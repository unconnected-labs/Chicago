// the host has the last word on where a player is
#include <random>
#include "save/saves.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

#include "fishing/fishing.hpp"
#include "hud/shop_data.hpp"
#include "net/ledger.hpp"
#include "net/net.hpp"
#include "net/referee.hpp"

using namespace chicago;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

int main() {
    const std::filesystem::path zones = std::filesystem::path(CHICAGO_GAME_DIR) / ".chicago_export" / "zones";
    if (!std::filesystem::exists(zones / "main_zone" / "zone.txt")) {
        std::puts("authority: no exported zones, skipped");
        return 0;
    }
    // props go down only beside their owner
    {
        Referee referee(zones);
        referee.add(1);
        CHECK(referee.warp(1, "tutorial_zone", "start", nullptr, {}));
        Vec3 at;
        std::string zone;
        CHECK(referee.where(1, at, zone));
        CHECK(referee.can_reach(1, at + Vec3{10, 0, 0}));
        CHECK(!referee.can_reach(1, at + Vec3{200, 0, 0}));
        CHECK(!referee.can_reach(2, at));
    }
    // the servers count of your stuff: honest changes pass, made up ones dont
    {
        const GameData game = load_game_data(zones.parent_path().parent_path());
        auto item = [](std::int64_t ref, const char* id, double size) {
            return Variant::dictionary({{"id", id}, {"ref", ref}, {"size", size}, {"quality", std::int64_t(0)}});
        };
        Variant save = Variant::dictionary({{"money", std::int64_t(25)}, {"inventory", Variant::array()},
                                            {"cosmetics_unlocked", Variant::array()}});
        for (int i = 1; i <= 250; ++i) save.find("inventory")->items().push_back(item(i, "fish_lake_salmon", 40));
        const Variant mine = save;
        const Prices prices = load_prices(zones.parent_path().parent_path());
        CHECK(!prices.empty() && prices.items.count("potion_coffee") && prices.items.count("skateboard"));
        Ledger books;
        WalletSent sent;
        auto tell = [&] {
            int refused = 0;
            for (const Variant& m : wallet_changes(save, sent)) {
                CHECK(m.encode().size() < 16 * 1024);
                refused += books.apply(m, game, prices);
            }
            return refused;
        };
        CHECK(tell() == 0 && books.money() == 25 && books.has(250));  // their save comes in as it is
        CHECK(wallet_changes(save, sent).empty());
        CHECK(save.encode() == mine.encode());  // and is never written
        auto& bag = save.find("inventory")->items();
        // money from nowhere, then a fish from nowhere
        save.set("money", std::int64_t(100000));
        CHECK(tell() == 1 && books.money() == 25);
        bag.push_back(item(900, "fish_lake_salmon", 900));
        CHECK(tell() == 1 && !books.has(900));
        // one the server rolled is fine, selling it pays
        books.grant_catch(game, "fish_lake_salmon", 50, 0);
        bag.push_back(item(901, "fish_lake_salmon", 50));
        CHECK(tell() == 0 && books.has(901));
        const int value = item_worth(game, bag.back());
        bag.pop_back();
        save.set("money", std::int64_t(100000 + value));
        CHECK(tell() == 0 && books.money() == 25 + value && !books.has(901));
        // shop things at the shop price, not a cent under
        std::int64_t have = 100000 + value;
        auto spend = [&](std::int64_t much) { save.set("money", have -= much); };
        books.grant_money(5000);
        save.set("money", have += 5000);
        CHECK(tell() == 0);
        const int coffee = prices.items.at("potion_coffee"), board = prices.items.at("skateboard");
        bag.push_back(item(902, "potion_coffee", 1));
        spend(coffee);
        CHECK(tell() == 0 && books.has(902));
        bag.back().set("count", Variant(std::int64_t(3)));  // two more on the pile
        spend(coffee * 2);
        CHECK(tell() == 0);
        bag.back().set("count", Variant(std::int64_t(9)));  // six free ones
        CHECK(tell() == 1);
        bag.push_back(item(903, "skateboard", 1));
        spend(board - 1);
        CHECK(tell() == 1 && !books.has(903));
        bag.push_back(item(904, "skateboard", 1));  // nothing payed at all
        CHECK(tell() == 1 && !books.has(904));
        bag.push_back(item(905, "flashlight", 1));
        spend(prices.items.at("flashlight"));
        CHECK(tell() == 0);
        bag.back().set("id", Variant("flashlight_dead"));
        CHECK(tell() == 0 && books.has(905));
        // looks the same
        const auto& [hat, cost] = *std::find_if(prices.cosmetics.begin(), prices.cosmetics.end(),
                                                [](const auto& c) { return c.second > 1; });
        auto wear = [&](const std::string& id) { save.find("cosmetics_unlocked")->items().emplace_back(id); };
        wear(hat);
        spend(1);
        CHECK(tell() == 1 && books.refused(hat));
        const auto next = std::find_if(prices.cosmetics.begin(), prices.cosmetics.end(),
                                       [&](const auto& c) { return c.second > 1 && c.first != hat; });
        wear(next->first);
        spend(next->second);
        CHECK(tell() == 0 && !books.refused(next->first));
        wear("not_sold_anywhere");
        spend(100);
        CHECK(tell() == 1);
        // gifting: only real ones, only once
        CHECK(!books.send(item(900, "fish_lake_salmon", 900)));
        CHECK(books.send(item(1, "fish_lake_salmon", 40)));
        // fishing gear is the same: what they came with, then only whats payed for
        CHECK(!books.has_bait("leeches") && !books.has_lure_effect("gold") && books.rod_luck() == 0);
        const auto bait = *prices.baits.rbegin();
        save.set("bait_unlocked", Variant::array());
        save.set("rod_luck", std::int64_t(3));
        save.find("bait_unlocked")->items().emplace_back(bait.first);
        CHECK(tell() == 2 && books.rod_luck() == 0 && !books.has_bait(bait.first));
        save.set("rod_luck", std::int64_t(1));
        save.find("bait_unlocked")->items().emplace_back("worms");
        spend(100);
        CHECK(tell() >= 0 && books.rod_luck() == 1);
        // drinking takes one you have, once each
        auto& now = save.find("inventory")->items();  // the sets above moved it
        now.push_back(Variant::dictionary({{"id", "potion_speed"}, {"ref", std::int64_t(950)}, {"size", 1.0}, {"quality", std::int64_t(0)}}));
        books.grant_item("potion_speed", 1, 0);
        tell();
        CHECK(books.drink(950) == "speed" && books.drink(950).empty() && books.drink(12345).empty());
        now.pop_back();
        tell();
        CHECK(!books.has(950));
        // only whats on their record shows on them
        CHECK(books.shows("species_cat") && books.shows(next->first) && !books.shows(hat) && !books.shows("hat_nobody_reported"));
        CHECK(!books.send(item(1, "fish_lake_salmon", 40)));
        CHECK(!books.send(item(2, "fish_lake_salmon", 400)));
    }
    // quests pay what we say, ranks are earned, bait runs out
    {
        const GameData game = load_game_data(zones.parent_path().parent_path());
        const Prices prices = load_prices(zones.parent_path().parent_path());
        auto quest = [](const char* title, std::int64_t tier) {
            return Variant::dictionary({{"title", title}, {"tier", tier}, {"gold_reward", std::int64_t(20000)}});
        };
        Variant quests = Variant::dictionary();
        quests.pairs().emplace_back(Variant(std::int64_t(1)), quest("Catch Lake Fish", 0));
        quests.pairs().emplace_back(Variant(std::int64_t(2)), quest("made up", 0));
        Variant save = Variant::dictionary({{"money", std::int64_t(0)}, {"level", std::int64_t(10)}, {"quests", quests},
                                            {"max_bait", std::int64_t(5)},
                                            {"bait_inv", Variant::dictionary({{"cricket", std::int64_t(1)}})},
                                            {"bait_unlocked", Variant::array({"cricket"})}});
        Ledger books;
        WalletSent sent;
        auto tell = [&] {
            int refused = 0;
            for (const Variant& m : wallet_changes(save, sent)) refused += books.apply(m, game, prices);
            return refused;
        };
        CHECK(tell() == 0);
        CHECK(books.shows("title_rank_10") && !books.shows("title_rank_15"));
        save.set("level", std::int64_t(50));  // saying so later does nothing
        save.set("money", std::int64_t(20000));
        save.find("quests")->pairs().pop_back();  // the made up one pays nothing
        CHECK(tell() == 1 && books.money() == 0 && !books.shows("title_rank_50"));
        // claiming what they havent done pays nothing
        save.find("quests")->pairs()[0].second = quest("Catch Lake Fish", 1);
        save.set("money", std::int64_t(20000 + 25));
        CHECK(tell() == 1 && books.money() == 0);
        // done for real (5 then 10 lake fish), it pays what we say
        for (int i = 0; i < 10; ++i) books.caught(game, Catch{"fish_lake_salmon", 50}, false);
        save.set("money", std::int64_t(0));
        CHECK(tell() == 0);
        save.find("quests")->pairs()[0].second = quest("Catch Lake Fish", 2);
        save.set("money", std::int64_t(50));
        CHECK(tell() == 0 && books.money() == 50);
        // out of bait, then a refill has to be payed for
        CHECK(books.has_bait("cricket"));
        books.use_bait("cricket");
        CHECK(!books.has_bait("cricket"));
        save.find("bait_inv")->set("cricket", Variant(std::int64_t(0)));
        CHECK(tell() == 0);
        save.find("bait_inv")->set("cricket", Variant(std::int64_t(5)));
        CHECK(tell() == 1 && !books.has_bait("cricket"));
        save.find("bait_inv")->set("cricket", Variant(std::int64_t(0)));
        CHECK(tell() == 0);
        save.find("bait_inv")->set("cricket", Variant(std::int64_t(5)));
        save.set("money", std::int64_t(50 - restock_cost("cricket", 0, 5)));
        CHECK(tell() == 0 && books.has_bait("cricket") && books.money() == 50 - restock_cost("cricket", 0, 5));
        // one used and refilled between two reports: their count reads full both times, its still a refill
        books.use_bait("cricket");
        const int refill = restock_cost("cricket", 4, 5);
        save.set("money", std::int64_t(50 - restock_cost("cricket", 0, 5) - refill));
        CHECK(tell() == 0 && books.bait_left("cricket") == 5);
        std::mt19937 dice(1);
        Reel reel(1, 1, dice);
        reel.challenge(1234);
        int seen = 0, frame = 0;
        for (; frame < 600 && !reel.over(); ++frame) {
            reel.step(true, true);
            for (const Reel::Star& star : reel.stars()) seen = std::max(seen, star.id);
        }
        // the reel counts down 120 frames before the stars start
        CHECK(seen == stars_by(1234, frame - 120));
        // the same quest twice over only counts once
        save.find("quests")->pairs().emplace_back(Variant(std::int64_t(9)), quest("Catch Lake Fish", 0));
        tell();
        save.find("quests")->pairs().pop_back();
        const std::int64_t before = books.money();
        save.set("money", std::int64_t(before + 25));
        CHECK(tell() == 1 && books.money() == before);
        // buddy upgrades and gloves arent just claimed
        save.set("buddy_level", std::int64_t(5));
        CHECK(tell() == 1 && books.buddy_level() == 0 && !books.holds("boxing_glove_super"));
    }
    // an honest player catching, selling and claiming for a long while is never told no
    {
        const GameData game = load_game_data(zones.parent_path().parent_path());
        const Prices prices = load_prices(zones.parent_path().parent_path());
        Saves saves(std::filesystem::temp_directory_path() / "chicago_honest", game, true);
        saves.load_slot(0);  // empty folder, so a new one
        Variant& save = saves.player();
        Ledger books;
        WalletSent sent;
        std::mt19937 dice(7);
        int refused = 0, claims = 0;
        auto tell = [&] {
            for (const Variant& m : wallet_changes(save, sent)) refused += books.apply(m, game, prices);
        };
        tell();
        std::vector<std::pair<std::string, float>> fish;
        for (const auto& [id, info] : game.items)
            if (info.loot_table == "lake" || info.loot_table == "ocean") fish.emplace_back(id, info.average_size);
        std::sort(fish.begin(), fish.end());
        for (int i = 0; i < 3000; ++i) {
            const auto& [id, size] = fish[dice() % fish.size()];
            Catch c{id, size * float(0.2 + (dice() % 30) / 10.0), int(dice() % 3)};
            c.xp = 20, c.rain = dice() % 4 == 0;
            books.grant_catch(game, c.id, c.size, c.quality, c.xp);
            books.caught(game, c, false);
            keep_catch(save, game, c, dice);
            tell();
            if (i % 5 == 4) {
                int earned = 0;
                sell_all(save, game, earned);
                tell();
            }
            std::vector<std::int64_t> ids;
            for (const auto& [key, q] : save.find("quests")->pairs()) ids.push_back(key.as_int());
            for (const std::int64_t quest : ids)
                if (!claim_quest(save, game, quest).empty()) ++claims, tell();
        }
        CHECK(claims > 40);
        CHECK(refused == 0);
        CHECK(books.money() == save.find("money")->as_int());
        std::printf("honest: %d claims, %d refused, level %d\n", claims, refused, books.level());
    }
    // catfish come out at night, perch by day
    {
        const GameData game = load_game_data(zones.parent_path().parent_path());
        CHECK(day_phase(6000) == kByDay && day_phase(12200) == kTwilight && day_phase(18000) == kByNight);
        auto seen = [&](const char* id, int phase) {
            std::mt19937 dice(3);
            Cast cast;
            cast.table = "lake", cast.bait = "gildedworm", cast.junk = 0, cast.phase = phase;
            int n = 0;
            Catch c;
            for (int i = 0; i < 4000; ++i) n += roll_catch(game, cast, dice, c) && c.id == id;
            return n;
        };
        CHECK(seen("fish_lake_catfish", kByNight) * 2 > seen("fish_lake_catfish", kByDay) * 3);
        CHECK(seen("fish_lake_perch", kByDay) * 4 > seen("fish_lake_perch", kByNight) * 5);
        CHECK(seen("fish_lake_walleye", kTwilight) * 4 > seen("fish_lake_walleye", kByDay) * 5);
        // no hour gets taken over by one fish
        for (const int phase : {kByDay, kTwilight, kByNight}) {
            int most = 0;
            for (const auto& [id, info] : game.items)
                if (info.category == "fish" && info.loot_table == "lake") most = std::max(most, seen(id.c_str(), phase));
            std::printf("variety: phase %d, the commonest is %.1f%%\n", phase, most / 40.0);
            CHECK(most < 4000 / 8);
        }
        int plain = 0;
        for (const auto& [id, info] : game.items)
            if (info.category == "fish" && info.loot_table == "lake") plain = std::max(plain, seen(id.c_str(), -1));
        std::printf("variety: without habits the commonest is %.1f%%\n", plain / 40.0);
        CHECK(seen("fish_lake_perch", kByNight) > 0);  // rarer, never gone
    }
    // holes a fiddled client could go through
    {
        const GameData game = load_game_data(zones.parent_path().parent_path());
        using V = Variant;
        auto arr = [](std::vector<V> items) { V a = V::array(); a.items() = std::move(items); return a; };
        auto item = [&](std::int64_t ref, const char* id, double size, std::int64_t quality) {
            return arr({V(ref), V(std::string(id)), V(size), V(quality), V(std::int64_t(1))});
        };
        auto msg = [&](bool opening, std::int64_t money, std::vector<V> added, std::vector<V> gone = {}) {
            V m = V::dictionary({{"type", "wallet"}});
            if (opening) m.set("o", V(std::int64_t(1)));
            m.set("a", arr(std::move(added))), m.set("r", arr(std::move(gone)));
            if (money >= 0) m.set("m", V(money));
            return m;
        };
        auto gift = [&](std::int64_t ref, const char* id) {
            return V::dictionary({{"ref", ref}, {"id", std::string(id)}, {"size", 1.0}, {"quality", std::int64_t(0)}});
        };
        Referee referee(zones);
        referee.add(1);
        // saying its the first report again changes nothing
        referee.wallet(1, msg(true, 0, {}));
        referee.wallet(1, msg(true, 999999, {}));
        CHECK(referee.ledger(1)->money() == 0);
        // a letter to yourself makes nothing up
        V letter = V::dictionary({{"items", arr({gift(100, "prop_toilet")})}});
        CHECK(referee.post(1, 1, letter) == 1 && letter.find("items")->items().empty());
        // not payed for yet: cant be used, sent or sold
        referee.wallet(1, msg(false, -1, {item(7, "prop_toilet", 1, 0)}));
        CHECK(!referee.ledger(1)->holds("prop_toilet"));
        letter = V::dictionary({{"items", arr({gift(7, "prop_toilet")})}});
        CHECK(referee.post(1, 1, letter) == 1);
        referee.wallet(1, msg(false, -1, {item(7, "prop_toilet", 1, 0)}));  // saying it again dont help
        CHECK(!referee.ledger(1)->holds("prop_toilet"));
        // bought things dont come bigger or better
        CHECK(referee.wallet(1, msg(false, 0, {item(8, "tambourine", 50, 0)})) >= 1);
        CHECK(!referee.ledger(1)->holds("tambourine"));
        CHECK(referee.wallet(1, msg(false, 0, {item(9, "tambourine", 1, 5)})) >= 1);
        // the labeler quest pays one time
        const Prices prices = load_prices(zones.parent_path().parent_path());
        Ledger books;
        const V quest = arr({arr({V(std::int64_t(1)), V(std::int64_t(0)), V("#37 Name Something with the Hand Labeler"), V(std::int64_t(0))})});
        auto quests = [&](bool opening, std::int64_t money, const V& list) {
            V m = msg(opening, money, opening ? std::vector<V>{item(1, "hand_labeler", 1, 0)} : std::vector<V>{});
            m.set("q", list);
            books.apply(m, game, prices);
        };
        quests(true, 0, quest);
        quests(false, 250, V::array());
        CHECK(books.money() == 250);
        quests(false, 250, quest);
        quests(false, 500, V::array());
        CHECK(books.money() == 250);
    }
    // the host rolls the dice, and says no to silly asks
    {
        Referee referee(zones);
        referee.add(1);
        CHECK(referee.warp(1, "main_zone", "start", nullptr, {}));
        Vec3 at;
        std::string zone;
        CHECK(referee.where(1, at, zone));
        auto ask = [&](const char* kind) {
            Variant v = Variant::dictionary({{"k", kind}, {"t", std::int64_t(0)}});
            v.set("a", Variant::vector3(at.x, at.y, at.z));
            return referee.roll(1, v, {Spot{SpotKind::Metal, at, 100, 0, 0}});
        };
        CHECK(ask("dig") && !ask("dig"));  // only once
        auto scratch = [&](std::int64_t serial) {
            return referee.roll(1, Variant::dictionary({{"k", "ticket"}, {"t", std::int64_t(0)}, {"n", serial}}), {});
        };
        const auto first = scratch(1), again = scratch(1);
        CHECK(first && again && first->encode() == again->encode());  // same ticket, same numbers
        CHECK(scratch(2) && scratch(3) && !scratch(4));
        referee.spent(1, 1);
        CHECK(!scratch(1));  // used up is used up
        CHECK(!ask("money"));
        CHECK(!ask("cloud"));  // no rain lure bite, no cloud
        // no bucket down, no buddy catch
        const Variant buddy = Variant::dictionary({{"k", "buddy"}, {"l", std::int64_t(1)}, {"o", std::int64_t(0)}, {"r", std::int64_t(7)}});
        referee.update(60);
        CHECK(!referee.roll(1, buddy, {}));
        Variant bucket = Variant::array();
        bucket.items() = {Variant("fish_trap"), Variant::vector3(at.x, at.y, at.z), Variant(0.0), Variant("main_zone")};
        Variant props = Variant::array();
        props.items().push_back(bucket);
        referee.props(1, props);
        CHECK(referee.placed(1).items().empty());  // they dont have a bucket
        Variant own = Variant::dictionary({{"id", "fish_trap"}, {"ref", std::int64_t(5)}, {"size", 1.0}, {"quality", std::int64_t(0)}});
        Variant have = Variant::dictionary({{"money", std::int64_t(0)}, {"inventory", Variant::array()}});
        have.find("inventory")->items().push_back(own);
        have.set("bait_inv", Variant::dictionary({{"worms", std::int64_t(5)}}));
        WalletSent sent;
        for (const Variant& m : wallet_changes(have, sent)) referee.wallet(1, m);
        referee.props(1, props);
        CHECK(referee.placed(1).items().size() == 1);
        referee.update(60);
        CHECK(referee.roll(1, buddy, {}) && !referee.roll(1, buddy, {}));
        CHECK(!referee.roll(1, Variant::dictionary({{"k", "dig"}, {"a", Variant::vector3(at.x + 50, at.y, at.z)}}), {}));
        // no water under the bobber, no bite ever
        referee.line(1, Variant::dictionary({{"a", Variant::vector3(at.x, at.y, at.z)}, {"b", "worms"}, {"l", ""}}));
        for (int i = 0; i < 100; ++i) CHECK(referee.fish(3, {}).empty());
        // out in the water smth bites sooner or later
        const Level island(zones / "main_zone" / "zone.txt");
        bool cast = false, bit = false;
        Variant thrown;
        std::uint32_t seq = 0;
        // walk off each way untill there is water in casting reach
        for (int way = 0; way < 8 && !cast; ++way) {
            CHECK(referee.warp(1, "main_zone", "start", nullptr, {}));
            for (int step = 0; step < 60 && !cast; ++step) {
                Variant list = Variant::array();
                for (int i = 0; i < 30; ++i) {
                    MoveInput in;
                    in.seq = ++seq, in.dx = std::cos(way * 0.785398f), in.dz = std::sin(way * 0.785398f);
                    list.items().push_back(in.pack());
                }
                referee.update(1);
                referee.inputs(1, list);
                referee.run();
                CHECK(referee.where(1, at, zone));
                for (float x = -9; x <= 9 && !cast; x += 3)
                    for (float z = -9; z <= 9 && !cast; z += 3) {
                        float surface = 0;
                        if (!island.casts_into(at.x + x, at.z + z, at.y + 10, surface)) continue;
                        thrown = Variant::dictionary(
                            {{"a", Variant::vector3(at.x + x, surface, at.z + z)}, {"b", "worms"}, {"l", ""}});
                        referee.line(1, thrown);
                        cast = true;
                    }
            }
        }
        CHECK(cast);
        // and they are told whats left of the bait, down to none
        std::int64_t left = -1;
        int bites = 0;
        referee.line(1, {});
        CHECK(!referee.landed(1));  // line came in, nothing on it
        auto bite = [&] {
            referee.line(1, {});
            referee.line(1, thrown);
            for (int i = 0; i < 4000; ++i)
                for (const auto& [to, message] : referee.fish(3, {}))
                    if (message.find("type")->as_string() == "bite") return true;
            return false;
        };
        CHECK(bite() && !referee.landed(1));  // the moment it bit
        CHECK(!referee.landed(1));            // and no second go
        CHECK(bite());
        referee.update(60);
        CHECK(referee.landed(1) && !referee.landed(1));
        referee.line(1, {});
        for (int i = 0; i < 4000 && left != 0; ++i) {
            referee.line(1, {});  // reeled in
            referee.line(1, thrown);
            for (const auto& [to, message] : referee.fish(3, {})) {
                if (message.find("type")->as_string() == "bite") ++bites;
                else left = message.find("n")->as_int();
            }
        }
        CHECK(bites > 0 && left == 0);
        referee.line(1, {});
        referee.line(1, thrown);
        const auto dry = referee.fish(3, {});
        CHECK(dry.size() == 1 && dry[0].second.find("n")->as_int() == 0);
    }

    Session server, client;
    LobbyConfig config;
    config.dedicated = true;
    config.type = LobbyType::Unlisted;
    server.set_zones(zones);
    client.set_zones(zones);
    CHECK(server.host(config, "Server", Variant::dictionary()));
    client.join("127.0.0.1:" + std::to_string(server.port()), "", "Ann", Variant::dictionary());

    std::vector<Variant> acks;
    bool joined = false, reset = false, refused = false;
    int ticket = 0;
    auto pump = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 500; ++i) {
            server.update(0.01f);
            for (const NetEvent& e : client.update(0.01f)) {
                if (e.type == NetEvent::Joined) joined = true;
                if (e.type == NetEvent::Correction) acks.push_back(e.data);
                if (e.type == NetEvent::Reset) reset = true;
                if (e.type == NetEvent::Refused) refused = true;
                if (e.type == NetEvent::Rolled && e.data.find("l")) ticket = int(e.data.find("l")->items().size());
            }
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    CHECK(pump([&] { return joined; }));
    CHECK(server.players().size() == 1);
    // a roll asked over the wire comes back
    client.send_roll(Variant::dictionary({{"k", "ticket"}, {"t", std::int64_t(1)}, {"n", std::int64_t(99)}}));
    CHECK(pump([&] { return ticket == 50; }));

    const Level level(zones / "main_zone" / "zone.txt");
    Mover mine;
    place_mover(level, mine, "start");
    client.send_warp("main_zone", "start");
    std::uint32_t seq = 0;
    auto keys = [&](float dx, float dz, int ticks, float speed) {
        std::vector<MoveInput> out;
        for (int i = 0; i < ticks; ++i) {
            MoveInput in;
            in.seq = ++seq, in.dx = dx, in.dz = dz, in.speed = speed;
            out.push_back(in);
            step_move(level, mine, in);
        }
        return out;
    };
    auto answered = [&](std::uint32_t upto) {
        return pump([&] { return !acks.empty() && acks.back().find("s")->as_int() >= upto; });
    };
    auto there = [&] {
        Mover m;
        CHECK(m.unpack(*acks.back().find("m")));
        return m.body.position;
    };

    // honest keys, a few at a time: the same place to the millimetre
    auto wait = [&](int rounds) { pump([&, n = 0]() mutable { return ++n >= rounds; }); };
    for (int i = 0; i < 30; ++i) client.send_input(keys(1, 0, 2, 1)), wait(4);
    CHECK(answered(seq));
    CHECK(length(there() - mine.body.position) < 0.001f);

    // a speed hack in the number is cut to the most any drink gives
    Mover before = mine;
    std::vector<MoveInput> fast;
    for (int i = 0; i < 20; ++i) {
        MoveInput in;
        in.seq = ++seq, in.dx = 1000, in.speed = 1000;
        in.flags = MoveInput::kSprinting;
        fast.push_back(in);
    }
    wait(40);
    client.send_input(fast);
    CHECK(answered(seq));
    CHECK(length(there() - before.body.position) < kSprint * kMostSpeed * 20 * kStep + 0.5f);

    // the wallet goes over the wire, and the host says when it dont add up
    {
        Variant save = Variant::dictionary({{"money", std::int64_t(25)}, {"inventory", Variant::array()}});
        client.send_wallet(save);
        wait(10);
        save.set("money", std::int64_t(99999));
        refused = false;
        client.send_wallet(save);
        CHECK(pump([&] { return refused; }));
        // an evening of buying and selling: still being listened to
        for (int i = 0; i < 40; ++i) {
            save.set("money", std::int64_t(99999 - i));
            client.send_wallet(save);
        }
        save.set("money", std::int64_t(999999));
        refused = false;
        client.send_wallet(save);
        CHECK(pump([&] { return refused; }));
    }

    // and in the clock: ten seconds of keys sent at once move a second or two
    const Vec3 from = there();
    std::vector<MoveInput> burst;
    for (int i = 0; i < 600; ++i) {
        MoveInput in;
        in.seq = ++seq, in.dz = 1;
        burst.push_back(in);
        if (burst.size() == 100) client.send_input(burst), burst.clear();
    }
    wait(30);
    CHECK(length(there() - from) < kWalk * 2.5f);

    // no door to an island from here
    client.send_warp("island_tiny_zone", "island_tiny_entrance");
    CHECK(pump([&] { return reset; }));
    // nor a name that walks out of the folder
    reset = false;
    client.send_warp("../../etc", "start");
    CHECK(pump([&] { return reset; }));
    // someone elses island flag: they see it, stand by it and travel, late comers too
    {
        Session owner, late;
        owner.set_zones(zones);
        late.set_zones(zones);
        owner.join("127.0.0.1:" + std::to_string(server.port()), "", "Cat", Variant::dictionary());
        bool in = false, seen = false, told = false;
        std::string zone;
        auto both = [&](int rounds) {
            for (int i = 0; i < rounds; ++i) {
                server.update(0.01f);
                for (const NetEvent& e : client.update(0.01f)) {
                    seen = seen || (e.type == NetEvent::Props && e.data.items().size() == 1);
                    if (e.type == NetEvent::Correction) acks.push_back(e.data), zone = e.data.find("z")->as_string();
                }
                for (const NetEvent& e : owner.update(0.01f)) in = in || e.type == NetEvent::Joined;
                for (const NetEvent& e : late.update(0.01f))
                    told = told || (e.type == NetEvent::Props && e.data.items().size() == 1);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        };
        for (int i = 0; i < 100 && !in; ++i) both(5);
        CHECK(in);
        owner.send_warp("main_zone", "start");
        client.send_warp("main_zone", "start");
        both(20);
        Vec3 flag{};
        {
            Mover spawned;
            place_mover(level, spawned, "start");
            flag = spawned.body.position;
        }
        Variant one = Variant::array();
        one.items() = {Variant("island_tiny"), Variant::vector3(flag.x, flag.y - 1, flag.z), Variant(0.0), Variant("main_zone")};
        Variant list = Variant::array();
        list.items().push_back(one);
        owner.send_props(list);
        both(10);
        CHECK(!seen);  // no island, no flag
        Variant have = Variant::dictionary({{"money", std::int64_t(0)}, {"inventory", Variant::array()}});
        have.find("inventory")->items().push_back(Variant::dictionary(
            {{"id", "prop_island_tiny"}, {"ref", std::int64_t(5)}, {"size", 1.0}, {"quality", std::int64_t(0)}}));
        owner.send_wallet(have);
        owner.send_props(list);
        both(30);
        CHECK(seen);
        client.send_warp("island_tiny_zone", "island_tiny_entrance");
        client.send_input(keys(0, 0, 2, 1));
        both(40);
        CHECK(zone == "island_tiny_zone");
        late.join("127.0.0.1:" + std::to_string(server.port()), "", "Dee", Variant::dictionary());
        for (int i = 0; i < 100 && !told; ++i) both(5);
        CHECK(told);
        owner.leave(), late.leave();
        both(30);
    }
    std::puts("authority ok");
}
