// the bait and lure menu
#include "hud/game_ui_internal.hpp"

namespace chicago {

// --- tacklebox ----------------------------------------------------------

namespace {

struct Tackled { const char *id, *icon, *name, *description; };
constexpr Tackled kBaitList[]{
    {"", "1", "No Bait", "No chance of catching anything with this!"},
    {"worms", "2", "Worms", "Low Quality Cheap Bait\nCatches Low Tier fish only"},
    {"cricket", "3", "Crickets", "Standard Quality Cheap Bait\nCatches all Tiers of fish\nLow chance of finding SHINING fish"},
    {"leech", "4", "Leeches", "Above Standard Quality Bait\nCatches all Tiers of fish\nLow chance of finding GLISTENING fish"},
    {"minnow", "5", "Minnows", "High Quality Bait\nCatches all Tiers of fish\nLow chance of finding OPULENT fish"},
    {"squid", "6", "Squid", "Very High Quality Bait\nCatches all Tiers of fish\nLow chance of finding RADIANT fish"},
    {"nautilus", "7", "Nautiluses", "Pristine Quality Bait\nCatches all Tiers of fish\nLow chance of finding ALPHA fish"},
    {"gildedworm", "25", "Gilded Worm", "Pristine Quality Bait\nCatches all Tiers of fish\nBest chance of finding ALPHA fish"},
};
constexpr Tackled kLureList[]{
    {"", "9", "Bare Hook", "Simple fishhook with no special qualities"},
    {"fly_hook", "10", "Fly Hook", "Catches have a higher chance of being smaller fish"},
    {"lucky_hook", "11", "Lucky Hook", "Gain a small amount of cash on every catch"},
    {"patient_lure", "12", "Patient Lure", "Catches wait for your input before beginning to reel in"},
    {"quick_jig", "13", "Quick Jig", "Reel Quicker and gain Rod Power"},
    {"salty_lure", "19", "Salty Lure", "Always catch Saltwater fish, no matter the body of water."},
    {"fresh_lure", "21", "Fresh Lure", "Always catch Freshwater fish, no matter the body of water."},
    {"efficient_lure", "14", "Efficient Lure", "Chance to not consume bait on catch"},
    {"magnet_lure", "15", "Magnet Lure", "Higher chance of catching treasure (and garbage...)"},
    {"large_lure", "16", "Large Lure", "Higher chance of catching bigger fish\n... chance to consume extra bait on catch"},
    {"attractive_angler", "17", "Attractive Angler", "Higher catch chance"},
    {"sparkling_lure", "18", "Sparkling Lure", "Higher chance of catching greater tiers of fish\n... chance to consume extra bait on catch"},
    {"double_hook", "20", "Double Hook", "Low Chance of doubling fish on catch\n... chance to consume extra bait on catch"},
    {"challenge_lure", "23", "Challenge Lure", "Popups appear during the fishing minigame, clicking them gives cash- but missing them hurts you!"},
    {"rain_lure", "24", "Shower Lure", "On catch, small chance to summon a tiny rainstorm above you."},
    {"gold_hook", "22", "Golden Hook", "Higher chance of catching extremely rare fish\n... always consumes 3x bait."},
};

Rect bait_box(float width, float height) {
    return {12 + 0.2f * (width - 24), 12 + 0.3f * (height - 24), 0.6f * (width - 24), 0.4f * (height - 24)};
}

struct BaitPanels { Rect all, lists, info, bait, lure, close; };
BaitPanels bait_panels(float width, float height) {
    const Rect all = bait_box(width, height);
    BaitPanels p{all, {}, {}, {}, {}, {all.x + all.w - 48, all.y + 8, 32, 36}};
    p.lists = {all.x + 0.007f * all.w, all.y + 0.12f * all.h, 0.693f * all.w, 0.861f * all.h};
    p.info = {all.x + 0.71f * all.w, p.lists.y, 0.281f * all.w, p.lists.h};
    const float half = (p.lists.w - 24) / 2, top = p.lists.y + 0.1f * p.lists.h + 8,
                tall = p.lists.y + p.lists.h - 8 - top;
    p.bait = {p.lists.x + 8, top, half, tall};
    p.lure = {p.lists.x + 16 + half, top, half, tall};
    return p;
}

constexpr float kRow = 42;

Rect bar_of(const Rect& panel) { return {panel.x + panel.w - 22, panel.y + 16, 10, panel.h - 32}; }

}  // namespace

BaitMenu::BaitMenu(Renderer& renderer, const std::string& game_dir) : renderer_(renderer), game_(game_dir) {
    art_.preload(renderer_, game_, "open", BagArt::kOpenFrames);
}

TextureId BaitMenu::texture(const std::string& path) {
    auto found = textures_.find(path);
    if (found == textures_.end()) found = textures_.emplace(path, renderer_.load_png(game_ + path)).first;
    return found->second;
}

void BaitMenu::set_scale(float scale) {
    if (scale == scale_) return;
    scale_ = scale;
    font_ = std::make_unique<Font>(renderer_, game_ + "Assets/Themes/accid___.ttf", 28, 2, scale);
}

std::pair<float, float> BaitMenu::bait_center(int row, float width, float height) {
    const BaitPanels p = bait_panels(width, height);
    return {p.bait.x + p.bait.w / 2 - 16, p.bait.y + 16 + float(row) * 42 + 19};
}

std::vector<BaitMenu::Entry> BaitMenu::entries(const Variant& player, float width, float height) const {
    const BaitPanels p = bait_panels(width, height);
    auto text = [&](const char* key) {
        const Variant* v = player.find(key);
        return v && v->type() == Variant::kString ? v->as_string() : std::string();
    };
    const std::string bait = text("bait_selected"), lure = text("lure_selected");
    const Variant* unlocked = player.find("bait_unlocked");
    const Variant* lures = player.find("lure_unlocked");
    const Variant* stock = player.find("bait_inv");
    std::vector<Entry> out;
    // a list scrolled further than it now goes is drawn from its last page
    auto top = [&](bool is_lure) {
        const auto [all, fit] = rows(is_lure, width, height, player);
        const Rect& panel = is_lure ? p.lure : p.bait;
        return panel.y + 16 - float(std::clamp(first_[is_lure], 0, std::max(all - fit, 0))) * kRow;
    };
    float y = top(false);
    auto add = [&](const Tackled& t, bool is_lure, const Variant* have) {
        if (*t.id && !(have && have->contains(t.id))) return;
        Entry e{t.id, t.name, std::string("Assets/Textures/UI/bait_icons") + t.icon + ".png", t.name, t.description,
                is_lure, (is_lure ? lure : bait) == t.id, false, {}};
        e.disabled = e.selected;
        if (!is_lure && *t.id) {
            const Variant* left = stock ? stock->find(t.id) : nullptr;
            const std::int64_t n = left ? left->as_int() : 0;
            e.label += " x" + std::to_string(n);
            if (n <= 0) e.disabled = true;
        }
        if (e.selected) e.label += " (selected)";
        const Rect& panel = is_lure ? p.lure : p.bait;
        e.rect = {panel.x + 10, y, panel.w - 52, 38};
        y += kRow;
        out.push_back(std::move(e));
    };
    for (const Tackled& t : kBaitList) add(t, false, unlocked);
    y = top(true);
    for (const Tackled& t : kLureList) add(t, true, lures);
    return out;
}

std::pair<int, int> BaitMenu::rows(bool lure, float width, float height, const Variant& player) const {
    const BaitPanels p = bait_panels(width, height);
    const Variant* have = player.find(lure ? "lure_unlocked" : "bait_unlocked");
    int all = 0;
    auto count = [&](const Tackled& t) { all += !*t.id || (have && have->contains(t.id)); };
    if (lure) for (const Tackled& t : kLureList) count(t);
    else for (const Tackled& t : kBaitList) count(t);
    const float tall = (lure ? p.lure : p.bait).h;
    return {all, std::max(1, int((tall - 16 + (kRow - 38)) / kRow))};
}

void BaitMenu::scroll(float x, float y, int by, float width, float height, const Variant& player) {
    const BaitPanels p = bait_panels(width, height);
    for (const bool lure : {false, true}) {
        if (!(lure ? p.lure : p.bait).contains(x, y)) continue;
        const auto [all, fit] = rows(lure, width, height, player);
        first_[lure] = std::clamp(first_[lure] + by, 0, std::max(all - fit, 0));
    }
}

bool BaitMenu::click(float x, float y, float width, float height, Variant& player) {
    const BaitPanels p = bait_panels(width, height);
    if ((thumbs_ ? p.close.grown(24, 24) : p.close).contains(x, y)) {
        close();
        return false;
    }
    // a click on a scroll bar goes to that part of the list
    for (const bool lure : {false, true}) {
        const Rect bar = bar_of(lure ? p.lure : p.bait);
        const auto [all, fit] = rows(lure, width, height, player);
        if (all > fit && bar.grown(6, 0).contains(x, y))
            first_[lure] = std::clamp(int((y - bar.y) / bar.h * float(all - fit + 1)), 0, all - fit);
    }
    for (const Entry& e : entries(player, width, height)) {
        const Rect& panel = e.lure ? p.lure : p.bait;
        if (e.rect.y >= panel.y && e.rect.y + e.rect.h <= panel.y + panel.h && e.rect.contains(x, y) && !e.disabled) {
            player.set(e.lure ? "lure_selected" : "bait_selected", Variant(e.id));
            return true;
        }
    }
    return false;
}

void BaitMenu::draw(std::vector<Quad>& out, const Variant& player, float mouse_x, float mouse_y, float width,
                    float height) {
    art_.draw(out, renderer_, game_, width * scale_, height * scale_);
    if (!open_ && fade_ <= 0.05f) return;
    const std::size_t first = out.size();
    const BaitPanels p = bait_panels(width, height);
    auto box = [&](Rect r, Color c, float radius) { out.push_back(box_quad(r, scale_, c, radius)); };
    auto write = [&](const std::string& s, float x, float y, Color c) {
        font_->draw(out, s, std::round(x * scale_), std::round(y * scale_), c);
    };
    auto centred = [&](const std::string& s, float x, float y, Color c) { write(s, x - font_->width(s) / 2, y, c); };
    box(p.all, kCream, 32);
    centred("SELECT FISHING BAIT", p.all.x + p.all.w / 2, p.all.y + 10, kGreen);
    box(p.lists, kPanel, 32);
    box(p.bait, kCream, 32);
    box(p.lure, kCream, 32);
    centred("Baits", p.bait.x + p.bait.w / 2, p.lists.y + 14, kGreen);
    centred("Lures", p.lure.x + p.lure.w / 2, p.lists.y + 14, kGreen);
    const std::vector<Entry> list = entries(player, width, height);
    for (const Entry& e : list) {
        const Rect& panel = e.lure ? p.lure : p.bait;
        if (e.rect.y < panel.y || e.rect.y + e.rect.h > panel.y + panel.h) continue;
        const bool over = e.rect.contains(mouse_x, mouse_y);
        if (over) hover_ = e.title + "\n" + e.description;
        const Color fill = e.disabled ? kBrown : over ? rgb(0.611765f, 0.568627f, 0.290196f) : kGreen;
        box(e.rect.grown(2, 0), fill, 12);
        out.push_back(box_quad(texture(e.icon), {e.rect.x + 4, e.rect.y + 2, 34, 34}, scale_));
        write(e.label, e.rect.x + 44, e.rect.y + (e.rect.h - font_->height()) / 2, e.disabled ? kPanel : kCream);
    }
    for (const bool lure : {false, true}) {
        const auto [all, fit] = rows(lure, width, height, player);
        if (all <= fit) continue;
        const Rect bar = bar_of(lure ? p.lure : p.bait);
        const float thumb = bar.h * float(fit) / float(all);
        const float at = (bar.h - thumb) * float(std::clamp(first_[lure], 0, all - fit)) / float(all - fit);
        box(bar, kPanel, 5);
        box({bar.x, bar.y + at, bar.w, thumb}, kGreen, 5);
    }
    box(p.info, kPanel, 32);
    float y = p.info.y + 16;
    const std::string info = hover_.empty() ? "Hover to see info..." : hover_;
    bool title = !hover_.empty();
    std::size_t from = 0;
    while (from <= info.size()) {
        const std::size_t end = std::min(info.find('\n', from), info.size());
        for (const std::string& line : wrap(*font_, info.substr(from, end - from), p.info.w - 32)) {
            write(line, p.info.x + 16, y, title ? kBrown : kCream);
            y += font_->height() + 1;
        }
        title = false;
        from = end + 1;
    }
    if (thumbs_) {
        close_button(out, p.close.grown(18, 18), scale_, false);
    } else {
        box(p.close.grown(2, 0), kGreen, 12);
        centred("X", p.close.x + 16, p.close.y + (p.close.h - font_->height()) / 2, kCream);
    }
    const float alpha = std::clamp(fade_ * 1.3f, 0.0f, 1.0f);
    for (std::size_t i = first; i < out.size(); ++i) out[i].tint.a *= alpha;
}

}  // namespace chicago
