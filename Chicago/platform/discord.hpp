// discord rich presence, over the pipe the discord app leaves open on this computer
#pragma once
#include <cstdint>
#include <string>

namespace chicago {

class Discord {
public:
    explicit Discord(std::string app_id);
    ~Discord() { close(); }
    Discord(const Discord&) = delete;
    Discord& operator=(const Discord&) = delete;

    // every frame. `shown` off hangs up, which takes the status down. never blocks
    void update(float dt, bool shown, const std::string& status);

private:
    bool open();
    void close();
    bool send(std::uint32_t op, const std::string& json);
    bool drain();  // throws away what discord says. false once its gone

    std::string app_, sent_;
    std::int64_t since_ = 0;
    std::intptr_t pipe_ = -1;
    float retry_ = 0, gap_ = 0;
    bool ready_ = false;
};

}  // namespace chicago
