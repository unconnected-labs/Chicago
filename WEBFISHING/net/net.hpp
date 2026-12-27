// multiplayer over UncNet in place of the original's Steam lobbies
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <filesystem>
#include <map>

#include "net/ledger.hpp"
#include "net/chalk.hpp"
#include "net/referee.hpp"
#include "core/variant.hpp"

namespace UncNet {
class RakPeerInterface;
}

namespace chicago {

// LOBBY_TYPE_DATA in SteamNetwork.gd
enum class LobbyType { Public, Unlisted, Private, Offline };

inline constexpr const char* kLobbyTags[]{"talkative", "quiet", "grinding", "chill",
                                          "silly",     "hardcore", "mature", "modded"};
inline constexpr unsigned short kFirstPort = 47770;  // hosts take the first free one
inline constexpr int kPortCount = 8;

struct LobbyConfig {
    std::string host_name = "Player", lobby_name;
    LobbyType type = LobbyType::Public;
    int cap = 12;
    unsigned tags = 0;  // bit i: kLobbyTags[i]
    bool auto_accept = true;
    std::string code;   // made by host() when empty
    bool dedicated = false;  // the host is a server, not a player
    int time = 0;            // 0 the day passes, 1 always day, 2 evening, 3 night
    bool scary = false;      // nights that are properly dark
    unsigned short port = 0;  // 0: the first free of the eight
};

struct LobbyListing {
    std::string address;  // "ip:port"
    std::uint64_t id = 0;
    std::string host_name, lobby_name;
    int count = 0, cap = 0;
    unsigned tags = 0;
    bool request = false, same_version = false;
};

struct NetPlayer {
    std::uint64_t id = 0;
    std::string name;
    Variant cosmetics;
};

struct NetEvent {
    enum Type {
        Joined,       // client: the host let us in
        Failed,       // client: `text` says why, `id` 1 if only nobody answered
        Disconnected, // client: lost the host
        PlayerJoined, // `player`
        PlayerLeft,   // `id`
        State,        // `id`, `data`
        Chat,         // `id`, `text`
        Request,      // host: `player` asks to join
        Chalk,        // `id`, `data`: cells drawn on a canvas
        Mail,         // `id`, `data`: a letter, or word of one
        World,        // client: `data` is the host's fish spots and clouds
        Correction,   // client: `data` is where the host has us
        Reset,        // client: the host will not have us there
        Admin,        // client: a dedicated server's word on whether we run it
        Voice,        // `id`, `text`: a voice packet
        Bite,         // client: `data` is what the host rolled on your line
        Bait,         // client: `data` has how much of a bait the host counts you as having
        Rolled,       // client: `data` answers a roll you asked for
        Summon,       // host: a rain lure made a cloud at `data`
        Refused,      // client: the server didnt count something of yours
        Props         // what player `id` has put down, the whole list in `data`
    };
    Type type;
    std::uint64_t id = 0;
    NetPlayer player;
    Variant data;
    std::string text;
    bool already = false;  // PlayerJoined: they were here before us
};

class Session {
public:
    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // false if no port is free, an offline lobby opens no socket
    bool host(LobbyConfig config, const std::string& name, const Variant& cosmetics);
    // `target` is "address" or "address:port", `code` is needed for Private
    void join(const std::string& target, const std::string& code, const std::string& name, const Variant& cosmetics);
    // looks for lobbies on the local network
    void discover();
    // joins the lobby on this network with that code, or reports Failed
    void join_code(const std::string& code, const std::string& name, const Variant& cosmetics);
    void leave();

    std::vector<NetEvent> update(float dt);

    void send_state(const Variant& state);  // postion and pose, may be dropped
    void send_chat(const std::string& text);
    void send_voice(const std::vector<std::uint8_t>& packet);  // dropped if the way is bad
    void send_chalk(const Variant& data);
    // a dedicated sever's drawings, to keep with its world
    Variant chalk_world() const;
    void set_chalk_world(const Variant& world);  // after host()
    void send_mail(std::uint64_t to, const Variant& data);  // to one player
    // tells the host what has changed in the bag and the purse. does nothing unless joined
    void send_wallet(const Variant& player);
    void answer(std::uint64_t id, bool accept);  // host: a request

    // sever authority (referee.hpp)
    void set_zones(const std::filesystem::path& zones);
    // code and maps, as one string
    struct Stats { int peers = 0, ping = -1; float in_kb = 0, out_kb = 0, loss = 0; };
    Stats stats() const;
    static std::string fingerprint(const std::filesystem::path& zones);
    std::string version() const { return version_.empty() ? fingerprint({}) : version_; }
    void send_input(const std::vector<MoveInput>& inputs);  // client: keys held
    void send_warp(const std::string& zone, const std::string& spawn, const Vec3* at = nullptr);
    void send_respawn();
    void send_drink(std::int64_t ref);  // client: drinking that one
    void send_spent(std::int64_t serial);  // client: that scratch ticket is done with
    void send_star(int id);               // client: popped a challenge star
    void send_line(const Variant& line);  // client: where your bobber is
    void send_roll(const Variant& ask);   // client: roll smth for me
    void send_props(const Variant& list);
    void publish_world(const Variant& spots);  // host: sent on a few times a second
    // seconds into the host's day, the same for everyone in the lobby
    double world_seconds() const { return world_seconds_; }
    void set_world_seconds(double seconds) { world_seconds_ = seconds; }
    bool dedicated() const { return dedicated_; }
    bool reached() const { return host_id_ != 0; }  // a host picked up, in or not
    int time_of_day() const { return config_.time; }  // LobbyConfig::time
    bool scary() const { return config_.scary; }
    void set_scary(bool on) { config_.scary = on; }  // the operator's, sent with the world

    bool active() const { return mode_ != Mode::Idle && mode_ != Mode::Browsing; }
    std::uint64_t host_id() const { return host_id_; }
    bool offline() const { return mode_ == Mode::Offline; }
    bool reached() const { return host_id_ != 0; }  // client: the host has picked up
    bool hosting() const { return mode_ == Mode::Hosting || mode_ == Mode::Offline; }
    bool connected() const { return mode_ == Mode::Hosting || mode_ == Mode::Offline || mode_ == Mode::Joined; }
    // a dedicated server has no host in the game
    void set_ops(const std::filesystem::path& file);
    void set_keys(const std::filesystem::path& file) { keys_file_ = file; }
    void op(std::uint64_t id);
    std::vector<std::string> ops() const;  // thier names
    void deop(std::size_t index);
    bool admin() const { return admin_; }  // client
    std::vector<NetPlayer> requests() const;  // still waiting for an answer

    // the host's, or an admin's
    void kick(std::uint64_t id);
    void ban(std::uint64_t id);
    void unban(std::size_t index);
    struct Banned { std::string name, address; };
    const std::vector<Banned>& bans() const { return banned_; }
    int ping(std::uint64_t id) const;  // ms, 0 if unknown
    const std::string& code() const { return config_.code; }
    const LobbyConfig& config() const { return config_; }
    unsigned short port() const { return port_; }
    std::uint64_t id() const { return id_; }
    const std::vector<NetPlayer>& players() const { return players_; }  // the others
    // what each of them has put down. kept here for whoevers still loading in when it comes
    const std::map<std::uint64_t, Variant>& placed() const { return placed_; }
    const std::vector<LobbyListing>& listings() const { return listings_; }

private:
    enum class Mode { Idle, Browsing, Offline, Hosting, Joining, Joined };
    struct Pending {
        NetPlayer player;
        bool waiting = false;  // for the host's answer
    };
    // allowances that refill: what one palyer may send
    struct Limit {
        float left = -1;
        bool take(float burst);
    };
    struct Member {
        Limit state, input, chat, mail, chalk, other, voice, wallet;
        std::string key;  // an admin's, empty for anyone else
        int strikes = 0, punches = -1;
        float punched = 0;  // seconds untill another counts
    };
    struct PeerDeleter {
        void operator()(UncNet::RakPeerInterface* peer) const;
    };

    bool start(unsigned short port, int connections);
    void fail(std::vector<NetEvent>& out, const std::string& why);
    void advertise();
    void accept(const NetPlayer& player, std::vector<NetEvent>* out);
    void refuse(std::uint64_t id, const std::string& why);
    void send(std::uint64_t to, const Variant& message, bool reliable);
    void send_all(const Variant& message, bool reliable, std::uint64_t except = 0);
    void relay_voice(std::uint64_t from, const std::uint8_t* packet, std::size_t size, std::uint64_t to);
    void host_message(std::uint64_t from, const Variant& message, std::vector<NetEvent>& out);
    void client_message(const Variant& message, std::vector<NetEvent>& out);
    void drop(std::uint64_t id, std::vector<NetEvent>& out);
    void from_client(std::uint64_t from, const std::string& type, const Variant& message, std::vector<NetEvent>& out);
    bool allowed(std::uint64_t from, const std::string& type);
    void punched(std::uint64_t by, const Variant& state, Member& member);
    void remember_chalk(const Variant& data);
    void send_world();
    void send_pings();
    void listing(const std::string& address, std::uint64_t id, const std::uint8_t* data, std::size_t size);

    std::unique_ptr<UncNet::RakPeerInterface, PeerDeleter> peer_;
    Mode mode_ = Mode::Idle;
    LobbyConfig config_;
    NetPlayer self_;
    std::string join_code_, wanted_code_, probe_;
    std::uint64_t id_ = 0, host_id_ = 0;
    unsigned short port_ = 0;
    float timer_ = 0;
    std::vector<NetPlayer> players_;
    std::vector<Pending> pending_;
    std::vector<Banned> banned_;
    std::string address_of(std::uint64_t id) const;
    std::string server_name_of_host() const;  // "address|port", what a key is filed under
    void save_ops() const;
    void grant(std::uint64_t id, const std::string& key);
    void tell_admins(const Variant& message);
    void tell_bans();
    void admin_message(std::uint64_t from, const Variant& message);
    std::filesystem::path ops_file_, keys_file_;
    std::map<std::string, std::string> ops_;  // key to name
    bool admin_ = false;
    std::vector<LobbyListing> listings_;
    std::vector<NetEvent> queued_;
    std::unique_ptr<Referee> referee_;
    std::map<std::uint64_t, Variant> placed_;
    Variant host_props_;  // the hosts own, for late comers
    WalletSent wallet_;  // what the host has heard of ours
    std::filesystem::path zones_;
    std::string version_;
    std::map<std::uint64_t, Member> members_;
    // connected, not yet said hello: how long, and the puzzle they were set
    struct Stranger { float age = 0; std::uint64_t nonce = 0; int bits = 0; };
    std::map<std::uint64_t, Stranger> strangers_;
    // how often each address has knocked or got it wrong this last minute
    struct Caller { float age = 0; int knocks = 0, wrong = 0; };
    std::map<std::string, Caller> callers_;
    void knock(std::uint64_t from);
    // the one set for us, part way worked
    struct Puzzle { std::uint64_t seed = 0, next = 0; int links = 0, bits = 0; std::vector<std::int64_t> answers; };
    Puzzle puzzle_;
    void work_puzzle();
    void wrong(std::uint64_t from, const std::string& why);
    Doodles chalk_;
    Variant spots_ = Variant::array();
    double world_seconds_ = 0;
    float ack_timer_ = 0, world_timer_ = 0, ping_timer_ = 0;
    std::map<std::uint64_t, int> pings_;  // client: everyone's, from the server
    bool dedicated_ = false;
    Member self_member_;
};

}  // namespace chicago
