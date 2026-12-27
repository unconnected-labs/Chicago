#include "mods/mods.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace chicago {
namespace {
constexpr std::size_t kMemory = 32u << 20;
constexpr int kSlice = 100000, kSlices = 50;  // five million instructions a call
}  // namespace

struct Mods::Mod {
    Mods* owner = nullptr;
    std::string name;
    lua_State* lua = nullptr;
    std::size_t used = 0;
    int slices = 0, failures = 0;
    bool running = false;
    std::multimap<std::string, int> handlers;  // event -> registry reference
    ~Mod() {
        if (lua) lua_close(lua);
    }

    static void* allocate(void* self, void* p, std::size_t was, std::size_t now) {
        Mod& m = *static_cast<Mod*>(self);
        if (!p) was = 0;
        if (now == 0) {
            std::free(p);
            m.used -= was;
            return nullptr;
        }
        if (m.running && now > was && m.used + (now - was) > kMemory) return nullptr;
        void* out = std::realloc(p, now);
        if (out) m.used += now - was;
        return out;
    }
    static Mod& of(lua_State* L) {
        void* self = nullptr;
        lua_getallocf(L, &self);
        return *static_cast<Mod*>(self);
    }
    static void watch(lua_State* L, lua_Debug*) {
        Mod& m = of(L);
        if (++m.slices <= kSlices) return;
        // past the limit evrey instruction errors, here and in the main thread
        lua_sethook(L, watch, LUA_MASKCOUNT, 1);
        lua_sethook(m.lua, watch, LUA_MASKCOUNT, 1);
        luaL_error(L, "ran too long");
    }

    // --- webfishing.* ---
    static std::string text(lua_State* L, int at) {
        std::size_t n = 0;
        const char* s = luaL_checklstring(L, at, &n);
        return std::string(s, std::min<std::size_t>(n, 200));
    }
    static int on(lua_State* L) {
        const std::string event = text(L, 1);
        luaL_checktype(L, 2, LUA_TFUNCTION);
        Mod& m = of(L);
        if (m.handlers.size() >= 64) return 0;
        lua_pushvalue(L, 2);
        m.handlers.emplace(event, luaL_ref(L, LUA_REGISTRYINDEX));
        return 0;
    }
    static int say(lua_State* L) {
        const std::string line = text(L, 1);
        Mods& mods = *of(L).owner;
        if (mods.said_ < 5 && mods.host_.say) ++mods.said_, mods.host_.say(line);
        return 0;
    }
    static int notify(lua_State* L) {
        const std::string line = text(L, 1);
        Mods& mods = *of(L).owner;
        if (mods.host_.notify) mods.host_.notify(line);
        return 0;
    }
    static int log(lua_State* L) {
        std::string line;
        for (int i = 1, n = lua_gettop(L); i <= n; ++i) {
            line += (i > 1 ? " " : "") + std::string(luaL_tolstring(L, i, nullptr)).substr(0, 200);
            lua_pop(L, 1);
        }
        Mod& m = of(L);
        if (m.owner->host_.log) m.owner->host_.log("[" + m.name + "] " + line);
        return 0;
    }
    static int players(lua_State* L) {
        const ModHost& host = of(L).owner->host_;
        lua_newtable(L);
        int i = 0;
        if (host.players)
            for (const std::string& name : host.players()) lua_pushstring(L, name.c_str()), lua_rawseti(L, -2, ++i);
        return 1;
    }
    static int me(lua_State* L) {
        const ModHost& host = of(L).owner->host_;
        ModHost::Player p;
        if (!host.me || !host.me(p)) return lua_pushnil(L), 1;
        lua_newtable(L);
        lua_pushstring(L, p.name.c_str()), lua_setfield(L, -2, "name");
        lua_pushstring(L, p.zone.c_str()), lua_setfield(L, -2, "zone");
        lua_pushnumber(L, p.x), lua_setfield(L, -2, "x");
        lua_pushnumber(L, p.y), lua_setfield(L, -2, "y");
        lua_pushnumber(L, p.z), lua_setfield(L, -2, "z");
        return 1;
    }
    static int kick(lua_State* L) {
        const std::string name = text(L, 1);
        const ModHost& host = of(L).owner->host_;
        lua_pushboolean(L, host.kick && host.kick(name));
        return 1;
    }
    static int open(lua_State* L) {
        for (const auto& [name, lib] : {luaL_Reg{LUA_GNAME, luaopen_base}, luaL_Reg{LUA_TABLIBNAME, luaopen_table},
                                        luaL_Reg{LUA_STRLIBNAME, luaopen_string}, luaL_Reg{LUA_MATHLIBNAME, luaopen_math},
                                        luaL_Reg{LUA_UTF8LIBNAME, luaopen_utf8},
                                        luaL_Reg{LUA_COLIBNAME, luaopen_coroutine}})
            luaL_requiref(L, name, lib, 1), lua_pop(L, 1);
        for (const char* gone : {"dofile", "loadfile", "load", "collectgarbage"}) lua_pushnil(L), lua_setglobal(L, gone);
        const luaL_Reg api[]{{"on", on},   {"say", say},         {"notify", notify}, {"log", log},
                             {"me", me},   {"players", players}, {"kick", kick},     {nullptr, nullptr}};
        luaL_newlib(L, api);
        lua_pushboolean(L, of(L).owner->host_.server), lua_setfield(L, -2, "server");
        lua_setglobal(L, "webfishing");
        lua_pushcfunction(L, log), lua_setglobal(L, "print");
        return 0;
    }
};

Mods::Mods(ModHost host) : host_(std::move(host)) {}
Mods::~Mods() = default;

void Mods::fail(Mod& mod, const char* what) {
    // a handler that alway fails would fill the log sixty times a second
    if (++mod.failures <= 5 && host_.log) host_.log("[" + mod.name + "] " + (what ? what : "error"));
}

void Mods::load_one(const std::filesystem::path& main) {
    std::ifstream in(main, std::ios::binary);
    std::string code((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (code.size() > (1u << 20)) return;
    auto mod = std::make_unique<Mod>();
    mod->owner = this, mod->name = main.parent_path().filename().string();
    mod->lua = lua_newstate(Mod::allocate, mod.get());
    if (!mod->lua) return;
    lua_State* L = mod->lua;
    lua_sethook(L, Mod::watch, LUA_MASKCOUNT, kSlice);
    lua_pushcfunction(L, Mod::open);
    mod->running = true;
    // "t": source only, crafted bytecode can break out of the sandbox
    if (lua_pcall(L, 0, 0, 0) != LUA_OK ||
        luaL_loadbufferx(L, code.data(), code.size(), ("@" + mod->name).c_str(), "t") != LUA_OK ||
        lua_pcall(L, 0, 0, 0) != LUA_OK)
        return fail(*mod, lua_tostring(L, -1));
    mod->running = false;
    if (host_.log) host_.log("mod loaded: " + mod->name);
    mods_.push_back(std::move(mod));
}

void Mods::load(const std::vector<std::filesystem::path>& packs) {
    std::error_code error;
    for (const auto& pack : packs)
        if (std::filesystem::is_regular_file(pack / "main.lua", error)) load_one(pack / "main.lua");
}

bool Mods::raise(const char* event, const std::function<int(lua_State*)>& push, int stop) {
    bool stopped = false;
    for (auto& mod : mods_) {
        lua_State* L = mod->lua;
        // Copied: a handler may register another while this runs
        std::vector<int> refs;
        for (auto [a, b] = mod->handlers.equal_range(event); a != b; ++a) refs.push_back(a->second);
        for (const int ref : refs) {
            mod->slices = 0;
            lua_sethook(L, Mod::watch, LUA_MASKCOUNT, kSlice);
            lua_settop(L, 0);
            lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
            const int count = push(L);
            mod->running = true;
            const int result = lua_pcall(L, count, 1, 0);
            mod->running = false;
            if (result != LUA_OK) fail(*mod, lua_tostring(L, -1));
            else if (stop >= 0 && lua_isboolean(L, -1) && lua_toboolean(L, -1) == stop) stopped = true;
            lua_settop(L, 0);
        }
    }
    return stopped;
}

void Mods::update(float dt) {
    said_ = std::max(0.0f, said_ - dt);
    if (!mods_.empty()) raise("update", [&](lua_State* L) { return lua_pushnumber(L, dt), 1; });
}

bool Mods::chat(const std::string& name, const std::string& text) {
    return !raise("chat", [&](lua_State* L) {
        lua_pushlstring(L, name.data(), name.size()), lua_pushlstring(L, text.data(), text.size());
        return 2;
    }, 0);
}

bool Mods::command(const std::string& word, const std::string& rest, const std::string& name) {
    return raise("command", [&](lua_State* L) {
        lua_pushlstring(L, word.data(), word.size()), lua_pushlstring(L, rest.data(), rest.size());
        lua_pushlstring(L, name.data(), name.size());
        return 3;
    }, 1);
}

void Mods::join(const std::string& name) {
    raise("join", [&](lua_State* L) { return lua_pushlstring(L, name.data(), name.size()), 1; });
}

void Mods::leave(const std::string& name) {
    raise("leave", [&](lua_State* L) { return lua_pushlstring(L, name.data(), name.size()), 1; });
}

}  // namespace chicago
