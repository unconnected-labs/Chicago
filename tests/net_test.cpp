// hosts and joins over the loopback interface
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

#include <cmath>

#include "audio/voice.hpp"
#include "net/net.hpp"

using namespace chicago;
using V = Variant;

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

namespace {

struct Peer {
    Session session;
    std::vector<NetEvent> events;
    const NetEvent* find(NetEvent::Type type) const {
        for (const NetEvent& e : events)
            if (e.type == type) return &e;
        return nullptr;
    }
};

void pump(std::initializer_list<Peer*> peers, const std::function<bool()>& done) {
    for (int i = 0; i < 600; ++i) {
        for (Peer* p : peers)
            for (NetEvent& e : p->session.update(0.01f)) p->events.push_back(std::move(e));
        if (done()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(!"timed out");
}

}  // namespace

int main() {
    const V cosmetics = V::dictionary({{"species", "species_cat"}});
    Peer host, ann, bob;
    LobbyConfig config;
    config.cap = 2;
    config.lobby_name = "pond";
    CHECK(host.session.host(config, "Host", cosmetics));
    CHECK(host.session.code().size() == 6);
    const std::string address = "127.0.0.1:" + std::to_string(host.session.port());

    ann.session.join(address, "", "Ann", cosmetics);
    pump({&host, &ann}, [&] { return ann.find(NetEvent::PlayerJoined) && host.find(NetEvent::PlayerJoined); });
    CHECK(ann.find(NetEvent::Joined) && ann.session.code() == host.session.code());
    CHECK(ann.session.reached());
    CHECK(ann.session.config().cap == 2);  // the host's limit, not the default
    CHECK(ann.find(NetEvent::PlayerJoined)->player.name == "Host");
    CHECK(ann.find(NetEvent::PlayerJoined)->already);  // no notice for who was there
    CHECK(!host.find(NetEvent::PlayerJoined)->already);
    CHECK(host.find(NetEvent::PlayerJoined)->player.cosmetics == cosmetics);

    const V pose = V::dictionary({{"p", V::vector3(1, 2, 3)}, {"z", "main_zone"}, {"du", 3}, {"dl", 1}, {"junk", "left out"}});
    ann.session.send_state(pose);
    host.session.send_chat("hello");
    pump({&host, &ann}, [&] {
        ann.session.send_state(pose);  // unreliable
        return host.find(NetEvent::State) && ann.find(NetEvent::Chat);
    });
    CHECK(host.find(NetEvent::State)->id == ann.session.id());
    CHECK(*host.find(NetEvent::State)->data.find("p") == V::vector3(1, 2, 3));
    CHECK(host.find(NetEvent::State)->data.find("du") && host.find(NetEvent::State)->data.find("dl"));
    CHECK(!host.find(NetEvent::State)->data.find("junk"));
    CHECK(ann.find(NetEvent::Chat)->text == "hello" && ann.find(NetEvent::Chat)->id == host.session.id());

    // voice, packed by the game's own code: both ways, and through a host
    {
        VoiceChat mouth, ear;
        mouth.open();
        std::vector<std::int16_t> tone(VoiceChat::kFrame * 5);
        for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = std::int16_t(8000 * std::sin(double(i) * 0.03));
        mouth.feed(tone.data(), int(tone.size()));
        const auto packets = mouth.capture(true, false);
        CHECK(packets.size() == 5 && mouth.beat(0) == Syllables::kNew && mouth.beat(0) == 0);
        for (const auto& packet : packets) ann.session.send_voice(packet), host.session.send_voice(packet);
        pump({&host, &ann}, [&] { return host.find(NetEvent::Voice) && ann.find(NetEvent::Voice); });
        const NetEvent* heard = host.find(NetEvent::Voice);
        CHECK(heard->id == ann.session.id() && ann.find(NetEvent::Voice)->id == host.session.id());
        const auto pcm = ear.decode(heard->id, reinterpret_cast<const std::uint8_t*>(heard->text.data()), heard->text.size());
        CHECK(pcm.size() == std::size_t(VoiceChat::kFrame));
        CHECK(ear.decode(9, packets[0].data(), 2).empty());
        // silence opens no microphone
        std::fill(tone.begin(), tone.end(), std::int16_t(0));
        mouth.feed(tone.data(), int(tone.size()));
        CHECK(mouth.capture(false, true).empty());
    }

    // a mouth keeps the talkers pace: as many syllables as were said, fed 20 ms at a time
    for (const int said : {2, 5, 8}) {  // a second, slow to fast
        Syllables ear;
        int heard = 0;
        std::vector<std::int16_t> frame(VoiceChat::kFrame);
        for (int f = 0; f < 150; ++f) {  // 3 s
            for (int i = 0; i < VoiceChat::kFrame; ++i) {
                const double t = double(f * VoiceChat::kFrame + i) / VoiceChat::kRate;
                const double swell = std::max(std::sin(t * said * 6.283185), 0.0);
                frame[std::size_t(i)] = std::int16_t(8000 * swell * std::sin(t * 1400));
            }
            heard += ear.feed(frame.data(), VoiceChat::kFrame) == Syllables::kNew;
        }
        std::printf("syllables: %d a second, heard %d in 3 s\n", said, heard);
        CHECK(heard == said * 3);
    }

    bob.session.join(address, "", "Bob", cosmetics);  // cap is 2
    pump({&host, &ann, &bob}, [&] { return bob.find(NetEvent::Failed) != nullptr; });
    CHECK(bob.find(NetEvent::Failed)->text == "That lobby is full.");

    // post and chalk go to the host and back
    ann.session.send_mail(host.session.id(), V(std::string("to the host")));
    host.session.send_mail(ann.session.id(), V(std::string("to Ann")));
    ann.session.send_chalk(V::array());
    pump({&host, &ann},
         [&] { return host.find(NetEvent::Mail) && ann.find(NetEvent::Mail) && host.find(NetEvent::Chalk); });
    CHECK(host.find(NetEvent::Mail)->id == ann.session.id() && host.find(NetEvent::Mail)->data.as_string() == "to the host");
    CHECK(ann.find(NetEvent::Mail)->id == host.session.id() && ann.find(NetEvent::Mail)->data.as_string() == "to Ann");

    // nobody comes in under a name that is taken, the host's included
    for (const char* name : {"A N N", "host"}) {
        Peer twin;
        twin.session.join(address, "", name, cosmetics);
        pump({&host, &ann, &twin}, [&] { return twin.find(NetEvent::Failed) != nullptr; });
        CHECK(twin.find(NetEvent::Failed)->text == "Someone by that name is already in the lobby.");
    }

    ann.session.leave();
    pump({&host}, [&] { return host.find(NetEvent::PlayerLeft) != nullptr; });
    CHECK(host.session.players().empty());

    // private with approval: the code is needed, then the host's answer
    config.type = LobbyType::Private;
    config.auto_accept = false;
    CHECK(host.session.host(config, "Host", cosmetics));
    const std::string private_address = "127.0.0.1:" + std::to_string(host.session.port());
    bob.events.clear();
    bob.session.join(private_address, "WRONG1", "Bob", cosmetics);
    pump({&host, &bob}, [&] { return bob.find(NetEvent::Failed) != nullptr; });
    for (const bool yes : {false, true}) {
        host.events.clear();
        bob.events.clear();
        bob.session.join(private_address, host.session.code(), "Bob", cosmetics);
        pump({&host, &bob}, [&] { return host.find(NetEvent::Request) != nullptr; });
        CHECK(host.session.players().empty());
        host.session.answer(host.find(NetEvent::Request)->id, yes);
        pump({&host, &bob}, [&] { return bob.find(yes ? NetEvent::Joined : NetEvent::Failed) != nullptr; });
    }
    host.session.leave();
    pump({&bob}, [&] { return bob.find(NetEvent::Disconnected) != nullptr; });

    // offline opens nothing
    config.type = LobbyType::Offline;
    CHECK(host.session.host(config, "Host", cosmetics));
    CHECK(host.session.connected() && host.session.port() == 0);

    // discovery, at least on this machine
    config.type = LobbyType::Public;
    config.auto_accept = true;
    CHECK(host.session.host(config, "Host", cosmetics));
    bob.session.leave();
    bob.session.discover();
    // another game may be hosting on this machine: look for our own lobby
    auto ours = [&]() -> const LobbyListing* {
        for (const LobbyListing& l : bob.session.listings())
            if (l.lobby_name == "pond") return &l;
        return nullptr;
    };
    pump({&host, &bob}, [&] { return ours() != nullptr; });
    CHECK(ours() && ours()->count == 1 && ours()->cap == 2 && ours()->same_version);
    bob.events.clear();
    bob.session.join_code(host.session.code(), "Bob", cosmetics);
    pump({&host, &bob}, [&] { return bob.find(NetEvent::Joined) != nullptr; });
    // an unlisted lobby is not shown, but its code finds it
    config.type = LobbyType::Unlisted;
    CHECK(host.session.host(config, "Host", cosmetics));
    bob.session.leave();
    bob.session.discover();
    for (int i = 0; i < 50; ++i) pump({&host, &bob}, [] { return true; });
    CHECK(!ours());
    bob.events.clear();
    bob.session.join_code(host.session.code(), "Bob", cosmetics);
    pump({&host, &bob}, [&] { return bob.find(NetEvent::Joined) != nullptr; });
    std::puts("net ok");
    // a dedicated server's admins: named at its console, known again by their key
    {
        const auto dir = std::filesystem::temp_directory_path() / "chicago-net-test";
        std::filesystem::remove_all(dir), std::filesystem::create_directories(dir);
        Peer server, cat, dog;
        LobbyConfig c;
        c.dedicated = true;
        c.type = LobbyType::Unlisted;
        server.session.set_ops(dir / "ops.txt");
        CHECK(server.session.host(c, "Server", cosmetics));
        const std::string at = "127.0.0.1:" + std::to_string(server.session.port());
        cat.session.set_keys(dir / "cat.txt");
        cat.session.join(at, "", "Cat", cosmetics);
        dog.session.join(at, "", "Dog", cosmetics);
        pump({&server, &cat, &dog}, [&] { return cat.find(NetEvent::Joined) && dog.find(NetEvent::Joined) && server.session.players().size() == 2; });
        dog.session.kick(cat.session.id());  // nobody's say-so
        server.session.op(cat.session.id());
        pump({&server, &cat, &dog}, [&] { return cat.session.admin(); });
        CHECK(server.session.players().size() == 2 && !dog.session.admin());
        cat.session.kick(dog.session.id());
        pump({&server, &cat, &dog}, [&] { return dog.find(NetEvent::Disconnected) && server.session.players().size() == 1; });
        cat.session.leave(), cat.events.clear();
        pump({&server}, [&] { return server.session.players().empty(); });
        cat.session.join(at, "", "Cat", cosmetics);
        pump({&server, &cat}, [&] { return cat.session.admin(); });
        dog.events.clear();
        dog.session.join(at, "", "Dog", cosmetics);
        pump({&server, &cat, &dog}, [&] { return dog.find(NetEvent::Joined) && server.session.players().size() == 2; });
        cat.session.ban(dog.session.id());
        pump({&server, &cat, &dog}, [&] { return cat.session.bans().size() == 1; });
        CHECK(cat.session.bans()[0].name == "Dog");
        cat.session.unban(0);
        pump({&server, &cat, &dog}, [&] { return cat.session.bans().empty() && server.session.bans().empty(); });
        std::filesystem::remove_all(dir);
    }
}
