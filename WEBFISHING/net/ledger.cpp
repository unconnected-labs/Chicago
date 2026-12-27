#include "net/ledger.hpp"

#include <algorithm>
#include <cmath>

#include "fishing/fishing.hpp"

namespace chicago {
namespace {

constexpr std::size_t kMostItems = 20000, kChunk = 100;
constexpr std::int64_t kMostMoney = 1'000'000'000'000;

std::int64_t number(const Variant* v) { return v ? std::clamp<std::int64_t>(v->as_int(), -kMostMoney, kMostMoney) : 0; }

// things you get by catching or digging, the rest you just buy
bool caught_only(const GameData& game, const std::string& id) {
    const auto found = game.items.find(id);
    return found != game.items.end() && found->second.loot_table != "none";
}

int worth(const GameData& game, const std::string& id, double size, std::int64_t quality) {
    const Variant entry = Variant::dictionary({{"id", id}, {"size", size}, {"quality", quality}});
    return item_worth(game, entry);
}

bool same(double a, double b) { return std::abs(a - b) <= 0.01 + std::abs(a) * 1e-5; }

}  // namespace

void Ledger::grant_item(const std::string& id, float size, int quality) {
    if (grants_.size() >= 256) grants_.erase(grants_.begin());
    grants_.push_back({id, double(size), quality});
}

void Ledger::grant_catch(const GameData& game, const std::string& id, float size, int quality) {
    grant_item(id, size, quality);
    // lucky lure and catchers luck pay a bit on top, this is the most they can
    const std::int64_t value = worth(game, id, size, quality);
    budget_ += value / 10 + 1 + std::max<std::int64_t>(10, value * 3 / 10) + 2;
}

bool Ledger::take_grant(const Item& item) {
    const auto found = std::find_if(grants_.begin(), grants_.end(), [&](const Item& g) {
        return g.id == item.id && g.quality == item.quality && same(g.size, item.size);
    });
    if (found == grants_.end()) return false;
    grants_.erase(found);
    return true;
}

bool Ledger::use(const std::string& id) {
    for (auto& [ref, item] : items_)
        if (item.id == id && !item.used) return item.used = true;
    return false;
}

void Ledger::grant_chest(const std::string& id) {
    if (!use(id)) return;
    budget_ += id == "ringbox" ? 1000 : 100;
    ++passes_;
}

void Ledger::grant_ticket(const std::string& id, std::int64_t most) {
    if (use(id)) budget_ += most;
}

bool Ledger::send(const Variant& entry, const GameData& game) {
    const Variant *ref = entry.find("ref"), *id = entry.find("id"), *size = entry.find("size"), *quality = entry.find("quality");
    if (!ref || !id) return false;
    Item item{id->as_string(), size ? size->as_real() : 1, quality ? quality->as_int() : 0};
    const auto found = items_.find(ref->as_int());
    if (found != items_.end()) {
        const bool theirs = found->second.id == item.id && found->second.quality == item.quality &&
                            same(found->second.size, item.size);
        if (theirs) items_.erase(found);
        return theirs;
    }
    // just caught, not told us yet
    return take_grant(item) || (!caught_only(game, item.id) && game.items.count(item.id));
}

int Ledger::apply(const Variant& message, const GameData& game) {
    int refused = 0;
    const Variant* opening = message.find("o");
    const bool trust = open_ && opening && opening->as_int() != 0;
    if (!trust) open_ = false;

    if (const Variant* gifts = message.find("g"); trust && gifts && gifts->is_array())
        for (const Variant& one : gifts->items())
            if (const auto& v = one.items(); v.size() == 3)
                grant_item(v[0].as_string().substr(0, 48), float(v[1].as_real()), int(v[2].as_int()));

    if (const Variant* added = message.find("a"); added && added->is_array())
        for (const Variant& one : added->items()) {
            const auto& v = one.items();
            if (v.size() != 4 || items_.size() >= kMostItems) continue;
            const std::int64_t ref = v[0].as_int();
            Item item{v[1].as_string().substr(0, 48), v[2].as_real(), v[3].as_int()};
            if (!std::isfinite(item.size)) continue;
            const auto found = items_.find(ref);
            if (found != items_.end() && found->second.id == item.id && found->second.quality == item.quality &&
                same(found->second.size, item.size)) {
                found->second.here = true;  // back out of the aquarium or whatever
            } else if (trust || take_grant(item) || !caught_only(game, item.id)) {
                items_[ref] = item;
            } else {
                ++refused;
                items_.erase(ref);
            }
        }
    if (const Variant* gone = message.find("r"); gone && gone->is_array())
        for (const Variant& ref : gone->items())
            if (const auto found = items_.find(ref.as_int()); found != items_.end()) found->second.here = false;

    bool claimed = false;
    if (const Variant* list = message.find("q"); list && list->is_array() && list->items().size() <= 256) {
        std::map<std::int64_t, Quest> now;
        for (const Variant& one : list->items()) {
            const auto& v = one.items();
            if (v.size() == 3)
                now[v[0].as_int()] = {v[1].as_int(), std::clamp<std::int64_t>(v[2].as_int(), 0, 20000)};
        }
        for (const auto& [id, had] : quests_) {
            const auto found = now.find(id);
            if (found == now.end() || found->second.tier > had.tier) budget_ += had.gold, claimed = true;
        }
        quests_ = std::move(now);
    }

    // a ring box thats gone paid out, $1000 or the ring
    for (auto& [ref, item] : items_)
        if (!item.here && !item.used && item.id == "ringbox") item.used = true, budget_ += 1000, ++passes_;

    const Variant* money = message.find("m");
    bool paid = false;
    if (money) {
        const std::int64_t now = number(money);
        std::int64_t delta = now - reported_;
        reported_ = now;
        if (trust) {
            money_ = std::max<std::int64_t>(now, 0);
        } else if (delta > 0) {
            // selling first: whatever left the bag pays for it. then lure money and such
            std::int64_t need = delta;
            for (auto it = items_.begin(); it != items_.end() && need > 0;) {
                if (it->second.here || (it->second.id == "ringbox" && !it->second.used)) {
                    ++it;
                    continue;
                }
                need -= worth(game, it->second.id, it->second.size, it->second.quality);
                it = items_.erase(it);
            }
            const std::int64_t spare = std::clamp<std::int64_t>(budget_, 0, std::max<std::int64_t>(need, 0));
            budget_ -= spare, need -= spare;
            money_ = std::min(money_ + delta - std::max<std::int64_t>(need, 0), kMostMoney);
            if (need > 0) ++refused;
        } else if (delta < 0) {
            paid = money_ + delta >= 0;
            money_ = std::max<std::int64_t>(money_ + delta, 0);
        }
    }

    if (const Variant* list = message.find("c"); list && list->is_array())
        for (const Variant& one : list->items()) {
            const std::string id = one.as_string().substr(0, 64);
            if (cosmetics_.count(id) || cosmetics_.size() >= 4096) continue;
            bool fine = trust || id.rfind("title_rank_", 0) == 0 || claimed || paid;
            if (!fine && passes_ > 0) --passes_, fine = true;
            if (fine) cosmetics_.insert(id), bad_cosmetics_.erase(id);
            else if (bad_cosmetics_.size() < 4096 && bad_cosmetics_.insert(id).second) ++refused;
        }
    return refused;
}

std::vector<Variant> wallet_changes(const Variant& player, WalletSent& sent) {
    std::map<std::int64_t, std::string> now;
    Variant added = Variant::array(), gone = Variant::array(), cosmetics = Variant::array(), quests = Variant::array();
    auto item = [&](const Variant& entry) {
        const Variant *ref = entry.find("ref"), *id = entry.find("id");
        if (!ref || !id || id->as_string() == "empty" || now.size() >= kMostItems) return;
        const Variant *size = entry.find("size"), *quality = entry.find("quality");
        const double big = size ? size->as_real() : 1;
        const std::int64_t q = quality ? quality->as_int() : 0;
        std::string& like = now[ref->as_int()];
        like = id->as_string() + ' ' + std::to_string(big) + ' ' + std::to_string(q);
        const auto had = sent.items.find(ref->as_int());
        if (had != sent.items.end() && had->second == like) return;
        Variant one = Variant::array();
        one.items() = {Variant(ref->as_int()), Variant(id->as_string()), Variant(big), Variant(q)};
        added.items().push_back(std::move(one));
    };
    if (const Variant* bag = player.find("inventory"); bag && bag->is_array())
        for (const Variant& entry : bag->items()) item(entry);
    if (const Variant* fish = player.find("saved_aqua_fish")) item(*fish);
    for (const auto& [ref, like] : sent.items)
        if (!now.count(ref)) gone.items().emplace_back(ref);

    if (const Variant* list = player.find("cosmetics_unlocked"); list && list->is_array())
        for (const Variant& id : list->items())
            if (sent.cosmetics.insert(id.as_string()).second) cosmetics.items().emplace_back(id.as_string());

    std::string said;
    if (const Variant* list = player.find("quests"); list && list->is_dictionary())
        for (const auto& [id, q] : list->pairs()) {
            const Variant *tier = q.find("tier"), *gold = q.find("gold_reward");
            Variant one = Variant::array();
            one.items() = {Variant(id.as_int()), Variant(tier ? tier->as_int() : 0), Variant(gold ? gold->as_int() : 0)};
            if (quests.items().size() < 256) quests.items().push_back(std::move(one));
            said += std::to_string(id.as_int()) + ':' + std::to_string(tier ? tier->as_int() : 0) + ' ';
        }
    const Variant* money = player.find("money");
    const std::int64_t cash = money ? money->as_int() : 0;

    // gifts still sitting unopened in the mailbox, so accepting them later counts
    Variant gifts = Variant::array();
    if (const Variant* mail = player.find("inbound_mail"); !sent.any && mail && mail->is_array())
        for (const Variant& letter : mail->items())
            if (const Variant* list = letter.find("items"); list && list->is_array())
                for (const Variant& entry : list->items()) {
                    const Variant *id = entry.find("id"), *size = entry.find("size"), *quality = entry.find("quality");
                    if (!id || gifts.items().size() >= 256) continue;
                    Variant one = Variant::array();
                    one.items() = {Variant(id->as_string()), Variant(size ? size->as_real() : 1.0),
                                   Variant(quality ? quality->as_int() : 0)};
                    gifts.items().push_back(std::move(one));
                }

    std::vector<Variant> out;
    if (sent.any && added.items().empty() && gone.items().empty() && cosmetics.items().empty() &&
        said == sent.quests && cash == sent.money)
        return out;
    // cut up, with the money and such in the last one
    auto message = [&] {
        Variant m = Variant::dictionary({{"type", "wallet"}});
        if (!sent.any) m.set("o", Variant(std::int64_t(1)));
        return m;
    };
    auto cut = [&](const char* key, const Variant& list) {
        for (std::size_t at = 0; at < list.items().size(); at += kChunk) {
            Variant part = Variant::array();
            const auto first = list.items().begin() + std::ptrdiff_t(at);
            part.items().assign(first, first + std::ptrdiff_t(std::min(kChunk, list.items().size() - at)));
            Variant m = message();
            m.set(key, std::move(part));
            out.push_back(std::move(m));
        }
    };
    cut("g", gifts);
    cut("a", added);
    cut("r", gone);
    cut("c", cosmetics);
    // the cosmetics go after the money in the same message so a buy lines up
    Variant last = message();
    if (!cosmetics.items().empty()) last.set("c", *out.back().find("c")), out.pop_back();
    last.set("m", Variant(cash));
    last.set("q", std::move(quests));
    out.push_back(std::move(last));
    sent.items = std::move(now);
    sent.money = cash;
    sent.quests = said;
    sent.any = true;
    return out;
}

}  // namespace chicago
