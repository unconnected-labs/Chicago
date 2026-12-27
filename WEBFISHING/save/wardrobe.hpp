// assets/mods/wardrobe.txt, as tools/mod_wardrobe.py writes it from the PennysCosmetics, wizard hat
// and HENESSY packs: a line a thing, tabs between
#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace chicago {

// "item": id category name desc cost icon r g b catmesh dogmesh alt mirror how face "dyed"
inline std::vector<std::vector<std::string>> wardrobe_lines(const std::filesystem::path& game) {
    std::vector<std::vector<std::string>> out;
    std::ifstream in(game / "engine/assets/mods/wardrobe.txt");
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> fields;
        for (std::size_t at = 0;;) {
            const std::size_t end = line.find('\t', at);
            fields.push_back(line.substr(at, end - at));
            if (end == std::string::npos) break;
            at = end + 1;
        }
        const std::size_t need = fields[0] == "item" ? 16 : fields[0] == "dyed" ? 10 : fields[0] == "hood" ? 4 : 0;
        if (need && fields.size() == need) out.push_back(std::move(fields));
    }
    return out;
}

}  // namespace chicago
