#include "app/install.hpp"

#include <SDL3/SDL.h>

#ifdef __ANDROID__
#include <filesystem>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>
#endif

namespace chicago {

#ifndef __ANDROID__
std::string install_folder() { return SDL_GetBasePath(); }
#else
namespace {

using File = std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)>;

// a relative path is looked up among the APK's assets
std::string read_all(const std::string& path) {
    std::size_t size = 0;
    std::unique_ptr<void, decltype(&SDL_free)> data(SDL_LoadFile(path.c_str(), &size), &SDL_free);
    return data ? std::string(static_cast<const char*>(data.get()), size) : std::string();
}

void unpack(const std::string& from, const std::filesystem::path& to) {
    File in(SDL_IOFromFile(from.c_str(), "rb"), &SDL_CloseIO);
    File out(SDL_IOFromFile(to.c_str(), "wb"), &SDL_CloseIO);
    if (!in || !out) throw std::runtime_error("cannot unpack " + from + ": " + SDL_GetError());
    std::vector<char> block(256 * 1024);
    while (const std::size_t got = SDL_ReadIO(in.get(), block.data(), block.size()))
        if (SDL_WriteIO(out.get(), block.data(), got) != got)
            throw std::runtime_error("no room to unpack the game files: " + std::string(SDL_GetError()));
    if (!SDL_CloseIO(out.release())) throw std::runtime_error("cannot write the game files");
}

}  // namespace

std::string install_folder() {
    static std::string done;
    if (!done.empty()) return done;
    std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath("Chicago", "WEBFISHING"), &SDL_free);
    if (!pref) throw std::runtime_error(std::string("no storage: ") + SDL_GetError());
    const std::filesystem::path data = std::filesystem::path(pref.get()) / "data";
    // the list: a stamp of the build, then every file that came with it
    std::istringstream list(read_all("files.txt"));
    std::string stamp, name;
    if (!std::getline(list, stamp)) throw std::runtime_error("the APK has no file list");
    if (read_all((data / "stamp").string()) != stamp) {
        SDL_ShowAndroidToast("Unpacking game files...", 1, -1, 0, 0);
        std::filesystem::remove_all(data);
        while (std::getline(list, name)) {
            if (name.empty()) continue;
            std::filesystem::create_directories((data / name).parent_path());
            unpack(name, data / name);
        }
        // written last: an unpacking cut short is done again
        if (!SDL_SaveFile((data / "stamp").c_str(), stamp.data(), stamp.size()))
            throw std::runtime_error("cannot write the game files");
    }
    done = data.string() + "/";
    return done;
}
#endif

}  // namespace chicago
