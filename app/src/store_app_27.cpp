/* RecompStore 2.7 - the new look's pieces: the aurora under every screen, the brand gradient and
 * the wordmark, the shade along the top and the bar along the bottom, Discover's frosted edges (the
 * next row peeking up under them), and an install's icon flying up to Downloads.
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

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
using Sfx = porpoise::sound::Effect;
using namespace layout;

namespace
{
/* The aurora's lights: where each starts, how big, how fast it rises, its sway, and its colour
 * (cyan and blue in turn). Fixed, so it looks the same every time the store opens. */
struct Light
{
    float x, y, r, speed, phase;
    bool blue;
};
const Light *lights()
{
    static Light l[8];
    static bool made = false;
    if (!made)
    {
        unsigned s = 0x27u;
        auto rnd = [&]() {
            s = s * 1664525u + 1013904223u;
            return float((s >> 8) & 0xFFFFFF) / float(0x1000000);
        };
        for (int i = 0; i < 8; ++i)
            l[i] = {rnd(), 0.6f + rnd() * 0.7f, 0.22f + rnd() * 0.22f, 0.000035f + rnd() * 0.00005f, rnd() * 6.28f, (i % 2) == 1};
        made = true;
    }
    return l;
}

Color mix(Color a, Color b, float t)
{
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
} // namespace

float Store::ent(float delay, float dur) const
{
    if (prefs_.reduced_motion) return 1.f;
    return clamp01((ent_t_ - delay) / dur);
}

void Store::draw_aurora(Gfx &gfx, float alpha)
{
    const float W = gfx.design_w(), H = gfx.design_h();
    /* Black, with deep navy rising from below the bottom edge. */
    gfx.panel(0, 0, W, H, C(0x000000, alpha), 1.f, 0);
    gfx.blob(W / 2, H * 1.2f, W * 1.2f * 2.f * 0.6f * 1.5f, H * 0.9f * 2.f * 0.6f * 1.7f, C(0x0B1D2E, alpha));
    /* The lights: each rises from under the screen to above it; its brightness rises and falls with
     * the trip (a sine), so it's never there at either end and never pops in or out. Still with
     * Reduce motion (where they stand a few seconds in). */
    const float ms = (prefs_.reduced_motion ? 4.f : time_) * 1000.f;
    const Light *l = lights();
    for (int i = 0; i < 8; ++i)
    {
        float ph = std::fmod(l[i].y * 0.66f + ms * l[i].speed * 0.66f, 1.f);
        if (ph < 0) ph += 1.f;
        const float y = 1.25f - ph * 1.5f;
        const float a = std::pow(std::sin(3.14159265f * ph), 1.6f) * 0.26f;
        const float x = l[i].x + std::sin(ms * 0.00035f + l[i].phase) * 0.09f;
        const float r = l[i].r * W;
        if (a > 0.003f)
            gfx.blob(x * W, y * H, r * 2.1f, r * 2.1f, C(l[i].blue ? kBrandBlue : kCyan, a * alpha));
    }
    /* A little darker at the top and more at the bottom, so words read on it. */
    if (vfade_)
    {
        const float flip[4] = {0, 1, 1, 0};
        gfx.image_part(vfade_, 0, 0, W, H * 0.4f, flip, C(0x000000, 0.12f * alpha));
        gfx.image(vfade_, 0, H * 0.4f, W, H * 0.6f, C(0x000000, 0.4f * alpha));
    }
}

void Store::draw_head_shade(Gfx &gfx)
{
    /* Always there (0.8 at the top, gone 170 down); deeper and longer once something has scrolled
     * under it (0.94, 220 down). */
    if (!vfade_) return;
    const float flip[4] = {0, 1, 1, 0};
    const float d = head_deep_;
    /* (2.7.1) Only the gradient: a flat band on top of it left a line across the screen. */
    gfx.image_part(vfade_, 0, 0, gfx.design_w(), 170 + 50 * d, flip, C(kInk, 0.8f + 0.14f * d));
}

void Store::draw_hint_band(Gfx &gfx)
{
    /* (2.7) The bar behind the button hints: frosted dark glass across the bottom, a fine line along
     * its top. Nothing is laid out under it (the pages and lists stop above it). */
    const float W = gfx.design_w(), H = gfx.design_h(), top = H - 84;
    if (vfade_)
        gfx.image(vfade_, 0, top - 26, W, 26, C(kInk, 0.35f));
    gfx.panel(0, top, W, 84, C(kInk, 0.62f), 1.f, 0);
    gfx.blob(W / 2, H + 30, W * 1.4f, 200, C(kBrandBlue, 0.10f));
    gfx.panel(0, top, W, 1.25f, C(kFrost, 0.10f), 1.f, 0);
}

void Store::grad_text(Gfx &gfx, Font f, float size, float x, float cy, float alpha, const std::string &s, float spacing)
{
    /* The gradient runs over the letters' own height (a capital's top to its foot): eight slices,
     * each in its colour, the first and last running on past the letters (descenders, accents). */
    const float w = gfx.measure(f, size, s, spacing);
    const float top = cy - size * 0.40f, bottom = cy + size * 0.40f;
    const int n = 8;
    const Color c0 = C(kCyan, alpha), c1 = C(kBrandBlue, alpha);
    for (int i = 0; i < n; ++i)
    {
        const float y0 = i == 0 ? cy - size : top + (bottom - top) * float(i) / float(n);
        const float y1 = i == n - 1 ? cy + size : top + (bottom - top) * float(i + 1) / float(n);
        gfx.push_clip(x - size, y0, w + size * 2, y1 - y0);
        gfx.text_mid(f, size, x, cy, mix(c0, c1, (float(i) + 0.5f) / float(n)), Align::Left, s, spacing);
        gfx.pop_clip();
    }
}

void Store::draw_wordmark(Gfx &gfx, float x, float cy, float size, float alpha, bool centre)
{
    /* "Recomp" in white, "Store" in the brand gradient, set tight. */
    const float sp = -size * 0.012f;
    const float w1 = gfx.measure(Font::ExtraBold, size, "Recomp", sp), w2 = gfx.measure(Font::ExtraBold, size, "Store", sp);
    if (centre) x -= (w1 + w2) / 2;
    gfx.text_mid(Font::ExtraBold, size, x, cy, C(kFrost, alpha), Align::Left, "Recomp", sp);
    grad_text(gfx, Font::ExtraBold, size, x + w1, cy, alpha, "Store", sp);
}

void Store::note_icon(Gfx &gfx, const std::string &id, float x, float y, float s)
{
    /* Where it lands on the screen: the layer's move and the content's scale (other tabs) applied. */
    float dx = 0, dy = 0, fade = 1;
    gfx.get_layer(dx, dy, fade);
    const float sc = gfx.look().content_scale;
    IconAt &at = icon_at_[id];
    at.x = gfx.design_w() / 2 + (x - gfx.design_w() / 2) * sc + dx;
    at.y = gfx.design_h() / 2 + (y - gfx.design_h() / 2) * sc + dy;
    at.s = s * sc;
    at.frame = frame_no_;
}

void Store::launch_fly(const App &a)
{
    if (prefs_.reduced_motion) { dl_pulse_ = 1; return; }
    Fly f;
    f.id = a.id;
    auto it = icon_at_.find(a.id);
    if (it != icon_at_.end() && frame_no_ - it->second.frame <= 3 && it->second.s > 4)
    {
        f.x = it->second.x;
        f.y = it->second.y;
        f.s = it->second.s;
    }
    else
    {
        f.s = 160;
        f.x = gfx_ ? gfx_->design_w() / 2 - f.s / 2 : 880;
        f.y = 540 - f.s / 2;
    }
    /* Several at once (Update all): one after another, a moment apart. */
    int waiting = 0;
    for (const Fly &o : flies_) waiting += o.t < 0.05f ? 1 : 0;
    f.t = -0.08f * float(waiting);
    flies_.push_back(f);
}

void Store::draw_flies(Gfx &gfx)
{
    /* Up in an arc to the Downloads pill's arrow, shrinking, a faint trail behind; it lands with a
     * glow in the pill. */
    const float tx = dl_pill_x_ + 7 + 17, ty = 76;
    for (const Fly &f : flies_)
    {
        if (f.t <= 0) continue;
        const App *a = find(f.id);
        Texture *icon = a ? art(*a).icon : nullptr;
        for (int ghost = 2; ghost >= 0; --ghost)
        {
            const float p = clamp01((f.t - 0.035f * float(ghost)) / 0.75f);
            if (p <= 0) continue;
            const float e = p < 0.5f ? 4 * p * p * p : 1 - std::pow(-2 * p + 2, 3.f) / 2;
            const float sx = f.x + f.s / 2, sy = f.y + f.s / 2;
            const float cx = (sx + tx) / 2, cy = std::min(sy, ty) - 180;
            const float u = 1 - e;
            const float x = u * u * sx + 2 * u * e * cx + e * e * tx, y = u * u * sy + 2 * u * e * cy + e * e * ty;
            const float s = f.s + (34 - f.s) * e;
            const float al = (p > 0.82f ? (1 - p) / 0.18f : 1.f) * (ghost == 0 ? 1.f : 0.22f / float(ghost));
            if (ghost == 0)
                gfx.blob(x, y, s * 2.2f, s * 2.2f, glow_of(icon, 0.45f * al));
            if (icon)
                gfx.image(icon, x - s / 2, y - s / 2, s, s, {1, 1, 1, al}, s * 0.22f);
            else
                gfx.panel(x - s / 2, y - s / 2, s, s, C(kCyan, 0.8f * al), 1.f, s * 0.22f);
        }
    }
}

void Store::draw_soft_band(Gfx &gfx, const std::vector<DLine> &lines, float y0, float y1, bool down, float k)
{
    if (y1 - y0 < 2 || k <= 0.01f) return;
    /* Discover's lines as they'd be drawn there, blurred: each picture drawn a few times round a
     * small circle and averaged (each copy at 1/n over the ones before), more blur further in; the
     * words once, faint. Then the glass: darker further in, a breath of the brand's colours. */
    const int bands = 5;
    const float W = gfx.design_w();
    for (int b = 0; b < bands; ++b)
    {
        const float a0 = y0 + (y1 - y0) * float(b) / float(bands), a1 = y0 + (y1 - y0) * float(b + 1) / float(bands);
        const float depth = down ? (float(b) + 0.5f) / float(bands) : 1.f - (float(b) + 0.5f) / float(bands);
        const float r = (2.f + 16.f * depth) * k;
        /* Words: under the bottom edge, fading as they go deeper (none under the bar: it reads over
         * nothing but the pictures' colours). */
        const float words = down ? 0.95f * std::pow(1.f - depth, 1.5f) + 0.05f : 0.f;
        gfx.push_clip(0, a0, W, a1 - a0);
        /* (2.7.1) Spread over two rings (the middle, six at half the radius, six at all of it), and
         * only ever a few pixels: further down, a picture that's blurred already (the icon's frosted
         * copy, a banner's) does the rest, so no separate copies show. */
        auto blurred = [&](float rad, auto &&draw_at) {
            int n = 0;
            for (int t = 0; t < 13; ++t)
            {
                const bool inner = t >= 1 && t <= 6;
                const float ang = float(t) * 1.0471976f + (inner ? 0.5236f : 0.f);
                const float rr = t == 0 ? 0.f : inner ? rad * 0.5f : rad;
                ++n;
                draw_at(std::cos(ang) * rr, std::sin(ang) * rr, 1.f / float(n));
            }
        };
        const float soft_r = std::min(r, 6.f); /* on a picture that's sharp */
        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            const DLine &L = lines[i];
            const float sy = kDiscTop + L.y - dscroll_;
            if (sy + L.h + 80 < a0 || sy - L.head > a1) continue;
            const int line_no = int(i);
            const float in = soft_entrance(line_no);
            if (in <= 0.01f) continue;
            if (L.head > 0 && words > 0.01f)
                gfx.text_mid(Font::Bold, 24, kL, sy - L.head + 16, C(kFrost, words * in), Align::Left, L.title);
            if (L.kind == 0 || L.kind == 4)
            {
                const App *a = L.items.empty() ? nullptr : L.items[std::size_t(L.kind == 0 ? std::clamp(slide_, 0, int(L.items.size()) - 1) : 0)];
                Art *t = a ? &art(*a) : nullptr;
                Texture *pic = t ? (t->blur ? t->blur : t->hero) : nullptr;
                const float h = L.h;
                blurred(pic && t && pic == t->blur ? 3.f + 5.f * depth : soft_r, [&](float ox, float oy, float al) {
                    if (pic)
                    {
                        float uv[4];
                        cover_uv(pic, kW, h, 0.5f, 0.5f, 1.f, uv);
                        gfx.image_part(pic, kL + ox, sy + oy, kW, h, uv, {0.7f, 0.7f, 0.7f, al * in}, 36);
                    }
                    else
                        gfx.panel(kL + ox, sy + oy, kW, h, C(kMidnight, al * in), 1.f, 36);
                });
                continue;
            }
            if (L.kind == 5)
            {
                const float bw = (kW - kTileGap * float(L.count() - 1)) / float(std::max(1, L.count()));
                for (int c = 0; c < L.count(); ++c)
                    gfx.panel(item_x(L, c, 0), sy, bw, L.h, C(kFrost, 0.07f * in), 1.f, 20);
                continue;
            }
            const int n = int(L.items.size());
            const int col = line_no == row_ ? std::clamp(col_, 0, n - 1) : (line_no < int(dcols_.size()) ? std::clamp(dcols_[std::size_t(line_no)], 0, n - 1) : 0);
            const int first = line_first(L, col);
            const int shown = L.kind == 1 ? 7 : L.kind == 3 ? 3 : n;
            for (int c = first; c < n && c < first + shown; ++c)
            {
                const App &a = *L.items[std::size_t(c)];
                Art &t = art(a);
                const float x = item_x(L, c, first);
                if (L.kind == 3)
                {
                    const float ww = kWideW, hh = kWideH;
                    Texture *pic = t.blur ? t.blur : t.hero ? t.hero : t.icon;
                    blurred(pic && pic == t.blur ? 3.f + 5.f * depth : soft_r, [&](float ox, float oy, float al) {
                        if (pic)
                        {
                            float uv[4];
                            cover_uv(pic, ww, hh, 0.5f, 0.5f, 1.f, uv);
                            gfx.image_part(pic, x + ox, sy + oy, ww, hh, uv, {1, 1, 1, al * in}, 28);
                        }
                        else
                            gfx.panel(x + ox, sy + oy, ww, hh, C(0x16233A, al * in), 1.f, 28);
                    });
                    if (words > 0.01f)
                        gfx.text_mid(Font::SemiBold, 21, x, sy + hh + 27, C(kFrost, words * in), Align::Left, fit(gfx, Font::SemiBold, 21, ww, a.name));
                    continue;
                }
                const float s = kTile;
                /* The icon's own frosted copy below the top slice (the sharp one there, barely moved). */
                Texture *soft = b > 0 ? soft_icon(a) : nullptr;
                Texture *pic = soft ? soft : t.icon;
                blurred(soft ? 3.f + 5.f * depth : std::min(soft_r, 3.f), [&](float ox, float oy, float al) {
                    if (pic)
                        gfx.image(pic, x + ox, sy + oy, s, s, {1, 1, 1, al * in}, 28);
                    else
                        gfx.panel(x + ox, sy + oy, s, s, C(0x16233A, al * in), 1.f, 28);
                });
                if (words > 0.01f)
                {
                    gfx.text_mid(Font::SemiBold, 21, x, sy + s + 27, C(kFrost, words * in), Align::Left, fit(gfx, Font::SemiBold, 21, s + 20, a.name));
                    gfx.text_mid(Font::Regular, 17, x, sy + s + 55, C(kMuted, words * in), Align::Left, fit(gfx, Font::Regular, 17, s + 20, tile_line(a, nullptr)));
                }
            }
        }
        gfx.pop_clip();
    }
    /* The glass over it. */
    if (vfade_)
    {
        const float flip[4] = {0, 1, 1, 0};
        if (down)
            gfx.image(vfade_, 0, y0, W, y1 - y0, C(kInk, 0.80f * k));
        else
            gfx.image_part(vfade_, 0, y0, W, y1 - y0, flip, C(kInk, 0.80f * k));
    }
    const float edge = down ? y1 + 20 : y0 - 20;
    gfx.blob(W / 2, edge, W * 1.5f, (y1 - y0) * 1.6f, C(kCyan, 0.07f * k));
    gfx.blob(W * 0.3f, edge, W * 0.9f, (y1 - y0) * 1.3f, C(kBrandBlue, 0.08f * k));
}
Store::PageSlide Store::page_slide() const
{
    /* (2.7.1) The page coming in from the right with depth: its art drifts 160 in, the panel 520,
     * the left column 300, each fading in as it comes, a little after one another (Ruben's "Slide").
     * Closing: everything fades together (page_t_). */
    PageSlide s;
    const float k = ease_out(page_t_);
    /* Closing, it clears a little quicker than it fades, so the store underneath reads sooner. */
    s.bg_a = s.left_a = s.panel_a = page_open_ ? k : std::pow(k, 1.5f);
    if (!page_open_ || open_t_ >= 1.2f || prefs_.reduced_motion) return s;
    auto e = [](float q) { q = clamp01(q); return 1 - std::pow(1 - q, 4.f); }; /* about cubic-bezier(.2,.8,.2,1) */
    auto seg = [&](float t, float delay, float dur) { return e((t - delay) / dur); };
    const float b = seg(open_t_, 0.08f, 0.76f), p = seg(open_t_, 0.16f, 0.68f), l = seg(open_t_, 0.26f, 0.68f);
    s.bg_dx = 160 * (1 - b), s.bg_a = b;
    s.panel_dx = 520 * (1 - p), s.panel_a = p;
    s.left_dx = 300 * (1 - l), s.left_a = l;
    s.panel_dx_was = 520 * (1 - seg(open_t_ - 1.f / 60.f, 0.16f, 0.68f));
    return s;
}

Store::StoreUnder Store::store_under() const
{
    /* (2.7.1) The store under a page: sliding off to the left as the page comes in (0.62 s, eased in
     * and out), hidden once the page covers it, fading back in as the page closes. */
    StoreUnder u;
    if (prefs_.reduced_motion) { u.a = page_t_ > 0.99f ? 0.f : 1.f - page_t_; return u; }
    if (page_open_)
    {
        if (open_t_ < 0.62f)
        {
            const float q = open_t_ / 0.62f;
            const float e = q < 0.5f ? 4 * q * q * q : 1 - std::pow(-2 * q + 2, 3.f) / 2;
            u.dx = -420 * e;
            /* Fading a little ahead of its slide, so the two screens never sit on top of each other
             * at half strength. */
            const float f = 1.f - clamp01(open_t_ / 0.45f);
            u.a = f * f;
        }
        else
            u.a = page_t_ > 0.99f || open_t_ < 9 ? 0.f : 1.f - page_t_;
        return u;
    }
    if (close_t_ < 0.34f)
        u.a = 0.4f + 0.6f * ease_out(close_t_ / 0.34f);
    return u;
}

porpoise::ui::Texture *Store::soft_icon(const App &a)
{
    /* (2.7.1) The icon blurred where it's decoded (as the backdrop's art is), small: drawn big it
     * stays smooth. Asked for the first time it's needed. */
    Art &t = art(a);
    if (!gfx_ || t.icon_file.empty()) return nullptr;
    if (!t.soft && !t.soft_asked)
    {
        t.soft_asked = true;
        t.soft_wait = true;
    }
    if (!t.soft && t.soft_wait)
        t.soft = gfx_->texture_file_async(t.icon_file + "#blur", &t.soft_wait, 64);
    return t.soft;
}
} // namespace recomp
