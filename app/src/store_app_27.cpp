/* RecompStore 2.7 - the new look's pieces: the aurora under every screen, the brand gradient and
 * the wordmark, the shade along the top and the bar along the bottom, Discover's frosted edges (the
 * next row peeking up under them), and an install's icon flying up to Downloads.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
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

} // namespace recomp
