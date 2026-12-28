#include "net/ledger.hpp"

#include <algorithm>
#include <cmath>

#include "fishing/fishing.hpp"
#include "hud/shop_data.hpp"
#include "save/daily_quests.hpp"
#include "save/quest_ladder.hpp"
#include "save/starting_save.hpp"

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

// everybody starts with these or gets them given
bool free_cosmetic(const std::string& id) {
    static const std::set<std::string> kFree{"species_rabbit", "species_lop", "species_bunny", "species_lop_bunny",
                                             "tail_rabbit", "tail_bunny", "pcolor_twi_cream", "scolor_twi_cream",
                                             "pattern_siamese", "pattern_wireframe"};
    for (const char* one : kStartingCosmetics)
        if (id == one) return true;
    return kFree.count(id) > 0;
}

// what a quest pays is for us to know, not for them to say
const QuestSpec* quest_spec(const std::string& title) {
    static const std::map<std::string, const QuestSpec*> kAll = [] {
        std::map<std::string, const QuestSpec*> out;
        auto add = [&](const auto& list) {
            for (const QuestSpec& q : list) out.emplace(q.title, &q);
        };
        add(kStartingQuests), add(kChicagoQuests), add(kDailyEasy), add(kDailyMedium), add(kDailyHard);
        out.emplace(kVoidQuest.title, &kVoidQuest);
        return out;
    }();
    const auto found = kAll.find(title);
    return found == kAll.end() ? nullptr : found->second;
}

// how many it takes at that tier
std::int64_t goal_of(const QuestSpec& q, std::int64_t tier) {
    if (q.goal) return std::int64_t(q.goal) << tier;
    return tier == 0 ? 1 : std::int64_t(5) << (tier - 1);
}

// "title_rank_25" -> 25, 0 if its not one
int rank_of(const std::string& id) {
    if (id.rfind("title_rank_", 0) != 0) return 0;
    return std::atoi(id.c_str() + 11);
}

}  // namespace

Prices load_prices(const std::filesystem::path& game_dir) {
    Prices out;
    auto cheapest = [](std::map<std::string, int>& into, const std::string& id, int cost) {
        const auto [at, added] = into.emplace(id, cost);
        if (!added) at->second = std::min(at->second, cost);
    };
    for (const char* shop : {"sell", "general_shop", "progression_shop", "vending", "spectral", "boat", "bait_shop"})
        for (const ShopSetup::Category& c : load_shop(game_dir, shop).categories)
            for (const ShopSetup::Entry& e : c.entries) {
                if (e.kind == ShopSetup::Kind::Item) cheapest(out.items, e.id, e.cost);
                if (e.kind == ShopSetup::Kind::Cosmetic) cheapest(out.cosmetics, e.id, e.cost);
                if (e.kind == ShopSetup::Kind::Lure) cheapest(out.lures, e.id, e.cost);
                if (e.kind == ShopSetup::Kind::License) cheapest(out.baits, e.id, e.cost);
                if (e.kind == ShopSetup::Kind::BaitUp) out.boxes.emplace(e.max_add, e.cost);
            }
    return out;
}

void Ledger::grant_item(const std::string& id, float size, int quality) {
    if (grants_.size() >= 256) grants_.erase(grants_.begin());
    grants_.push_back({id, double(size), quality});
}

void Ledger::add_xp(std::int64_t amount) {
    Variant rank = Variant::dictionary({{"level", level_}, {"xp", xp_}});
    chicago::add_xp(rank, amount);
    level_ = rank.find("level")->as_int(), xp_ = rank.find("xp")->as_int();
}

void Ledger::did(const std::string& action, int times) {
    for (auto& [id, q] : quests_)
        if (const QuestSpec* spec = quest_spec(q.title); spec && action == spec->action) q.progress += times;
}

void Ledger::caught(const GameData& game, const Catch& fish, bool dark) {
    const auto item = game.items.find(fish.id);
    if (item == game.items.end()) return;
    for (auto& [id, q] : quests_) {
        const QuestSpec* spec = quest_spec(q.title);
        if (!spec) continue;
        const std::string a = spec->action;
        if (catch_counts(a, spec->goal_id, item->second, fish) || (dark && (a == "catch_night" || a == "catch_lamp")))
            ++q.progress;
    }
}

void Ledger::use_bait(const std::string& id) {
    if (const auto found = stock_.find(id); found != stock_.end() && found->second.left > 0) --found->second.left;
}

std::int64_t Ledger::bait_left(const std::string& id) const {
    if (!heard_) return -1;
    const auto found = stock_.find(id);
    return found != stock_.end() && has_bait(id) ? found->second.left : 0;
}

bool Ledger::holds(const std::string& id) const {
    return std::any_of(items_.begin(), items_.end(),
                       [&](const auto& one) { return one.second.here && !one.second.unpaid && one.second.id == id; }) ||
           std::any_of(grants_.begin(), grants_.end(), [&](const Item& g) { return g.id == id; });
}

bool Ledger::has_bait(const std::string& id) const {
    if (id.empty()) return true;
    if (id != "worms" && !baits_.count(id)) return false;
    if (!heard_) return true;
    const auto found = stock_.find(id);
    return found != stock_.end() && found->second.left > 0;
}

void Ledger::grant_catch(const GameData& game, const std::string& id, float size, int quality, int xp) {
    grant_item(id, size, quality);
    add_xp((std::int64_t(xp) * 5 + 3) / 4);  // a deluxe drink adds a quarter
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
        if (item.id == id && !item.unpaid && item.opened < item.count) return ++item.opened > 0;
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

bool Ledger::send(const Variant& entry) {
    const Variant *ref = entry.find("ref"), *id = entry.find("id"), *size = entry.find("size"), *quality = entry.find("quality");
    if (!ref || !id) return false;
    Item item{id->as_string(), size ? size->as_real() : 1, quality ? quality->as_int() : 0};
    open_ = false;
    const auto found = items_.find(ref->as_int());
    if (found != items_.end()) {
        const bool theirs = !found->second.unpaid && found->second.id == item.id && found->second.quality == item.quality &&
                            same(found->second.size, item.size);
        if (theirs) items_.erase(found);
        return theirs;
    }
    // just caught, not told us yet. smth bought is told before the backpack opens
    return take_grant(item);
}

bool Ledger::holds_prop(const std::string& code, const GameData& game) const {
    return std::any_of(items_.begin(), items_.end(), [&](const auto& one) {
        // portable bait is used up as it goes down
        if (one.second.unpaid || (!one.second.here && code != "portable_bait")) return false;
        const auto item = game.items.find(one.second.id);
        return item != game.items.end() && item->second.prop_code == code;
    });
}

bool Ledger::shows(const std::string& id) const {
    if (const int rank = rank_of(id); rank > 0) return rank <= level_;
    return id.empty() || cosmetics_.count(id) > 0 || free_cosmetic(id);
}

bool Ledger::has_lure_effect(const std::string& effect) const {
    return effect.empty() ||
           std::any_of(lures_.begin(), lures_.end(), [&](const std::string& id) { return lure_effect(id) == effect; });
}

std::string Ledger::drink(std::int64_t ref) {
    const auto found = items_.find(ref);
    if (found == items_.end() || !found->second.here || found->second.unpaid || found->second.swigs >= found->second.count)
        return "";
    const std::string kind = brew_of(found->second.id);
    if (!kind.empty()) ++found->second.swigs, did("drink");
    return kind;
}

int Ledger::apply(const Variant& message, const GameData& game, const Prices& prices) {
    int refused = 0;
    heard_ = true;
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
            if (v.size() != 5 || items_.size() >= kMostItems) continue;
            const std::int64_t ref = v[0].as_int();
            Item item{v[1].as_string().substr(0, 48), v[2].as_real(), v[3].as_int(),
                      std::clamp<std::int64_t>(v[4].as_int(), 1, 9999)};
            if (!std::isfinite(item.size)) continue;
            const auto found = items_.find(ref);
            const bool known = found != items_.end() && found->second.quality == item.quality &&
                               same(found->second.size, item.size) &&
                               (found->second.id == item.id ||
                                (found->second.id == "flashlight" && item.id == "flashlight_dead"));  // bulb went
            if (known) {
                // more on the pile has to be payed for
                const std::int64_t extra = item.count - found->second.count;
                item.used = found->second.used;
                item.unpaid = found->second.unpaid;
                item.swigs = std::max<std::int64_t>(found->second.swigs - std::max<std::int64_t>(-extra, 0), 0);
                item.opened = std::max<std::int64_t>(found->second.opened - std::max<std::int64_t>(-extra, 0), 0);
                found->second = item;  // back out of the aquarium or whatever
                if (!trust && extra > 0 && owed_.size() < kMostItems) owed_.push_back({ref, extra}), found->second.unpaid = true;
            } else if (trust || take_grant(item)) {
                items_[ref] = item;
            } else if (!caught_only(game, item.id) && same(item.size, 1) && item.quality == 0 && owed_.size() < kMostItems) {
                // bought things are all one size and plain, bigger or better sells for more
                if (item.id != "empty_hand" && item.id != "fishing_rod_simple")
                    item.unpaid = true, owed_.push_back({ref, item.count});
                items_[ref] = item;
            } else {
                ++refused;
                items_.erase(ref);
            }
        }
    if (const Variant* gone = message.find("r"); gone && gone->is_array())
        for (const Variant& ref : gone->items())
            if (const auto found = items_.find(ref.as_int()); found != items_.end()) {
                if (found->second.swigs > 0) items_.erase(found);  // drunk, not somthing to sell
                else found->second.here = false;
            }

    if (const Variant* rank = message.find("x"); trust && rank && rank->is_array() && rank->items().size() == 2) {
        level_ = std::clamp<std::int64_t>(rank->items()[0].as_int(), 1, kMaxLevel);
        xp_ = std::clamp<std::int64_t>(rank->items()[1].as_int(), 0, 1'000'000);
    }

    std::set<std::string> won_items, won_cosmetics;  // rewards of what got claimed just now
    std::int64_t pot = 0;  // spent in this report, to pay for what turned up
    if (const Variant* list = message.find("q"); list && list->is_array() && list->items().size() <= 256) {
        std::map<std::int64_t, Quest> now;
        std::set<std::string> titles;  // one of each, or one catch would count many times
        for (const Variant& one : list->items()) {
            const auto& v = one.items();
            if (v.size() != 4) continue;
            const std::int64_t id = v[0].as_int();
            std::int64_t tier = std::clamp<std::int64_t>(v[1].as_int(), 0, 20);
            std::int64_t progress = std::clamp<std::int64_t>(v[3].as_int(), 0, 1'000'000);
            const std::string title = v[2].as_string().substr(0, 96);
            if (!titles.insert(title).second) continue;
            // they go up one claim at a time, new ones start at nothing, and we do the counting
            if (!trust) {
                auto had = quests_.find(id);
                // a new days daily takes the same number, its not the same quest
                if (had != quests_.end() && had->second.title != title) had = quests_.end();
                tier = std::min(tier, had == quests_.end() ? 0 : had->second.tier + 1);
                progress = had == quests_.end() ? 0 : had->second.progress;
            }
            now[id] = {tier, title, progress};
        }
        for (auto& [id, had] : quests_) {
            auto found = now.find(id);
            if (found != now.end() && found->second.title != had.title) found = now.end();
            if (found != now.end() && found->second.tier <= had.tier) continue;
            const QuestSpec* spec = quest_spec(had.title);
            if (!spec) continue;
            // did they do it? a tenth short is let go, for what happend between two reports
            const std::int64_t goal = goal_of(*spec, had.tier);
            const bool done = spec->action == std::string("rename") ? holds("hand_labeler")
                                                                    : had.progress >= goal - goal / 10;
            if (!done) continue;
            if (spec->action == std::string("rename") && !paid_once_.insert(had.title + std::to_string(had.tier)).second) continue;
            if (found != now.end()) found->second.progress = std::max<std::int64_t>(had.progress - goal, 0);
            budget_ += std::int64_t(spec->reward) << had.tier;
            add_xp(std::int64_t(std::floor(spec->reward * 0.3 / 5 + 0.5) * 5) << had.tier);
            for (const char* reward : spec->rewards) {
                const std::string r = reward ? reward : "";
                if (r.starts_with("$")) won_items.insert(r.substr(1));
                else if (r.starts_with("*")) won_cosmetics.insert({r.substr(1), "s" + r.substr(1)});
                else if (!r.empty()) won_cosmetics.insert(r);
            }
        }
        quests_ = std::move(now);
    }

    // a ring box thats gone paid out, $1000 or the ring
    for (auto& [ref, item] : items_)
        if (!item.here && !item.used && !item.unpaid && item.id == "ringbox") item.used = true, budget_ += 1000, ++passes_;

    const Variant* money = message.find("m");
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
                if (it->second.here || it->second.unpaid || (it->second.id == "ringbox" && !it->second.used)) {
                    ++it;
                    continue;
                }
                need -= worth(game, it->second.id, it->second.size, it->second.quality);
                did("sell");
                it = items_.erase(it);
            }
            const std::int64_t spare = std::clamp<std::int64_t>(budget_, 0, std::max<std::int64_t>(need, 0));
            budget_ -= spare, need -= spare;
            money_ = std::min(money_ + delta - std::max<std::int64_t>(need, 0), kMostMoney);
            if (need > 0) ++refused;
        } else if (delta < 0) {
            if (money_ + delta >= 0) pot = -delta;
            money_ = std::max<std::int64_t>(money_ + delta, 0);
        }
    }

    // items are cut over a few messages, the money comes in the last one and settles up
    if (money) {
        for (const Owed& owed : owed_) {
            const auto found = items_.find(owed.ref);
            if (found == items_.end()) continue;
            const std::string& id = found->second.id;
            const auto price = prices.items.find(id);
            bool fine = prices.empty() || won_items.count(id);
            // the camp loan hands you an island when the last bit is payed
            if (!fine && pot > 0 && id.rfind("prop_island_", 0) == 0) fine = true;
            if (!fine && price != prices.items.end() && pot >= price->second * owed.count)
                pot -= price->second * owed.count, fine = true;
            found->second.unpaid = false;  // payed for, or cut back to what was
            if (fine) continue;
            ++refused;
            if ((found->second.count -= owed.count) <= 0) items_.erase(found);
        }
        owed_.clear();
    }

    // bait and lures unlocked, rod upgrades: payed for like the rest
    auto unlock = [&](const char* key, std::set<std::string>& have, const std::map<std::string, int>& cost) {
        const Variant* list = message.find(key);
        if (!list || !list->is_array()) return;
        for (const Variant& one : list->items()) {
            const std::string id = one.as_string().substr(0, 48);
            if (have.count(id) || have.size() >= 64) continue;
            bool fine = trust || prices.empty();
            const auto price = cost.find(id);
            if (!fine && price != cost.end() && pot >= price->second) pot -= price->second, fine = true;
            if (fine) have.insert(id);
            else if (!id.empty() && id != "worms") ++refused;
        }
    };
    // a bigger tacklebox
    if (const Variant* box = message.find("k")) {
        const std::int64_t wants = std::clamp<std::int64_t>(box->as_int(), 5, 50);
        if (trust || prices.empty()) max_bait_ = wants;
        while (max_bait_ < wants) {
            const auto listed = prices.boxes.find(int(max_bait_ + 5));
            const std::int64_t cost = listed != prices.boxes.end()
                                          ? listed->second
                                          : kUpgradeCost[std::clamp<std::int64_t>(max_bait_ / 5 - 1, 0, 10)];
            if (pot < cost) break;
            pot -= cost, max_bait_ += 5;
        }
        if (max_bait_ < wants) ++refused;
    }
    const std::set<std::string> had_baits = baits_;
    unlock("B", baits_, prices.baits);
    unlock("L", lures_, prices.lures);
    // how much of each bait is left, going up means they payed for a refill
    if (const Variant* list = message.find("s"); list && list->is_array())
        for (const Variant& one : list->items()) {
            const auto& v = one.items();
            if (v.size() != 2) continue;
            const std::string id = v[0].as_string().substr(0, 48);
            if (!stock_.count(id) && stock_.size() >= 32) continue;
            const std::int64_t count = std::clamp<std::int64_t>(v[1].as_int(), 0, max_bait_);
            Stock& s = stock_[id];
            const bool fresh = baits_.count(id) && !had_baits.count(id);  // comes full
            if (trust || prices.empty() || fresh) {
                s.left = count;
            } else if (count > s.left && (count > s.said || count == max_bait_)) {
                // filled from what we count: a bait used since their last report still counts
                const int cost = restock_cost(id, s.left, max_bait_);
                if (pot >= cost) pot -= cost, s.left = count;
                else if (count > s.said) ++refused;
            } else {
                s.left = std::min(s.left, count);
            }
            s.said = count;
        }
    if (const Variant* rod = message.find("u"); rod && rod->is_array() && rod->items().size() == 4) {
        int* levels[]{&rod_chance_, &rod_luck_, &buddy_level_, &rod_speed_};
        for (std::size_t i = 0; i < 4; ++i) {
            const int wants = int(std::clamp<std::int64_t>(rod->items()[i].as_int(), 0, 5));
            if (trust || prices.empty()) *levels[i] = wants;
            while (*levels[i] < wants && pot >= kUpgradeCost[*levels[i]]) pot -= kUpgradeCost[(*levels[i])++];
            if (*levels[i] < wants) ++refused;
        }
    }

    if (const Variant* list = message.find("c"); list && list->is_array())
        for (const Variant& one : list->items()) {
            const std::string id = one.as_string().substr(0, 64);
            if (cosmetics_.count(id) || cosmetics_.size() >= 4096) continue;
            bool fine = trust || free_cosmetic(id) || won_cosmetics.count(id) || rank_of(id) > 0;  // ranks: see shows()
            const auto price = prices.cosmetics.find(id);
            if (!fine && price != prices.cosmetics.end() && pot >= price->second) pot -= price->second, fine = true;
            const auto made = game.cosmetics.find(id);
            if (!fine && passes_ > 0 && (id == "accessory_ring" || (made != game.cosmetics.end() && made->second.chest_reward)))
                --passes_, fine = true;
            if (!fine && prices.empty()) fine = true;
            if (fine) cosmetics_.insert(id), bad_cosmetics_.erase(id);
            else if (bad_cosmetics_.size() < 4096 && bad_cosmetics_.insert(id).second) ++refused;
        }
    if (money) open_ = false;  // thats the whole save heard, whatever they say next
    return refused;
}

std::vector<Variant> wallet_changes(const Variant& player, WalletSent& sent) {
    std::map<std::int64_t, std::string> now;
    Variant added = Variant::array(), gone = Variant::array(), cosmetics = Variant::array(), quests = Variant::array();
    auto item = [&](const Variant& entry) {
        const Variant *ref = entry.find("ref"), *id = entry.find("id");
        if (!ref || !id || id->as_string() == "empty" || now.size() >= kMostItems) return;
        const Variant *size = entry.find("size"), *quality = entry.find("quality"), *count = entry.find("count");
        const std::int64_t n = count ? std::max<std::int64_t>(count->as_int(), 1) : 1;
        const double big = size ? size->as_real() : 1;
        const std::int64_t q = quality ? quality->as_int() : 0;
        std::string& like = now[ref->as_int()];
        like = id->as_string() + ' ' + std::to_string(big) + ' ' + std::to_string(q) + ' ' + std::to_string(n);
        const auto had = sent.items.find(ref->as_int());
        if (had != sent.items.end() && had->second == like) return;
        Variant one = Variant::array();
        one.items() = {Variant(ref->as_int()), Variant(id->as_string()), Variant(big), Variant(q), Variant(n)};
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
            const Variant *tier = q.find("tier"), *title = q.find("title");
            Variant one = Variant::array();
            const Variant* progress = q.find("progress");
            one.items() = {Variant(id.as_int()), Variant(tier ? tier->as_int() : 0), Variant(title ? title->as_string() : ""),
                           Variant(progress ? progress->as_int() : 0)};
            if (quests.items().size() < 256) quests.items().push_back(std::move(one));
            said += std::to_string(id.as_int()) + ':' + std::to_string(tier ? tier->as_int() : 0) + ' ';
        }
    const Variant* money = player.find("money");
    const std::int64_t cash = money ? money->as_int() : 0;

    Variant baits = Variant::array(), lures = Variant::array(), rod = Variant::array();
    std::string gear;
    for (const auto& [key, into] : {std::pair{"bait_unlocked", &baits}, {"lure_unlocked", &lures}})
        if (const Variant* list = player.find(key); list && list->is_array())
            for (const Variant& id : list->items())
                if (into->items().size() < 64) into->items().emplace_back(id.as_string()), gear += id.as_string() + ' ';
    for (const char* key : {"rod_chance", "rod_luck", "buddy_level", "rod_speed"}) {
        const Variant* level = player.find(key);
        rod.items().emplace_back(level ? level->as_int() : 0);
        gear += std::to_string(rod.items().back().as_int()) + ' ';
    }

    const Variant* box = player.find("max_bait");
    const std::int64_t most = box ? box->as_int() : 5;
    gear += std::to_string(most) + ' ';
    Variant stock = Variant::array();
    if (const Variant* list = player.find("bait_inv"); list && list->is_dictionary())
        for (const auto& [id, count] : list->pairs()) {
            if (stock.items().size() >= 32) break;
            Variant one = Variant::array();
            one.items() = {Variant(id.as_string()), Variant(count.as_int())};
            stock.items().push_back(std::move(one));
            gear += id.as_string() + ' ' + std::to_string(count.as_int()) + ' ';
        }
    // only counts when they join, after that the server keeps its own
    const Variant *level = player.find("level"), *xp = player.find("xp");
    Variant rank = Variant::array();
    rank.items() = {Variant(level ? level->as_int(1) : 1), Variant(xp ? xp->as_int() : 0)};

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
        said == sent.quests && cash == sent.money && gear == sent.gear)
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
    last.set("B", std::move(baits));
    last.set("L", std::move(lures));
    last.set("u", std::move(rod));
    last.set("k", Variant(most));
    last.set("s", std::move(stock));
    if (!sent.any) last.set("x", std::move(rank));
    out.push_back(std::move(last));
    sent.items = std::move(now);
    sent.money = cash;
    sent.quests = said;
    sent.gear = gear;
    sent.any = true;
    return out;
}

}  // namespace chicago
