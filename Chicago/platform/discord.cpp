#include "platform/discord.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif !defined(__ANDROID__)
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace chicago {
namespace {

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out + '"';
}

}  // namespace

Discord::Discord(std::string app_id) : app_(std::move(app_id)), since_(std::time(nullptr)) {}

#ifdef __ANDROID__  // the phone app has no pipe to talk to
bool Discord::open() { return false; }
void Discord::close() {}
bool Discord::send(std::uint32_t, const std::string&) { return false; }
bool Discord::drain() { return false; }
#elif defined(_WIN32)
bool Discord::open() {
    for (int i = 0; i < 10; ++i) {
        const std::string name = "\\\\.\\pipe\\discord-ipc-" + std::to_string(i);
        const HANDLE h = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        pipe_ = reinterpret_cast<std::intptr_t>(h);
        return true;
    }
    return false;
}

void Discord::close() {
    if (pipe_ != -1) CloseHandle(reinterpret_cast<HANDLE>(pipe_));
    pipe_ = -1, ready_ = false, sent_.clear();
}

bool Discord::send(std::uint32_t op, const std::string& json) {
    const std::uint32_t head[2]{op, std::uint32_t(json.size())};
    std::string all(reinterpret_cast<const char*>(head), sizeof head);
    all += json;
    DWORD wrote = 0;
    return WriteFile(reinterpret_cast<HANDLE>(pipe_), all.data(), DWORD(all.size()), &wrote, nullptr) && wrote == all.size();
}

bool Discord::drain() {
    const HANDLE h = reinterpret_cast<HANDLE>(pipe_);
    DWORD waiting = 0;
    if (!PeekNamedPipe(h, nullptr, 0, nullptr, &waiting, nullptr)) return false;
    char buffer[2048];
    while (waiting > 0) {
        DWORD got = 0;
        if (!ReadFile(h, buffer, waiting < sizeof buffer ? waiting : DWORD(sizeof buffer), &got, nullptr) || !got) return false;
        waiting -= got, ready_ = true;
    }
    return true;
}
#else
bool Discord::open() {
    const char* dirs[]{std::getenv("XDG_RUNTIME_DIR"), std::getenv("TMPDIR"), "/tmp"};
    // the normal one, then where flatpak, snap and vesktop put theirs
    constexpr const char* kInside[]{"", "app/com.discordapp.Discord/", "snap.discord/", ".flatpak/dev.vencord.Vesktop/xdg-run/"};
    for (const char* dir : dirs) {
        if (!dir || !*dir) continue;
        for (const char* inside : kInside)
            for (int i = 0; i < 10; ++i) {
                sockaddr_un at{};
                at.sun_family = AF_UNIX;
                const int n = std::snprintf(at.sun_path, sizeof at.sun_path, "%s/%sdiscord-ipc-%d", dir, inside, i);
                if (n < 0 || n >= int(sizeof at.sun_path)) continue;
                const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
                if (fd < 0) return false;
                fcntl(fd, F_SETFL, O_NONBLOCK);
                fcntl(fd, F_SETFD, FD_CLOEXEC);
                if (connect(fd, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0) {
                    pipe_ = fd;
                    return true;
                }
                ::close(fd);
            }
    }
    return false;
}

void Discord::close() {
    if (pipe_ != -1) ::close(int(pipe_));
    pipe_ = -1, ready_ = false, sent_.clear();
}

bool Discord::send(std::uint32_t op, const std::string& json) {
    const std::uint32_t head[2]{op, std::uint32_t(json.size())};
    std::string all(reinterpret_cast<const char*>(head), sizeof head);
    all += json;
    // MSG_NOSIGNAL: discord quitting mustnt take the game with it
    return ::send(int(pipe_), all.data(), all.size(), MSG_NOSIGNAL) == ssize_t(all.size());
}

bool Discord::drain() {
    char buffer[2048];
    for (;;) {
        const ssize_t got = recv(int(pipe_), buffer, sizeof buffer, 0);
        if (got > 0) ready_ = true;
        else return got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
    }
}
#endif

void Discord::update(float dt, bool shown, const std::string& status) {
    retry_ -= dt, gap_ -= dt;
    if (!shown) {
        close();
        retry_ = 0;
        return;
    }
    if (pipe_ == -1) {
        if (retry_ > 0) return;
        retry_ = 15;  // not running: look again in a bit
        if (!open() || !send(0, "{\"v\":1,\"client_id\":" + quoted(app_) + "}")) close();
        return;
    }
    if (!drain()) return close();
    // once its said hello, only on a change and not too often, discord limits these
    if (!ready_ || status == sent_ || gap_ > 0) return;
#ifdef _WIN32
    const long long pid = GetCurrentProcessId();
#elif defined(__ANDROID__)
    const long long pid = 0;
#else
    const long long pid = getpid();
#endif
    const std::string body = "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"" + std::to_string(std::time(nullptr)) +
                             "\",\"args\":{\"pid\":" + std::to_string(pid) + ",\"activity\":{\"details\":" + quoted(status) +
                             ",\"timestamps\":{\"start\":" + std::to_string(since_) + "}}}}";
    if (!send(1, body)) return close();
    sent_ = status, gap_ = 4;
}

}  // namespace chicago
