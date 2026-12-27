#include "core/variant.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

namespace chicago {
namespace {

constexpr std::uint32_t kWide = 1u << 16;     // 64-bit int or real
constexpr std::uint32_t kShared = 1u << 31;   // on a container's count

template <class T>
void put(std::vector<std::uint8_t>& out, T value) {
    std::uint8_t bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

template <class T>
bool take(const std::vector<std::uint8_t>& in, std::size_t& at, T& value) {
    if (in.size() - at < sizeof(T)) return false;
    std::memcpy(&value, in.data() + at, sizeof(T));
    at += sizeof(T);
    return true;
}

int float_count(Variant::Type type) {
    return type == Variant::kVector2 ? 2 : type == Variant::kVector3 ? 3 : type == Variant::kColor ? 4 : 0;
}

}  // namespace

Variant Variant::vector2(float x, float y) {
    Variant v;
    v.type_ = kVector2;
    v.floats_[0] = x;
    v.floats_[1] = y;
    return v;
}

Variant Variant::vector3(float x, float y, float z) {
    Variant v;
    v.type_ = kVector3;
    v.floats_[0] = x;
    v.floats_[1] = y;
    v.floats_[2] = z;
    return v;
}

Variant Variant::array(std::initializer_list<Variant> items) {
    Variant v;
    v.type_ = kArray;
    v.items_ = items;
    return v;
}

Variant Variant::dictionary(std::initializer_list<std::pair<Variant, Variant>> pairs) {
    Variant v;
    v.type_ = kDictionary;
    v.pairs_.assign(pairs.begin(), pairs.end());
    return v;
}

std::int64_t Variant::as_int(std::int64_t fallback) const {
    if (type_ == kInt || type_ == kBool) return int_;
    if (type_ == kReal && real_ > -9e18 && real_ < 9e18) return std::int64_t(real_);
    return fallback;
}

double Variant::as_real(double fallback) const {
    if (type_ == kReal) return real_;
    return type_ == kInt || type_ == kBool ? double(int_) : fallback;
}

std::string Variant::as_string(const std::string& fallback) const { return type_ == kString ? string_ : fallback; }

bool Variant::contains(std::string_view text) const {
    return std::any_of(items_.begin(), items_.end(),
                       [&](const Variant& v) { return v.type_ == kString && v.string_ == text; });
}

const Variant* Variant::find(std::string_view key) const {
    for (const auto& [k, v] : pairs_)
        if (k.type_ == kString && k.string_ == key) return &v;
    return nullptr;
}

Variant* Variant::find(std::string_view key) {
    return const_cast<Variant*>(static_cast<const Variant*>(this)->find(key));
}

void Variant::set(const std::string& key, Variant value) {
    type_ = kDictionary;
    if (Variant* found = find(key)) *found = std::move(value);
    else pairs_.emplace_back(Variant(key), std::move(value));
}

void Variant::erase(std::string_view key) {
    std::erase_if(pairs_, [&](const auto& p) { return p.first.type_ == kString && p.first.string_ == key; });
}

void Variant::write(std::vector<std::uint8_t>& out) const {
    switch (type_) {
        case kNil: put(out, std::uint32_t(kNil)); break;
        case kBool:
            put(out, std::uint32_t(kBool));
            put(out, std::uint32_t(int_ != 0));
            break;
        case kInt: {
            const bool wide = int_ > INT32_MAX || int_ < INT32_MIN;
            put(out, std::uint32_t(kInt) | (wide ? kWide : 0));
            if (wide) put(out, int_);
            else put(out, std::int32_t(int_));
            break;
        }
        case kReal: {
            const bool wide = double(float(real_)) != real_;
            put(out, std::uint32_t(kReal) | (wide ? kWide : 0));
            if (wide) put(out, real_);
            else put(out, float(real_));
            break;
        }
        case kString:
            put(out, std::uint32_t(kString));
            put(out, std::uint32_t(string_.size()));
            out.insert(out.end(), string_.begin(), string_.end());
            out.resize(out.size() + (4 - string_.size() % 4) % 4, 0);
            break;
        case kDictionary:
            put(out, std::uint32_t(kDictionary));
            put(out, std::uint32_t(pairs_.size()) | (shared_ ? kShared : 0));
            for (const auto& [k, v] : pairs_) {
                k.write(out);
                v.write(out);
            }
            break;
        case kArray:
            put(out, std::uint32_t(kArray));
            put(out, std::uint32_t(items_.size()) | (shared_ ? kShared : 0));
            for (const Variant& v : items_) v.write(out);
            break;
        default:
            put(out, std::uint32_t(type_));
            for (int i = 0; i < float_count(type_); ++i) put(out, floats_[i]);
    }
}

bool Variant::read(const std::vector<std::uint8_t>& in, std::size_t& at, Variant& out, int depth,
                   std::size_t& left) {
    std::uint32_t header = 0;
    if (depth < 0 || left == 0 || !take(in, at, header)) return false;
    --left;
    const bool wide = header & kWide;
    out = Variant();
    out.type_ = Type(header & 0xff);
    switch (out.type_) {
        case kNil: return true;
        case kBool: {
            std::uint32_t v = 0;
            if (!take(in, at, v)) return false;
            out.int_ = v != 0;
            return true;
        }
        case kInt: {
            if (wide) return take(in, at, out.int_);
            std::int32_t v = 0;
            if (!take(in, at, v)) return false;
            out.int_ = v;
            return true;
        }
        case kReal: {
            if (wide) return take(in, at, out.real_);
            float v = 0;
            if (!take(in, at, v)) return false;
            out.real_ = v;
            return true;
        }
        case kString: {
            std::uint32_t n = 0;
            if (!take(in, at, n)) return false;
            const std::size_t padded = std::size_t(n) + (4 - n % 4) % 4;
            if (in.size() - at < padded) return false;
            out.string_.assign(reinterpret_cast<const char*>(in.data()) + at, n);
            at += padded;
            return true;
        }
        case kDictionary:
        case kArray: {
            std::uint32_t n = 0;
            if (!take(in, at, n)) return false;
            out.shared_ = n & kShared;
            n &= ~kShared;
            if (n > (in.size() - at) / 4) return false;  // every value takes 4 bytes or more
            for (std::uint32_t i = 0; i < n; ++i) {
                Variant first;
                if (!read(in, at, first, depth - 1, left)) return false;
                if (out.type_ == kArray) {
                    out.items_.push_back(std::move(first));
                    continue;
                }
                Variant second;
                if (!read(in, at, second, depth - 1, left)) return false;
                out.pairs_.emplace_back(std::move(first), std::move(second));
            }
            return true;
        }
        case kVector2:
        case kVector3:
        case kColor:
            for (int i = 0; i < float_count(out.type_); ++i)
                if (!take(in, at, out.floats_[i])) return false;
            return true;
        default: return false;
    }
}

std::vector<std::uint8_t> Variant::encode() const {
    std::vector<std::uint8_t> out;
    write(out);
    return out;
}

std::optional<Variant> Variant::decode(const std::vector<std::uint8_t>& bytes) {
    return decode(bytes, 64, bytes.size());
}

std::optional<Variant> Variant::decode(const std::vector<std::uint8_t>& bytes, int depth, std::size_t values) {
    Variant out;
    std::size_t at = 0;
    if (!read(bytes, at, out, depth, values) || at != bytes.size()) return std::nullopt;
    return out;
}

std::optional<Variant> read_var_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::uint32_t length = 0;
    if (!in.read(reinterpret_cast<char*>(&length), 4) || length > (64u << 20)) return std::nullopt;
    std::vector<std::uint8_t> bytes(length);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), length)) return std::nullopt;
    return Variant::decode(bytes);
}

bool write_var_file(const std::filesystem::path& path, const Variant& value) {
    const std::vector<std::uint8_t> bytes = value.encode();
    const std::uint32_t length = std::uint32_t(bytes.size());
    // nothing new, nothing written: reading costs a drive no wear, writing does
    if (std::ifstream old(path, std::ios::binary); old) {
        std::uint32_t was = 0;
        std::vector<std::uint8_t> held(bytes.size());
        if (old.read(reinterpret_cast<char*>(&was), 4) && was == length &&
            old.read(reinterpret_cast<char*>(held.data()), length) && held == bytes &&
            old.peek() == std::ifstream::traits_type::eof())
            return true;
    }
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(&length), 4);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        if (!out.flush()) return false;
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    return !error;
}

}  // namespace chicago
