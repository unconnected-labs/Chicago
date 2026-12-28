#include "net/net.hpp"

#include "build_hash.hpp"

#include <bit>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <random>

#include "MessageIdentifiers.h"
#include "RakPeerInterface.h"
#include "UncNetStatistics.h"
#include "UncNetTypes.h"

namespace chicago {
namespace {

// SHA-256 of two words, its first 64 bits: enough to make a puzzle of
std::uint64_t digest(std::uint64_t a, std::uint64_t b) {
    static constexpr std::uint32_t k[64]{
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::uint32_t w[64]{std::uint32_t(a >> 32), std::uint32_t(a), std::uint32_t(b >> 32), std::uint32_t(b),
                        0x80000000u};
    w[15] = 128;  // bits in the message
    for (int i = 16; i < 64; ++i) {
        const std::uint32_t x = w[i - 15], y = w[i - 2];
        w[i] = w[i - 16] + (std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3)) + w[i - 7] +
               (std::rotr(y, 17) ^ std::rotr(y, 19) ^ (y >> 10));
    }
    std::uint32_t h[8]{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t one = h[7] + (std::rotr(h[4], 6) ^ std::rotr(h[4], 11) ^ std::rotr(h[4], 25)) +
                                  ((h[4] & h[5]) ^ (~h[4] & h[6])) + k[i] + w[i];
        const std::uint32_t two = (std::rotr(h[0], 2) ^ std::rotr(h[0], 13) ^ std::rotr(h[0], 22)) +
                                  ((h[0] & h[1]) ^ (h[0] & h[2]) ^ (h[1] & h[2]));
        std::copy_backward(h, h + 7, h + 8);
        h[4] += one;
        h[0] = one + two;
    }
    return std::uint64_t(h[0] + 0x6a09e667) << 32 | std::uint32_t(h[1] + 0xbb67ae85);
}

// a newcomer works a chain of links, each begun from the last
constexpr int kLinks = 8, kLinkBits = 15, kMostBits = 18;  // about 0.1 s of work, up to 1 s under load
bool solved(std::uint64_t seed, std::uint64_t answer, int bits) { return (digest(seed, answer) >> (64 - bits)) == 0; }

std::uint64_t puzzle_seed(std::uint64_t nonce, const std::string& name) {
    std::uint64_t seed = nonce;
    for (const unsigned char c : name) seed = digest(seed, c);
    return seed;
}

bool chain_holds(std::uint64_t seed, const Variant* answers, int bits) {
    if (!answers || !answers->is_array() || answers->items().size() != kLinks) return false;
    for (const Variant& v : answers->items()) {
        const auto answer = std::uint64_t(v.as_int());
        if (!solved(seed, answer, bits)) return false;
        seed = digest(seed, answer);
    }
    return true;
}

// a name as the eye takes it: without case, spaces or punctuation
std::string likeness(const std::string& name) {
    std::string out;
    for (const unsigned char c : name)
        if (std::isalnum(c)) out += char(std::tolower(c));
    return out.empty() ? name : out;
}


using V = Variant;

constexpr const char* kVersion = "1.12c9";  // and the build hash after it
constexpr std::uint8_t kMessage = ID_USER_PACKET_ENUM;
// a voice packet, raw: [kVoice][packet] up, [kVoice][who, 8 bytes][packet] down
constexpr std::uint8_t kVoice = ID_USER_PACKET_ENUM + 1;
constexpr std::size_t kMostVoice = 400;
constexpr std::size_t kMaxPacket = 16 * 1024;
constexpr float kJoinTimeout = 10, kCodeSearch = 2, kHelloTimeout = 20;  // long enough for a slow machine's puzzle
// how much of a message off the network is worth reading
constexpr int kDepth = 6;
constexpr std::size_t kValues = 6000;

std::string clipped(const V* v, std::size_t length) {
    return v ? v->as_string().substr(0, length) : std::string();
}

std::int64_t number(const V& d, const char* key, std::int64_t fallback = 0) {
    const V* v = d.find(key);
    return v ? v->as_int(fallback) : fallback;
}

std::string line(const V* v, std::size_t length) {
    std::string s = clipped(v, length);
    std::erase_if(s, [](char c) { return static_cast<unsigned char>(c) < 32; });
    return s;
}

// a line of chat: as line(), keeping the mark a local message starts with
std::string chat_line(const V* v) {
    const std::string s = line(v, 128);
    return v && v->as_string().starts_with('\x02') && !s.empty() ? '\x02' + s : s;
}

// worn cosmetics: names, and lists of names
V worn(const V& from) {
    V out = V::dictionary();
    if (!from.is_dictionary()) return out;
    for (const auto& [key, value] : from.pairs()) {
        if (out.pairs().size() >= 32) break;
        const std::string name = key.as_string().substr(0, 32);
        if (value.type() == V::kString) out.set(name, value.as_string().substr(0, 64));
        else if (value.type() == V::kArray) {
            V list = V::array();
            for (const V& one : value.items())
                if (list.items().size() < 16 && one.type() == V::kString) list.items().emplace_back(one.as_string().substr(0, 64));
            out.set(name, std::move(list));
        }
    }
    return out;
}

V owned(const V& worn, const Ledger& books) {
    V out = V::dictionary();
    for (const auto& [key, value] : worn.pairs()) {
        if (value.type() == V::kString) {
            if (books.shows(value.as_string())) out.set(key.as_string(), value);
        } else if (value.is_array()) {
            V list = V::array();
            for (const V& one : value.items())
                if (books.shows(one.as_string())) list.items().push_back(one);
            out.set(key.as_string(), std::move(list));
        }
    }
    return out;
}

// a pose to pass on: only what the game reads, of the right kind and size
V pose(const V& from) {
    V out = V::dictionary();
    for (const char* key : {"y", "m", "v", "f", "r", "g", "s", "x", "t", "k", "w", "vn", "vk", "hs", "hq", "vs", "nn", "dt", "lt", "sz", "ln", "bp", "bq", "cp", "tp", "lo", "lw", "ng", "gn", "rf", "wa", "ru", "rk", "lk", "sk", "sa", "sf", "st", "sl", "sp", "sq", "du", "dl"}) {
        const V* v = from.find(key);
        if (v && (v->type() == V::kInt || v->type() == V::kBool || (v->type() == V::kReal && std::isfinite(v->as_real()))))
            out.set(key, *v);
    }
    for (const char* key : {"z", "e", "c", "h", "hi", "gp"})
        if (const V* v = from.find(key); v && v->type() == V::kString) out.set(key, v->as_string().substr(0, 64));
    for (const char* key : {"p", "q", "b", "lp", "nk", "hp"})
        if (const V* v = from.find(key); v && v->type() == V::kVector3 && std::isfinite(v->x() + v->y() + v->z()))
            out.set(key, *v);
    if (const V* v = from.find("o")) out.set("o", worn(*v));
    return out;
}

V player_data(const NetPlayer& p) {
    return V::dictionary({{"id", std::int64_t(p.id)}, {"name", p.name}, {"cosmetics", p.cosmetics}});
}

NetPlayer player_from(const V& d, std::uint64_t id) {
    const V* cosmetics = d.find("cosmetics");
    NetPlayer p{id, line(d.find("name"), 32), cosmetics ? worn(*cosmetics) : V::dictionary()};
    if (p.name.empty()) p.name = "Player";
    return p;
}

// stands for the code in a ping reply, so unlisted lobbies can be found by it
std::int64_t code_hash(const std::string& code) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : code) h = (h ^ std::uint8_t(std::toupper(c))) * 16777619u;
    return h;
}

}  // namespace

void Session::PeerDeleter::operator()(UncNet::RakPeerInterface* peer) const {
    peer->Shutdown(200);
    UncNet::RakPeerInterface::DestroyInstance(peer);
}

Session::Session() = default;
Session::~Session() = default;

bool Session::start(unsigned short port, int connections) {
    peer_.reset(UncNet::RakPeerInterface::GetInstance());
    UncNet::SocketDescriptor socket(port, nullptr);
    peer_->SetOccasionalPing(true);  // keeps the pings current
    if (peer_->Startup(unsigned(connections), &socket, 1) != UncNet::UNCNET_STARTED) {
        peer_.reset();
        return false;
    }
    port_ = port;
    id_ = peer_->GetMyGUID().g;
    return true;
}

void Session::leave() {
    wallet_ = {};
    host_props_ = {};
    placed_.clear();
    puzzle_ = {};
    probe_.clear();
    peer_.reset();
    pings_.clear();
    mode_ = Mode::Idle;
    host_id_ = 0;
    players_.clear();
    pending_.clear();
    banned_.clear();
    queued_.clear();
    port_ = 0;
    referee_.reset();
    members_.clear();
    strangers_.clear();
    callers_.clear();
    chalk_.clear();
    spots_ = V::array();
    dedicated_ = false;
    admin_ = false;
    self_member_ = {};
}

bool Session::Limit::take(float burst) {
    if (left < 0) left = burst;
    if (left < 1) return false;
    --left;
    return true;
}

Session::Stats Session::stats() const {
    Stats s;
    if (!peer_) return s;
    for (unsigned i = 0; i < 64; ++i) {
        const UncNet::SystemAddress at = peer_->GetSystemAddressFromIndex(i);
        if (at == UncNet::UNASSIGNED_SYSTEM_ADDRESS) continue;
        UncNet::UncNetStatistics one;
        if (!peer_->GetStatistics(i, &one)) continue;
        ++s.peers;
        s.ping = std::max(s.ping, mode_ == Mode::Joined ? ping(id_) : peer_->GetAveragePing(at));
        s.in_kb += float(one.valueOverLastSecond[UncNet::ACTUAL_BYTES_RECEIVED]) / 1024;
        s.out_kb += float(one.valueOverLastSecond[UncNet::ACTUAL_BYTES_SENT]) / 1024;
        s.loss = std::max(s.loss, one.packetlossLastSecond);
    }
    return s;
}

// the code's digest, folded with the maps': collision must agree too
std::string Session::fingerprint(const std::filesystem::path& zones) {
    std::uint64_t hash = 0xcbf29ce484222325ull;
    auto add = [&](const std::string& bytes) {
        for (const unsigned char c : bytes)
            if (c != '\r') hash = (hash ^ c) * 0x100000001b3ull;
    };
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(zones, error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".txt") files.push_back(it->path());
    std::sort(files.begin(), files.end(), [&](const auto& a, const auto& b) {
        return a.lexically_relative(zones).generic_string() < b.lexically_relative(zones).generic_string();
    });
    for (const auto& file : files) {
        add(file.lexically_relative(zones).generic_string());
        std::ifstream in(file, std::ios::binary);
        add(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    }
    char text[48];
    std::snprintf(text, sizeof text, "%s-%016llx", kVersion,
                  static_cast<unsigned long long>(hash ^ CHICAGO_SOURCE_HASH));
    return text;
}

void Session::set_zones(const std::filesystem::path& zones) {
    if (version_.empty() || zones != zones_) version_ = fingerprint(zones);
    zones_ = zones;
    if (mode_ != Mode::Hosting || referee_) return;
    referee_ = std::make_unique<Referee>(zones_);
    for (const NetPlayer& p : players_) referee_->add(p.id);
}

bool Session::host(LobbyConfig config, const std::string& name, const Variant& cosmetics) {
    leave();
    config.cap = std::clamp(config.cap, 1, 32);
    if (config.code.empty()) {
        constexpr char kCharacters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890";
        std::random_device random;
        for (int i = 0; i < 6; ++i) config.code += kCharacters[random() % 36];
    }
    config_ = std::move(config);
    self_ = {0, name.substr(0, 32), cosmetics};
    if (config_.type == LobbyType::Offline) {
        mode_ = Mode::Offline;
        return true;
    }
    bool started = false;
    // a few spare connections, so a full lobby can still say so
    if (config_.port) started = start(config_.port, config_.cap + 4);
    for (int i = 0; i < kPortCount && !started && !config_.port; ++i) started = start(kFirstPort + i, config_.cap + 4);
    if (!started) return false;
    peer_->SetMaximumIncomingConnections(static_cast<unsigned short>(config_.cap + 4));
    self_.id = id_;
    mode_ = Mode::Hosting;
    dedicated_ = config_.dedicated;
    if (!zones_.empty()) set_zones(zones_);
    advertise();
    return true;
}

// the lobby data a ping returns
void Session::advertise() {
    if (mode_ != Mode::Hosting || config_.type == LobbyType::Private) return;
    V d = V::dictionary({{"w", "webfishing_gamelobby"}, {"h", code_hash(config_.code)}, {"v", version()}});
    if (config_.type == LobbyType::Public) {
        d.set("n", self_.name.substr(0, 32));
        d.set("l", config_.lobby_name.substr(0, 40));
        d.set("c", int(players_.size()) + (dedicated_ ? 0 : 1));
        d.set("m", config_.cap);
        d.set("t", int(config_.tags));
        d.set("r", !config_.auto_accept);
    }
    const std::vector<std::uint8_t> bytes = d.encode();
    peer_->SetOfflinePingResponse(reinterpret_cast<const char*>(bytes.data()), unsigned(bytes.size()));
}

void Session::join(const std::string& target, const std::string& code, const std::string& name,
                   const Variant& cosmetics) {
    leave();
    self_ = {0, name.substr(0, 32), cosmetics};
    join_code_ = code;
    config_ = {};
    timer_ = 0;
    mode_ = Mode::Joining;

    std::string address = target;
    int port = kFirstPort;
    if (const std::size_t colon = target.rfind(':'); colon != std::string::npos) {
        address = target.substr(0, colon);
        port = std::atoi(target.c_str() + colon + 1);
    }
    auto failed = [&](const char* why) {
        leave();
        queued_.push_back({NetEvent::Failed, 0, {}, {}, why});
    };
    if (address.empty() || port <= 0 || port > 65535) return failed("That is not an address.");
    if (!start(0, 1)) return failed("Could not open a socket.");
    self_.id = id_;
    probe_.clear();
    if (target.find(':') == std::string::npos) {
        // no port given: whichever of a host's ports answers first
        probe_ = address;
        for (int i = 0; i < kPortCount; ++i) peer_->Ping(address.c_str(), kFirstPort + i, false);
        return;
    }
    if (peer_->Connect(address.c_str(), static_cast<unsigned short>(port), nullptr, 0) !=
        UncNet::CONNECTION_ATTEMPT_STARTED)
        failed("Could not find that address.");
}

void Session::discover() {
    if (active()) return;
    if (mode_ != Mode::Browsing) {
        if (!start(0, 1)) return;
        mode_ = Mode::Browsing;
    }
    listings_.clear();
    // loopback too: a firewall may drop broadcasts, even our own
    for (const char* to : {"255.255.255.255", "127.0.0.1"})
        for (int i = 0; i < kPortCount; ++i) peer_->Ping(to, kFirstPort + i, false);
}

void Session::join_code(const std::string& code, const std::string& name, const Variant& cosmetics) {
    leave();
    discover();
    if (mode_ != Mode::Browsing) return queued_.push_back({NetEvent::Failed, 0, {}, {}, "Could not open a socket."});
    self_ = {0, name.substr(0, 32), cosmetics};
    wanted_code_ = code;
    timer_ = 0;
    mode_ = Mode::Joining;
}

void Session::listing(const std::string& address, std::uint64_t id, const std::uint8_t* data, std::size_t size) {
    const auto d = V::decode({data, data + size}, 2, 32);
    if (!d || !d->is_dictionary() || clipped(d->find("w"), 32) != "webfishing_gamelobby") return;
    if (!probe_.empty()) {
        const NetPlayer me = self_;
        return join(address, std::string(join_code_), me.name, me.cosmetics);
    }
    if (!wanted_code_.empty()) {
        if (number(*d, "h") != code_hash(wanted_code_)) return;
        const std::string code = wanted_code_;
        wanted_code_.clear();
        const NetPlayer me = self_;
        return join(address, code, me.name, me.cosmetics);
    }
    if (!d->find("n")) return;  // unlisted
    LobbyListing l{address,
                   id,
                   clipped(d->find("n"), 32),
                   clipped(d->find("l"), 40),
                   int(number(*d, "c")),
                   int(number(*d, "m")),
                   unsigned(number(*d, "t")),
                   number(*d, "r") != 0,
                   clipped(d->find("v"), 40) == version()};
    for (const LobbyListing& old : listings_)
        if (old.id == id) return;
    listings_.push_back(std::move(l));
}

void Session::send(std::uint64_t to, const V& message, bool reliable) {
    if (!peer_) return;
    std::vector<std::uint8_t> bytes = message.encode();
    bytes.insert(bytes.begin(), kMessage);
    if (bytes.size() > kMaxPacket) return;
    // a pose that turns up late is dropped, else it plays what they already did again. its own
    // channel, so a resend of something else dont hold poses back
    const V* type = message.find("type");
    const bool pose = !reliable && type && type->as_string() == "state";
    peer_->Send(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()),
                reliable ? HIGH_PRIORITY : MEDIUM_PRIORITY,
                reliable ? RELIABLE_ORDERED : pose ? UNRELIABLE_SEQUENCED : UNRELIABLE, pose ? 1 : 0,
                UncNet::UncNetGUID(to), false);
}

void Session::send_all(const V& message, bool reliable, std::uint64_t except) {
    for (const NetPlayer& p : players_)
        if (p.id != except) send(p.id, message, reliable);
}

void Session::relay_voice(std::uint64_t from, const std::uint8_t* packet, std::size_t size, std::uint64_t to) {
    if (!peer_) return;
    std::vector<std::uint8_t> bytes{kVoice};
    if (from)
        for (int i = 0; i < 8; ++i) bytes.push_back(std::uint8_t(from >> (i * 8)));
    bytes.insert(bytes.end(), packet, packet + size);
    peer_->Send(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()), HIGH_PRIORITY, UNRELIABLE, 0,
                UncNet::UncNetGUID(to), false);
}

void Session::send_voice(const std::vector<std::uint8_t>& packet) {
    if (packet.empty() || packet.size() > kMostVoice) return;
    if (mode_ == Mode::Joined) relay_voice(0, packet.data(), packet.size(), host_id_);
    else if (mode_ == Mode::Hosting)
        for (const NetPlayer& p : players_) relay_voice(id_, packet.data(), packet.size(), p.id);
}

void Session::send_state(const Variant& state) {
    V message = V::dictionary({{"type", "state"}, {"id", std::int64_t(id_)}, {"data", state}});
    if (mode_ == Mode::Hosting) {
        punched(id_, state, self_member_);
        send_all(message, false);
    } else if (mode_ == Mode::Joined) {
        send(host_id_, message, false);
    }
}

void Session::send_chat(const std::string& text) {
    V message = V::dictionary({{"type", "chat"}, {"id", std::int64_t(id_)}, {"text", text.substr(0, 128)}});
    if (mode_ == Mode::Hosting) send_all(message, true);
    else if (mode_ == Mode::Joined) send(host_id_, message, true);
}

void Session::send_chalk(const Variant& data) {
    const V message = V::dictionary({{"type", "chalk"}, {"id", std::int64_t(id_)}, {"data", data}});
    if (mode_ == Mode::Hosting) {
        remember_chalk(data);
        send_all(message, true);
    } else if (mode_ == Mode::Joined) {
        send(host_id_, message, true);
    }
}

void Session::send_mail(std::uint64_t to, const Variant& data) {
    const V message = V::dictionary(
        {{"type", "mail"}, {"id", std::int64_t(id_)}, {"to", std::int64_t(to)}, {"data", data}});
    if (mode_ == Mode::Hosting) send(to, message, true);
    else if (mode_ == Mode::Joined) send(host_id_, message, true);
}

void Session::send_wallet(const Variant& player) {
    if (mode_ != Mode::Joined) {
        wallet_ = {};  // a new server hears the lot again
        return;
    }
    for (const V& message : wallet_changes(player, wallet_)) send(host_id_, message, true);
}

// keys, doors and respawns go reliably and in order
void Session::send_input(const std::vector<MoveInput>& inputs) {
    if (mode_ != Mode::Joined || inputs.empty()) return;
    V list = V::array();
    for (const MoveInput& in : inputs) list.items().push_back(in.pack());
    send(host_id_, V::dictionary({{"type", "input"}, {"l", list}}), true);
}

void Session::send_warp(const std::string& zone, const std::string& spawn, const Vec3* at) {
    if (mode_ != Mode::Joined) return;
    V message = V::dictionary({{"type", "warp"}, {"z", zone}, {"s", spawn}});
    if (at) message.set("a", V::vector3(at->x, at->y, at->z));
    send(host_id_, message, true);
}

void Session::send_respawn() {
    if (mode_ == Mode::Joined) send(host_id_, V::dictionary({{"type", "respawn"}}), true);
}

void Session::send_props(const Variant& list) {
    if (mode_ == Mode::Joined) send(host_id_, V::dictionary({{"type", "props"}, {"l", list}}), true);
    if (mode_ != Mode::Hosting) return;
    host_props_ = list;
    if (referee_) referee_->host_props(list);
    send_all(V::dictionary({{"type", "placed"}, {"id", std::int64_t(id_)}, {"l", list}}), true);
}

void Session::send_drink(std::int64_t ref) {
    if (mode_ == Mode::Joined) send(host_id_, V::dictionary({{"type", "drink"}, {"r", ref}}), true);
}

void Session::send_spent(std::int64_t serial) {
    if (mode_ == Mode::Joined) send(host_id_, V::dictionary({{"type", "spent"}, {"n", serial}}), true);
}

void Session::send_star(int id) {
    if (mode_ == Mode::Joined) send(host_id_, V::dictionary({{"type", "star"}, {"i", std::int64_t(id)}}), true);
}

void Session::send_landed() {
    if (mode_ == Mode::Joined) send(host_id_, V::dictionary({{"type", "landed"}}), true);
}

void Session::send_line(const Variant& line) {
    if (mode_ != Mode::Joined) return;
    V message = line;
    message.set("type", "line");
    send(host_id_, message, true);
}

void Session::send_roll(const Variant& ask) {
    if (mode_ != Mode::Joined) return;
    V message = ask;
    message.set("type", "roll");
    send(host_id_, message, true);
}

void Session::publish_world(const Variant& spots) { spots_ = spots; }

void Session::send_world() {
    send_all(V::dictionary({{"type", "world"}, {"t", world_seconds_}, {"n", spots_}, {"scary", config_.scary}}), false);
}

// what each player's ping is, as measured here
void Session::send_pings() {
    V list = V::array();
    for (const NetPlayer& p : players_) {
        list.items().push_back(std::int64_t(p.id));
        list.items().push_back(std::int64_t(ping(p.id)));
    }
    send_all(V::dictionary({{"type", "pings"}, {"p", list}}), false);
}

Variant Session::chalk_world() const { return pack_doodles(chalk_); }

void Session::set_chalk_world(const Variant& world) { chalk_ = unpack_doodles(world); }

void Session::remember_chalk(const Variant& data) {
    const V *key = data.find("k"), *cells = data.find("c");
    if (!key || !cells || !cells->is_array() || key->as_string().size() > 64) return;
    if (!chalk_.count(key->as_string()) && chalk_.size() >= 32) return;
    auto& drawing = chalk_[key->as_string()];
    const auto& list = cells->items();
    for (std::size_t i = 0; i + 2 < list.size(); i += 3) {
        const std::pair<int, int> cell{int(std::clamp<std::int64_t>(list[i].as_int(), -100, 99)),
                                       int(std::clamp<std::int64_t>(list[i + 1].as_int(), -100, 99))};
        const auto color = list[i + 2].as_int();
        if (color < 0 || color > 6) drawing.erase(cell);
        else drawing[cell] = int(color);
    }
}

// a glove swung: whoever stands in front of it is thrown, on the host too
void Session::punched(std::uint64_t by, const Variant& state, Member& member) {
    if (referee_) referee_->spare(by, number(state, "ng") != 0);
    const V *count = state.find("k"), *yaw = state.find("y"), *zone = state.find("z"), *at = state.find("p");
    if (!count) return;
    const int punches = int(count->as_int());
    const bool more = member.punches >= 0 && punches > member.punches;
    if (more && referee_) referee_->threw(by, std::min(punches - member.punches, 4));
    member.punches = punches;
    if (!more || !referee_ || member.punched > 0 || !yaw || !zone || !at) return;
    member.punched = 0.3f;
    Vec3 from{at->x(), at->y(), at->z()};
    std::string where = zone->as_string();
    if (by != id_ && !referee_->where(by, from, where)) return;
    referee_->punch(by, from, float(yaw->as_real()), where, clipped(state.find("h"), 32) == "boxing_glove_super");
}

// someone at the door: an address may not knock without end
void Session::knock(std::uint64_t from) {
    Caller& c = callers_[address_of(from)];
    if (++c.knocks > 30) return wrong(from, "Too many tries.");
    std::random_device random;
    const std::uint64_t nonce = (std::uint64_t(random()) << 31) ^ random();
    int recent = 0;  // the busier the door, the harder
    for (const auto& [at, caller] : callers_) recent += caller.knocks;
    const int bits = std::min(kLinkBits + recent / 40, kMostBits);
    strangers_[from] = {0, nonce, bits};
    send(from, V::dictionary({{"type", "challenge"}, {"n", std::int64_t(nonce)}, {"links", kLinks}, {"bits", bits}}), true);
}

// a few wrong answers, private codes guessed among them
void Session::wrong(std::uint64_t from, const std::string& why) {
    const std::string at = address_of(from);
    Caller& c = callers_[at];
    refuse(from, why);
    strangers_.erase(from);
    if (++c.wrong >= 8 && !at.empty()) peer_->AddToBanList(at.c_str(), 5 * 60 * 1000);
}

// a few milliseconds of it a frame, so joining never stalls the scren
void Session::work_puzzle() {
    if (!puzzle_.links || mode_ != Mode::Joining) return;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(3);
    while (int(puzzle_.answers.size()) < puzzle_.links) {
        if (solved(puzzle_.seed, puzzle_.next, puzzle_.bits)) {
            puzzle_.answers.push_back(std::int64_t(puzzle_.next));
            puzzle_.seed = digest(puzzle_.seed, puzzle_.next);
            puzzle_.next = 0;
        } else if ((++puzzle_.next & 255) == 0 && std::chrono::steady_clock::now() > until) {
            return;
        }
    }
    V answers = V::array();
    for (const std::int64_t a : puzzle_.answers) answers.items().emplace_back(a);
    std::string key;  // only ever the one this very server gave us
    if (std::ifstream in(keys_file_); in)
        for (std::string server, k; in >> server >> k;)
            if (server == server_name_of_host()) key = k;
    send(host_id_, V::dictionary({{"type", "hello"}, {"version", version()}, {"name", self_.name},
                                  {"cosmetics", self_.cosmetics}, {"code", join_code_},
                                  {"answers", std::move(answers)}, {"key", key}}), true);
    puzzle_ = {};
}

void Session::refuse(std::uint64_t id, const std::string& why) {
    send(id, V::dictionary({{"type", "denied"}, {"text", why}}), true);
    peer_->CloseConnection(UncNet::UncNetGUID(id), true, 0, LOW_PRIORITY);
}

std::string Session::address_of(std::uint64_t id) const {
    if (!peer_) return {};
    const UncNet::SystemAddress at = peer_->GetSystemAddressFromGuid(UncNet::UncNetGUID(id));
    return at == UncNet::UNASSIGNED_SYSTEM_ADDRESS ? std::string() : std::string(at.ToString(false));
}

void Session::kick(std::uint64_t id) {
    if (mode_ == Mode::Joined && admin_)
        return send(host_id_, V::dictionary({{"type", "admin"}, {"act", "kick"}, {"who", std::int64_t(id)}}), true);
    if (mode_ != Mode::Hosting) return;
    refuse(id, "You were kicked from the lobby.");
    drop(id, queued_);
}

void Session::ban(std::uint64_t id) {
    if (mode_ == Mode::Joined && admin_)
        return send(host_id_, V::dictionary({{"type", "admin"}, {"act", "ban"}, {"who", std::int64_t(id)}}), true);
    if (mode_ != Mode::Hosting) return;
    const auto found = std::find_if(players_.begin(), players_.end(), [&](const NetPlayer& p) { return p.id == id; });
    if (found == players_.end()) return;
    if (const std::string at = address_of(id); !at.empty()) banned_.push_back({found->name, at});
    refuse(id, "You were banned from the lobby.");
    drop(id, queued_);
    tell_bans();
}

void Session::unban(std::size_t index) {
    if (mode_ == Mode::Joined && admin_)
        return send(host_id_, V::dictionary({{"type", "admin"}, {"act", "unban"}, {"who", std::int64_t(index)}}), true);
    if (index >= banned_.size()) return;
    banned_.erase(banned_.begin() + std::ptrdiff_t(index));
    tell_bans();
}

std::vector<NetPlayer> Session::requests() const {
    std::vector<NetPlayer> out;
    for (const Pending& p : pending_)
        if (p.waiting) out.push_back(p.player);
    return out;
}

std::string Session::server_name_of_host() const {
    if (!peer_) return {};
    const UncNet::SystemAddress at = peer_->GetSystemAddressFromGuid(UncNet::UncNetGUID(host_id_));
    return at == UncNet::UNASSIGNED_SYSTEM_ADDRESS ? std::string() : std::string(at.ToString(true));
}

void Session::set_ops(const std::filesystem::path& file) {
    ops_file_ = file;
    ops_.clear();
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);)
        if (const auto space = line.find(' '); space == 32) ops_[line.substr(0, space)] = line.substr(space + 1);
}

void Session::save_ops() const {
    std::ofstream out(ops_file_, std::ios::trunc);
    for (const auto& [key, name] : ops_) out << key << ' ' << name << '\n';
}

std::vector<std::string> Session::ops() const {
    std::vector<std::string> out;
    for (const auto& [key, name] : ops_) out.push_back(name);
    return out;
}

void Session::op(std::uint64_t id) {
    const auto found = std::find_if(players_.begin(), players_.end(), [&](const NetPlayer& p) { return p.id == id; });
    if (!dedicated_ || found == players_.end() || !members_[id].key.empty()) return;
    constexpr char kHex[] = "0123456789abcdef";
    std::random_device random;
    std::string key;
    for (int i = 0; i < 32; ++i) key += kHex[random() % 16];
    std::string name = found->name;
    std::replace(name.begin(), name.end(), '\n', ' ');
    ops_[key] = name;
    save_ops();
    grant(id, key);
}

void Session::deop(std::size_t index) {
    if (index >= ops_.size()) return;
    const std::string key = std::next(ops_.begin(), std::ptrdiff_t(index))->first;
    ops_.erase(key);
    save_ops();
    for (auto& [id, m] : members_)
        if (m.key == key) m.key.clear(), send(id, V::dictionary({{"type", "admin_revoke"}}), true);
}

void Session::grant(std::uint64_t id, const std::string& key) {
    members_[id].key = key;
    send(id, V::dictionary({{"type", "admin_grant"}, {"key", key}}), true);
    tell_bans();
    for (const NetPlayer& p : requests())
        send(id, V::dictionary({{"type", "request"}, {"player", player_data(p)}}), true);
}

void Session::tell_admins(const V& message) {
    for (const auto& [id, m] : members_)
        if (!m.key.empty()) send(id, message, true);
}

void Session::tell_bans() {
    V names = V::array();
    for (const Banned& b : banned_) names.items().emplace_back(b.name);
    tell_admins(V::dictionary({{"type", "bans"}, {"l", std::move(names)}}));
}

// an admin's button, each other is the console's business
void Session::admin_message(std::uint64_t from, const V& message) {
    if (members_[from].key.empty()) return;
    const std::string act = clipped(message.find("act"), 8);
    const std::uint64_t who = std::uint64_t(number(message, "who"));
    const auto target = members_.find(who);
    const bool theirs = who != from && (target == members_.end() || target->second.key.empty());
    if (act == "kick" && theirs) kick(who);
    else if (act == "ban" && theirs) ban(who);
    else if (act == "unban") unban(std::size_t(who));
    else if (act == "accept" || act == "deny") answer(who, act == "accept");
}

int Session::ping(std::uint64_t id) const {
    if (!peer_) return 0;
    if (mode_ == Mode::Joined) {
        // as the sever has it, the host's own row shows this player's
        const auto found = pings_.find(id == host_id_ ? id_ : id);
        return found == pings_.end() ? 0 : found->second;
    }
    return id == id_ ? 0 : std::max(peer_->GetAveragePing(UncNet::UncNetGUID(id)), 0);
}

void Session::accept(const NetPlayer& player, std::vector<NetEvent>* out) {
    V others = V::array();
    if (!dedicated_) others.items().push_back(player_data(self_));
    for (const NetPlayer& p : players_) others.items().push_back(player_data(p));
    send(player.id, V::dictionary({{"type", "welcome"}, {"v", version()}, {"players", others}, {"code", config_.code},
                                  {"dedicated", dedicated_}, {"ask", !config_.auto_accept}, {"lobby", config_.lobby_name}, {"t", world_seconds_},
                                  {"time", config_.time}, {"scary", config_.scary}, {"cap", config_.cap}}),
         true);
    send_all(V::dictionary({{"type", "joined"}, {"player", player_data(player)}}), true);
    players_.push_back(player);
    members_[player.id] = {};
    strangers_.erase(player.id);
    if (referee_) referee_->add(player.id);
    // what already stands
    if (referee_) {
        auto show = [&](std::uint64_t whose, const V& list) {
            if (list.is_array() && !list.items().empty())
                send(player.id, V::dictionary({{"type", "placed"}, {"id", std::int64_t(whose)}, {"l", list}}), true);
        };
        for (const NetPlayer& p : players_) show(p.id, referee_->placed(p.id));
        show(id_, host_props_);
    }
    // a server has no canvas of its own to show a newcomer, only its memory
    if (dedicated_)
        for (const auto& [key, drawing] : chalk_) {
            V cells = V::array();
            auto flush = [&] {
                if (!cells.items().empty())
                    send(player.id, V::dictionary({{"type", "chalk"}, {"id", std::int64_t(id_)},
                                                   {"data", V::dictionary({{"k", key}, {"c", cells}})}}), true);
                cells = V::array();
            };
            for (const auto& [cell, color] : drawing) {
                cells.items().insert(cells.items().end(), {V(cell.first), V(cell.second), V(color)});
                if (cells.items().size() >= 900) flush();
            }
            flush();
        }
    advertise();
    NetEvent event{NetEvent::PlayerJoined, player.id, player};
    if (out) out->push_back(event);
    else queued_.push_back(event);
}

void Session::answer(std::uint64_t id, bool yes) {
    if (mode_ == Mode::Joined && admin_)
        return send(host_id_, V::dictionary({{"type", "admin"}, {"act", yes ? "accept" : "deny"}, {"who", std::int64_t(id)}}), true);
    const auto found = std::find_if(pending_.begin(), pending_.end(),
                                    [&](const Pending& p) { return p.player.id == id && p.waiting; });
    if (found == pending_.end()) return;
    const NetPlayer player = found->player;
    pending_.erase(found);
    tell_admins(V::dictionary({{"type", "settled"}, {"id", std::int64_t(id)}}));
    if (!yes) refuse(id, "Your request to join was denied.");
    else if (int(players_.size()) + (dedicated_ ? 0 : 1) >= config_.cap) refuse(id, "That lobby is full.");
    else accept(player, nullptr);
}

void Session::host_message(std::uint64_t from, const V& message, std::vector<NetEvent>& out) {
    const std::string type = clipped(message.find("type"), 16);
    const bool member = std::any_of(players_.begin(), players_.end(),
                                    [&](const NetPlayer& p) { return p.id == from; });
    if (type == "hello") {
        const auto stranger = strangers_.find(from);
        if (stranger == strangers_.end()) return;
        const Stranger set = stranger->second;
        strangers_.erase(stranger);
        if (member || std::any_of(pending_.begin(), pending_.end(),
                                  [&](const Pending& p) { return p.player.id == from; }))
            return;
        if (clipped(message.find("version"), 40) != version())
            return refuse(from, "Version mismatch: you and the server need the same build.");
        if (!chain_holds(puzzle_seed(set.nonce, clipped(message.find("name"), 32)), message.find("answers"), set.bits))
            return wrong(from, "That did not check out.");
        if (config_.type == LobbyType::Private && code_hash(clipped(message.find("code"), 16)) != code_hash(config_.code))
            return wrong(from, "That lobby is private; its code is needed.");
        const NetPlayer player = player_from(message, from);
        // one of each name: nobody walks in as someone already here
        const std::string wanted = likeness(player.name);
        auto taken = [&](const NetPlayer& p) { return likeness(p.name) == wanted; };
        if ((!dedicated_ && taken(self_)) || std::any_of(players_.begin(), players_.end(), taken) ||
            std::any_of(pending_.begin(), pending_.end(), [&](const Pending& p) { return taken(p.player); }))
            return refuse(from, "Someone by that name is already in the lobby.");
        if (int(players_.size()) + (dedicated_ ? 0 : 1) >= config_.cap) return refuse(from, "That lobby is full.");
        if (const std::string at = address_of(from);
            std::any_of(banned_.begin(), banned_.end(), [&](const Banned& b) { return b.address == at; }))
            return refuse(from, "You are banned from that lobby.");
        const std::string key = clipped(message.find("key"), 40);
        const bool runs_it = dedicated_ && ops_.count(key);
        if (config_.auto_accept || runs_it) {
            accept(player, &out);
            if (runs_it) grant(from, key);
            return;
        }
        pending_.push_back({player, true});
        out.push_back({NetEvent::Request, from, player});
        tell_admins(V::dictionary({{"type", "request"}, {"player", player_data(player)}}));
        return;
    }
    if (member) from_client(from, type, message, out);
}

// each kind of message has an allowance
bool Session::allowed(std::uint64_t from, const std::string& type) {
    Member& m = members_[from];
    const bool ok = type == "state"  ? m.state.take(60)
                    : type == "input" ? m.input.take(300)  // two keys a message, and a hiccup arrives all at once
                    : type == "chat"  ? m.chat.take(8)
                    : type == "mail"  ? m.mail.take(6)
                    : type == "chalk" ? m.chalk.take(60)
                    : type == "wallet" ? m.wallet.take(400)
                                      : m.other.take(30);
    if (!ok && ++m.strikes > 600) {
        refuse(from, "Sending too much.");
        drop(from, queued_);
    }
    return ok;
}

void Session::from_client(std::uint64_t from, const std::string& type, const V& message, std::vector<NetEvent>& out) {
    // the sender is whoever the connection says, not what the message says
    if (!allowed(from, type)) return;
    if (type == "input") {
        if (const V* list = message.find("l"); referee_ && list && list->is_array() && list->items().size() <= 120)
            referee_->inputs(from, *list);
    } else if (type == "warp") {
        if (!referee_) return;
        SpotField field;
        field.unpack(spots_);
        if (!referee_->warp(from, clipped(message.find("z"), 32), clipped(message.find("s"), 48), message.find("a"),
                            field.spots))
            send(from, V::dictionary({{"type", "reset"}}), true);
    } else if (type == "admin") {
        admin_message(from, message);
    } else if (type == "respawn") {
        if (referee_) referee_->respawn(from);
    } else if (type == "drink") {
        if (referee_) referee_->drink(from, message.find("r") ? message.find("r")->as_int() : 0);
    } else if (type == "spent") {
        if (referee_) referee_->spent(from, message.find("n") ? message.find("n")->as_int() : 0);
    } else if (type == "star") {
        if (referee_) referee_->star(from, message.find("i") ? int(message.find("i")->as_int()) : 0);
    } else if (type == "line") {
        if (referee_) referee_->line(from, message);
    } else if (type == "landed") {
        if (referee_ && !referee_->landed(from)) send(from, V::dictionary({{"type", "refused"}}), true);
    } else if (type == "roll") {
        SpotField field;
        field.unpack(spots_);
        if (referee_)
            if (const auto answer = referee_->roll(from, message, field.spots)) {
                // the cloud is for whoever owns the world, not the asker
                if (const V* at = answer->find("a"); at && clipped(answer->find("k"), 8) == "cloud")
                    out.push_back({NetEvent::Summon, from, {}, *at, clipped(answer->find("z"), 32)});
                else
                    send(from, *answer, true);
            }
    } else if (type == "props") {
        if (const V* list = message.find("l"); referee_ && list && list->is_array()) {
            referee_->props(from, *list);
            // only what was let stand goes any further
            const V stands = referee_->placed(from);
            send_all(V::dictionary({{"type", "placed"}, {"id", std::int64_t(from)}, {"l", stands}}), true, from);
            if (!dedicated_) placed_[from] = stands, out.push_back({NetEvent::Props, from, {}, stands});
        }
    } else if (type == "state") {
        const V* data = message.find("data");
        if (!data) return;
        V safe = pose(*data);
        punched(from, safe, members_[from]);
        // where they are is the host's to say, whatever they claim
        if (referee_) {
            Vec3 at;
            std::string zone;
            if (!referee_->where(from, at, zone)) return;
            safe.set("p", V::vector3(at.x, at.y, at.z));
            safe.set("z", zone);
            if (const V* used = safe.find("q"); used && used->type() == V::kVector3 &&
                                               !referee_->can_reach(from, {used->x(), used->y(), used->z()}))
                safe.set("q", V());
            // looks they never payed for dont show. before their first wallet the one they joined in stays
            if (const Ledger* books = referee_->keeps_books() ? referee_->ledger(from) : nullptr)
                if (const V* look = safe.find("o")) {
                    if (books->heard()) safe.set("o", owned(*look, *books));
                    else safe.pairs().erase(std::remove_if(safe.pairs().begin(), safe.pairs().end(),
                                                           [](const auto& one) { return one.first.as_string() == "o"; }),
                                            safe.pairs().end());
                }
        }
        // nothing in hand that isnt theirs
        if (const Ledger* books = referee_ && referee_->keeps_books() ? referee_->ledger(from) : nullptr; books && books->heard())
            if (const V* held = safe.find("h")) {
                std::string id = clipped(held, 48);
                if (id == "lantern_out") id = "lantern";
                if (!id.empty() && !books->holds(id)) safe.set("h", V(std::string()));
            }
        send_all(V::dictionary({{"type", "state"}, {"id", std::int64_t(from)}, {"data", safe}}), false, from);
        out.push_back({NetEvent::State, from, {}, std::move(safe)});
    } else if (type == "chat") {
        const std::string text = chat_line(message.find("text"));
        if (text.empty()) return;
        send_all(V::dictionary({{"type", "chat"}, {"id", std::int64_t(from)}, {"text", text}}), true, from);
        out.push_back({NetEvent::Chat, from, {}, {}, text});
    } else if (type == "wallet") {
        if (referee_ && referee_->wallet(from, message) > 0)
            send(from, V::dictionary({{"type", "refused"}}), true);
    } else if (type == "mail") {
        const V* sent = message.find("data");
        if (!sent) return;
        V letter = *sent;
        const V* data = &letter;
        const std::uint64_t to = std::uint64_t(number(message, "to"));
        if (to == from) return;  // no writing to yourself
        if (referee_ && referee_->post(from, to, letter) > 0)
            send(from, V::dictionary({{"type", "refused"}}), true);
        if (to == id_ && !dedicated_)
            out.push_back({NetEvent::Mail, from, {}, *data});
        else if (std::any_of(players_.begin(), players_.end(), [&](const NetPlayer& p) { return p.id == to; }))
            send(to, V::dictionary({{"type", "mail"}, {"id", std::int64_t(from)}, {"data", *data}}), true);
    } else if (type == "chalk") {
        const V* data = message.find("data");
        if (!data) return;
        // only what the player could have drawn goes any further
        V drawn = *data;
        if (referee_ && !referee_->chalk(from, *data, drawn)) return;
        remember_chalk(drawn);
        send_all(V::dictionary({{"type", "chalk"}, {"id", std::int64_t(from)}, {"data", drawn}}), true, from);
        out.push_back({NetEvent::Chalk, from, {}, drawn});
    }
}

void Session::client_message(const V& message, std::vector<NetEvent>& out) {
    const std::string type = clipped(message.find("type"), 16);
    const std::uint64_t id = std::uint64_t(number(message, "id"));
    if (type == "denied") return fail(out, clipped(message.find("text"), 128));
    if (type == "challenge" && mode_ == Mode::Joining) {
        const std::int64_t links = number(message, "links"), bits = number(message, "bits");
        if (links < 1 || links > 16 || bits < 1 || bits > 20)  // not our CPU
            return fail(out, "That lobby asks too much of a newcomer.");
        puzzle_ = {puzzle_seed(std::uint64_t(number(message, "n")), self_.name), 0, int(links), int(bits), {}};
        return;
    }
    if (type == "welcome" && mode_ == Mode::Joining) {
        if (clipped(message.find("v"), 40) != version())
            return fail(out, "Version mismatch: you and the server need the same build.");
        mode_ = Mode::Joined;
        config_.code = clipped(message.find("code"), 16);
        config_.lobby_name = line(message.find("lobby"), 40);
        const V* time = message.find("time");
        config_.time = time ? int(std::clamp<std::int64_t>(time->as_int(), 0, 3)) : 0;
        const V* scary = message.find("scary");
        config_.scary = scary && scary->type() == V::kBool && scary->as_int() != 0;
        dedicated_ = number(message, "dedicated") != 0;
        config_.cap = int(std::clamp<std::int64_t>(number(message, "cap"), 1, 32));
        config_.auto_accept = number(message, "ask") == 0;
        if (const V* t = message.find("t")) world_seconds_ = std::clamp(t->as_real(), 0.0, 1e9);
        out.push_back({NetEvent::Joined});
        if (const V* others = message.find("players"); others && others->is_array())
            for (const V& d : others->items()) {
                if (players_.size() >= 32) break;
                players_.push_back(player_from(d, std::uint64_t(number(d, "id"))));
                out.push_back({NetEvent::PlayerJoined, players_.back().id, players_.back()});
                out.back().already = true;
            }
        return;
    }
    if (mode_ != Mode::Joined) return;
    if (type == "joined") {
        const V* d = message.find("player");
        if (!d || players_.size() >= 32) return;
        players_.push_back(player_from(*d, std::uint64_t(number(*d, "id"))));
        out.push_back({NetEvent::PlayerJoined, players_.back().id, players_.back()});
    } else if (type == "left") {
        drop(id, out);
    } else if (type == "ack") {
        out.push_back({NetEvent::Correction, host_id_, {}, message});
    } else if (type == "reset") {
        out.push_back({NetEvent::Reset, host_id_});
    } else if (type == "bait") {
        out.push_back({NetEvent::Bait, host_id_, {}, message});
    } else if (type == "bite") {
        if (const V* d = message.find("d")) out.push_back({NetEvent::Bite, host_id_, {}, *d});
    } else if (type == "placed") {
        if (const V* list = message.find("l"); list && list->is_array() && (placed_.size() < 64 || placed_.count(id)))
            placed_[id] = *list, out.push_back({NetEvent::Props, id, {}, *list});
    } else if (type == "refused") {
        out.push_back({NetEvent::Refused, host_id_});
    } else if (type == "rolled") {
        out.push_back({NetEvent::Rolled, host_id_, {}, message});
    } else if (type == "admin_grant" && dedicated_) {
        admin_ = true;
        const std::string key = clipped(message.find("key"), 40), server = server_name_of_host();
        if (!keys_file_.empty() && key.size() == 32 && !server.empty()) {
            std::map<std::string, std::string> keys;
            if (std::ifstream in(keys_file_); in)
                for (std::string at, k; in >> at >> k;) keys[at] = k;
            keys[server] = key;
            std::ofstream file(keys_file_, std::ios::trunc);
            for (const auto& [at, k] : keys) file << at << ' ' << k << '\n';
        }
        out.push_back({NetEvent::Admin, 1});
    } else if (type == "admin_revoke") {
        admin_ = false;
        banned_.clear();
        out.push_back({NetEvent::Admin, 0});
    } else if (type == "bans" && admin_) {
        banned_.clear();
        if (const V* list = message.find("l"); list && list->is_array())
            for (const V& name : list->items())
                if (banned_.size() < 256) banned_.push_back({line(&name, 32), {}});
    } else if (type == "request" && admin_) {
        if (const V* d = message.find("player")) {
            const NetPlayer player = player_from(*d, std::uint64_t(number(*d, "id")));
            out.push_back({NetEvent::Request, player.id, player});
        }
    } else if (type == "settled" && admin_) {
        out.push_back({NetEvent::PlayerLeft, id});
    } else if (type == "world") {
        if (const V* t = message.find("t")) world_seconds_ = std::clamp(t->as_real(), 0.0, 1e9);
        if (const V* scary = message.find("scary")) config_.scary = scary->type() == V::kBool && scary->as_int() != 0;
        if (const V* n = message.find("n"); n && n->is_array()) out.push_back({NetEvent::World, host_id_, {}, *n});
    } else if (type == "pings") {
        const V* list = message.find("p");
        if (!list || !list->is_array()) return;
        pings_.clear();
        const auto& items = list->items();
        for (std::size_t i = 0; i + 1 < items.size() && pings_.size() < 64; i += 2)
            pings_[std::uint64_t(items[i].as_int())] = int(std::clamp<std::int64_t>(items[i + 1].as_int(), 0, 9999));
    } else if (type == "state") {
        if (const V* data = message.find("data")) out.push_back({NetEvent::State, id, {}, *data});
    } else if (type == "chat") {
        out.push_back({NetEvent::Chat, id, {}, {}, chat_line(message.find("text"))});
    } else if (type == "mail") {
        if (const V* data = message.find("data")) out.push_back({NetEvent::Mail, id, {}, *data});
    } else if (type == "chalk") {
        if (const V* data = message.find("data")) out.push_back({NetEvent::Chalk, id, {}, *data});
    }
}

void Session::drop(std::uint64_t id, std::vector<NetEvent>& out) {
    if (std::erase_if(pending_, [&](const Pending& p) { return p.player.id == id; }))
        tell_admins(V::dictionary({{"type", "settled"}, {"id", std::int64_t(id)}}));
    if (!std::erase_if(players_, [&](const NetPlayer& p) { return p.id == id; })) return;
    out.push_back({NetEvent::PlayerLeft, id});
    placed_.erase(id);
    members_.erase(id);
    if (referee_) referee_->remove(id);
    if (mode_ != Mode::Hosting) return;
    send_all(V::dictionary({{"type", "left"}, {"id", std::int64_t(id)}}), true);
    advertise();
}

void Session::fail(std::vector<NetEvent>& out, const std::string& why) {
    const bool joined = mode_ == Mode::Joined;
    leave();
    out.push_back({joined ? NetEvent::Disconnected : NetEvent::Failed, 0, {}, {}, why});
}

std::vector<NetEvent> Session::update(float dt) {
    std::vector<NetEvent> out;
    out.swap(queued_);
    world_seconds_ += dt;
    if (mode_ == Mode::Hosting) {
        // the game's own clock (Game::day_ticks)
        const float held[]{6000, 12200, 18000};
        if (referee_)
            referee_->set_time(config_.time > 0 && config_.time < 4 ? held[config_.time - 1]
                                                                   : float(std::fmod(world_seconds() * 20 + 1000, 24000.0))),
                referee_->update(dt);
        auto refill = [&](Member& m) {
            const std::pair<Limit*, std::pair<float, float>> rates[]{
                {&m.state, {30, 60}}, {&m.input, {60, 120}}, {&m.chat, {2, 8}},
                {&m.mail, {1, 6}},    {&m.chalk, {20, 60}},  {&m.other, {10, 30}},
                {&m.voice, {60, 60}},
                // a big bag comes in a couple hundred pieces
                {&m.wallet, {5, 400}}};
            for (const auto& [limit, rate] : rates)
                if (limit->left >= 0) limit->left = std::min(limit->left + rate.first * dt, rate.second);
            m.punched = std::max(m.punched - dt, 0.0f);
            if (m.strikes > 0 && (m.strikes -= 1) < 0) m.strikes = 0;
        };
        refill(self_member_);
        for (auto& [id, m] : members_) refill(m);
        // a connection that never says hello is only taking up a place
        for (auto it = strangers_.begin(); it != strangers_.end();) {
            if ((it->second.age += dt) < kHelloTimeout) {
                ++it;
                continue;
            }
            if (peer_) peer_->CloseConnection(UncNet::UncNetGUID(it->first), true, 0, LOW_PRIORITY);
            it = strangers_.erase(it);
        }
        for (auto it = callers_.begin(); it != callers_.end();)
            if ((it->second.age += dt) > 60) it = callers_.erase(it);
            else ++it;
    }
    work_puzzle();
    if (mode_ == Mode::Joining) {
        timer_ += dt;
        if (!probe_.empty() && timer_ > 1.5f) {  // no answer to the pings: try the first port
            const NetPlayer me = self_;
            join(probe_ + ":" + std::to_string(kFirstPort), std::string(join_code_), me.name, me.cosmetics);
        }
        if (!wanted_code_.empty() && timer_ > kCodeSearch) {
            wanted_code_.clear();
            fail(out, "No lobby with that code was found on this network.");
        } else if (timer_ > kJoinTimeout && !host_id_) {
            fail(out, "No answer from that address.");
            out.back().id = 1;
        }
    }
    while (peer_) {
        UncNet::Packet* packet = peer_->Receive();
        if (!packet) break;
        // copied, cuz handling it may destroy the peer
        const std::vector<std::uint8_t> data(packet->data, packet->data + packet->length);
        const std::uint64_t from = packet->guid.g;
        const std::string address = std::string(packet->systemAddress.ToString(false)) + ':' +
                                    std::to_string(packet->systemAddress.GetPort());
        peer_->DeallocatePacket(packet);
        if (data.empty()) continue;

        switch (data[0]) {
            case ID_UNCONNECTED_PONG: {
                const std::size_t header = 1 + sizeof(UncNet::TimeMS);
                // the sender's GUID comes before its data
                if (data.size() > header) listing(address, from, data.data() + header, data.size() - header);
                break;
            }
            case ID_NEW_INCOMING_CONNECTION:
                if (mode_ == Mode::Hosting) knock(from);
                break;
            case ID_CONNECTION_REQUEST_ACCEPTED: {
                if (mode_ != Mode::Joining || host_id_) break;
                host_id_ = from;  // hello once it has set its puzzle
                break;
            }
            case ID_CONNECTION_ATTEMPT_FAILED:
                fail(out, "No answer from that address.");
                out.back().id = 1;  // worth another attempt
                break;
            case ID_CONNECTION_BANNED: fail(out, "That lobby is not taking you for a few minutes."); break;
            case ID_NO_FREE_INCOMING_CONNECTIONS: fail(out, "That lobby is full."); break;
            case ID_DISCONNECTION_NOTIFICATION:
            case ID_CONNECTION_LOST:
                if (mode_ == Mode::Hosting) strangers_.erase(from), drop(from, out);
                else fail(out, "Lost connection to Host.");
                break;
            case kMessage: {
                if (data.size() > kMaxPacket) break;
                const auto message = V::decode({data.begin() + 1, data.end()}, kDepth, kValues);
                if (!message || !message->is_dictionary()) break;
                if (mode_ == Mode::Hosting) host_message(from, *message, out);
                else if (from == host_id_) client_message(*message, out);
                break;
            }
            case kVoice: {
                if (mode_ == Mode::Hosting) {
                    const std::size_t size = data.size() - 1;
                    if (size == 0 || size > kMostVoice ||
                        std::none_of(players_.begin(), players_.end(), [&](const NetPlayer& p) { return p.id == from; }) ||
                        !members_[from].voice.take(60))
                        break;  // too much is only dropped: nobody is put out for talking
                    for (const NetPlayer& p : players_)
                        if (p.id != from) relay_voice(from, data.data() + 1, size, p.id);
                    if (!dedicated_)
                        out.push_back({NetEvent::Voice, from, {}, {}, std::string(data.begin() + 1, data.end())});
                } else if (from == host_id_ && data.size() > 9 && data.size() <= 9 + kMostVoice) {
                    std::uint64_t who = 0;
                    for (int i = 0; i < 8; ++i) who |= std::uint64_t(data[std::size_t(1 + i)]) << (i * 8);
                    out.push_back({NetEvent::Voice, who, {}, {}, std::string(data.begin() + 9, data.end())});
                }
                break;
            }
            default: break;
        }
    }
    if (mode_ == Mode::Hosting) {
        if (referee_ && (ack_timer_ += dt) >= 0.05f) {
            ack_timer_ = 0;
            for (const NetPlayer& p : players_)
                if (referee_->run(); const auto answer = referee_->ack(p.id)) send(p.id, *answer, false);
        }
        if (referee_ && referee_->anyone_fishing()) {
            SpotField field;
            field.unpack(spots_);
            for (const auto& [to, bite] : referee_->fish(std::min(dt, 0.5f), field.spots)) send(to, bite, true);
        }
        if ((world_timer_ += dt) >= 0.25f) world_timer_ = 0, send_world();
        if ((ping_timer_ += dt) >= 1) ping_timer_ = 0, send_pings();
    }
    return out;
}

}  // namespace chicago
