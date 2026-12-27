#include "core/packs.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>

namespace chicago::packs {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kMaxEntries = 4096;
constexpr std::size_t kMaxFile = 64u << 20, kMaxPack = 512u << 20;

// RFC 1951. nothing is read or written outside the two buffers
class Inflate {
public:
    Inflate(const std::uint8_t* data, std::size_t size, std::size_t limit) : in_(data), size_(size), limit_(limit) {}

    std::optional<Bytes> run() {
        for (bool last = false; !last && ok_;) {
            last = bits(1) != 0;
            const int type = bits(2);
            if (type == 0) stored();
            else if (type == 1) fixed();
            else if (type == 2) dynamic();
            else ok_ = false;
        }
        if (!ok_) return std::nullopt;
        return std::move(out_);
    }

private:
    struct Code { int count[16]{}, symbol[288]{}; };

    int bits(int n) {
        while (held_ < n) {
            if (at_ >= size_) return ok_ = false, 0;
            buffer_ |= std::uint32_t(in_[at_++]) << held_, held_ += 8;
        }
        const int v = int(buffer_ & ((1u << n) - 1));
        buffer_ >>= n, held_ -= n;
        return v;
    }
    static void build(Code& c, const int* length, int n) {
        for (int i = 0; i < n; ++i) ++c.count[length[i]];
        c.count[0] = 0;
        int next[16]{};
        for (int i = 1; i < 16; ++i) next[i] = next[i - 1] + c.count[i - 1];
        for (int i = 0; i < n; ++i)
            if (length[i]) c.symbol[next[length[i]]++] = i;
    }
    int decode(const Code& c) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16 && ok_; ++len) {
            code |= bits(1);
            if (code - first < c.count[len]) return c.symbol[index + code - first];
            index += c.count[len], first = (first + c.count[len]) << 1, code <<= 1;
        }
        return ok_ = false, 0;
    }
    void stored() {
        buffer_ = 0, held_ = 0;
        if (at_ + 4 > size_) return void(ok_ = false);
        const std::size_t n = in_[at_] | std::size_t(in_[at_ + 1]) << 8;
        at_ += 4;
        if (at_ + n > size_ || out_.size() + n > limit_) return void(ok_ = false);
        out_.insert(out_.end(), in_ + at_, in_ + at_ + n);
        at_ += n;
    }
    void codes(const Code& lengths, const Code& distances) {
        static constexpr int kBase[]{3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                     31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr int kExtra[]{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                      2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr int kFrom[]{1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                     33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                     1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr int kMore[]{0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                     6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (ok_) {
            const int symbol = decode(lengths);
            if (symbol == 256) return;
            if (symbol < 256) {
                if (out_.size() >= limit_) return void(ok_ = false);
                out_.push_back(std::uint8_t(symbol));
                continue;
            }
            if (symbol > 285) return void(ok_ = false);
            const int n = kBase[symbol - 257] + bits(kExtra[symbol - 257]);
            const int d = decode(distances);
            if (d > 29) return void(ok_ = false);
            const std::size_t back = std::size_t(kFrom[d] + bits(kMore[d]));
            if (back > out_.size() || out_.size() + std::size_t(n) > limit_) return void(ok_ = false);
            for (int i = 0; i < n; ++i) out_.push_back(out_[out_.size() - back]);
        }
    }
    void fixed() {
        int length[288];
        for (int i = 0; i < 288; ++i) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        Code lengths, distances;
        build(lengths, length, 288);
        std::fill(length, length + 30, 5);
        build(distances, length, 30);
        codes(lengths, distances);
    }
    void dynamic() {
        static constexpr int kOrder[]{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4;
        if (nl > 286 || nd > 30) return void(ok_ = false);
        int length[320]{};
        for (int i = 0; i < nc; ++i) length[kOrder[i]] = bits(3);
        Code first;
        build(first, length, 19);
        int i = 0;
        while (ok_ && i < nl + nd) {
            const int s = decode(first);
            if (s < 16) { length[i++] = s; continue; }
            int value = 0, times = 0;
            if (s == 16) {
                if (i == 0) return void(ok_ = false);
                value = length[i - 1], times = 3 + bits(2);
            } else {
                times = s == 17 ? 3 + bits(3) : 11 + bits(7);
            }
            if (i + times > nl + nd) return void(ok_ = false);
            while (times--) length[i++] = value;
        }
        if (!ok_) return;
        Code lengths, distances;
        build(lengths, length, nl);
        build(distances, length + nl, nd);
        codes(lengths, distances);
    }

    const std::uint8_t* in_;
    std::size_t size_, limit_, at_ = 0;
    std::uint32_t buffer_ = 0;
    int held_ = 0;
    bool ok_ = true;
    Bytes out_;
};

// a name from a zip is somebody else's: it may only name a file under `root`
bool safe(const std::string& name) {
    if (name.empty() || name.size() > 240 || name.front() == '/') return false;
    if (name.find_first_of(std::string("\\:\0", 3)) != std::string::npos) return false;
    std::stringstream parts(name);
    for (std::string part; std::getline(parts, part, '/');)
        if (part == ".." || part == ".") return false;
    return true;
}

bool unzip(const fs::path& zip, const fs::path& to) {
    std::error_code error;
    const auto size = fs::file_size(zip, error);
    if (error || size < 22 || size > kMaxPack) return false;
    std::ifstream in(zip, std::ios::binary);
    const Bytes z((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (z.size() != size) return false;
    auto u16 = [&](std::size_t at) { return std::size_t(z[at] | z[at + 1] << 8); };
    auto u32 = [&](std::size_t at) { return u16(at) | u16(at + 2) << 16; };
    std::size_t end = z.size() - 22;
    while (u32(end) != 0x06054b50) {
        if (end == 0 || z.size() - end > 66000) return false;
        --end;
    }
    const std::size_t count = u16(end + 10);
    std::size_t at = u32(end + 16), total = 0;
    if (count > kMaxEntries) return false;
    for (std::size_t i = 0; i < count; ++i) {
        if (at + 46 > z.size() || u32(at) != 0x02014b50) return false;
        const std::size_t method = u16(at + 10), packed = u32(at + 20), whole = u32(at + 24), nlen = u16(at + 28),
                          local = u32(at + 42);
        if (at + 46 + nlen > z.size()) return false;
        const std::string name(reinterpret_cast<const char*>(&z[at + 46]), nlen);
        at += 46 + nlen + u16(at + 30) + u16(at + 32);
        if (!name.empty() && name.back() == '/') continue;
        total += whole;
        if (!safe(name) || whole > kMaxFile || total > kMaxPack) return false;
        if (local + 30 > z.size() || u32(local) != 0x04034b50) return false;
        const std::size_t data = local + 30 + u16(local + 26) + u16(local + 28);
        if (data > z.size() || packed > z.size() - data) return false;
        Bytes out;
        if (method == 0) {
            out.assign(z.begin() + std::ptrdiff_t(data), z.begin() + std::ptrdiff_t(data + packed));
        } else if (method == 8) {
            auto made = Inflate(z.data() + data, packed, whole).run();
            if (!made) return false;
            out = std::move(*made);
        } else {
            return false;
        }
        if (out.size() != whole) return false;
        const fs::path file = to / fs::path(std::u8string(name.begin(), name.end()));
        fs::create_directories(file.parent_path(), error);
        std::ofstream w(file, std::ios::binary | std::ios::trunc);
        w.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
        if (!w) return false;
    }
    return true;
}

// people zip the folder rather than what is in it: step into a lone folder
fs::path inner(fs::path root) {
    std::error_code error;
    for (int depth = 0; depth < 2; ++depth) {
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(root, error))
            if (e.path().filename() != ".stamp" && e.path().filename() != "__MACOSX") found.push_back(e.path());
        if (found.size() != 1 || !fs::is_directory(found[0], error)) break;
        const fs::path name = found[0].filename();
        if (name == "Assets" || name == "Sounds" || name == "Resources" || name == ".chicago_export") break;
        root = found[0];
    }
    return root;
}

std::map<std::string, std::string> files;  // path under the content folder -> a pack's file
fs::path base;

}  // namespace

std::vector<fs::path> open(const fs::path& folder, std::vector<std::string>* problems) {
    std::vector<fs::path> found, out;
    std::error_code error;
    for (const auto& e : fs::directory_iterator(folder, error))
        if (e.path().filename().string().front() != '.') found.push_back(e.path());
    std::sort(found.begin(), found.end());
    for (const fs::path& p : found) {
        if (fs::is_directory(p, error)) {
            out.push_back(inner(p));
            continue;
        }
        if (p.extension() != ".zip") continue;
        const fs::path to = folder / ".unpacked" / p.stem();
        const std::string stamp = std::to_string(fs::file_size(p, error)) + " " +
                                  std::to_string(static_cast<long long>(fs::last_write_time(p, error).time_since_epoch().count()));
        std::string had;
        std::getline(std::ifstream(to / ".stamp"), had);
        if (had != stamp) {
            fs::remove_all(to, error);
            fs::create_directories(to, error);
            if (!unzip(p, to)) {
                fs::remove_all(to, error);
                if (problems) problems->push_back(p.filename().string() + " is not a .zip that can be read");
                continue;
            }
            std::ofstream(to / ".stamp") << stamp;
        }
        out.push_back(inner(to));
    }
    return out;
}

void overlay(const fs::path& content, const std::vector<fs::path>& packs) {
    files.clear();
    base = content.lexically_normal();
    std::error_code error;
    // the maps' textures are numbered
    std::multimap<std::string, std::string> numbered;
    std::ifstream names(content / ".chicago_export" / "names.txt");
    for (std::string line; std::getline(names, line);)
        if (const auto tab = line.find('\t'); tab != std::string::npos)
            numbered.emplace(line.substr(tab + 1), line.substr(0, tab));
    for (const fs::path& pack : packs)
        for (fs::recursive_directory_iterator it(pack, error), end; it != end; it.increment(error)) {
            if (!it->is_regular_file(error)) continue;
            const std::string rel = it->path().lexically_relative(pack).generic_string(), from = it->path().string();
            files[rel] = from;
            for (auto [a, b] = numbered.equal_range(rel); a != b; ++a) files[a->second] = from;
        }
}

std::string resolve(const std::string& path) {
    if (files.empty()) return path;
    const auto found = files.find(fs::path(path).lexically_normal().lexically_relative(base).generic_string());
    return found == files.end() ? path : found->second;
}

}  // namespace chicago::packs
