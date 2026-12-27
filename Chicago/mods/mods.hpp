// Mods: mods/<name>/main.lua (or a .zip of it), in the game and on a server
#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct lua_State;

namespace chicago {

// what a mod can see and do
struct ModHost {
    struct Player { std::string name, zone; float x = 0, y = 0, z = 0; };
    bool server = false;
    std::function<void(const std::string&)> say, notify, log;
    std::function<std::vector<std::string>()> players;
    std::function<bool(Player&)> me;  // false where nobody is playing
    std::function<bool(const std::string&)> kick;
};

class Mods {
public:
    explicit Mods(ModHost host);
    ~Mods();
    // each pack with a main.lua in it becomes a mod
    void load(const std::vector<std::filesystem::path>& packs);
    std::size_t size() const { return mods_.size(); }
    void update(float dt);
    // false if a mod would have the line not shown
    bool chat(const std::string& name, const std::string& text);
    // a typed "/word rest", true if a mod took it
    bool command(const std::string& word, const std::string& rest, const std::string& name);
    void join(const std::string& name);
    void leave(const std::string& name);

private:
    struct Mod;
    // runs evrey mod's `event`, true if one returned `stop`
    bool raise(const char* event, const std::function<int(lua_State*)>& push, int stop = -1);
    void load_one(const std::filesystem::path& main);
    void fail(Mod& mod, const char* what);
    ModHost host_;
    std::vector<std::unique_ptr<Mod>> mods_;
    float said_ = 0;  // lines lately, so no mod floods the chat
};

}  // namespace chicago
