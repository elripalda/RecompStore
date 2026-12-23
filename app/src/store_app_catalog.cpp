/* RecompStore 4.0 - the Catalog: everything in the store, a part at a time (the chips), sorted and
 * filtered; and the sheets at the right of the screen (Sort & Filter, Search, a game's Options,
 * Request a Game).
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "porpoise_sound.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
constexpr const char *kRequestUrl = "https://recompstore.com/contact?about=request";
const char *const kCats[4] = {"games", "emulators", "apps", "tools"};

/* Search's keys: A to Z and 0 to 9, six a row, then Space, Delete, Clear and Done, two a row. */
constexpr int kKeysPer = 6, kLetters = 36, kKeys = 40;
std::string lower(std::string s)
{
    for (char &c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
char key_char(int i) { return i < 26 ? char('A' + i) : char('0' + i - 26); }
} // namespace

/* ---- A grid of tiles: the games as covers, then everything else as icons ------------------ */

/* Where tile i is (from the grid's own top): the first `games` are covers, the rest icons under
 * them, below a heading when there are both. */
Store::GridAt Store::grid_at(int i, int games) const
{
    GridAt g;
    const int per = cols();
    const float row = cover_h() + 95, small = col_w() + 103; /* a row of covers, of icons, with the words under it */
    const float gap = games > 0 ? float((games + per - 1) / per) * row + 26 + 49.7f : 0;
    const bool cover = i < games;
    const int k = cover ? i : i - games;
    g.x = kX + float(k % per) * col_step();
    g.y = cover ? float(k / per) * row : gap + float(k / per) * small;
    g.w = col_w();
    g.h = cover ? cover_h() : col_w();
    return g;
}

float Store::grid_height(int games, int n) const
{
    if (n <= 0) return 0;
    const GridAt g = grid_at(n - 1, games);
    return g.y + g.h + kUnderTile;
}

/* Moves around it. -1: up, off its first row; 1: down, off its last. */
int Store::grid_move(int &at, int games, int n, int moves, bool u, bool d)
{
    if (n <= 0) return u ? -1 : d ? 1 : 0;
    at = std::clamp(at, 0, n - 1);
    if (moves)
    {
        const int to = std::clamp(at + moves, 0, n - 1);
        if (to != at) { at = to; play(int(Sfx::Move)); }
    }
    if (u || d)
    {
        const GridAt here = grid_at(at, games);
        int best = -1;
        float best_y = 1e9f, best_x = 1e9f;
        for (int i = 0; i < n; ++i)
        {
            const GridAt g = grid_at(i, games);
            const float dy = d ? g.y - here.y : here.y - g.y, dx = std::fabs(g.x - here.x);
            if (dy < 1) continue;
            if (dy < best_y - 1 || (dy < best_y + 1 && dx < best_x)) { best = i; best_y = dy; best_x = dx; }
        }
        if (best < 0) return u ? -1 : 1;
        at = best;
        play(int(Sfx::Move));
    }
    return 0;
}

void Store::draw_grid(Gfx &gfx, const std::vector<const App *> &list, int games, float top, int sel, const std::string &key, const std::string &second)
{
    const int n = int(list.size());
    if (!second.empty() && games > 0 && n > games)
        head(gfx, 27, kX, top + grid_at(games, games).y - 49.7f + 14.9f, C(kFrost), second);
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i)
        {
            const bool here = i == sel;
            if (here != (pass == 1)) continue;
            const GridAt g = grid_at(i, games);
            const float y = top + g.y;
            if (y > foot_y() + 20 || y + g.h + kUnderTile < kTopEnd - 40) continue;
            const float k = focus_k(key + std::to_string(i), here);
            if (!list[std::size_t(i)]) { draw_request(gfx, g.x, y, g.w, g.h, k); continue; }
            const App &a = *list[std::size_t(i)];
            draw_card(gfx, a, g.x, y, g.w, g.h, k, badge_of(a));
            draw_card_text(gfx, a, g.x, y + g.h, g.w, k);
        }
}

/* ---- What's in it ------------------------------------------------------------------------- */

std::vector<Store::CatChip> Store::cat_chip_list() const
{
    std::vector<CatChip> out;
    const std::string q = search_.empty() ? std::string(tr("Search")) : "\xE2\x80\x9C" + search_ + "\xE2\x80\x9D";
    out.push_back({ChipSearch, q, Ico::Search, false});
    out.push_back({ChipFilter, tr("Sort & Filter"), Ico::SortFilter, false});
    static const char *const names[4] = {N_("Games"), N_("Emulators"), N_("Apps"), N_("Tools")};
    bool any[4] = {}, betas = false, sources = false;
    for (const App &a : catalog_.apps)
    {
        if (a.beta || !a.beta_opt.version.empty()) betas = true;
        if (a.custom) sources = true;
        else if (!a.beta) any[category_index(a.category)] = true;
    }
    for (int i = 0; i < 4; ++i)
        if (any[i]) out.push_back({PartGames + i, tr(names[i]), Ico::None, cat_part_ == PartGames + i});
    out.push_back({PartSoon, tr("Coming Soon"), Ico::None, cat_part_ == PartSoon});
    if (betas) out.push_back({PartBetas, tr("Betas"), Ico::None, cat_part_ == PartBetas});
    if (sources) out.push_back({PartSources, tr("Your Sources"), Ico::None, cat_part_ == PartSources});
    return out;
}

std::vector<const App *> Store::cat_list() const
{
    std::vector<const App *> v;
    if (cat_part_ == PartSoon)
    {
        for (const App &a : catalog_.soon)
            if (search_match(a)) v.push_back(&a);
        /* The games, then Request a Game (a null), then the emulators, apps and tools. */
        const auto rest = std::stable_partition(v.begin(), v.end(), [](const App *a) { return tall(*a); });
        if (search_.empty()) v.insert(rest, nullptr);
        return v;
    }
    for (const App &a : catalog_.apps)
    {
        const bool in = cat_part_ == PartBetas     ? a.beta || !a.beta_opt.version.empty()
                        : cat_part_ == PartSources ? a.custom
                        : cat_part_ == PartAll     ? !a.beta
                                                   : !a.beta && a.category == kCats[std::clamp(cat_part_ - PartGames, 0, 3)];
        if (!in || !search_match(a)) continue;
        if (!cat_console_.empty() && a.console != cat_console_) continue;
        if (cat_new_ && !inst_v(a.id).empty()) continue;
        v.push_back(&a);
    }
    static const char *const modes[4] = {"installs", "new", "updated", "az"};
    sort_by(modes[std::clamp(prefs_.all_sort, 0, 3)], v);
    if (!search_.empty())
    {
        /* Searched for: names that start with it first. */
        const std::string q = lower(search_);
        std::stable_partition(v.begin(), v.end(), [&](const App *a) { return lower(a->name).rfind(q, 0) == 0; });
    }
    if (cat_part_ >= PartBetas) /* mixed: the covers first, then the icons */
        std::stable_partition(v.begin(), v.end(), [](const App *a) { return tall(*a); });
    return v;
}

/* Coming Soon says which of its two parts is which; elsewhere the chips do. */
float Store::cat_grid_top() const
{
    return kGridTop + (cat_part_ == PartSoon && cat_games_ > 0 && int(cat_cache_.size()) > cat_games_ ? 52.f : 0.f);
}

const std::vector<const App *> &Store::cat_apps()
{
    const std::string key = std::to_string(revision_) + "/" + std::to_string(cat_part_) + "/" + search_ + "/" + cat_console_ + "/" +
                            std::to_string(prefs_.all_sort) + (cat_new_ ? "/new/" + std::to_string(int(time_ * 2)) : "");
    if (key != cat_cache_key_)
    {
        cat_cache_key_ = key;
        cat_cache_ = cat_list();
        cat_games_ = 0;
        for (const App *a : cat_cache_) cat_games_ += !a || tall(*a);
        cat_at_ = std::clamp(cat_at_, 0, std::max(0, int(cat_cache_.size()) - 1));
    }
    return cat_cache_;
}

void Store::show_part(int part)
{
    search_.clear();
    cat_console_.clear();
    cat_new_ = false;
    cat_part_ = part;
    cat_at_ = 0;
    cat_chips_ = false;
    cat_y_ = cat_to_ = 0;
    go_tab(AllApps, 1);
}

std::vector<std::string> Store::consoles_here() const
{
    /* The consoles the games come from, the ones with the most first. */
    std::map<std::string, int> n;
    for (const App &a : catalog_.apps)
        if (!a.beta && tall(a) && console_name(a.console)) ++n[a.console];
    std::vector<std::pair<int, std::string>> v;
    for (const auto &kv : n) v.push_back({-kv.second, kv.first});
    std::sort(v.begin(), v.end());
    std::vector<std::string> out;
    for (const auto &p : v) out.push_back(p.second);
    return out;
}

void Store::update_catalog(float dt, int moves, bool u, bool d)
{
    if (no_catalog()) { retry_catalog(); return; }
    const auto &list = cat_apps();
    const int n = int(list.size());
    const float grid_top = cat_grid_top();
    const auto chips = cat_chip_list();
    if (cat_chips_ || n == 0)
    {
        cat_chips_ = true;
        const int c = std::clamp(cat_chip40_ + moves, 0, int(chips.size()) - 1);
        if (c != cat_chip40_) { cat_chip40_ = c; play(int(Sfx::Move)); }
        if (d && n > 0)
        {
            cat_chips_ = false;
            play(int(Sfx::Move));
        }
        if (pressed(pad::BtnCross))
        {
            const int id = chips[std::size_t(cat_chip40_)].id;
            if (id == ChipSearch) open_side(SideFind);
            else if (id == ChipFilter) open_side(SideFilter);
            else
            {
                cat_part_ = cat_part_ == id && !search_.empty() ? int(PartAll) : id;
                if (cat_part_ != PartGames && cat_part_ != PartAll) cat_console_.clear();
                cat_at_ = 0;
                play(int(Sfx::Select));
            }
        }
    }
    else
    {
        if (grid_move(cat_at_, cat_games_, n, moves, u, d) == -1)
        {
            cat_chips_ = true;
            for (int i = 0; i < int(chips.size()); ++i)
                if (chips[std::size_t(i)].on) cat_chip40_ = i;
            play(int(Sfx::Move));
        }
        const App *a = cat_at_ < int(list.size()) ? list[std::size_t(cat_at_)] : nullptr;
        if (a) focus_id_ = a->id;
        if (a) tile_buttons(*a);
        else if (pressed(pad::BtnCross)) open_side(SideRequest);
        else if (pressed(pad::BtnTriangle) || pressed(pad::BtnSquare)) play(int(Sfx::Error));
    }
    if (pressed(pad::BtnCircle) && (!search_.empty() || !cat_console_.empty() || cat_new_))
    {
        /* Out of the search, and of the filters. */
        search_.clear();
        cat_console_.clear();
        cat_new_ = false;
        if (cat_part_ == PartAll) cat_part_ = PartGames;
        cat_at_ = 0;
        play(int(Sfx::Back));
    }
    /* The first row with the title over it; past that, the focused row in the middle. */
    const GridAt g = grid_at(cat_at_, cat_games_);
    const float most = std::max(0.f, grid_top + grid_height(cat_games_, n) + 34 - foot_y());
    cat_to_ = cat_chips_ || g.y < 1 ? 0.f : std::clamp(grid_top + g.y + (g.h + kUnderTile) / 2 - (kTopEnd + foot_y()) / 2, 0.f, most);
    ease_to(cat_y_, cat_to_, dt);
}

void Store::draw_catalog(Gfx &gfx)
{
    if (catalog_.apps.empty()) { draw_no_catalog(gfx); return; }
    const auto &list = cat_apps();
    const float W = gfx.design_w(), y = cat_y_;
    gfx.push_clip(0, kTopEnd - 8, W, foot_y() - kTopEnd + 8, kTopFade);
    const int n = int(std::count_if(list.begin(), list.end(), [](const App *a) { return a != nullptr; }));
    std::string sub;
    if (!search_.empty()) sub = plural(n, N_("1 result"), N_("{n} results"));
    else
        switch (cat_part_)
        {
        case PartGames: sub = plural(n, N_("1 game for PS5. You bring your own copy of each game."), N_("{n} games for PS5. You bring your own copy of each game.")); break;
        case PartEmulators: sub = plural(n, N_("1 emulator for PS5"), N_("{n} emulators for PS5")); break;
        case PartApps: sub = plural(n, N_("1 app for PS5"), N_("{n} apps for PS5")); break;
        case PartTools: sub = plural(n, N_("1 tool for PS5"), N_("{n} tools for PS5")); break;
        case PartSoon: sub = plural(n, N_("1 on the way"), N_("{n} on the way")); break;
        case PartBetas: sub = tr("Unlocked on this PS5 with a code"); break;
        case PartAll: sub = plural(n, N_("1 listing for PS5"), N_("{n} games, emulators, apps and tools for PS5")); break;
        default: sub = tr("From sources you added. RecompStore hasn't checked them."); break;
        }
    if (y < 260)
        draw_title(gfx, search_.empty() ? std::string(tr("Catalog")) : trf("Results for \xE2\x80\x9C{text}\xE2\x80\x9D", {{"text", search_}}), sub, -y);
    /* The chips, moved along when there are more than fit. */
    if (y < 240)
    {
        const auto chips = cat_chip_list();
        std::vector<float> ws;
        float all = 0, at = 0, aw = 0;
        for (std::size_t i = 0; i < chips.size(); ++i)
        {
            if (int(i) == cat_chip40_) at = all;
            const bool filtered = chips[i].id == ChipFilter && (!cat_console_.empty() || cat_new_);
            ws.push_back(chip40_w(gfx, chips[i].label, chips[i].icon) + (filtered ? 20 : 0));
            if (int(i) == cat_chip40_) aw = ws.back();
            all += ws.back() + 10;
        }
        const float to = std::clamp(cat_chips_ ? at + aw / 2 - page_w() / 2 : 0.f, 0.f, std::max(0.f, all - 10 - page_w()));
        ease_to(chips_x_, to, dt_, 18);
        float x = kX - chips_x_;
        for (std::size_t i = 0; i < chips.size(); ++i)
        {
            const float k = focus_k("chip" + std::to_string(i), cat_chips_ && int(i) == cat_chip40_ && side_ == SideNone);
            draw_chip40(gfx, x, 278 - y, chips[i].label, chips[i].icon, chips[i].on, k);
            if (chips[i].id == ChipSearch && !search_.empty()) gfx.panel(x, 278 - y, ws[i], 56, {0, 0, 0, 0}, 1.f, 8, C(kCyan), 1.5f);
            if (chips[i].id == ChipFilter && ws[i] > chip40_w(gfx, chips[i].label, chips[i].icon) + 1)
                gfx.panel(x + ws[i] - 32, 278 - y + 23, 10, 10, C(kCyan), 1.f, 5);
            x += ws[i] + 10;
        }
    }
    if (list.empty())
    {
        const float cy = 600;
        ico(gfx, Ico::Search, W / 2, cy - 70, 72, C(kDim));
        head(gfx, 30, W / 2, cy, C(kFrost), tr("Nothing Found"), Align::Center);
        body(gfx, 400, 21, W / 2, cy + 42, C(kMuted), cat_part_ == PartSoon ? tr("Nothing on the way right now.") : tr("Try another word, or fewer filters."), Align::Center);
    }
    else
    {
        const float top = cat_grid_top() - y;
        if (cat_grid_top() > kGridTop) head(gfx, 27, kX, top - 49.7f + 14.9f, C(kFrost), tr("Games"));
        draw_grid(gfx, list, cat_games_, top, cat_chips_ || page_open_ ? -1 : cat_at_, "c", tr("Emulators and Apps"));
    }
    gfx.pop_clip();
}

void Store::draw_request(Gfx &gfx, float x, float y, float w, float h, float k)
{
    /* Request a Game: a dashed outline, a plus. */
    const float z = 1 + 0.05f * k, cw = w * z, ch = h * z, cx = x - (cw - w) / 2, cy = y - (ch - h) / 2 - 8 * k;
    focus_shape(gfx, cx, cy, cw, ch, 12 * z, k);
    gfx.panel(cx, cy, cw, ch, k > 0.01f ? C(0x1B2740, 0.75f * k + 0.05f) : C(kFrost, 0.03f), 1.f, 12 * z);
    if (k < 0.99f)
    {
        const Color c = C(kFrost, 0.24f * (1 - k));
        const float dash = 11, gap = 8, r = 12;
        for (float t = r; t < cw - r; t += dash + gap)
        {
            const float l = std::min(dash, cw - r - t);
            gfx.panel(cx + t, cy, l, 2, c, 1.f, 0);
            gfx.panel(cx + t, cy + ch - 2, l, 2, c, 1.f, 0);
        }
        for (float t = r; t < ch - r; t += dash + gap)
        {
            const float l = std::min(dash, ch - r - t);
            gfx.panel(cx, cy + t, 2, l, c, 1.f, 0);
            gfx.panel(cx + cw - 2, cy + t, 2, l, c, 1.f, 0);
        }
    }
    const auto lines = wrap(gfx, body_font(700), 22 * kBodyK, w - 24, tr("Request a Game"), 2);
    ico(gfx, Ico::Plus, x + w / 2, y + h / 2 - 22 - 8 * k, 44, C(kFrost));
    for (std::size_t i = 0; i < lines.size(); ++i)
        body(gfx, 700, 22, x + w / 2, y + h / 2 + 30 - 8 * k + float(i) * 30, C(kFrost), lines[i], Align::Center);
}

/* ---- The sheets ---------------------------------------------------------------------------- */

void Store::open_side(int which)
{
    if (which == SideFind)
    {
        find_key_ = 0;
        find_part_ = cat_part_;
        if (search_.empty()) cat_part_ = PartAll;
    }
    side_ = side_was_ = which;
    side_sel_ = 0;
    side_scroll_ = 0;
    if (side_t_ < 0.01f) side_t_ = 0;
    play(int(Sfx::Open));
}

void Store::close_side()
{
    side_ = SideNone;
    play(int(Sfx::Back));
}

std::vector<Store::SideRow> Store::filter_rows() const
{
    static const char *const sorts[4] = {N_("Popular"), N_("Newest"), N_("Recently Updated"), N_("A to Z")};
    static const char *const parts[] = {N_("Games"), N_("Emulators"), N_("Apps"), N_("Tools"), N_("Coming Soon"), N_("Betas"), N_("Your Sources"), N_("Everything")};
    std::vector<SideRow> out;
    out.push_back({FilterSort, Ico::Sort, tr("Sort"), tr(sorts[std::clamp(prefs_.all_sort, 0, 3)])});
    const ConsoleName *c = console_name(cat_console_);
    if (!consoles_here().empty()) out.push_back({FilterConsole, Ico::Games, tr("Console"), c ? tr(c->name) : tr("Any")});
    out.push_back({FilterShow, Ico::Apps, tr("Show"), tr(parts[std::clamp(cat_part_, 0, 7)])});
    out.push_back({FilterNew, Ico::Hide, tr("Hide Installed"), cat_new_ ? tr("On") : tr("Off")});
    out.push_back({FilterFind, Ico::Search, tr("Search"), search_.empty() ? std::string(tr("Find a game by name")) : search_});
    SideRow clear{FilterClear, Ico::Clear, tr("Clear All"), tr("Every game, most popular first")};
    clear.gap = true;
    out.push_back(clear);
    return out;
}

std::vector<std::pair<std::string, std::string>> Store::choices_for(int row) const
{
    std::vector<std::pair<std::string, std::string>> out;
    if (row == FilterSort)
    {
        static const char *const sorts[4] = {N_("Popular"), N_("Newest"), N_("Recently Updated"), N_("A to Z")};
        for (int i = 0; i < 4; ++i) out.push_back({std::to_string(i), tr(sorts[i])});
    }
    else if (row == FilterConsole)
    {
        out.push_back({"", tr("Any")});
        for (const std::string &id : consoles_here()) out.push_back({id, tr(console_name(id)->name)});
    }
    else if (row == FilterShow)
        for (const CatChip &c : cat_chip_list())
            if (c.id < ChipSearch) out.push_back({std::to_string(c.id), c.label});
    return out;
}

void Store::choose(int row, const std::string &value)
{
    if (row == FilterSort) { prefs_.all_sort = std::atoi(value.c_str()); save_prefs(); }
    else if (row == FilterConsole)
    {
        cat_console_ = value;
        if (!value.empty() && cat_part_ != PartAll) cat_part_ = PartGames;
    }
    else if (row == FilterShow)
    {
        cat_part_ = std::atoi(value.c_str());
        if (cat_part_ != PartGames) cat_console_.clear();
    }
    cat_at_ = 0;
}

bool Store::update_side(float dt)
{
    if (side_ == SideNone) return false;
    if (side_ == SideFind) return update_find(dt);
    if (side_ == SideRequest)
    {
        if (pressed(pad::BtnCircle) || pressed(pad::BtnCross)) close_side();
        return true;
    }
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    int n = 0;
    std::vector<SideRow> rows;
    std::vector<std::pair<std::string, std::string>> picks;
    const App *oa = side_ == SideOptions ? find(opt_app_) : nullptr;
    if (side_ == SideOptions && !oa) { close_side(); return true; }
    if (side_ == SideChoices) { picks = choices_for(side_pick_); n = int(picks.size()); }
    else { rows = side_ == SideFilter ? filter_rows() : side_ == SideStorage ? storage_rows() : option_rows(*oa); n = int(rows.size()); }
    const int s = std::clamp(side_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, std::max(0, n - 1));
    if (s != side_sel_) { side_sel_ = s; if (u || d) play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle) || ((side_ == SideOptions || side_ == SideStorage) && pressed(pad::BtnSquare)))
    {
        if (side_ == SideChoices) { side_ = side_was_ = SideFilter; side_sel_ = side_back_; side_scroll_ = 0; play(int(Sfx::Back)); }
        else close_side();
        return true;
    }
    if (!pressed(pad::BtnCross) || n == 0) return true;
    if (side_ == SideOptions) { press_option(rows[std::size_t(side_sel_)].id); return true; }
    if (side_ == SideStorage) { press_storage(rows[std::size_t(side_sel_)].id); return true; }
    if (side_ == SideChoices)
    {
        choose(side_pick_, picks[std::size_t(side_sel_)].first);
        side_ = side_was_ = SideFilter;
        side_sel_ = side_back_;
        side_scroll_ = 0;
        play(int(Sfx::Select));
        return true;
    }
    const int id = rows[std::size_t(side_sel_)].id;
    if (id == FilterNew) { cat_new_ = !cat_new_; cat_at_ = 0; play(int(Sfx::Select)); }
    else if (id == FilterFind) open_side(SideFind);
    else if (id == FilterClear)
    {
        search_.clear();
        cat_console_.clear();
        cat_new_ = false;
        cat_part_ = PartGames;
        cat_at_ = 0;
        prefs_.all_sort = 0;
        save_prefs();
        play(int(Sfx::Select));
    }
    else
    {
        side_back_ = side_sel_;
        side_pick_ = id;
        side_ = side_was_ = SideChoices;
        side_sel_ = 0;
        side_scroll_ = 0;
        const std::string now = id == FilterSort ? std::to_string(prefs_.all_sort) : id == FilterConsole ? cat_console_ : std::to_string(cat_part_);
        const auto v = choices_for(id);
        for (int i = 0; i < int(v.size()); ++i)
            if (v[std::size_t(i)].first == now) side_sel_ = i;
        play(int(Sfx::Open));
    }
    return true;
}

void Store::draw_sides(Gfx &gfx)
{
    if (side_t_ <= 0.003f) return;
    const int which = side_was_;
    const float k = side_t_, W = gfx.design_w(), H = gfx.design_h();
    if (which == SideFind) { draw_find(gfx, k); return; }
    if (which == SideRequest) { draw_request_sheet(gfx, k); return; }
    if (which == SideOptions) { draw_options(gfx, k); return; }
    const float x = draw_side(gfx, 660, k) + 49, w = 660 - 97;
    (void)W;
    if (which == SideFilter)
    {
        head(gfx, 30, x, 144.5f, C(kFrost), tr("Sort & Filter"));
        draw_side_rows(gfx, filter_rows(), side_ == SideFilter ? side_sel_ : -1, x, 194, w, H - 34, side_scroll_, 1.f);
        return;
    }
    if (which == SideStorage)
    {
        const auto list = console_list();
        const ConsoleApp *c = sto_at_ >= 0 && sto_at_ < int(list.size()) ? list[std::size_t(sto_at_)] : nullptr;
        head(gfx, 30, x, 144.5f, C(kFrost), fit(gfx, Font::ExtraBold, 30 * kHeadK, w, con_select_ || !c ? std::string(tr("Storage")) : c->name));
        draw_side_rows(gfx, storage_rows(), side_ == SideStorage ? side_sel_ : -1, x, 194, w, H - 34, side_scroll_, 1.f);
        return;
    }
    /* A row's choices, the one picked with a check. */
    head(gfx, 30, x, 144.5f, C(kFrost), side_pick_ == FilterSort ? tr("Sort") : side_pick_ == FilterConsole ? tr("Console") : tr("Show"));
    const std::string now = side_pick_ == FilterSort ? std::to_string(prefs_.all_sort) : side_pick_ == FilterConsole ? cat_console_ : std::to_string(cat_part_);
    std::vector<SideRow> rows;
    for (const auto &p : choices_for(side_pick_))
    {
        SideRow r;
        r.icon = p.first == now ? Ico::Ready : Ico::None;
        r.title = p.second;
        if (side_pick_ == FilterConsole && !p.first.empty())
        {
            int n = 0;
            for (const App &a : catalog_.apps) n += !a.beta && tall(a) && a.console == p.first;
            r.sub = plural(n, N_("1 game"), N_("{n} games"));
        }
        rows.push_back(r);
    }
    draw_side_rows(gfx, rows, side_ == SideChoices ? side_sel_ : -1, x, 194, w, H - 34, side_scroll_, 1.f);
}

/* ---- Search ---------------------------------------------------------------------------------- */

void Store::open_find()
{
    if (tab_ != AllApps)
    {
        search_.clear();
        cat_console_.clear();
        cat_new_ = false;
        go_tab(AllApps, 1);
        cat_part_ = PartAll;
        cat_y_ = cat_to_ = 0;
    }
    cat_at_ = 0;
    cat_chips_ = true;
    cat_chip40_ = 0;
    open_side(SideFind);
}

bool Store::update_find(float dt)
{
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    auto type = [&](char c) {
        if (search_.size() >= 40) { play(int(Sfx::Error)); return; }
        search_ += c;
        cat_part_ = PartAll;
        cat_at_ = 0;
        play(int(Sfx::Select));
    };
    auto erase = [&] {
        if (search_.empty()) { play(int(Sfx::Error)); return; }
        search_.pop_back();
        while (!search_.empty() && (static_cast<unsigned char>(search_.back()) & 0xC0) == 0x80) search_.pop_back();
        cat_at_ = 0;
        play(int(Sfx::Move));
    };
    auto done = [&] {
        if (search_.empty()) cat_part_ = find_part_ == PartAll ? int(PartGames) : find_part_;
        cat_chips_ = cat_apps().empty();
        cat_chip40_ = 0;
        close_side();
    };
    int k = find_key_;
    if (l || r)
    {
        const int per = k < kLetters ? kKeysPer : 2, row = k < kLetters ? k / per : (k - kLetters) / 2, first = k < kLetters ? row * per : kLetters + row * 2;
        k = std::clamp(k + (r ? 1 : -1), first, first + per - 1);
    }
    if (d)
    {
        if (k + kKeysPer < kLetters) k += kKeysPer;
        else if (k < kLetters) k = kLetters + (k % kKeysPer) / 3;
        else if (k < kLetters + 2) k += 2;
    }
    if (u)
    {
        if (k >= kLetters + 2) k -= 2;
        else if (k >= kLetters) k = kLetters - kKeysPer + (k - kLetters) * 3 + 1;
        else if (k >= kKeysPer) k -= kKeysPer;
    }
    if (k != find_key_) { find_key_ = k; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle) || pressed(pad::BtnOptions) || pressed(pad::BtnR2)) { done(); return true; }
    if (pressed(pad::BtnSquare)) erase();
    else if (pressed(pad::BtnTriangle)) type(' ');
    else if (pressed(pad::BtnCross))
    {
        if (find_key_ < kLetters) type(char(std::tolower(key_char(find_key_))));
        else if (find_key_ == kLetters) type(' ');
        else if (find_key_ == kLetters + 1) erase();
        else if (find_key_ == kLetters + 2) { search_.clear(); cat_at_ = 0; play(int(Sfx::Select)); }
        else done();
    }
    return true;
}

void Store::draw_find(Gfx &gfx, float k)
{
    const float x = draw_side(gfx, 820, k) + 49, w = 723;
    head(gfx, 30, x, 150.5f, C(kFrost), tr("Search"));
    gfx.panel(x, 189, w, 76, C(0x141F33, 0.9f), 1.f, 14, C(0x2AA8A6), 2);
    ico(gfx, Ico::Search, x + 38, 227, 24, C(kFrost));
    const std::string shown = fit(gfx, body_font(700), 28 * kBodyK, w - 110, search_);
    float tx = x + 66;
    if (search_.empty()) body(gfx, 400, 24, tx + 8, 227, C(kDim), tr("Find a game, an emulator or an app"));
    else tx += body(gfx, 700, 28, tx, 227, C(kFrost), shown);
    if (prefs_.reduced_motion || std::fmod(time_, 1.f) < 0.6f) gfx.panel(tx + 3, 209, 3, 36, C(kCyan), 1.f, 1);
    float hx = x + 4;
    ico(gfx, Ico::BtnTriangle, hx + 12, 296.5f, 24, C(kSoft));
    hx += 33 + body(gfx, 500, 19, hx + 33, 296.5f, C(kSoft), tr("Space")) + 28;
    ico(gfx, Ico::BtnSquare, hx + 12, 296.5f, 24, C(kSoft));
    body(gfx, 500, 19, hx + 33, 296.5f, C(kSoft), tr("Delete"));
    const int n = int(cat_apps().size());
    if (!search_.empty()) body(gfx, 500, 19, x + w - 4, 296.5f, C(kMuted), plural(n, N_("1 result"), N_("{n} results")), Align::Right);
    static const char *const last[4] = {N_("Space"), N_("Delete"), N_("Clear"), N_("Done")};
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < kKeys; ++i)
        {
            const bool here = i == find_key_ && side_ == SideFind;
            if (here != (pass == 1)) continue;
            const bool big = i >= kLetters;
            const float kw = big ? 356.5f : 112.17f;
            const float kx = big ? x + float((i - kLetters) % 2) * 366.5f : x + float(i % kKeysPer) * 122.17f;
            const float ky = big ? 789.6f + float((i - kLetters) / 2) * 76 : 333.6f + float(i / kKeysPer) * 76;
            const float f = focus_k("key" + std::to_string(i), here);
            const float z = 1 + (big ? 0.02f : 0.05f) * f;
            focus_shape(gfx, kx - kw * (z - 1) / 2, ky - 33 * (z - 1), kw * z, 66 * z, 18, f);
            const bool fin = i == kKeys - 1;
            gfx.panel(kx - kw * (z - 1) / 2, ky - 33 * (z - 1), kw * z, 66 * z, fin ? C(0x17474D) : f > 0.01f ? C(0x26324A) : C(kFrost, 0.06f), 1.f, 18,
                      fin ? C(0x2B6F74) : C(kFrost, 0.16f), 1.f);
            const std::string t = big ? std::string(tr(last[i - kLetters])) : std::string(1, key_char(i));
            body(gfx, 700, 24, kx + kw / 2, ky + 33, C(kFrost), t, Align::Center);
        }
}

/* ---- Request a Game --------------------------------------------------------------------------- */

void Store::draw_request_sheet(Gfx &gfx, float k)
{
    const float x = draw_side(gfx, 660, k) + 49, w = 660 - 97;
    head(gfx, 30, x, 144.5f, C(kFrost), tr("Request a Game"));
    const auto lines = wrap(gfx, body_font(400), 21 * kBodyK, w, tr("Tell us which game you'd like to see on PS5. Scan this with your phone, and send it from there."), 4);
    for (std::size_t i = 0; i < lines.size(); ++i) body(gfx, 400, 21, x, 200 + float(i) * 31, C(kSoft), lines[i]);
    const float s = 380, qy = 220 + float(lines.size()) * 31 + 14, qx = x + (w - s) / 2;
    gfx.panel(qx - 24, qy, s + 48, s + 48, C(0xFFFFFF), 1.f, 24);
    if (side_ == SideRequest || side_t_ > 0.5f) draw_qr(gfx, kRequestUrl, qx, qy + 24, s);
    body(gfx, 600, 22, x + w / 2, qy + s + 48 + 40, C(kFrost), "recompstore.com/contact", Align::Center);
    ico(gfx, Ico::BtnCircle, x + 13, gfx.design_h() - 60, 26, C(kBody));
    body(gfx, 600, 20, x + 40, gfx.design_h() - 60, C(kBody), tr("Close"));
}
} // namespace recomp
