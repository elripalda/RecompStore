/* RecompStore 4.0 - the Library: what's on this PS5, the games first (Cover Flow, covers, wide or a
 * list), then the emulators and apps.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "porpoise_sound.hpp"

#include <algorithm>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
/* Cover Flow, after RecompLauncher's: game cases standing in a row, the one in front flat to the
 * screen, the others turned towards it, each on its own reflection. All laid out on 1920x1080, the
 * camera 1200 in front of the middle of the row, then as large as the page (flow_f()): the cases fill
 * the screen alike at every interface size. */
constexpr float kCaseW = 364, kCaseH = 539, kDepth = 36, kCaseRim = 7, kK = 364.f / 392.f;
constexpr float kMidX = 960, kEyeY = 607.84f, kCaseTop = 182, kEye = 1200, kReflect = 150;
constexpr float kListRow = 128;
float flow_f() { return canvas_h / 1080; }
/* Library's Wide view: four across. */
float wide_w() { return (page_w() - 3 * 24) / 4; }
float wide_h() { return wide_w() * 0.56f; }
float wide_row() { return wide_h() + 95; }

struct At
{
    float x, z, turn; /* the middle of a case's face, and how it's turned (radians) */
};
At at_of(float d)
{
    const float n = std::fabs(d), t = std::min(1.f, n), sign = d < 0 ? -1.f : 1.f;
    return {sign * (t * 314 + std::max(0.f, n - 1) * 162) * kK, -t * 162, -sign * 42.f * t * 0.0174533f};
}
/* A point of a case (from the middle of its face: x right, y on the screen, z towards the viewer). */
Corner corner(const At &a, float x, float y, float z)
{
    const float c = std::cos(a.turn), s = std::sin(a.turn);
    const float wx = a.x + x * c + z * s, wz = a.z - x * s + z * c, w = (kEye - wz) / kEye;
    const float f = flow_f();
    return {(kMidX + wx / w) * f, (kEyeY + (y - kEyeY) / w) * f, w};
}
void face(const At &a, float x0, float y0, float x1, float y1, float z, Corner out[4])
{
    out[0] = corner(a, x0, y0, z);
    out[1] = corner(a, x1, y0, z);
    out[2] = corner(a, x1, y1, z);
    out[3] = corner(a, x0, y1, z);
}
} // namespace

Store::Mine Store::mine() const
{
    Mine m;
    for (const App *a : library_apps()) (tall(*a) ? m.games : m.apps).push_back(a);
    return m;
}

void Store::update_shelf(float dt, int moves, bool u, bool d)
{
    const Mine m = mine();
    const int games = int(m.games.size()), n = games + int(m.apps.size());
    if (n == 0)
    {
        lib_at_ = 0;
        lib_y_ = lib_to_ = 0;
        focus_id_.clear();
        if (pressed(pad::BtnCross) && !catalog_.apps.empty()) show_part(PartGames);
        return;
    }
    /* The same one stays focused as the list changes (an update, a new order). */
    if (lib_at_ >= n || (m.games.size() + m.apps.size() > 0 && !lib_key_.empty()))
    {
        int at = -1;
        for (int i = 0; i < n && at < 0; ++i)
            if ((i < games ? m.games[std::size_t(i)] : m.apps[std::size_t(i - games)])->id == lib_key_) at = i;
        lib_at_ = at >= 0 ? at : std::clamp(lib_at_, 0, n - 1);
    }
    const int view = games ? prefs_.lib_view : 0;
    const int was = lib_at_;
    if (view == 3 && lib_at_ < games)
    {
        if (moves) lib_at_ = std::clamp(lib_at_ + moves, 0, games - 1);
        if (pressed(pad::BtnL2) || pressed(pad::BtnR2)) lib_at_ = std::clamp(lib_at_ + (pressed(pad::BtnR2) ? 5 : -5), 0, games - 1);
        if (d && !m.apps.empty()) { lib_game_ = lib_at_; lib_at_ = games; }
    }
    else if (view == 3)
    {
        int at = lib_at_ - games;
        if (grid_move(at, 0, n - games, moves, u, d) == -1) lib_at_ = std::clamp(lib_game_, 0, games - 1);
        else lib_at_ = games + at;
    }
    else if (view == 1)
        lib_at_ = std::clamp(lib_at_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
    else if (view == 2)
    {
        const bool game = lib_at_ < games;
        const int first = game ? 0 : games, count = game ? games : n - games, per = game ? 4 : cols();
        int k = lib_at_ - first;
        if (moves) lib_at_ = std::clamp(lib_at_ + moves, 0, n - 1);
        else if (d)
        {
            if (k / per < (count - 1) / per) lib_at_ = first + std::min(count - 1, k + per);
            else if (game && n > games) lib_at_ = games + std::min(n - games - 1, (k % per) * cols() / 4);
        }
        else if (u)
        {
            if (k >= per) lib_at_ = first + k - per;
            else if (!game) lib_at_ = std::min(games - 1, (games - 1) / 4 * 4 + (k % per) * 4 / cols());
        }
    }
    else
        grid_move(lib_at_, games, n, moves, u, d);
    if (lib_at_ != was && (view == 1 || view == 2 || view == 3)) play(int(Sfx::Move));
    const App *a = lib_at_ < games ? m.games[std::size_t(lib_at_)] : m.apps[std::size_t(lib_at_ - games)];
    lib_key_ = a->id;
    focus_id_ = a->id;
    tile_buttons(*a);

    /* Where the page goes. */
    if (view == 3)
    {
        const float grid = foot_y() + 74 + 49.7f; /* the icons under the row of cases */
        const GridAt g = grid_at(std::max(0, lib_at_ - games), 0);
        const float most = std::max(0.f, grid + grid_height(0, n - games) + 34 - foot_y());
        lib_to_ = lib_at_ < games ? 0.f : std::clamp(grid + g.y + (g.h + kUnderTile) / 2 - (kTopEnd + foot_y()) / 2, 0.f, most);
        /* The row's spring: quick, with a little give. */
        const float want = float(lib_at_ < games ? lib_at_ : std::clamp(lib_game_, 0, games - 1));
        if (prefs_.reduced_motion || flow_new_) { flow_x_ = want; flow_v_ = 0; flow_new_ = false; }
        for (int i = 0; i < 4; ++i)
        {
            const float s = std::min(dt, 0.05f) / 4;
            flow_v_ += ((want - flow_x_) * 190 - flow_v_ * 15.2f) * s;
            flow_x_ += flow_v_ * s;
        }
        if (std::fabs(want - flow_x_) < 0.0008f && std::fabs(flow_v_) < 0.004f) { flow_x_ = want; flow_v_ = 0; }
        const bool still = std::fabs(want - flow_x_) < 0.03f && lib_at_ < games;
        flow_glow_ = approach(flow_glow_, still ? 1.f : 0.f, dt, still ? 7.f : 22.f);
    }
    else if (view == 1)
    {
        const float total = 154 + float(n) * kListRow + 24;
        lib_to_ = std::clamp(154 + float(lib_at_) * kListRow + 58 - (kTopEnd + foot_y()) / 2, 0.f, std::max(0.f, total - foot_y()));
    }
    else
    {
        const float top = 154;
        float y0, h, end;
        if (view == 2)
        {
            const float second = games ? float((games + 3) / 4) * wide_row() + 26 + 49.7f : 0;
            const bool game = lib_at_ < games;
            y0 = game ? float(lib_at_ / 4) * wide_row() : second + grid_at(lib_at_ - games, 0).y;
            h = (game ? wide_h() : col_w()) + kUnderTile;
            end = m.apps.empty() ? float((games - 1) / 4) * wide_row() + wide_h() + kUnderTile : second + grid_height(0, n - games);
        }
        else
        {
            const GridAt g = grid_at(lib_at_, games);
            y0 = g.y, h = g.h + kUnderTile, end = grid_height(games, n);
        }
        lib_to_ = y0 < 1 ? 0.f : std::clamp(top + y0 + h / 2 - (kTopEnd + foot_y()) / 2, 0.f, std::max(0.f, top + end + 34 - foot_y()));
    }
    ease_to(lib_y_, lib_to_, dt);
}

void Store::draw_shelf(Gfx &gfx)
{
    const Mine m = mine();
    const float W = gfx.design_w();
    const int games = int(m.games.size()), n = games + int(m.apps.size());
    if (n == 0)
    {
        draw_empty(gfx, Ico::Library, tr("Nothing Installed Yet"), tr("Games, emulators and apps you install show up here."), tr("Open the Catalog"), 1);
        return;
    }
    const int view = games ? prefs_.lib_view : 0;
    gfx.push_clip(0, kTopEnd - (view == 3 ? 40.f : 8.f), W, foot_y() - kTopEnd + (view == 3 ? 40.f : 8.f), view == 3 ? 0.f : kTopFade);
    const int sel = page_open_ ? -1 : lib_at_;
    if (view == 3)
    {
        if (lib_y_ < foot_y())
        {
            gfx.set_layer(under_dx_, -lib_y_, under_a_);
            draw_flow(gfx, m.games);
            gfx.set_layer(under_dx_, 0, under_a_);
        }
        if (!m.apps.empty())
        {
            const float top = foot_y() + 74 - lib_y_;
            if (lib_y_ < 20) ico(gfx, Ico::ChevronDown, W / 2, foot_y() - 22, 26, C(kFrost, 0.6f * (1 - lib_y_ / 20)));
            if (top < foot_y())
            {
                head(gfx, 27, kX, top + 14.9f, C(kFrost), tr("Emulators and Apps"));
                draw_grid(gfx, m.apps, 0, top + 49.7f, sel >= games ? sel - games : -1, "l", false, "");
            }
        }
    }
    else if (view == 1)
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < n; ++i)
            {
                if ((i == sel) != (pass == 1)) continue;
                const float y = 154 + float(i) * kListRow - lib_y_;
                if (y > foot_y() || y + 116 < kTopEnd - 40) continue;
                const App &a = *(i < games ? m.games[std::size_t(i)] : m.apps[std::size_t(i - games)]);
                const float k = focus_k("ll" + std::to_string(i), i == sel);
                draw_app_line(gfx, a, kX, y, page_w(), k, hero_kicker(a) == tr("Installed") ? version_line(a) : hero_kicker(a) + " \xC2\xB7 " + version_line(a), kind_line(a));
            }
    else if (view == 2)
    {
        const float top = 154 - lib_y_, second = games ? float((games + 3) / 4) * wide_row() + 26 + 49.7f : 0;
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < games; ++i)
            {
                if ((i == sel) != (pass == 1)) continue;
                const float x = kX + float(i % 4) * (wide_w() + 24), y = top + float(i / 4) * wide_row();
                if (y > foot_y() || y + wide_row() < kTopEnd - 40) continue;
                const float k = focus_k("lw" + std::to_string(i), i == sel);
                draw_wide40(gfx, *m.games[std::size_t(i)], x, y, wide_w(), wide_h(), k);
                draw_card_text(gfx, *m.games[std::size_t(i)], x, y + wide_h(), wide_w(), k);
            }
        if (!m.apps.empty())
        {
            head(gfx, 27, kX, top + second - 49.7f + 14.9f, C(kFrost), tr("Emulators and Apps"));
            draw_grid(gfx, m.apps, 0, top + second, sel >= games ? sel - games : -1, "l", false, "");
        }
    }
    else
    {
        std::vector<const App *> all = m.games;
        all.insert(all.end(), m.apps.begin(), m.apps.end());
        draw_grid(gfx, all, games, 154 - lib_y_, sel, "l", false, tr("Emulators and Apps"));
    }
    gfx.pop_clip();
}

std::string Store::version_line(const App &a) const
{
    const std::string v = inst_v(a.id);
    if (v.empty() || v == "?") return kind_word(a);
    return trf("Version {version}", {{"version", v.substr(version_start(v))}});
}

/* A game or an app as a row of a list: its picture, its name, a line under it, a word at the right. */
void Store::draw_app_line(Gfx &gfx, const App &a, float x, float y, float w, float k, const std::string &sub, const std::string &right)
{
    draw_line(gfx, x, y, w, 116, k);
    x += 6 * k;
    if (tall(a)) draw_art(gfx, a, x + 27, y + 15, 58, 86, 8);
    else draw_art(gfx, a, x + 27, y + 29, 58, 58, 12);
    const float rw = right.empty() ? 0.f : body_w(gfx, 500, 19, right) + 30;
    const float tw = w - 107 - 27 - rw;
    body(gfx, 500, 22, x + 107, y + 43.5f, C(kFrost), fit(gfx, body_font(500), 22 * kBodyK, tw, a.name));
    body(gfx, 400, 18, x + 107, y + 73, C(kMuted), fit(gfx, body_font(400), 18 * kBodyK, tw, sub));
    if (!right.empty()) body(gfx, 500, 19, x + w - 27, y + 58, C(kMuted), right, Align::Right);
}

void Store::draw_wide40(Gfx &gfx, const App &a, float x, float y, float w, float h, float k)
{
    const float z = 1 + 0.04f * k, cw = w * z, ch = h * z, cx = x - (cw - w) / 2, cy = y - (ch - h) / 2 - 7 * k;
    focus_shape(gfx, cx, cy, cw, ch, 12, k);
    Texture *t = pic(a, PicWide);
    if (!t)
    {
        /* No wide art: its icon on a card of its colour. */
        gfx.panel(cx, cy, cw, ch, C(0x141F33), 0.7f, 12, C(kFrost, 0.1f), 1.f);
        draw_art(gfx, a, cx + cw / 2 - ch * 0.31f, cy + ch * 0.19f, ch * 0.62f, ch * 0.62f, 14);
    }
    else
    {
        float uv[4];
        cover_uv(t, cw, ch, float(a.banner_x) / 100.f, float(a.banner_y) / 100.f, 1.f, uv);
        gfx.image_part(t, cx, cy, cw, ch, uv, {}, 12);
        if (Texture *l = pic(a, PicLogo))
        {
            const float as = float(l->width) / float(std::max(1, l->height));
            float lw = cw * 0.56f, lh = lw / as;
            if (lh > ch * 0.36f) { lh = ch * 0.36f; lw = lh * as; }
            if (vfade_) gfx.image(vfade_, cx, cy + ch * 0.35f, cw, ch * 0.65f, C(0x05080D, 0.62f), 12);
            gfx.image(l, cx + 18, cy + ch - lh - 16, lw, lh);
        }
    }
    const std::string b = badge_of(a);
    if (!b.empty() && b != tr("Installed")) draw_badge(gfx, cx + 10, cy + 10, b);
}

/* ---- Cover Flow ----------------------------------------------------------------------------- */

void Store::draw_case(Gfx &gfx, const App &a, float d, float alpha)
{
    if (alpha <= 0.003f) return;
    const At p = at_of(d);
    const float n = std::fabs(d), t = std::min(1.f, n);
    const float lit = 1 - std::min(0.35f, t * 0.12f + std::max(0.f, n - 1) * 0.05f);
    const bool blue = prefs_.case_color == 1;
    const Color plate = blue ? C(0x0A3FA8) : C(0x141518), edge = blue ? C(0x3E78E6) : C(0x3B3F46);
    const Color wall = blue ? C(0x2A62D0) : C(0x3A3D43), wall2 = blue ? C(0x08307F) : C(0x16171A);
    auto dim = [&](Color c, float al) { return Color{c.r * lit, c.g * lit, c.b * lit, c.a * al}; };
    const float x0 = -kCaseW / 2, x1 = kCaseW / 2, y0 = kCaseTop, y1 = kCaseTop + kCaseH, r0 = y1, r1 = y1 + kReflect;
    Corner q[4];
    /* The sides that can be seen: one at most, the one turned to the viewer. */
    for (int side = 0; side < 2; ++side)
    {
        const float sx = side ? x1 : x0;
        const Corner f = corner(p, sx, y0, 0), b = corner(p, sx, y0, -kDepth);
        const float out = side ? b.x - f.x : f.x - b.x;
        if (out <= 0.05f) continue;
        constexpr int strips = 4; /* shaded from the front to the back */
        for (int i = 0; i < strips; ++i)
        {
            const float za = -kDepth * float(i) / strips, zb = -kDepth * float(i + 1) / strips, m = (float(i) + 0.5f) / strips;
            const Color c{wall.r + (wall2.r - wall.r) * m, wall.g + (wall2.g - wall.g) * m, wall.b + (wall2.b - wall.b) * m, 1};
            const float yt = y0 + 6, yb = y1 - 6;
            q[0] = corner(p, sx, yt, side ? za : zb);
            q[1] = corner(p, sx, yt, side ? zb : za);
            q[2] = corner(p, sx, yb, side ? zb : za);
            q[3] = corner(p, sx, yb, side ? za : zb);
            gfx.quad3d(nullptr, q, kDepth / strips, kCaseH - 12, dim(c, alpha), 0, false, false);
            q[0] = corner(p, sx, r0 + 6, side ? za : zb);
            q[1] = corner(p, sx, r0 + 6, side ? zb : za);
            q[2] = corner(p, sx, r1, side ? zb : za);
            q[3] = corner(p, sx, r1, side ? za : zb);
            gfx.quad3d(nullptr, q, kDepth / strips, kReflect - 6, dim(c, 0.40f * alpha), 0, true, false);
        }
    }
    /* What's on the front: the cover, or the icon on a card of its colour. */
    Texture *cover = pic(a, PicCoverBig);
    if (!cover) cover = pic(a, PicCover);
    Texture *icon = cover ? nullptr : pic(a, PicIcon);
    Color card = hsl(218, 0.44f, 0.19f);
    if (icon && icon->has_tint)
    {
        float hue = 0, sat = 0;
        hue_of(icon->tint, hue, sat);
        card = hsl(hue, std::clamp(sat, 0.3f, 0.6f), 0.19f);
    }
    const float ix0 = x0 + kCaseRim, ix1 = x1 - kCaseRim, iy0 = y0 + kCaseRim, iy1 = y1 - kCaseRim, ih = iy1 - iy0, iw = ix1 - ix0;
    float uv[4] = {0, 0, 1, 1};
    if (cover) cover_uv(cover, iw, ih, 0.5f, 0.5f, 1.f, uv);

    /* Its reflection on the floor, the whole case upside down, fading out. */
    {
        const float al = 0.42f * alpha, side_al = 0.39f * alpha;
        face(p, x0, r0, x1, r0 + kCaseRim, 0, q);
        gfx.quad3d(nullptr, q, kCaseW, kCaseRim, dim(edge, al * 0.9f), 0, false, false);
        for (int s = 0; s < 2; ++s)
        {
            face(p, s ? x1 - kCaseRim : x0, r0 + kCaseRim, s ? x1 : x0 + kCaseRim, r1, 0, q);
            gfx.quad3d(nullptr, q, kCaseRim, kReflect - kCaseRim, dim(plate, side_al), 0, true, false);
        }
        face(p, ix0, r0 + kCaseRim, ix1, r1, 0, q);
        const float part = (kReflect - kCaseRim) / ih;
        if (cover)
        {
            const float ruv[4] = {uv[0], uv[3] - (uv[3] - uv[1]) * part, uv[2], uv[3]};
            gfx.quad3d(cover, q, iw, kReflect - kCaseRim, dim({1, 1, 1, 1}, side_al), 0, true, true, ruv);
        }
        else
            gfx.quad3d(nullptr, q, iw, kReflect - kCaseRim, dim(card, side_al), 0, true, false);
    }
    /* The case, then what's on it. */
    face(p, x0, y0, x1, y1, 0, q);
    gfx.panel3d(q, kCaseW, kCaseH, 0, dim(plate, alpha), 1.f, 12, dim(edge, alpha), 1.5f, 0, 0);
    face(p, ix0, iy0, ix1, iy1, 0, q);
    if (cover)
        gfx.quad3d(cover, q, iw, ih, dim({1, 1, 1, 1}, alpha), 7, false, false, uv);
    else
    {
        gfx.quad3d(nullptr, q, iw, ih, dim(card, alpha), 7, false, false);
        const float s = iw * 0.62f, cy = iy0 + ih * 0.40f;
        if (icon)
        {
            face(p, -s / 2, cy - s / 2, s / 2, cy + s / 2, 0, q);
            gfx.quad3d(icon, q, s, s, dim({1, 1, 1, 1}, alpha), 26, false, false);
        }
        const auto lines = wrap(gfx, body_font(700), 28 * kBodyK, iw - 40, a.name, 3);
        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            const float ly = icon ? cy + s / 2 + 58 + float(i) * 36 : iy0 + ih / 2 + (float(i) - float(lines.size() - 1) / 2) * 36;
            gfx.text_mapped(body_font(700), 28 * kBodyK, lines[i], dim(C(kFrost), alpha), Align::Center,
                            [&](float tx, float ty) { return corner(p, tx, ly + ty, 0); });
        }
    }
}

void Store::draw_flow(Gfx &gfx, const std::vector<const App *> &list)
{
    const int n = int(list.size());
    if (!n) return;
    const float W = gfx.design_w(), f = flow_f();
    /* The furthest first, so each one stands in front of the next one out. */
    std::vector<int> order;
    for (int i = std::max(0, int(std::floor(flow_x_)) - 7); i <= std::min(n - 1, int(std::ceil(flow_x_)) + 7); ++i) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return std::fabs(float(a) - flow_x_) > std::fabs(float(b) - flow_x_); });
    for (int i : order)
    {
        const float d = float(i) - flow_x_;
        draw_case(gfx, *list[std::size_t(i)], d, clamp01(6.5f - std::fabs(d)));
    }
    /* The light round the one in front, once the row has landed. */
    if (flow_glow_ > 0.01f && !page_open_)
    {
        const float x = (kMidX - kCaseW / 2) * f;
        gfx.panel(x, kCaseTop * f, kCaseW * f, kCaseH * f, {0, 0, 0, 0}, 1.f, 12 * f, tone(0.95f * flow_glow_), 0, 9 * f);
        gfx.panel(x, kCaseTop * f, kCaseW * f, kCaseH * f, {0, 0, 0, 0}, 1.f, 12 * f, tone(0.75f * flow_glow_), 0, 26 * f);
    }
    const App &a = *list[std::size_t(std::clamp(int(std::lround(flow_x_)), 0, n - 1))];
    float px = 48;
    while (px > 30 && head_w(gfx, px, a.name) > W - 420) px -= 2;
    head(gfx, px, W / 2, 863.6f * f, C(kFrost), fit(gfx, Font::ExtraBold, px * kHeadK, W - 360, a.name), Align::Center);
    /* Under it: whether it's ready, and its console. */
    bool up = false;
    state_of(a, &up);
    const JobState job = engine().job();
    const bool busy = job.phase == Phase::Working && job.app_id == a.id, ready = game_ready(a);
    const std::string word = busy ? primary_word(a) : up ? tr("Update Ready") : ready ? tr("Ready to Play") : tr("Needs Your Game Files");
    const Ico wi = busy ? Ico::Downloads : up ? Ico::Update : ready ? Ico::Ready : Ico::GameFiles;
    const ConsoleName *c = console_name(a.console);
    const std::string cn = c ? std::string(tr(c->name)) : std::string();
    const float w1 = 36 + body_w(gfx, 400, 25, word), w2 = cn.empty() ? 0.f : 36 + 38 + body_w(gfx, 400, 25, cn);
    float x = W / 2 - (w1 + w2) / 2;
    ico(gfx, wi, x + 13, 922.7f * f, 26, tone());
    x += 36;
    x += body(gfx, 400, 25, x, 922.7f * f, C(kSoft), word);
    if (!cn.empty())
    {
        x += 36;
        ico(gfx, Ico::Games, x + 14, 922.7f * f, 28, tone());
        body(gfx, 400, 25, x + 38, 922.7f * f, C(kSoft), cn);
    }
}

void Store::draw_empty(Gfx &gfx, Ico i, const std::string &title, const std::string &sub, const std::string &button, float k)
{
    const float cx = gfx.design_w() / 2, cy = 440;
    gfx.panel(cx - 64, cy - 64, 128, 128, C(kFrost, 0.06f), 1.f, 64, C(kFrost, 0.12f), 1.f);
    ico(gfx, i, cx, cy, 60, C(kSoft));
    head(gfx, 42, cx, cy + 118, C(kFrost), title, Align::Center);
    body(gfx, 400, 22, cx, cy + 168, C(kMuted), sub, Align::Center);
    if (!button.empty())
    {
        const float w = button_w(gfx, button, Ico::BtnCross, true);
        draw_button(gfx, cx - w / 2, cy + 216, button, Ico::BtnCross, true, k);
    }
}
} // namespace recomp
