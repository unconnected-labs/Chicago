// the binary form of the Godot 3 values that File.store_var writes
#pragma once
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chicago {

class Variant {
public:
    // numbered as in Godot's Variant::Type
    enum Type { kNil = 0, kBool = 1, kInt = 2, kReal = 3, kString = 4, kVector2 = 5, kVector3 = 7,
                kColor = 14, kDictionary = 18, kArray = 19 };
    using Pairs = std::vector<std::pair<Variant, Variant>>;

    Variant() = default;
    Variant(bool v) : type_(kBool), int_(v) {}
    Variant(int v) : type_(kInt), int_(v) {}
    Variant(std::int64_t v) : type_(kInt), int_(v) {}
    Variant(double v) : type_(kReal), real_(v) {}
    Variant(const char* v) : type_(kString), string_(v) {}
    Variant(std::string v) : type_(kString), string_(std::move(v)) {}
    static Variant vector2(float x, float y);
    static Variant vector3(float x, float y, float z);
    static Variant array(std::initializer_list<Variant> items = {});
    static Variant dictionary(std::initializer_list<std::pair<Variant, Variant>> pairs = {});

    Type type() const { return type_; }
    bool is_dictionary() const { return type_ == kDictionary; }
    bool is_array() const { return type_ == kArray; }
    // numbers convert between int, real and bool
    std::int64_t as_int(std::int64_t fallback = 0) const;
    double as_real(double fallback = 0) const;
    std::string as_string(const std::string& fallback = {}) const;
    float x() const { return floats_[0]; }
    float y() const { return floats_[1]; }
    float z() const { return floats_[2]; }

    // Arrays
    std::vector<Variant>& items() { return items_; }
    const std::vector<Variant>& items() const { return items_; }
    bool contains(std::string_view text) const;
    // dictionaries keep insertion order
    Pairs& pairs() { return pairs_; }
    const Pairs& pairs() const { return pairs_; }
    const Variant* find(std::string_view key) const;
    Variant* find(std::string_view key);
    void set(const std::string& key, Variant value);  // in place if the key exists
    void erase(std::string_view key);

    bool operator==(const Variant&) const = default;

    std::vector<std::uint8_t> encode() const;
    // nullopt for damaged data or a type this does not handle
    static std::optional<Variant> decode(const std::vector<std::uint8_t>& bytes);
    // the same for bytes off the network: no deeper than `depth`
    static std::optional<Variant> decode(const std::vector<std::uint8_t>& bytes, int depth, std::size_t values);

private:
    void write(std::vector<std::uint8_t>& out) const;
    static bool read(const std::vector<std::uint8_t>& in, std::size_t& at, Variant& out, int depth,
                     std::size_t& left);

    Type type_ = kNil;
    std::int64_t int_ = 0;
    double real_ = 0;
    std::string string_;
    float floats_[4]{};
    std::vector<Variant> items_;
    Pairs pairs_;
    bool shared_ = false;  // a flag Godot stores with containers
};

// File.get_var and File.store_var: a lenght, then the value
std::optional<Variant> read_var_file(const std::filesystem::path& path);
bool write_var_file(const std::filesystem::path& path, const Variant& value);

}  // namespace chicago
