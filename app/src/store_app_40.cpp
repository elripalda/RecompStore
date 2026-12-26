/* RecompStore 4.0 - what every screen is made of, after RecompLauncher's Big Picture: the light
 * behind the page in the focused game's colour, its art, the top bar, tall covers for games and
 * square icons for everything else, buttons, chips, list rows, side sheets, and the hints along
 * the bottom. All sizes are the design's, in a 1920x1080 space.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"

#include <ctime>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;

void sui::soft_shadow(Gfx &gfx, float x, float y, float w, float h, float r, float dy, float blur, float a)
{
    /* The edge glow starts at 0.6 of its colour: the middle is filled the same, so there's no line. */
    gfx.panel(x, y + dy, w, h, {0, 0, 0, 0.6f * a}, 1.f, r, {0, 0, 0, a}, 0, blur);
}

/* Letters as capitals, for the small line over a name: Latin, Vietnamese and Cyrillic; others have none. */
std::string sui::caps(const std::string &s)
{
    const bool turkish = language() == Lang::Turkish;
    std::string o;
    for (std::size_t i = 0; i < s.size();)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const std::size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (n > 3 || i + n > s.size())
        {
            o.append(s, i, n);
            i += n;
            continue;
        }
        unsigned cp = n == 1 ? c : n == 2 ? c & 0x1Fu : c & 0x0Fu;
        for (std::size_t k = 1; k < n; ++k) cp = cp << 6 | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
        i += n;
        if (cp >= 'a' && cp <= 'z') cp = turkish && cp == 'i' ? 0x130 : cp - 32;
        else if (cp >= 0xE0 && cp <= 0xFE && cp != 0xF7) cp -= 0x20;
        else if (cp == 0x131) cp = 'I';
        else if (cp == 0xFF) cp = 0x178;
        else if ((cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E)) cp -= cp % 2 == 0;
        else if ((cp >= 0x100 && cp <= 0x177) || cp == 0x1A1 || (cp >= 0x1EA0 && cp <= 0x1EF9)) cp -= cp % 2 == 1;
        else if (cp == 0x1B0) cp = 0x1AF;
        else if (cp >= 0x430 && cp <= 0x44F) cp -= 0x20;
        else if (cp >= 0x450 && cp <= 0x45F) cp -= 0x50;
        if (cp < 0x80) o += char(cp);
        else if (cp < 0x800) { o += char(0xC0 | cp >> 6); o += char(0x80 | (cp & 0x3F)); }
        else { o += char(0xE0 | cp >> 12); o += char(0x80 | (cp >> 6 & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
    }
    return o;
}

/* ---- Pictures ------------------------------------------------------------------------- */

namespace
{
/* A strip of white whose opacity runs through stops (at, alpha), w or h long: a shade, drawn in a
 * colour over a game's art. */
Texture *ramp(Gfx &gfx, const std::vector<std::pair<float, float>> &stops, bool down)
{
    constexpr int n = 256;
    std::vector<std::uint8_t> px(std::size_t(n) * 4, 255);
    for (int i = 0; i < n; ++i)
    {
        const float t = (float(i) + 0.5f) / float(n);
        float a = stops.back().second;
        for (std::size_t s = 0; s + 1 < stops.size(); ++s)
            if (t >= stops[s].first && t <= stops[s + 1].first)
            {
                const float k = (t - stops[s].first) / std::max(0.0001f, stops[s + 1].first - stops[s].first);
                a = stops[s].second + (stops[s + 1].second - stops[s].second) * k;
                break;
            }
        px[std::size_t(i) * 4 + 3] = std::uint8_t(std::lround(255.f * clamp01(a)));
    }
    return down ? gfx.texture_rgba(px.data(), 1, n) : gfx.texture_rgba(px.data(), n, 1);
}
} // namespace

void Store::load_look(Gfx &gfx)
{
    atlas40_ = gfx.texture_file(gfx.asset_dir() + "/ui/store-icons.png", 960);
    shade_l_ = ramp(gfx, {{0.f, 0.93f}, {0.38f, 0.7f}, {0.74f, 0.14f}, {1.f, 0.14f}}, false);
    shade_v_ = ramp(gfx, {{0.f, 0.7f}, {0.22f, 0.f}, {0.40f, 0.f}, {0.84f, 0.88f}, {1.f, 1.f}}, true);
    shade_f_ = ramp(gfx, {{0.f, 0.72f}, {0.40f, 0.45f}, {0.78f, 0.92f}, {1.f, 1.f}}, true);
}

void Store::ico(Gfx &gfx, Ico i, float cx, float cy, float size, Color c)
{
    const int n = int(i);
    if (!atlas40_ || i == Ico::None || c.a <= 0.003f) return;
    const float cu = 1.f / float(kIconCols), cv = 1.f / float(kIconRows), hu = 0.5f / 960.f, hv = 0.5f / (96.f * float(kIconRows));
    const float u = float(n % kIconCols) * cu, v = float(n / kIconCols) * cv;
    const float uv[4] = {u + hu, v + hv, u + cu - hu, v + cv - hv};
    gfx.image_part(atlas40_, cx - size / 2, cy - size / 2, size, size, uv, c);
}

Texture *Store::pic(const App &a, int kind)
{
    if (!gfx_) return nullptr;
    const std::string *file = kind == PicHero || kind == PicBlur || kind == PicWide ? &a.hero_file : kind == PicLogo ? &a.logo_file
                              : kind == PicCover || kind == PicCoverBig ? &a.cover_file : &a.icon_file;
    if (file->empty())
    {
        if (file == &a.hero_file) engine().want_art(a.hero_url); /* (4.0.2) backdrops come only when one's drawn */
        return nullptr;
    }
    Shown &s = art_[a.id].pic[kind];
    s.used = frame_no_;
    if (s.file != *file)
    {
        if (s.tex) gfx_->free_texture(s.tex);
        s.tex = nullptr;
        s.file = *file;
        s.wait = true;
    }
    if (!s.tex && s.wait)
    {
        /* Loaded no bigger than it's drawn: no mipmaps, so a big picture drawn small shimmers. */
        static const float side[PicCount] = {244, 1920, 900, 256, 344, 566, 480};
        const int most = kind == PicBlur ? 256 : std::min(4096, int(std::ceil(side[kind] * px_scale_)));
        s.tex = gfx_->texture_file_async(kind == PicBlur ? s.file + "#blur" : kind == PicCoverBig ? s.file + "#big" : kind == PicWide ? s.file + "#wide" : s.file, &s.wait, most);
    }
    return s.tex;
}

void Store::trim_art()
{
    /* Now and then: over its share, the pictures not drawn for the longest go (they load again). */
    if (!gfx_ || frame_no_ % 45 != 0) return;
    std::size_t bytes = 0;
    std::vector<std::pair<unsigned, Shown *>> old;
    for (auto &kv : art_)
        for (Shown &s : kv.second.pic)
            if (s.tex)
            {
                bytes += std::size_t(s.tex->width) * std::size_t(s.tex->height) * 4;
                if (frame_no_ - s.used > 150) old.push_back({s.used, &s});
            }
    const std::size_t most = std::size_t(px_scale_ > 1.4f ? 640 : 320) << 20;
    if (bytes <= most) return;
    std::sort(old.begin(), old.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
    for (auto &o : old)
    {
        if (bytes <= most * 3 / 4) break;
        Texture *t = o.second->tex;
        bytes -= std::min(bytes, std::size_t(t->width) * std::size_t(t->height) * 4);
        gfx_->free_texture(t);
        o.second->tex = nullptr;
        o.second->wait = true;
    }
}

/* ---- The game's colour, and its art behind the page ------------------------------------- */

int Store::hero_use() const
{
    if (page_open_) return HeroPage;
    if (prefs_.backdrop != 0) return HeroNone;
    if (tab_ == Discover) return home_to_ < 60 ? HeroPage : HeroNone;
    if (tab_ == Library && prefs_.lib_view == 3) return HeroFlow;
    return HeroNone;
}

/* (4.0.2) The games beside the focused one, the next one first: in its row on Home, or in Cover Flow. */
std::vector<std::string> Store::beside_focus() const
{
    std::vector<const App *> row;
    int at = -1;
    if (page_open_) return {};
    if (tab_ == Discover && !shelves_.empty())
    {
        const Shelf &s = shelves_[std::size_t(std::clamp(home_row_, 0, int(shelves_.size()) - 1))];
        const auto it = home_col_.find(s.key);
        row = s.apps;
        at = it == home_col_.end() ? 0 : it->second;
    }
    else if (tab_ == Library)
    {
        row = mine().games;
        at = lib_at_;
    }
    std::vector<std::string> ids;
    for (const int i : {at + 1, at - 1})
        if (at >= 0 && at < int(row.size()) && i >= 0 && i < int(row.size())) ids.push_back(row[std::size_t(i)]->id);
    return ids;
}

void Store::tick_look(float dt)
{
    dt_ = dt;
    const std::string id = page_open_ ? page_id_ : tab_ == Settings || tab_ == Updates ? std::string() : focus_id_;
    const App *a = id.empty() ? nullptr : find(id);

    /* The colour: Customization's own, else from the game's cover (its icon without one). While that's
     * loading, it stays as it is. */
    float h = 177, s = 0.88f;
    bool own = false, loading = false;
    if (prefs_.accent > 0)
    {
        static const float picks[4][2] = {{177, 0.88f}, {268, 0.80f}, {28, 0.90f}, {330, 0.80f}};
        const float *p = picks[std::clamp(prefs_.accent, 1, 4) - 1];
        h = p[0], s = p[1], own = prefs_.accent > 1;
    }
    else if (a)
    {
        const Texture *t = tall(*a) ? pic(*a, PicCover) : nullptr;
        loading = tall(*a) && !t && !a->cover_file.empty();
        if (!loading && (!t || !t->has_tint))
        {
            t = pic(*a, PicIcon);
            loading = !t && !a->icon_file.empty();
        }
        if (t && t->has_tint)
        {
            hue_of(t->tint, h, s);
            s = std::clamp(s, 0.48f, 0.88f);
            own = true;
        }
    }
    if (own || !loading)
    {
        const Color want = own ? hsl(h, s, 0.64f) : C(kCyan), under = own ? hsl(h, s * 0.55f, 0.13f) : C(kMidnight);
        const float to[3] = {want.r, want.g, want.b}, dto[3] = {under.r, under.g, under.b};
        for (int c = 0; c < 3; ++c) { tone_to_[c] = to[c]; deep_to_[c] = dto[c]; }
    }
    const float k = prefs_.reduced_motion ? 1.f : std::min(1.f, dt * 6.f);
    for (int c = 0; c < 3; ++c)
    {
        tone_[c] += (tone_to_[c] - tone_[c]) * k;
        deep_[c] += (deep_to_[c] - deep_[c]) * k;
    }

    /* The art: the focused game's, once the focus has rested on it for a moment (running along a row
     * doesn't load every picture it passes). What's shown stays until the next one is loaded. Then every
     * one glides to its new share of the backdrop, so going back and forth halfway through turns round
     * smoothly: nothing blinks, whatever order they come in. */
    const int use = hero_use();
    if (use != HeroNone) hero_mode_ = use;
    const std::string next = use != HeroNone && a ? id : std::string();
    if (next != hero_next_)
    {
        hero_next_ = next;
        hero_rest_ = 0;
    }
    /* The same game can be in another row, or on the page just closed: its neighbours are others then. */
    const std::string where = next.empty() || page_open_ ? "" : next + (tab_ == Discover ? "/" + home_key_ : "");
    if (where != hero_where_)
    {
        hero_where_ = where;
        hero_beside_ = where.empty() ? std::vector<std::string>() : beside_focus();
    }
    hero_rest_ = std::min(9.f, hero_rest_ + dt);
    const bool rested = hero_rest_ > 0.12f || hero_k_ < 0.02f || page_open_;
    /* (4.0.2) Staying on one: the art of the games beside it, so it's there when the focus moves on. */
    if (!next.empty() && !page_open_ && hero_rest_ > 0.5f)
        for (const std::string &other : hero_beside_)
            if (const App *o = find(other); o && o->hero_file.empty()) engine().want_art(o->hero_url, true);
    const bool coming = !next.empty() && (!a->hero_file.empty() || !a->hero_url.empty());
    const bool loaded = !next.empty() && rested && pic(*a, PicHero);
    if (loaded && (heroes_.empty() || heroes_.back().id != next))
    {
        if (hero_k_ < 0.02f || prefs_.reduced_motion) heroes_.clear();
        HeroArt art{next, heroes_.empty() ? 1000.f : 0.f, 0.f};
        for (std::size_t i = 0; i < heroes_.size(); ++i)
            if (heroes_[i].id == next) { art = heroes_[i]; heroes_.erase(heroes_.begin() + long(i)); break; }
        heroes_.push_back(art);
        if (heroes_.size() > 4)
            heroes_.erase(std::min_element(heroes_.begin(), heroes_.end() - 1, [](const HeroArt &x, const HeroArt &y) { return x.share < y.share; }));
    }
    for (HeroArt &art : heroes_) glide(art.share, art.speed, &art == &heroes_.back() ? 1000.f : 0.f, dt, 8.f);
    if (heroes_.size() > 1)
        heroes_.erase(std::remove_if(heroes_.begin(), heroes_.end() - 1, [](const HeroArt &x) { return x.share < 4; }), heroes_.end() - 1);
    /* On: this one's shown, or it's about to be (the last one's held for up to a second). */
    const bool on = loaded || (!next.empty() && !rested) || (coming && hero_rest_ < 1.f);
    const bool some = !heroes_.empty() && (hero_k_ > 0.02f || loaded);
    hero_k_ = prefs_.reduced_motion ? (on && some ? 1.f : 0.f) : approach(hero_k_, on && some ? 1.f : 0.f, dt, on && some ? 7.f : 5.f);
    if (hero_k_ < 0.004f && !(on && some)) { hero_k_ = 0; heroes_.clear(); }
}

void Store::draw_hero(Gfx &gfx, float alpha)
{
    const float k = hero_k_ * alpha;
    if (k <= 0.003f) return;
    const float W = gfx.design_w(), H = gfx.design_h();
    /* One over the other, each see-through enough that every one ends up with its share. */
    float sum = 0;
    for (const HeroArt &art : heroes_)
    {
        const App *ap = find(art.id);
        Texture *t = ap ? pic(*ap, PicHero) : nullptr;
        const float share = std::max(0.f, art.share);
        if (!t || share <= 0) continue;
        sum += share;
        float uv[4];
        cover_uv(t, W, H, 0.5f, float(ap->banner_y) / 100.f, 1.f, uv);
        gfx.image_part(t, 0, 0, W, H, uv, {1, 1, 1, k * share / sum});
    }
    if (hero_mode_ == HeroFlow)
    {
        if (shade_f_) gfx.image(shade_f_, 0, 0, W, H, C(prefs_.oled ? 0x000000 : kMidnight, k));
        return;
    }
    if (shade_l_) gfx.image(shade_l_, 0, 0, W, H, deep(k));
    if (shade_v_) gfx.image(shade_v_, 0, 0, W, H, deep(k));
}

void Store::draw_backdrop(Gfx &gfx, float alpha, bool hero)
{
    Look look = gfx.look();
    look.background = 18; /* the shader's BG_STORE */
    look.still = prefs_.reduced_motion;
    look.light0 = tone();
    look.effect = 1;
    look.light1 = {prefs_.backdrop == 2 ? 1.f : prefs_.backdrop == 3 ? 2.f : 0.f, prefs_.oled ? 1.f : 0.f, 0, 1};
    gfx.set_look(look);
    gfx.background(alpha);
    if (hero) draw_hero(gfx, alpha);
}

Color Store::accent(float a) const { return tone(a); }

/* ---- Pieces ------------------------------------------------------------------------------ */

void Store::ease_to(float &x, float to, float dt, float quick)
{
    float &v = glide_v_[&x];
    if (prefs_.reduced_motion) { x = to; v = 0; }
    else glide(x, v, to, dt, quick);
}

float Store::focus_k(const std::string &key, bool on)
{
    float &k = k_[key];
    const float to = on ? 1.f : 0.f;
    k += (to - k) * (prefs_.reduced_motion ? 1.f : std::min(1.f, dt_ * 15.f));
    if (std::fabs(k - to) < 0.004f) k = to;
    return k;
}

void Store::focus_shape(Gfx &gfx, float x, float y, float w, float h, float r, float k, bool shadow)
{
    if (k <= 0.01f) return;
    if (shadow) soft_shadow(gfx, x, y, w, h, r, 18, 20, 0.5f * k);
    gfx.panel(x, y, w, h, {0, 0, 0, 0}, 1.f, r + 4, tone(0.72f * k), 0, 15);
    gfx.panel(x - 4, y - 4, w + 8, h + 8, {0, 0, 0, 0}, 1.f, r + 4, C(kFrost, k), 4.f);
}

void Store::ring(Gfx &gfx, float x, float y, float w, float h, float r, float amount, bool)
{
    focus_shape(gfx, x, y, w, h, r, amount, false);
}

void Store::draw_art(Gfx &gfx, const App &a, float x, float y, float w, float h, float r, float alpha, bool big)
{
    if (alpha <= 0.003f) return;
    const bool want_cover = h > w * 1.2f;
    if (want_cover && !a.cover_file.empty())
    {
        Texture *t = pic(a, big ? PicCoverBig : PicCover);
        if (!t && big) t = pic(a, PicCover);
        if (t)
        {
            float uv[4];
            cover_uv(t, w, h, 0.5f, 0.5f, 1.f, uv);
            gfx.image_part(t, x, y, w, h, uv, {1, 1, 1, alpha}, r);
            return;
        }
        draw_shimmer(gfx, x, y, w, h, r);
        return;
    }
    Texture *icon = pic(a, PicIcon);
    if (!want_cover)
    {
        if (icon) gfx.image(icon, x, y, w, h, {1, 1, 1, alpha}, r);
        else if (!a.icon_file.empty()) draw_shimmer(gfx, x, y, w, h, r);
        else
        {
            gfx.panel(x, y, w, h, C(0x141F33, alpha), 0.8f, r, C(kFrost, 0.10f * alpha), 1.f);
            static const Ico kinds[4] = {Ico::Games, Ico::Emulators, Ico::Apps, Ico::Tools};
            ico(gfx, kinds[category_index(a.category)], x + w / 2, y + h / 2, w * 0.42f, C(kMuted, alpha));
        }
        return;
    }
    /* No cover: a card in the icon's colour, the icon on it, and the name under that. */
    float hue = 218, sat = 0.44f;
    if (icon && icon->has_tint) hue_of(icon->tint, hue, sat);
    const Color c = hsl(hue, icon && icon->has_tint ? std::clamp(sat, 0.3f, 0.6f) : 0.44f, 0.19f, alpha);
    gfx.panel(x, y, w, h, c, 0.5f, r, C(kFrost, 0.10f * alpha), 1.f);
    const float s = w * 0.62f, px = std::clamp(w * 0.082f, 13.f, 28.f);
    if (icon) gfx.image(icon, x + (w - s) / 2, y + h * 0.40f - s / 2, s, s, {1, 1, 1, alpha}, r * 1.1f);
    const auto lines = wrap(gfx, body_font(700), px * kBodyK, w - px * 1.6f, a.name, 2);
    const float lh = px * 1.3f, mid = icon ? y + h * 0.40f + s / 2 + (h * 0.60f - s / 2) / 2 : y + h / 2;
    for (std::size_t i = 0; i < lines.size(); ++i)
        body(gfx, 700, px, x + w / 2, mid + lh * (float(i) - float(lines.size() - 1) / 2), C(kFrost, alpha), lines[i], Align::Center);
}

/* A tile's flag, inside its top corner: what it has (a tick for installed, an arrow for an update). */
void Store::draw_badge(Gfx &gfx, float x, float y, const std::string &s, bool light)
{
    const Ico i = s == tr("Installed") ? Ico::Ready : s == tr("Update") ? Ico::Update : Ico::None;
    const bool lit = light || i == Ico::Update;
    const float lead = i == Ico::None ? 10.f : 32.f, w = body_w(gfx, 700, 15, s) + lead + 11;
    gfx.panel(x, y, w, 30, lit ? tone(0.96f) : C(kMidnight, 0.90f), 1.f, 8, C(kFrost, lit ? 0.f : 0.16f), 1.f);
    if (i != Ico::None) ico(gfx, i, x + 18, y + 15, 19, lit ? C(0x08101C) : C(kCyan));
    body(gfx, 700, 15, x + lead, y + 15, C(lit ? 0x08101C : kFrost), s);
}

std::string Store::badge_of(const App &a) const
{
    if (a.soon) return "";
    bool up = false;
    state_of(a, &up);
    if (up) return tr("Update");
    if (!inst_v(a.id).empty()) return tr("Installed");
    if (a.beta) return tr("Beta");
    if (a.testing) return tr("Testers");
    return "";
}

std::string Store::kind_word(const App &a) const
{
    static const char *const kinds[4] = {N_("Game"), N_("Emulator"), N_("App"), N_("Tool")};
    return tr(kinds[category_index(a.category)]);
}

std::string Store::kind_line(const App &a, std::uint32_t *dot) const
{
    if (dot) *dot = 0;
    if (const ConsoleName *c = a.category == "games" ? console_name(a.console) : nullptr)
    {
        if (dot) *dot = c->dot;
        return tr(c->name);
    }
    if (a.soon) return a.date.empty() ? kind_word(a) : a.date;
    const std::string m = a.custom ? a.source_name : maker(a);
    return m.empty() ? kind_word(a) : m;
}

void Store::draw_card(Gfx &gfx, const App &a, float x, float y, float w, float h, float k, const std::string &badge)
{
    const float z = 1 + (w < 200 ? 0.06f : 0.05f) * k, lift = (w < 200 ? 7.f : 8.f) * k;
    const float cw = w * z, ch = h * z, cx = x + (w - cw) / 2, cy = y + (h - ch) / 2 - lift, r = 12 * z;
    if (k > 0.01f) focus_shape(gfx, cx, cy, cw, ch, r, k);
    draw_art(gfx, a, cx, cy, cw, ch, r);
    if (!badge.empty()) draw_badge(gfx, cx + 10 * z, cy + 10 * z, badge);
    note_icon(gfx, a.id, cx, cy, cw);
}

void Store::draw_card_text(Gfx &gfx, const App &a, float x, float y, float w, float k)
{
    /* Its name and its console, under the tile (y: the tile's bottom). */
    (void)k;
    body(gfx, 700, 19, x + 2, y + 25.3f, C(kFrost), fit(gfx, body_font(700), 19 * kBodyK, w - 4, a.name));
    std::uint32_t dot = 0;
    const std::string line = kind_line(a, &dot);
    float tx = x + 2;
    if (dot)
    {
        gfx.panel(tx, y + 48.8f, 10, 10, C(dot), 1.f, 5);
        tx += 18;
    }
    const float room = x + w - 2 - tx;
    if (!dot && maker_verified(a) && !a.custom && !a.soon)
    {
        const std::string t = fit(gfx, body_font(400), 16 * kBodyK, room - 22, line);
        const float tw = body(gfx, 400, 16, tx, y + 53.8f, C(kMuted), t);
        draw_seal(gfx, tx + tw + 13, y + 53.8f, 16, C(kCyan));
    }
    else
        body(gfx, 400, 16, tx, y + 53.8f, C(kMuted), fit(gfx, body_font(400), 16 * kBodyK, room, line));
}

float Store::button_w(Gfx &gfx, const std::string &label, Ico i, bool main) const
{
    return (i == Ico::None ? 52.f : 24 + 28 + 12 + 26) + (main ? body_w(gfx, 800, 25, label) : body_w(gfx, 700, 23, label));
}

float Store::draw_button(Gfx &gfx, float x, float y, const std::string &label, Ico i, bool main, float k, float alpha, bool off)
{
    const float w = button_w(gfx, label, i, main), h = 60, z = 1 + 0.04f * k;
    const float cw = w * z, ch = h * z, cx = x - (cw - w) / 2, cy = y - (ch - h) / 2;
    focus_shape(gfx, cx, cy, cw, ch, 12, k * alpha);
    const Color ink = main ? C(0x08101C, alpha) : C(kFrost, (off ? 0.5f : 1.f) * alpha);
    if (main) gfx.panel(cx, cy, cw, ch, tone(alpha * (off ? 0.45f : 1.f)), 1.f, 12);
    else gfx.panel(cx, cy, cw, ch, C(kMidnight, 0.82f * alpha), 1.f, 12, C(kFrost, 0.16f * alpha), 1.f);
    float tx = x + 26;
    if (i != Ico::None)
    {
        ico(gfx, i, x + 24 + 14, y + h / 2, 28, ink);
        tx = x + 24 + 28 + 12;
    }
    body(gfx, main ? 800 : 700, main ? 25.f : 23.f, tx, y + h / 2, ink, label);
    return w;
}

float Store::chip40_w(Gfx &gfx, const std::string &label, Ico i) const
{
    return 50 + (i == Ico::None ? 0.f : 32.f) + body_w(gfx, 500, 22, label);
}

float Store::draw_chip40(Gfx &gfx, float x, float y, const std::string &label, Ico i, bool on, float k)
{
    const float w = chip40_w(gfx, label, i), h = 56;
    focus_shape(gfx, x, y, w, h, 8, k, false);
    gfx.panel(x, y, w, h, on ? C(kFrost) : C(kMidnight, 0.28f), 1.f, 8, C(kFrost, on ? 0.f : 0.16f), 1.f);
    const Color ink = C(on ? kMidnight : kFrost);
    float tx = x + 25;
    if (i != Ico::None)
    {
        ico(gfx, i, tx + 11, y + h / 2, 22, ink);
        tx += 32;
    }
    body(gfx, on ? 600 : 500, 22, tx, y + h / 2, ink, label);
    return w;
}

/* ---- A box over the store ------------------------------------------------------------------- */

void Store::pop_box(Gfx &gfx, float k, float x, float y, float w, float h, float zoom)
{
    /* What's under it goes dark, then the box: in the middle over the button hints, a little bigger
     * than it's laid out where there's room. What's drawn after is in it, until set_layer(). */
    const float W = gfx.design_w(), H = gfx.design_h();
    gfx.panel(0, 0, W, H, C(0x03060C, 0.66f * k), 1.f, 0);
    const float z = std::min({zoom, (H - 150) / h, (W - 160) / w}) * (prefs_.reduced_motion ? 1.f : 0.975f + 0.025f * k);
    gfx.set_layer((W / 2 - (x + w / 2)) * z, (H / 2 - (y + h / 2)) * z - 46 + (prefs_.reduced_motion ? 0.f : (1 - k) * 16), k, z);
    pop_panel(gfx, x, y, w, h);
}

void Store::pop_panel(Gfx &gfx, float x, float y, float w, float h, float r)
{
    soft_shadow(gfx, x, y, w, h, r, 14, 34, 0.55f);
    gfx.panel(x, y, w, h, C(0x131A2B), 0.92f, r, C(kFrost, 0.13f), 1.f);
}

void Store::pop_button(Gfx &gfx, float x, float y, float w, float h, const std::string &label, bool on, int kind, float alpha)
{
    /* kind: 0 a plain one, 1 the one that does it, 2 one that deletes. */
    focus_shape(gfx, x, y, w, h, 12, on ? alpha : 0.f, false);
    const Color bg = kind == 1 ? tone(alpha) : kind == 2 ? C(0xE5484D, (on ? 0.95f : 0.18f) * alpha) : C(kFrost, (on ? 0.18f : 0.09f) * alpha);
    gfx.panel(x, y, w, h, bg, 1.f, 12, kind == 1 ? Color{0, 0, 0, 0} : kind == 2 ? C(0xE5484D, 0.55f * alpha) : C(kFrost, 0.15f * alpha), kind == 1 ? 0.f : 1.f);
    const Color ink = kind == 1 ? C(0x08101C, alpha) : kind == 2 && !on ? C(0xFFA39D, alpha) : C(kFrost, alpha);
    gfx.text_mid(Font::Bold, h < 60 ? 21.f : 22.f, x + w / 2, y + h / 2, ink, Align::Center, fit(gfx, Font::Bold, h < 60 ? 21.f : 22.f, w - 24, label));
}

void Store::pop_row(Gfx &gfx, float x, float y, float w, float h, bool on, float alpha)
{
    focus_shape(gfx, x, y, w, h, 14, on ? alpha : 0.f, false);
    gfx.panel(x, y, w, h, C(kFrost, (on ? 0.14f : 0.05f) * alpha), 1.f, 14, C(kFrost, 0.10f * alpha), 1.f);
}

void Store::draw_line(Gfx &gfx, float x, float y, float w, float h, float k)
{
    x += 6 * k;
    focus_shape(gfx, x, y, w, h, 22, k);
    gfx.panel(x, y, w, h, C(kFrost, 0.06f + 0.08f * k), 1.f, 22, C(kFrost, 0.12f), 1.f);
}

void Store::draw_title(Gfx &gfx, const std::string &title, const std::string &sub, float dy)
{
    head(gfx, 56, kX, 184.8f + dy, C(kFrost), title);
    if (!sub.empty()) body(gfx, 400, 21, kX, 236.3f + dy, C(kMuted), fit(gfx, body_font(400), 21 * kBodyK, page_w(), sub));
}

void Store::draw_bar40(Gfx &gfx, float x, float y, float w, float h, float part, bool moving)
{
    gfx.panel(x, y, w, h, C(kFrost, 0.12f), 1.f, h / 2);
    if (moving)
    {
        /* How far isn't known: a piece going back and forth. */
        const float p = prefs_.reduced_motion ? 0.3f : 0.5f - 0.5f * std::cos(time_ * 1.8f);
        gfx.panel(x + (w - w * 0.35f) * p, y, w * 0.35f, h, C(kCyan), 1.f, h / 2);
    }
    else if (part > 0)
        gfx.panel(x, y, std::max(h, w * clamp01(part)), h, C(kCyan), 1.f, h / 2);
}

void Store::draw_spinner(Gfx &gfx, float cx, float cy, float r, float alpha)
{
    for (int i = 0; i < 8; ++i)
    {
        const float ang = float(i) * 0.785398f, lit = std::fmod(time_ * 1.4f - float(i) / 8.f + 8.f, 1.f), d = r * 0.6f;
        gfx.panel(cx + std::cos(ang) * r - d / 2, cy + std::sin(ang) * r - d / 2, d, d, C(kCyan, (0.25f + 0.75f * lit) * alpha), 1.f, d / 2);
    }
}

/* ---- Sheets at the right ------------------------------------------------------------------ */

float Store::draw_side(Gfx &gfx, float w, float k)
{
    const float W = gfx.design_w(), H = gfx.design_h();
    gfx.panel(0, 0, W, H, C(0x03060C, 0.58f * k), 1.f, 0);
    const float x = W - w * ease_out(k);
    gfx.panel(x, 0, w + 40, H, {0, 0, 0, 0}, 1.f, 0, {0, 0, 0, 0.5f * k}, 0, 26);
    gfx.panel(x, 0, w, H, C(prefs_.oled ? 0x0B0F18 : 0x141A2B), 0.62f, 0);
    gfx.panel(x, 0, 1, H, C(kFrost, 0.10f), 1.f, 0);
    return x;
}

void Store::draw_side_rows(Gfx &gfx, const std::vector<SideRow> &rows, int sel, float x, float y, float w, float bottom, float &scroll, float alpha)
{
    /* Rows 77 high, 10 apart, a line between groups; a little closer when that's all it takes to show
     * them all, else scrolled to keep the focused one in view. */
    float want = -10;
    for (std::size_t i = 0; i < rows.size(); ++i) want += 87 + (rows[i].gap && i ? 18 : 0);
    const float s = want > bottom - y && want * 0.88f <= bottom - y ? (bottom - y) / want : 1.f;
    const float h = 77 * s, gap = 10 * s, group = 18 * s;
    float at = 0, sel_y = 0;
    std::vector<float> ys;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].gap && i) at += group;
        ys.push_back(at);
        if (int(i) == sel) sel_y = at;
        at += h + gap;
    }
    const float view = bottom - y, most = std::max(0.f, at - gap - view);
    const float to = std::clamp(sel_y + h / 2 - view / 2, 0.f, most);
    ease_to(scroll, to, dt_, 20);
    gfx.push_clip(x - 40, y - 30, w + 80, view + 60);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const SideRow &r = rows[i];
        const float ry = y + ys[i] - scroll;
        if (ry > bottom + 40 || ry + h < y - 40) continue;
        const float k = focus_k("side" + std::to_string(int(side_)) + "/" + std::to_string(i), int(i) == sel);
        if (r.gap && i) gfx.panel(x, ry - gap / 2 - group / 2, w, 1, C(kFrost, 0.10f * alpha), 1.f, 0);
        draw_line(gfx, x, ry, w, h, k);
        const float dx = 6 * k;
        const Color ink = r.danger ? C(0xFFB4A8, alpha) : C(kFrost, alpha);
        ico(gfx, r.icon, x + 27 + 13 + dx, ry + h / 2, 26, ink);
        const float tx = x + 75 + dx, tw = w - 75 - 27;
        if (r.sub.empty())
            body(gfx, 500, 22, tx, ry + h / 2, ink, fit(gfx, body_font(500), 22 * kBodyK, tw, r.title));
        else
        {
            body(gfx, 500, 22, tx, ry + 25.8f * s, ink, fit(gfx, body_font(500), 22 * kBodyK, tw, r.title));
            body(gfx, 400, 18, tx, ry + 53.2f * s, C(kMuted, alpha), fit(gfx, body_font(400), 18 * kBodyK, tw, r.sub));
        }
    }
    gfx.pop_clip();
}

/* ---- The top bar ---------------------------------------------------------------------------- */

std::string Store::clock_text() const
{
    std::time_t t = std::time(nullptr);
    if (fixed_clock_) t = 21 * 3600 + 41 * 60; /* the preview */
    const long long mins = (long long)(t / 60) + tz_min_;
    const int m = int(((mins % 1440) + 1440) % 1440), h = m / 60;
    const bool h24 = prefs_.clock == 0 ? h24_ : prefs_.clock == 2;
    char b[16];
    if (h24) std::snprintf(b, sizeof b, "%d:%02d", h, m % 60);
    else std::snprintf(b, sizeof b, "%d:%02d %s", h % 12 ? h % 12 : 12, m % 60, h < 12 ? "AM" : "PM");
    return b;
}

void Store::draw_clock(Gfx &gfx, float alpha)
{
    body(gfx, 600, 22, kX + page_w(), 71.4f, C(kBody, alpha), clock_text(), Align::Right);
}

int Store::nav_badge() const
{
    int n = 0;
    for (const DlRow &r : dl_rows())
        n += r.kind == DlRow::Store || r.kind == DlRow::Going || r.kind == DlRow::Waiting || r.kind == DlRow::Update || (r.kind == DlRow::Ready && r.state == 2) ? 1 : 0;
    return n;
}

void Store::draw_nav(Gfx &gfx)
{
    const auto order = tab_order();
    const int badge = badge_n_;
    /* Each section's button, as wide as its name; the whole bar in the middle. A long language gets
     * smaller words rather than a bar over the logo. */
    float px = 22, total = 0;
    std::vector<float> ws;
    for (;; px -= 1)
    {
        ws.clear();
        total = 19 + 36 + 20 + 20 + 36 + 19;
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            float w = body_w(gfx, 500, px, tab_name(order[i])) + 2 * (px < 20 ? 18 : 26);
            if (order[i] == Updates && badge > 0) w += 34;
            ws.push_back(w);
            total += w + (i ? 6 : 0);
        }
        if (total <= page_w() - 598 || px <= 15) break;
    }
    const float x0 = (gfx.design_w() - total) / 2, y = 38;
    gfx.panel(x0, y, total, 68, C(0x141F33, prefs_.oled ? 0.96f : 0.9f), 1.f, 14, C(kFrost, 0.10f), 1.f);
    auto shoulder = [&](float x, const char *t) {
        ico(gfx, Ico::BtnShoulder, x + 18, 72, 36, C(kDim));
        body(gfx, 700, 12, x + 18, 72, C(kDim), t, Align::Center);
    };
    shoulder(x0 + 19, "L1");
    shoulder(x0 + total - 19 - 36, "R1");
    /* The white behind the section that's open slides to the next one. */
    float x = x0 + 75, to_x = x, to_w = 0;
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        if (order[i] == tab_) { to_x = x; to_w = ws[i]; }
        x += ws[i] + 6;
    }
    const float s = prefs_.reduced_motion || nav_x_ < 0 ? 1.f : std::min(1.f, dt_ * 16.f);
    if (nav_x_ < 0) { nav_x_ = to_x; nav_w_ = to_w; }
    nav_x_ += (to_x - nav_x_) * s;
    nav_w_ += (to_w - nav_w_) * s;
    if (to_w > 0) gfx.panel(nav_x_, 45, nav_w_, 54, C(kFrost), 1.f, 10);
    x = x0 + 75;
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        const float over = clamp01((std::min(x + ws[i], nav_x_ + nav_w_) - std::max(x, nav_x_)) / ws[i]);
        const bool dark = over > 0.5f;
        const Color ink = C(dark ? kMidnight : kFrost);
        const float pad = px < 20 ? 18.f : 26.f;
        body(gfx, dark ? 700 : 500, px, x + pad, 72, ink, tab_name(order[i]));
        if (order[i] == Updates && badge > 0)
        {
            const float bx = x + ws[i] - pad - 24;
            dl_pill_x_ = bx - 12;
            if (dl_pulse_ > 0.01f) gfx.panel(bx - 3 * dl_pulse_, 60 - 3 * dl_pulse_, 24 + 6 * dl_pulse_, 24 + 6 * dl_pulse_, {0, 0, 0, 0}, 1.f, 15, C(kCyan, dl_pulse_), 0, 10);
            gfx.panel(bx, 60, 24, 24, C(dark ? 0x12B5AE : kCyan), 1.f, 12);
            body(gfx, 700, badge > 9 ? 12.f : 15.f, bx + 12, 72, C(kMidnight), std::to_string(std::min(badge, 99)), Align::Center);
        }
        else if (order[i] == Updates)
            dl_pill_x_ = x + ws[i] - pad - 24;
        x += ws[i] + 6;
    }
    draw_clock(gfx, 1.f);
}

void Store::draw_back_pill(Gfx &gfx, float alpha)
{
    const std::string s = tr("Back");
    const float w = 19 + 28 + 14 + body_w(gfx, 600, 22, s) + 29;
    gfx.panel(392, 43, w, 58, C(kMidnight, 0.6f * alpha), 1.f, 12, C(kFrost, 0.16f * alpha), 1.f);
    ico(gfx, Ico::BtnCircle, 392 + 19 + 14, 72, 28, C(kFrost, alpha));
    body(gfx, 600, 22, 392 + 61, 72, C(kFrost, alpha), s);
}

/* ---- The bottom ------------------------------------------------------------------------------ */

void Store::foot_fade(Gfx &gfx, float k)
{
    if (vfade_ && k > 0.01f) gfx.image(vfade_, 0, foot_y() - 64, gfx.design_w(), 64, C(prefs_.oled ? 0x000000 : kMidnight, 0.92f * k));
}

void Store::draw_foot(Gfx &gfx, std::vector<Hint> hints, bool sections)
{
    const float W = gfx.design_w(), cy = foot_y() + 46.5f;
    gfx.panel(0, foot_y(), W, kFootH, C(prefs_.oled ? 0x000000 : kMidnight), 1.f, 0);
    gfx.panel(0, foot_y(), W, 1, C(kFrost, 0.10f), 1.f, 0);
    std::stable_sort(hints.begin(), hints.end(), [](const Hint &a, const Hint &b) { return a.rank < b.rank; });
    /* Two buttons that do the same are one hint, the first's. */
    for (std::size_t i = 0; i < hints.size(); ++i)
        for (std::size_t j = i + 1; j < hints.size();)
            if (hints[j].label == hints[i].label) hints.erase(hints.begin() + std::ptrdiff_t(j));
            else ++j;
    const Color ink = C(kBody);
    /* All of them on one line: a long language's a little smaller. */
    float px = 20;
    for (; px > 14; px -= 1)
    {
        float w = sections ? 36 + 9 + 13 + 9 + 36 + 13 + body_w(gfx, 600, px, tr("Sections")) : -46.f;
        for (const Hint &h : hints) w += 26 + 14 + body_w(gfx, 600, px, h.label) + 46;
        if (w <= page_w() - 12) break;
    }
    float x = 102;
    for (const Hint &h : hints)
    {
        ico(gfx, h.icon, x + 13, cy, 26, ink);
        if (h.icon == Ico::BtnStick) body(gfx, 700, 11, x + 13, cy, ink, "R3", Align::Center);
        x += 26 + 14;
        x += body(gfx, 600, px, x, cy, ink, h.label) + 46;
    }
    if (sections)
    {
        auto shoulder = [&](const char *t) {
            ico(gfx, Ico::BtnShoulder, x + 18, cy, 36, ink);
            body(gfx, 700, 12, x + 18, cy, ink, t, Align::Center);
            x += 36;
        };
        shoulder("L1");
        body(gfx, 600, px, x + 18, cy, C(kDim), "+", Align::Center);
        x += 36;
        shoulder("R1");
        body(gfx, 600, px, x + 13, cy, ink, tr("Sections"));
    }
}
} // namespace recomp
