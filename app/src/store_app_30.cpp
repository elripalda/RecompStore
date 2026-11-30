/* RecompStore 3.0 - Discover's slider (filled by recompstore.com's picks, each slide saying why it's
 * there), the bar's Search button, and Search full screen.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_layout.hpp"
#include "store_ui.hpp"
#include "porpoise_sound.hpp"
#include "ui_app_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
using Sfx = porpoise::sound::Effect;
namespace pad = porpoise::pad;
using namespace layout;

namespace
{
/* "2026-11-25" as "Nov 25", in the language's own short month. */
std::string short_day(const std::string &iso)
{
    if (iso.size() < 10) return iso;
    const int m = std::atoi(iso.substr(5, 2).c_str()), d = std::atoi(iso.substr(8, 2).c_str());
    if (m < 1 || m > 12 || d < 1) return iso;
    const char *mon[] = {trc("short month", "Jan"), trc("short month", "Feb"), trc("short month", "Mar"), trc("short month", "Apr"),
                         trc("short month", "May"), trc("short month", "Jun"), trc("short month", "Jul"), trc("short month", "Aug"),
                         trc("short month", "Sep"), trc("short month", "Oct"), trc("short month", "Nov"), trc("short month", "Dec")};
    return trf("{month} {day}", {{"month", mon[m - 1]}, {"day", std::to_string(d)}});
}

std::string today_iso()
{
    const std::time_t t = std::time(nullptr);
    char b[16] = {0};
    if (const std::tm *tm = std::gmtime(&t)) std::strftime(b, sizeof b, "%Y-%m-%d", tm);
    return b;
}

const char *category_label(const std::string &c)
{
    return c == "emulators" ? tr("Emulators") : c == "apps" ? tr("Apps") : c == "tools" ? tr("Tools") : tr("Games");
}

constexpr float kSearchBtn = 52; /* the bar's round Search button */
constexpr int kSearchPer = kGridPer; /* tiles a line in Search */
} // namespace

/* ---- The slider ------------------------------------------------------------------------------ */

bool Store::spot_driven() const { return !charts_.spotlight.empty(); }

std::string Store::header_reason(const App &a, int &tone) const
{
    tone = 3;
    for (const SpotPick &p : charts_.spotlight)
    {
        if (p.id != a.id) continue;
        if (p.why == "trending")
        {
            tone = 0;
            return p.n > 0 ? trf("#{n} Trending this week", {{"n", std::to_string(p.n)}}) : std::string(tr("Trending this week"));
        }
        if (p.why == "new")
        {
            tone = 1;
            return p.at.empty() ? std::string(tr("New")) : trf("New \xC2\xB7 Added {day}", {{"day", short_day(p.at)}});
        }
        if (p.why == "updated")
        {
            tone = 2;
            if (p.at.empty() || p.at == today_iso()) return tr("Updated today");
            return trf("Updated {day}", {{"day", short_day(p.at)}});
        }
        if (p.why == "top")
            return p.n == 1 ? std::string(tr("Top of the charts")) : trf("#{n} in Top charts", {{"n", std::to_string(std::max(1, p.n))}});
        return tr("Featured");
    }
    return tr("Featured");
}

void Store::spot_content(Gfx &gfx, const App &a, float x, float y, float w, float h, float R, float alpha, float words)
{
    /* alpha > 0: the art across the whole slide (its slow drift); words > 0: the chip, the name or
     * logo, the line under it, the blurb and the button, from the bottom left up. */
    if (alpha > 0.001f)
    {
        Art &t = art(a);
        if (t.hero)
        {
            float uv[4];
            const float z = prefs_.reduced_motion ? 1.f : 1.f + 0.06f * (0.5f - 0.5f * std::cos(time_ * 3.14159f / 16.f));
            cover_uv(t.hero, w, h, a.banner_x / 100.f, a.banner_y / 100.f, std::max(1.f, a.banner_zoom / 100.f) * z, uv);
            gfx.image_part(t.hero, x, y, w, h, uv, {1, 1, 1, alpha}, R);
        }
        else if (t.blur)
        {
            const float uvb[4] = {0.03f, 0.08f, 0.97f, 0.92f};
            gfx.image_part(t.blur, x, y, w, h, uvb, {0.8f, 0.8f, 0.8f, alpha}, R);
        }
    }
    if (words <= 0.001f) return;
    const float fade = words;
    /* Everything fits between the top and the progress along the bottom, with room to spare: a
     * long blurb loses a line (or goes), a logo is kept to a modest height. */
    const float pad = 64, tw = std::min(760.f, w * 0.48f);
    const float tx = x + pad;
    int tone = 3;
    const std::string why = header_reason(a, tone);
    bool up = false;
    state_of(a, &up);
    const bool inst = !inst_v(a.id).empty();
    std::string meta = category_label(a.category);
    if (const std::string m = maker(a); !m.empty()) meta += " \xC2\xB7 " + trf("By {name}", {{"name", m}});
    if (const ChartStat *cs = charts_.stat(a.id); cs && cs->installs >= 10)
    {
        std::string t = plural(cs->installs, N_("1 console"), N_("{n} consoles"));
        const std::string raw = std::to_string(cs->installs);
        if (const std::size_t p = t.find(raw); p != std::string::npos) t.replace(p, raw.size(), grouped(cs->installs));
        meta += " \xC2\xB7 " + t;
    }
    const float top_pad = 30, bottom_room = 50; /* the progress sits in the bottom 50 */
    const float chip_h = 34, n_size = 50, n_lh = 54, b_size = 20, b_lh = 28, btn_h = 48;
    const auto name = wrap(gfx, Font::ExtraBold, n_size, tw, a.name, 2);
    const float logo_h = draw_logo(gfx, a, a.logo_banner, tx, 0, std::min(tw, 460.f), 96, 0);
    const float name_h = logo_h >= 0 ? logo_h : n_lh * float(name.size());
    const float fixed = chip_h + 14 + name_h + 12 + 22 + btn_h;
    const float room = h - top_pad - bottom_room;
    int lines = 2;
    while (lines > 0 && fixed + 14 + b_lh * float(lines) + 18 > room) --lines;
    const auto blurb = lines > 0 ? wrap(gfx, Font::Regular, b_size, tw, written(a.blurb.empty() ? a.description : a.blurb), lines)
                                 : std::vector<std::string>();
    const float blurb_h = blurb.empty() ? 0.f : 14 + b_lh * float(blurb.size());
    const float total = fixed + blurb_h + 18;
    float ty = std::max(y + top_pad, y + h - bottom_room - total);
    {
        const Color bg = tone == 0 ? C(kCyan, fade) : tone == 1 ? C(kFrost, fade) : tone == 2 ? C(kBrandBlue, 0.95f * fade) : C(kFrost, 0.18f * fade);
        const Color fg = tone <= 1 ? C(kMidnight, fade) : C(kFrost, fade);
        const float cw = gfx.measure(Font::Bold, 17, why) + 32;
        gfx.panel(tx, ty, cw, chip_h, bg, 1.f, chip_h / 2);
        gfx.text_mid(Font::Bold, 17, tx + 16, ty + chip_h / 2, fg, Align::Left, why);
    }
    ty += chip_h + 14;
    if (logo_h >= 0)
        draw_logo(gfx, a, a.logo_banner, tx, ty, std::min(tw, 460.f), 96, fade);
    else
        for (std::size_t i = 0; i < name.size(); ++i)
            gfx.text_mid(Font::ExtraBold, n_size, tx, ty + n_lh * (float(i) + 0.5f), C(kFrost, fade), Align::Left, name[i], -1.2f);
    ty += name_h + 12;
    gfx.text_mid(Font::SemiBold, 18, tx, ty + 11, C(0xC3CEDC, fade), Align::Left, fit(gfx, Font::SemiBold, 18, tw, meta));
    ty += 22;
    if (!blurb.empty())
    {
        ty += 14;
        draw_lines(gfx, Font::Regular, b_size, tx, ty, b_lh, C(0xDBE3EE, fade), blurb);
        ty += b_lh * float(blurb.size());
    }
    ty += 18;
    /* The button: what Cross does on the game's page (Install, Update), or that it's here already. */
    {
        const char *label = !inst ? tr("Install") : up ? tr("Update") : tr("Installed");
        const bool lit = !inst || up;
        const float lw = gfx.measure(Font::Bold, 19, label);
        const float bw = 18 + 24 + 10 + lw + 26;
        if (lit)
            gfx.panel(tx, ty, bw, btn_h, C(kCyan, fade), 1.f, btn_h / 2);
        else
            gfx.panel(tx, ty, bw, btn_h, C(kFrost, 0.14f * fade), 1.f, btn_h / 2, C(kFrost, 0.22f * fade), 1.25f);
        const Color fg = lit ? C(kMidnight, fade) : C(kFrost, fade);
        gfx.glyph(Glyph::Cross, tx + 18 + 12, ty + btn_h / 2, 19, fg);
        gfx.text_mid(Font::Bold, 19, tx + 18 + 24 + 10, ty + btn_h / 2, fg, Align::Left, label);
        const char *more = tr("Details and screenshots on its page");
        if (gfx.measure(Font::Regular, 17, more) < tw - bw - 24)
            gfx.text_mid(Font::Regular, 17, tx + bw + 20, ty + btn_h / 2, C(kMuted, 0.9f * fade), Align::Left, more);
    }
}

void Store::draw_spot_banner(Gfx &gfx, const App &a, float x, float y, float w, float h, float fade, float focus, const App *prev,
                             int index, int count)
{
    const float R = 32;
    /* Its shadow, the dark under it, the art (the one before under the one fading in). */
    gfx.panel(x + 12, y + 30, w - 24, h - 24, {0, 0, 0, 0}, 1.f, R, {0, 0, 0, 0.42f}, 0, 34);
    gfx.panel(x, y, w, h, C(0x070B13), 1.f, R);
    const bool turning = prev && prev != &a && fade < 0.999f;
    if (turning) spot_content(gfx, *prev, x, y, w, h, R, 1.f, 0.f);
    spot_content(gfx, a, x, y, w, h, R, turning ? fade : 1.f, 0.f);
    /* The words' side: dark from the left, clear by two thirds across; and along the bottom, under the
     * progress. */
    if (hfade_)
    {
        gfx.image(hfade_, x, y, w * 0.72f, h, C(0x05080D, 0.94f), R);
        gfx.image(hfade_, x, y, w * 0.40f, h, C(0x05080D, 0.40f), R);
    }
    if (vfade_)
        gfx.image(vfade_, x, y + h * 0.45f, w, h * 0.55f, C(0x05080D, 0.70f), R);
    if (turning) spot_content(gfx, *prev, x, y, w, h, R, 0.f, std::max(0.f, 1.f - 2.f * fade));
    spot_content(gfx, a, x, y, w, h, R, 0.f, turning ? std::max(0.f, 2.f * fade - 1.f) : fade);
    /* Where it is in the turn: a segment a slide, the one on filling as its time runs. */
    if (count > 1)
    {
        const float sx0 = x + 64, sx1 = x + w - 64, gap = 10, sh = 5, sy = y + h - 26;
        const float sw = (sx1 - sx0 - gap * float(count - 1)) / float(count);
        const float frac = clamp01(slide_t_ / std::max(1.f, float(catalog_.header_interval)));
        for (int k = 0; k < count; ++k)
        {
            const float sx = sx0 + float(k) * (sw + gap);
            gfx.panel(sx, sy, sw, sh, C(kFrost, k < index ? 0.7f : 0.22f), 1.f, sh / 2);
            if (k == index) gfx.panel(sx, sy, std::max(sh, sw * frac), sh, C(kCyan), 1.f, sh / 2);
        }
    }
    gfx.panel(x, y, w, h, {0, 0, 0, 0}, 1.f, R, kRim, 1.25f);
    ring(gfx, x, y, w, h, R, focus);
}

/* ---- The Search button ----------------------------------------------------------------------- */

void Store::draw_magnifier(Gfx &gfx, float cx, float cy, float size, Color c)
{
    const float r = size * 0.32f, st = std::max(2.f, size * 0.105f);
    const float ox = cx - size * 0.08f, oy = cy - size * 0.08f;
    gfx.panel(ox - r, oy - r, 2 * r, 2 * r, {0, 0, 0, 0}, 1.f, r, c, st);
    /* The handle: from the ring's edge, down to the right. */
    const float d = 0.70710678f, len = size * 0.30f, th = st * 1.1f;
    const float sx = ox + (r - st * 0.2f) * d, sy = oy + (r - st * 0.2f) * d;
    const float ex = sx + len * d, ey = sy + len * d;
    const float nx = -d * th / 2, ny = d * th / 2;
    const Corner q[4] = {{sx + nx, sy + ny, 1}, {sx - nx, sy - ny, 1}, {ex - nx, ey - ny, 1}, {ex + nx, ey + ny, 1}};
    gfx.quad3d(nullptr, q, th, len, c, th / 2, false, false);
}

void Store::draw_search_button(Gfx &gfx)
{
    if (!booted_) return;
    const float cy = 76, s = kSearchBtn;
    search_btn_x_ = 1920 - kL - s;
    const bool entering = ent_t_ < 8 && !prefs_.reduced_motion;
    const float e = entering ? ease_out(ent(0.9f, 0.6f)) : 1.f;
    if (e <= 0.001f) return;
    float ldx = 0, ldy = 0, lfade = 1;
    gfx.get_layer(ldx, ldy, lfade);
    gfx.set_layer(ldx + 12 * (1 - e), ldy, lfade * e);
    const float x = search_btn_x_, y = cy - s / 2;
    glass(gfx, x, y, s, s, s / 2, kGlass, true);
    if (srch_) gfx.panel(x, y, s, s, C(kCyan, 0.25f), 1.f, s / 2, C(kCyan, 0.8f), 1.5f);
    draw_magnifier(gfx, x + s / 2, cy, 26, C(0xE8EEF6));
    gfx.set_layer(ldx, ldy, lfade);
}

/* ---- Search, full screen --------------------------------------------------------------------- */

void Store::open_search_full()
{
    if (srch_) return;
    srch_ = true;
    srch_t_ = 0;
    srch_row_ = -1;
    srch_col_ = 0;
    srch_scroll_ = 0;
    srch_lib_text_ = search_; /* the Library's own search, back when this closes */
    search_ = srch_text_;
    play(int(Sfx::Open));
}

void Store::close_search_full()
{
    if (!srch_) return;
    srch_ = false;
    srch_text_ = search_;
    search_ = srch_lib_text_;
    play(int(Sfx::Back));
}

std::vector<const App *> Store::search_results(int chip) const
{
    /* (3.0) Asked several times a frame (the chips' counts too): worked out once for each query,
     * filter and catalog revision. */
    chip = std::clamp(chip, 0, 4);
    SearchCache &c = srch_cache_[chip];
    if (c.valid && c.revision == revision_ && c.query == search_) return c.out;
    c.out = search_results_now(chip);
    c.valid = true;
    c.revision = revision_;
    c.query = search_;
    return c.out;
}

std::vector<const App *> Store::search_results_now(int chip) const
{
    static const char *cats[5] = {"", "games", "emulators", "apps", "tools"};
    const std::string cat = cats[std::clamp(chip, 0, 4)];
    std::vector<const App *> out;
    auto ok = [&](const App &a) { return !a.beta && !a.soon && (cat.empty() || a.category == cat); };
    if (search_.empty())
    {
        /* Nothing typed: what's trending, then the top of the charts, then the rest. */
        for (const auto *list : {&charts_.trending, &charts_.top})
            for (const std::string &id : *list)
                if (const App *a = find(id); a && ok(*a) && std::find(out.begin(), out.end(), a) == out.end()) out.push_back(a);
        for (const App &a : catalog_.apps)
            if (ok(a) && out.size() < 28 && std::find(out.begin(), out.end(), &a) == out.end()) out.push_back(&a);
        if (out.size() > 28) out.resize(28);
        return out;
    }
    /* Typed: names that start with it first, then the rest that match; each part as the charts rank it. */
    auto low = [](std::string t) {
        for (char &c : t) c = char(std::tolower(static_cast<unsigned char>(c)));
        return t;
    };
    std::string q = low(search_);
    while (!q.empty() && q.back() == ' ') q.pop_back();
    while (!q.empty() && q[0] == ' ') q.erase(0, 1);
    std::vector<const App *> starts, rest;
    for (const App &a : catalog_.apps)
        if (ok(a) && search_match(a)) (low(a.name).rfind(q, 0) == 0 ? starts : rest).push_back(&a);
    auto installs = [&](const App *a) { const ChartStat *s = charts_.stat(a->id); return s ? s->installs : 0; };
    auto by_rank = [&](const App *x, const App *y) { return installs(x) > installs(y); };
    std::stable_sort(starts.begin(), starts.end(), by_rank);
    std::stable_sort(rest.begin(), rest.end(), by_rank);
    out = starts;
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

bool Store::update_search_full(float dt)
{
    srch_t_ = std::min(1.f, srch_t_ + dt * 5.f);
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    if (pressed(pad::BtnCircle) || pressed(pad::BtnR3))
    {
        close_search_full();
        return true;
    }
    if (pressed(pad::BtnL1) || pressed(pad::BtnR1))
    {
        srch_chip_ = (srch_chip_ + (pressed(pad::BtnR1) ? 1 : 4)) % 5;
        srch_col_ = 0;
        if (srch_row_ > 0) srch_row_ = 0;
        play(int(Sfx::Move));
    }
    if (pressed(pad::BtnTriangle) && !search_.empty())
    {
        search_.clear();
        srch_row_ = -1;
        srch_col_ = 0;
        play(int(Sfx::Select));
    }
    const auto res = search_results(srch_chip_);
    const int n = int(res.size());
    const int lines = (n + kSearchPer - 1) / kSearchPer;
    if (srch_row_ >= lines) srch_row_ = lines - 1;
    if (srch_row_ < 0)
    {
        if (d && n > 0) { srch_row_ = 0; srch_col_ = 0; play(int(Sfx::Move)); }
        else if (pressed(pad::BtnCross) || pressed(pad::BtnSquare)) open_kb(3);
        return true;
    }
    if (u)
    {
        --srch_row_;
        play(int(Sfx::Move));
    }
    else if (d && srch_row_ + 1 < lines)
    {
        ++srch_row_;
        srch_col_ = std::min(srch_col_, n - 1 - srch_row_ * kSearchPer);
        play(int(Sfx::Move));
    }
    if (srch_row_ >= 0)
    {
        const int in_line = std::min(kSearchPer, n - srch_row_ * kSearchPer);
        const int c = std::clamp(srch_col_ + (r ? 1 : 0) - (l ? 1 : 0), 0, std::max(0, in_line - 1));
        if (c != srch_col_) { srch_col_ = c; play(int(Sfx::Move)); }
        const int at = srch_row_ * kSearchPer + srch_col_;
        if (at >= 0 && at < n)
        {
            focus_id_ = res[std::size_t(at)]->id;
            if (pressed(pad::BtnCross)) open(focus_id_);
            else if (pressed(pad::BtnSquare)) toggle_pin(focus_id_);
        }
    }
    else if (pressed(pad::BtnSquare))
        open_kb(3);
    return true;
}

void Store::draw_search_full(Gfx &gfx)
{
    if (!srch_) return;
    const float k = ease_out(srch_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    /* Over the store: its own room, the aurora under a dark veil. */
    draw_backdrop(gfx, k);
    gfx.panel(0, 0, W, H, C(0x05080D, 0.55f * k), 1.f, 0);
    gfx.set_layer(0, (1 - k) * 24, k);
    /* Where the bar is: the name of the screen, and how to leave it. */
    gfx.text_mid(Font::ExtraBold, 40, kL, 76, C(kFrost), Align::Left, tr("Search"), -0.6f);
    /* The field, across the grid's width, the magnifier at its left. */
    const float fx = kL, fy = 126, fw = kW, fh = 78;
    const bool field_on = srch_row_ < 0;
    glass(gfx, fx, fy, fw, fh, fh / 2, {1, 1, 1, field_on ? 0.12f : 0.07f}, true);
    ring(gfx, fx, fy, fw, fh, fh / 2, field_on ? 1.f : 0.f);
    draw_magnifier(gfx, fx + 48, fy + fh / 2, 30, field_on ? C(kCyan) : C(kMuted));
    const float tx = fx + 88;
    if (search_.empty())
        gfx.text_mid(Font::Regular, 27, tx, fy + fh / 2, C(kDim), Align::Left, tr("Search games, emulators, apps and tools"));
    else
    {
        const std::string shown = fit(gfx, Font::SemiBold, 28, fw - 96 - 260, search_);
        gfx.text_mid(Font::SemiBold, 28, tx, fy + fh / 2, C(kFrost), Align::Left, shown);
        if (field_on && std::fmod(time_, 1.f) < 0.6f)
            gfx.panel(tx + gfx.measure(Font::SemiBold, 28, shown) + 4, fy + fh / 2 - 16, 3, 32, C(kCyan), 1.f, 1.5f);
    }
    {
        const char *what = field_on ? tr("Press Cross to type") : search_.empty() ? "" : tr("Triangle clears it");
        if (*what) gfx.text_mid(Font::Regular, 19, fx + fw - 40, fy + fh / 2, C(kMuted), Align::Right, what);
    }
    /* The parts of the store as chips, with how many match in each. */
    float cy = fy + fh + 38;
    {
        const char *names[5] = {tr("All"), tr("Games"), tr("Emulators"), tr("Apps"), tr("Tools")};
        float cx = fx;
        gfx.glyph(Glyph::L1, cx + 20, cy, 30, C(kMuted));
        cx += 52;
        for (int i = 0; i < 5; ++i)
        {
            const int cnt = int(search_results(i).size());
            if (i > 0 && cnt == 0 && srch_chip_ != i) continue;
            const std::string label = search_.empty() ? std::string(names[i]) : std::string(names[i]) + "  " + std::to_string(cnt);
            const float w = gfx.measure(Font::SemiBold, 20, label) + 40, h = 44;
            const bool on = i == srch_chip_;
            gfx.panel(cx, cy - h / 2, w, h, on ? C(kFrost) : C(kFrost, 0.08f), 1.f, h / 2, on ? Color{0, 0, 0, 0} : kRim, on ? 0.f : 1.25f);
            gfx.text_mid(on ? Font::Bold : Font::SemiBold, 20, cx + w / 2, cy, on ? C(kMidnight) : C(0xDBE6F0), Align::Center, label);
            cx += w + 10;
        }
        gfx.glyph(Glyph::R1, cx + 22, cy, 30, C(kMuted));
    }
    cy += 38;
    const auto res = search_results(srch_chip_);
    const int n = int(res.size());
    const char *head = search_.empty() ? tr("Trending now") : n == 0 ? "" : n == 1 ? tr("1 match") : nullptr;
    const std::string head_s = head ? std::string(head) : trf("{n} matches", {{"n", std::to_string(n)}});
    if (!head_s.empty()) gfx.text_mid(Font::Bold, 24, fx, cy + 16, C(kFrost), Align::Left, head_s);
    cy += kHead;
    if (n == 0)
    {
        gfx.text_mid(Font::Bold, 30, W / 2, cy + 120, C(kFrost), Align::Center, trf("Nothing matches \"{search}\"", {{"search", search_}}));
        gfx.text_mid(Font::Regular, 21, W / 2, cy + 168, C(kMuted), Align::Center,
                     tr("Try part of the name, the developer, or the system it came from."));
        gfx.set_layer();
        return;
    }
    /* The grid: seven a line, scrolled so the focused line is whole; the rest fade under the hints. */
    const float top = cy, bottom = H - 96;
    const int lines = (n + kSearchPer - 1) / kSearchPer;
    const float want = srch_row_ <= 0 ? 0.f : std::max(0.f, float(srch_row_) * (kTileLine + kGridGap) - (bottom - top - kTileLine - 20) + 0.f);
    srch_scroll_ = prefs_.reduced_motion ? want : approach(srch_scroll_, want, 1.f / 60.f, 12.f);
    gfx.clip(0, top - 20, W, bottom - top + 20);
    for (int i = 0; i < n; ++i)
    {
        const int line = i / kSearchPer, col = i % kSearchPer;
        const float x = kL + float(col) * (kTile + kTileGap), y = top + float(line) * (kTileLine + kGridGap) - srch_scroll_;
        if (y > bottom || y + kTileLine < top - 20) continue;
        float &f = dfocus_[900000 + i];
        f = approach(f, srch_row_ == line && srch_col_ == col ? 1.f : 0.f, 1.f / 60.f, prefs_.reduced_motion ? 60.f : 14.f);
        draw_tile(gfx, *res[std::size_t(i)], x, y, kTile, ease_out(f));
    }
    gfx.unclip();
    if (vfade_ && lines * (kTileLine + kGridGap) - srch_scroll_ > bottom - top)
        gfx.image(vfade_, 0, bottom - 120, W, 120, C(0x05080D, 0.9f));
    gfx.set_layer();
}
} // namespace recomp

namespace recomp
{
std::string Store::for_game_name(const App &a) const
{
    /* (3.0) A mod's game: its name when the catalog has it, else its title ID. */
    if (a.for_game.empty()) return "";
    if (const App *g = find(a.for_game)) return g->name;
    return a.for_game;
}
} // namespace recomp
