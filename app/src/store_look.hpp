/* RecompStore - the 4.0 look, after RecompLauncher's Big Picture: its colours, type sizes and the
 * grid every screen is laid out on. Sizes here are the design's (a 1920x1080 space, text in CSS
 * pixels); store_app_40.cpp draws the pieces.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "store_ui.hpp"

#include <string>

namespace recomp::sui
{
#include "store_icons.inc"

/* The page: 96 in at each side, the bar at the top, the button hints along the bottom. */
inline constexpr float kX = 96, kFootH = 92, kTopEnd = 124, kTopFade = 34;
/* How large it all is (Customization > Interface Size): the design's own size, or smaller on a
 * larger page. page_w() and foot_y() are the page between its sides, and where the hints start. */
inline float canvas_w = 1920, canvas_h = 1080;
inline float page_w() { return canvas_w - 2 * kX; }
inline float foot_y() { return canvas_h - kFootH; }
/* Tiles: a game's tall cover is 2 to 3, everything else a square icon. As many across as fit at
 * about the size of the design's (seven). */
inline constexpr float kGridTop = 362, kColGap = 30.1667f;
inline int cols() { return int((page_w() + kColGap) / 251.1667f + 0.5f); }
inline float col_step() { return (page_w() + kColGap) / float(cols()); }
inline float col_w() { return col_step() - kColGap; }
inline float cover_h() { return col_w() * 1.4977f; }

/* Text sizes are CSS pixels; Gfx measures a font by its line box (ascent to descent). */
inline constexpr float kBodyK = 1.2f, kHeadK = 1.088f;
inline porpoise::ui::Font body_font(int weight)
{
    using porpoise::ui::Font;
    return weight >= 700 ? Font::Bold : weight >= 600 ? Font::SemiBold : Font::Regular;
}
/* 500 and 800 have no cut of their own: the one below, a little heavier. */
inline float body_heavy(int weight) { return weight == 500 ? 0.022f : weight >= 800 ? 0.03f : 0.f; }

/* Text in Figtree, centred on cy. Returns its width. */
inline float body(porpoise::ui::Gfx &gfx, int weight, float px, float x, float cy, Color c, const std::string &s,
                  porpoise::ui::Align align = porpoise::ui::Align::Left, float spacing = 0)
{
    return gfx.text_mid(body_font(weight), px * kBodyK, x, cy, c, align, s, spacing, body_heavy(weight));
}
inline float body_w(porpoise::ui::Gfx &gfx, int weight, float px, const std::string &s, float spacing = 0)
{
    return gfx.measure(body_font(weight), px * kBodyK, s, spacing);
}
/* Headings in Archivo, a little tight. */
inline float head(porpoise::ui::Gfx &gfx, float px, float x, float cy, Color c, const std::string &s,
                  porpoise::ui::Align align = porpoise::ui::Align::Left)
{
    return gfx.text_mid(porpoise::ui::Font::ExtraBold, px * kHeadK, x, cy, c, align, s, -px * 0.02f);
}
inline float head_w(porpoise::ui::Gfx &gfx, float px, const std::string &s)
{
    return gfx.measure(porpoise::ui::Font::ExtraBold, px * kHeadK, s, -px * 0.02f);
}

/* A soft shadow under a box, dy down (what's drawn over it covers the middle). */
void soft_shadow(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float r, float dy, float blur, float a);
/* In capitals, where the letters have them. */
std::string caps(const std::string &s);

inline Color hsl(float h, float s, float l, float a = 1)
{
    const float c = (1 - std::fabs(2 * l - 1)) * s, hp = h / 60.f;
    const float x = c * (1 - std::fabs(hp - 2 * float(int(hp / 2)) - 1)), m = l - c / 2;
    float r = 0, g = 0, b = 0;
    switch (int(hp) % 6)
    {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
    }
    return {r + m, g + m, b + m, a};
}

/* A colour's hue (0..360) and saturation, from the tint worked out as a picture loads. */
inline void hue_of(std::uint32_t rgb, float &h, float &s)
{
    const float r = float((rgb >> 16) & 255) / 255.f, g = float((rgb >> 8) & 255) / 255.f, b = float(rgb & 255) / 255.f;
    const float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
    const float full = 1 - std::fabs(mx + mn - 1); /* the most colour there is at this lightness */
    h = 0;
    s = full > 0.0001f ? std::min(1.f, d / full) : 0;
    if (d < 0.0001f) return;
    if (mx == r) h = (g - b) / d;
    else if (mx == g) h = (b - r) / d + 2;
    else h = (r - g) / d + 4;
    h *= 60;
    if (h < 0) h += 360;
}

/* A console by RecompLauncher's id: its name, and the colour of its dot. "" and 0 when it isn't one. */
struct ConsoleName
{
    const char *id, *name;
    std::uint32_t dot;
};
inline const ConsoleName *console_name(const std::string &id)
{
    static const ConsoleName all[] = {
        {"n64", "Nintendo 64", 0xE5484D},  {"x360", "Xbox 360", 0x5CC22C},     {"xbox", "Xbox", 0x2FA84F},
        {"xone", "Xbox One", 0x0B8F52},    {"xseries", "Xbox Series X|S", 0x107C10}, {"ps1", "PlayStation", 0x9AA4B2},
        {"ps2", "PlayStation 2", 0x3D7DD8}, {"ps3", "PlayStation 3", 0x5B8DEF}, {"ps4", "PlayStation 4", 0x2F6FE0},
        {"psp", "PSP", 0x5B6B8C},          {"vita", "PS Vita", 0x5C8DE6},      {"gc", "GameCube", 0x8B6CF0},
        {"wii", "Wii", 0x4FC3F7},          {"wiiu", "Wii U", 0x00A2C7},        {"switch", "Nintendo Switch", 0xE60012},
        {"switch2", "Nintendo Switch 2", 0xFF3B47}, {"3ds", "Nintendo 3DS", 0xD6262D}, {"ds", "Nintendo DS", 0xAAB4C2},
        {"gba", "Game Boy Advance", 0x6C63FF}, {"gb", "Game Boy", 0x9BBC0F},   {"gbc", "Game Boy Color", 0xF2C12E},
        {"snes", "Super Nintendo", 0xB38CF2}, {"nes", "NES", 0xC8102E},        {"vb", "Virtual Boy", 0xC4121B},
        {"genesis", "Sega Genesis", 0x1F6FD1}, {"s32x", "Sega 32X", 0xD4A017}, {"saturn", "Sega Saturn", 0x4F7CFF},
        {"dc", "Dreamcast", 0xFF8A3D},     {"gg", "Game Gear", 0x3B82C4},      {"pce", "TurboGrafx-16", 0xC25BD6},
        {"atari2600", "Atari 2600", 0xD36B2C}, {"arcade", "Arcade", 0xFF5FA2}, {"amiga", "Amiga", 0xE5762B},
        {"cdi", "CD-i", 0x2BB3A3},         {"pc", "PC", 0xA7B3C4},             {"mobile", N_("Mobile"), 0x7DD3A8},
        {"ps5", "PS5", 0xE8EDF3}};
    for (const ConsoleName &c : all)
        if (id == c.id) return &c;
    return nullptr;
}
} // namespace recomp::sui
