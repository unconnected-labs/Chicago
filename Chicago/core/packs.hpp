// texture packs and mods as people hand them round: folders or .zip files
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace chicago::packs {

// evrey pack in `folder`, by name: folders as they are
std::vector<std::filesystem::path> open(const std::filesystem::path& folder,
                                        std::vector<std::string>* problems = nullptr);

// puts the packs' files over the game's, later names over earlier
void overlay(const std::filesystem::path& content, const std::vector<std::filesystem::path>& packs);

// where to read `path` from: a pack's file if one covers it
std::string resolve(const std::string& path);

}  // namespace chicago::packs
