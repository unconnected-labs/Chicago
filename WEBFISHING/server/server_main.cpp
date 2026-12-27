// webfishing_ds: a lobby with nobody playing in it
#ifndef _WIN32
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctime>
#endif
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "mods/mods.hpp"
#include "core/packs.hpp"
#include "net/net.hpp"

using namespace chicago;

namespace {

volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

constexpr const char* kHelp =
    "webfishing_ds [options]\n"
    "  --name NAME      lobby name (default \"Chicago Server\")\n"
    "  --players N      at most N players, 1-32 (default 12)\n"
    "  --time WHEN      day, evening or night for good (default: the day passes)\n"
    "  --scary          nights you can barely see in without a light\n"
    "  --world FILE     where chalk drawings are kept (default chicago-world.sav\n"
    "                   beside this program)\n"
    "  --port N         UDP port (default the first free of 47770-47777)\n"
    "  --unlisted       not shown on the local network; joined by code or address\n"
    "  --private        a code is needed to join\n"
    "  --approve        each join waits for an admin, or the console, to accept it\n"
    "  --code CODE      the code, six letters or numbers (default made up)\n"
    "  --game DIR       the folder holding .chicago_export (default: content/ beside this program)\n"
    "Commands while running: list, say TEXT, night scary|normal, kick N, ban N, bans, unban N,\n"
    "  op N (make player N of `list` an admin), ops, deop N, requests, accept N, deny N, quit\n";

// lines typed at the server, read on their own thread so the world keeps going
#ifndef _WIN32
// what killed it, for whoever looks afterwards
int crash_log = 2;
void crashed(int signal) {
    char line[96];
    const int n = std::snprintf(line, sizeof line, "webfishing_ds: crashed, signal %d, at %lld\n", signal,
                                static_cast<long long>(::time(nullptr)));
    void* frames[64];
    const int depth = backtrace(frames, 64);
    for (const int to : {2, crash_log}) {
        if (write(to, line, std::size_t(n)) < 0) continue;
        backtrace_symbols_fd(frames, depth, to);
    }
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}
#endif

struct Console {
    std::mutex lock;
    std::vector<std::string> lines;
};

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    LobbyConfig config;
    config.lobby_name = "Chicago Server";
    config.dedicated = true;
    config.cap = 12;
    std::filesystem::path game = std::filesystem::path(argv[0]).parent_path() / "content";
    if (!std::filesystem::exists(game / ".chicago_export")) game = CHICAGO_GAME_DIR;
    std::filesystem::path world = std::filesystem::path(argv[0]).parent_path() / "chicago-world.sav";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
        if (a == "--name" && value) config.lobby_name = std::string(value).substr(0, 40), ++i;
        else if (a == "--players" && value) config.cap = std::atoi(value), ++i;
        else if (a == "--time" && value) {
            const std::string t = value;
            config.time = t == "day" ? 1 : t == "evening" ? 2 : t == "night" ? 3 : 0, ++i;
        }
        else if (a == "--scary") config.scary = true;
        else if (a == "--world" && value) world = value, ++i;
        else if (a == "--port" && value) config.port = static_cast<unsigned short>(std::atoi(value)), ++i;
        else if (a == "--unlisted") config.type = LobbyType::Unlisted;
        else if (a == "--private") config.type = LobbyType::Private;
        else if (a == "--approve") config.auto_accept = false;
        else if (a == "--code" && value) config.code = std::string(value).substr(0, 6), ++i;
        else if (a == "--game" && value) game = value, ++i;
        else {
            std::fputs(kHelp, a == "--help" || a == "-h" ? stdout : stderr);
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    const std::filesystem::path zones = game / ".chicago_export" / "zones";
    std::unique_ptr<Level> main_zone;
    try {
        main_zone = std::make_unique<Level>(zones / "main_zone" / "zone.txt");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "webfishing_ds: %s\nGive the folder with --game.\n", error.what());
        return 1;
    }

    Session session;
    session.set_zones(zones);
    session.set_ops(std::filesystem::path(argv[0]).parent_path() / "webfishing_ds-ops.txt");
    if (!session.host(config, "Server", Variant::dictionary())) {
        std::fprintf(stderr, "webfishing_ds: could not open a port\n");
        return 1;
    }
    if (const auto saved = read_var_file(world))
        if (const Variant* chalk = saved->find("chalk")) session.set_chalk_world(*chalk);
    std::printf("\"%s\" is up on UDP port %u, code %s, %d players at most.\n", config.lobby_name.c_str(),
                unsigned(session.port()), session.code().c_str(), session.config().cap);

#ifndef _WIN32
    // an SSH window closing, or the end of a pipe it writes to
    std::signal(SIGHUP, SIG_IGN);
    std::signal(SIGPIPE, SIG_IGN);
    const std::string report = (std::filesystem::path(argv[0]).parent_path() / "webfishing_ds-crash.log").string();
    if (const int file = ::open(report.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644); file >= 0) crash_log = file;
    void* warm[1];
    backtrace(warm, 1);  // loads what it needs now, not inside the handler
    for (const int signal : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) std::signal(signal, crashed);
#endif
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    auto console = std::make_shared<Console>();
    std::thread([console] {
        char buffer[512];
        while (std::fgets(buffer, sizeof buffer, stdin)) {
            std::string line = buffer;
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
            const std::lock_guard guard(console->lock);
            console->lines.push_back(std::move(line));
        }
        // run without a console (a service), it simply has no commands
    }).detach();

    const std::filesystem::path mod_folder = std::filesystem::path(argv[0]).parent_path() / "mods";
    std::error_code ignored;
    std::filesystem::create_directories(mod_folder, ignored);
    ModHost host;
    host.server = true;
    host.say = [&](const std::string& line) { session.send_chat(line); };
    host.log = [](const std::string& line) { std::printf("%s\n", line.c_str()); };
    host.notify = host.log;
    host.players = [&] {
        std::vector<std::string> out;
        for (const NetPlayer& p : session.players()) out.push_back(p.name);
        return out;
    };
    host.kick = [&](const std::string& who) {
        for (const NetPlayer& p : session.players())
            if (p.name == who) return session.kick(p.id), true;
        return false;
    };
    std::map<std::uint64_t, std::string> names;
    Mods mods(std::move(host));
    std::vector<std::string> problems;
    mods.load(packs::open(mod_folder, &problems));
    for (const std::string& problem : problems) std::fprintf(stderr, "webfishing_ds: %s\n", problem.c_str());

    std::mt19937 random{std::random_device{}()};
    SpotField field;
    field.reset(random);
    auto name_of = [&](std::uint64_t id) {
        for (const NetPlayer& p : session.players())
            if (p.id == id) return p.name;
        return std::string("?");
    };
    // the chalk belongs to this world: written when it has changed
    bool drawn = false;
    float since = 0;
    auto keep = [&] {
        if (!drawn) return;
        drawn = false;
        if (!write_var_file(world, Variant::dictionary({{"chalk", session.chalk_world()}})))
            std::fprintf(stderr, "webfishing_ds: could not write %s\n", world.string().c_str());
    };
    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    double owed = 0;
    int failures = 0;
    while (!stopping) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        const auto now = Clock::now();
        const float dt = std::chrono::duration<float>(now - last).count();
        last = now;
        try {
            for (owed += std::min(dt, 0.5f); owed >= kStep; owed -= kStep) field.step(random, main_zone.get());
            session.publish_world(field.pack());
            mods.update(dt);
            std::fflush(stdout);
            for (const NetEvent& event : session.update(dt)) {
                if (event.type == NetEvent::PlayerJoined) {
                    std::printf("%s joined.\n", event.player.name.c_str());
                    names[event.player.id] = event.player.name;
                    mods.join(event.player.name);
                } else if (event.type == NetEvent::Request) {
                    std::printf("%s asks to join: requests, then accept N or deny N.\n", event.player.name.c_str());
                } else if (event.type == NetEvent::PlayerLeft) {
                    std::printf("Someone left; %zu here.\n", session.players().size());
                    mods.leave(names[event.id]);
                    names.erase(event.id);
                } else if (event.type == NetEvent::Chat) {
                    const std::string name = name_of(event.id);
                    const std::string line =
                        event.text.substr(!event.text.empty() && event.text.front() == '\x02' ? 1 : 0);
                    std::printf("<%s> %s\n", name.c_str(), line.c_str());
                    const auto space = line.find(' ');
                    if (!line.empty() && line.front() == '/')
                        mods.command(line.substr(1, space == std::string::npos ? space : space - 1),
                                     space == std::string::npos ? std::string() : line.substr(space + 1), name);
                    else
                        mods.chat(name, line);
                }
                else if (event.type == NetEvent::Summon && event.data.type() == Variant::kVector3)
                    field.spawn(SpotKind::TinyCloud, {event.data.x(), event.data.y(), event.data.z()}, 0, event.text);
                else if (event.type == NetEvent::Chalk)
                    drawn = true;
                else if (event.type == NetEvent::State) {
                    if (const Variant* used = event.data.find("q"); used && used->type() == Variant::kVector3)
                        field.wipe({used->x(), used->y(), used->z()});
                }
            }

            if ((since += dt) >= 10) since = 0, keep();

            std::vector<std::string> lines;
            {
                const std::lock_guard guard(console->lock);
                lines.swap(console->lines);
            }
            for (const std::string& line : lines) {
                const std::size_t space = line.find(' ');
                const std::string word = line.substr(0, space);
                const std::string rest = space == std::string::npos ? "" : line.substr(space + 1);
                const std::size_t n = std::size_t(std::max(std::atoi(rest.c_str()), 0));
                const auto& players = session.players();
                if (word == "quit" || word == "stop") {
                    stopping = 1;
                } else if (word == "list") {
                    for (std::size_t i = 0; i < players.size(); ++i)
                        std::printf("%zu  %s  (%d ms)\n", i + 1, players[i].name.c_str(), session.ping(players[i].id));
                    std::printf("%zu here.\n", players.size());
                } else if (word == "night" && (rest == "scary" || rest == "normal")) {
                    session.set_scary(rest == "scary");
                    std::printf("Nights are %s.\n", rest.c_str());
                } else if (word == "say" && !rest.empty()) {
                    session.send_chat(rest);
                } else if ((word == "kick" || word == "ban") && n >= 1 && n <= players.size()) {
                    const std::uint64_t id = players[n - 1].id;
                    std::printf("%s %s.\n", word == "kick" ? "Kicked" : "Banned", players[n - 1].name.c_str());
                    if (word == "kick") session.kick(id);
                    else session.ban(id);
                } else if (word == "op" && n >= 1 && n <= players.size()) {
                    session.op(players[n - 1].id);
                    std::printf("%s is an admin.\n", players[n - 1].name.c_str());
                } else if (word == "ops") {
                    const auto ops = session.ops();
                    for (std::size_t i = 0; i < ops.size(); ++i) std::printf("%zu  %s\n", i + 1, ops[i].c_str());
                    std::printf("%zu admins.\n", ops.size());
                } else if (word == "deop" && n >= 1 && n <= session.ops().size()) {
                    session.deop(n - 1);
                } else if (word == "requests") {
                    const auto waiting = session.requests();
                    for (std::size_t i = 0; i < waiting.size(); ++i)
                        std::printf("%zu  %s\n", i + 1, waiting[i].name.c_str());
                    std::printf("%zu waiting.\n", waiting.size());
                } else if ((word == "accept" || word == "deny") && n >= 1 && n <= session.requests().size()) {
                    session.answer(session.requests()[n - 1].id, word == "accept");
                } else if (word == "bans") {
                    for (std::size_t i = 0; i < session.bans().size(); ++i)
                        std::printf("%zu  %s  %s\n", i + 1, session.bans()[i].name.c_str(), session.bans()[i].address.c_str());
                } else if (word == "unban" && n >= 1 && n <= session.bans().size()) {
                    session.unban(n - 1);
                } else if (!line.empty()) {
                    std::fputs(kHelp, stdout);
                }
            }
        } catch (const std::exception& error) {
            if (++failures <= 20) std::fprintf(stderr, "webfishing_ds: %s\n", error.what());
        }
    }
    std::puts("Closing.");
    keep();
    session.leave();
}
