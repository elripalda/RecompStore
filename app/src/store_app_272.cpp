/* RecompStore 2.7.2 - developers: who made an app (their name and the Verified badge under its
 * name, on its tile and in the rows), their page in the store (picture, about, links, a QR code to
 * their page on recompstore.com, their apps), and their card first in More from under an app's page.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"

#include <algorithm>
#include <cmath>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
/* The badge's seal as recompstore.com draws it (a 24-unit box): its outline, then the check. */
const float kSeal[][2] = {{12, 2.5f},    {14.4f, 4.3f},  {17.4f, 4.2f},  {18.3f, 7.0f},  {20.8f, 8.7f},  {19.9f, 11.6f}, {20.8f, 14.4f},
                          {18.3f, 16.2f}, {17.4f, 19.0f}, {14.4f, 18.9f}, {12, 21.5f},    {9.6f, 19.7f},  {6.6f, 19.8f},  {5.7f, 17.0f},
                          {3.2f, 15.2f},  {4.1f, 12.4f},  {3.2f, 9.5f},   {5.7f, 7.8f},   {6.6f, 5.0f},   {9.6f, 5.1f}};
const float kTick[][2] = {{8.3f, 12.2f}, {10.8f, 14.7f}, {15.8f, 9.6f}};

bool in_seal(float x, float y)
{
    const int n = int(sizeof kSeal / sizeof kSeal[0]);
    bool in = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
    {
        const float xi = kSeal[i][0], yi = kSeal[i][1], xj = kSeal[j][0], yj = kSeal[j][1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) in = !in;
    }
    return in;
}

float seg_dist(float px, float py, float ax, float ay, float bx, float by)
{
    const float dx = bx - ax, dy = by - ay;
    const float t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
    const float ex = ax + dx * t - px, ey = ay + dy * t - py;
    return std::sqrt(ex * ex + ey * ey);
}

/* A link's kind as the developer's page names it. */
const char *link_label(const std::string &kind)
{
    if (kind == "kofi") return "Ko-fi";
    if (kind == "patreon") return "Patreon";
    if (kind == "paypal") return "PayPal";
    if (kind == "discord") return "Discord";
    if (kind == "x") return "X";
    if (kind == "youtube") return "YouTube";
    if (kind == "github") return "GitHub";
    if (kind == "site") return tr("Website");
    return tr("Support");
}

std::string bare_url(std::string u)
{
    if (u.rfind("https://", 0) == 0) u = u.substr(8);
    if (u.rfind("www.", 0) == 0) u = u.substr(4);
    while (!u.empty() && u.back() == '/') u.pop_back();
    return u;
}

const float kDvTile = 176, kDvGap = 28;
const int kDvShown = 7;
} // namespace

/* ---- Who made it ---------------------------------------------------------------------------- */

const Developer *Store::dev_by_slug(const std::string &slug) const
{
    if (slug.empty()) return nullptr;
    for (const Developer &d : catalog_.developers)
        if (d.slug == slug) return &d;
    return nullptr;
}

const Developer *Store::dev_of(const App &a) const { return a.custom ? nullptr : dev_by_slug(a.dev); }

std::string Store::maker(const App &a) const
{
    if (const Developer *d = dev_of(a)) return d->name;
    if (!a.author.empty()) return a.author;
    return a.kind == "original" ? std::string("RecompStore") : std::string();
}

bool Store::maker_verified(const App &a) const
{
    const Developer *d = dev_of(a);
    return d && d->verified;
}

std::vector<const App *> Store::dev_apps(const std::string &slug) const
{
    std::vector<const App *> out;
    for (const App &a : catalog_.apps)
        if (a.dev == slug && !a.custom && !a.beta && !a.soon) out.push_back(&a);
    for (const App &a : catalog_.soon)
        if (a.dev == slug) out.push_back(&a);
    return out;
}

/* ---- The badge ------------------------------------------------------------------------------ */

void Store::draw_seal(Gfx &gfx, float cx, float cy, float size, Color c)
{
    if (!seal_)
    {
        /* White, its check cut out (so the ground shows through it), smoothed 4x4 a pixel. */
        const int side = 96, ss = 4;
        std::vector<std::uint8_t> px(std::size_t(side) * side * 4, 255);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                int hits = 0;
                for (int sy = 0; sy < ss; ++sy)
                    for (int sx = 0; sx < ss; ++sx)
                    {
                        const float u = (float(x) + (float(sx) + 0.5f) / ss) * 24.f / side, v = (float(y) + (float(sy) + 0.5f) / ss) * 24.f / side;
                        if (!in_seal(u, v)) continue;
                        const float d = std::min(seg_dist(u, v, kTick[0][0], kTick[0][1], kTick[1][0], kTick[1][1]),
                                                 seg_dist(u, v, kTick[1][0], kTick[1][1], kTick[2][0], kTick[2][1]));
                        if (d > 1.15f) ++hits;
                    }
                px[(std::size_t(y) * side + std::size_t(x)) * 4 + 3] = std::uint8_t(hits * 255 / (ss * ss));
            }
        seal_ = gfx.texture_rgba(px.data(), side, side);
    }
    if (seal_) gfx.image(seal_, cx - size / 2, cy - size / 2, size, size, c);
}

/* ---- A developer's picture ------------------------------------------------------------------ */

void Store::draw_dev_pic(Gfx &gfx, const Developer &d, float x, float y, float size, float alpha)
{
    Texture *tex = nullptr;
    if (!d.avatar_file.empty() && gfx_)
    {
        auto it = dev_pics_.find(d.avatar_file);
        if (it == dev_pics_.end()) it = dev_pics_.emplace(d.avatar_file, std::make_pair<Texture *, bool>(nullptr, true)).first;
        if (!it->second.first && it->second.second)
            it->second.first = gfx_->texture_file_async(d.avatar_file, &it->second.second, int(std::ceil(size * px_scale_)));
        tex = it->second.first;
    }
    gfx.panel(x, y, size, size, C(0x16233A, alpha), 1.f, size / 2, C(0xFFFFFF, 0.22f * alpha), 1.5f);
    if (tex)
        gfx.image(tex, x, y, size, size, {1, 1, 1, alpha}, size / 2);
    else
    {
        gfx.panel(x, y, size, size, C(kBrandBlue, alpha), 1.f, size / 2);
        std::string initial = d.name.empty() ? std::string("?") : d.name.substr(0, 1);
        for (char &ch : initial) ch = char(std::toupper(static_cast<unsigned char>(ch)));
        gfx.text_mid(Font::ExtraBold, size * 0.46f, x + size / 2, y + size / 2, C(kFrost, alpha), Align::Center, initial);
    }
}

/* ---- The developer's page ------------------------------------------------------------------- */

void Store::open_dev(const std::string &slug)
{
    if (!dev_by_slug(slug)) return;
    dv_slug_ = slug;
    dv_scroll_ = 0;
    open_panel(PanelDev);
    panel_sel_ = 0;
    /* On the app whose page it was opened from, when it's one of theirs. */
    if (page_open_)
    {
        const auto apps = dev_apps(slug);
        for (int i = 0; i < int(apps.size()); ++i)
            if (apps[std::size_t(i)]->id == page_id_) panel_sel_ = i;
    }
}

bool Store::update_dev_panel(float dt)
{
    const auto apps = dev_apps(dv_slug_);
    if (!dev_by_slug(dv_slug_)) { panel_ = 0; return true; }
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const int n = int(apps.size());
    if (n > 0)
    {
        const int s2 = std::clamp(panel_sel_ + (r ? 1 : 0) - (l ? 1 : 0), 0, n - 1);
        if (s2 != panel_sel_) { panel_sel_ = s2; play(int(Sfx::Move)); }
    }
    if (pressed(pad::BtnCircle)) { panel_ = 0; play(int(Sfx::Back)); return true; }
    if (pressed(pad::BtnSquare) && n > 0 && !apps[std::size_t(panel_sel_)]->soon) { toggle_pin(apps[std::size_t(panel_sel_)]->id); return true; }
    if (pressed(pad::BtnCross) && n > 0)
    {
        const std::string id = apps[std::size_t(std::clamp(panel_sel_, 0, n - 1))]->id;
        panel_ = 0;
        if (page_open_ && id == page_id_) { play(int(Sfx::Back)); return true; } /* the page it's on already */
        if (page_open_)
        {
            /* Its page; Circle comes back to the one under it. */
            page_back_.push_back(page_id_);
            if (page_back_.size() > 16) page_back_.erase(page_back_.begin());
        }
        open(id);
    }
    return true;
}

void Store::draw_dev_panel(Gfx &gfx, float k)
{
    const Developer *d = dev_by_slug(dv_slug_);
    if (!d) return;
    const auto apps = dev_apps(dv_slug_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 1500, pad = 52, pic = 132, qr = 196;
    const float tx = pad + pic + 32, tw = bw - tx - pad - qr - 40;
    const auto about = d->about.empty() ? std::vector<std::string>{} : wrap(gfx, body_font(400), 19 * kBodyK, tw, written(d->about), 3);
    const std::size_t nlinks = std::min<std::size_t>(d->links.size(), 6);
    const float links_h = nlinks ? 16 + 36.f * float((nlinks + 1) / 2) : 0;
    const float head_h = std::max(pic, 58 + 12 + 36 + (about.empty() ? 0 : 14 + 31.f * float(about.size())) + links_h);
    bool covers = false;
    for (const App *a : apps) covers = covers || tall(*a);
    const float art_h = covers ? kDvTile * 1.5f : kDvTile; /* covers and icons stand on one line */
    const float row_h = apps.empty() ? 40 : art_h + 74;
    const float bh = pad + std::max(head_h, qr + 50) + 34 + 56 + row_h + pad - 10;
    const float bx = (W - bw) / 2, by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    draw_dev_pic(gfx, *d, bx + pad, y, pic);
    /* The name, the badge after it; under it, Verified developer and how many apps. */
    {
        const std::string name = fit(gfx, Font::ExtraBold, 44 * kHeadK, tw - 60, d->name);
        const float nw = head(gfx, 44, bx + tx, y + 29, C(kFrost), name);
        if (d->verified) draw_seal(gfx, bx + tx + nw + 14 + 18, y + 31, 36, C(kCyan));
        float cy = y + 58 + 12 + 17, cx = bx + tx;
        if (d->verified)
        {
            const char *v = tr("Verified developer");
            const float pw = 12 + 22 + 8 + body_w(gfx, 600, 17, v) + 16;
            gfx.panel(cx, cy - 18, pw, 36, C(kCyan, 0.12f), 1.f, 18, C(kCyan, 0.45f), 1.25f);
            draw_seal(gfx, cx + 12 + 11, cy, 22, C(kCyan));
            body(gfx, 600, 17, cx + 12 + 22 + 8, cy, C(kCyan), v);
            cx += pw + 16;
        }
        int listed = 0;
        for (const App *a : apps) listed += a->soon ? 0 : 1;
        body(gfx, 400, 18, cx, cy, C(kMuted), plural(listed, "1 app in RecompStore", "{n} apps in RecompStore"));
        float ay = y + 58 + 12 + 36;
        if (!about.empty())
        {
            ay += 14;
            ay += draw_lines(gfx, body_font(400), 19 * kBodyK, bx + tx, ay, 31, C(kSoft), about);
        }
        if (nlinks)
        {
            ay += 16;
            const float colw = tw / 2;
            for (std::size_t i = 0; i < nlinks; ++i)
            {
                const float lx = bx + tx + float(i % 2) * colw, ly = ay + 36.f * float(i / 2) + 16;
                const float lw = body(gfx, 600, 17, lx, ly, C(kMuted), link_label(d->links[i].first)) + 12;
                body(gfx, 400, 17, lx + lw, ly, C(kFrost), fit(gfx, body_font(400), 17 * kBodyK, colw - lw - 20, bare_url(d->links[i].second)));
            }
        }
    }
    /* Their page on recompstore.com, to open on a phone. */
    {
        const float qx = bx + bw - pad - qr;
        draw_qr(gfx, "https://recompstore.com/dev/" + d->slug, qx, y, qr);
        body(gfx, 400, 16, qx + qr / 2, y + qr + 32, C(kMuted), tr("Scan for their page"), Align::Center);
    }
    y += std::max(head_h, qr + 50) + 34;
    gfx.panel(bx + pad, y - 14, bw - pad * 2, 1, C(kFrost, 0.12f), 1.f, 0);
    head(gfx, 26, bx + pad, y + 20, C(kFrost), trf("By {author}", {{"author", d->name}}));
    y += 56;
    const int n = int(apps.size());
    if (!n)
    {
        body(gfx, 400, 20, bx + pad, y + 14, C(kMuted), tr("Nothing listed right now."));
        gfx.set_layer();
        return;
    }
    const int sel = std::clamp(panel_sel_, 0, n - 1);
    const int first = std::clamp(sel - kDvShown + 2, 0, std::max(0, n - kDvShown));
    dv_scroll_ = prefs_.reduced_motion ? float(first) : approach(dv_scroll_, float(first), dt_, 14.f);
    const float x0 = bx + pad - dv_scroll_ * (kDvTile + kDvGap);
    gfx.push_clip(bx + 2, y - 40, bw - 4, row_h + 60);
    for (int i = 0; i < n; ++i)
    {
        const float x = x0 + float(i) * (kDvTile + kDvGap);
        if (x + kDvTile < bx || x > bx + bw) continue;
        const App &a = *apps[std::size_t(i)];
        const float f = focus_k("dev:" + std::to_string(i), i == sel), h = tall(a) ? kDvTile * 1.5f : kDvTile;
        draw_card(gfx, a, x, y + art_h - h, kDvTile, h, f);
        draw_card_text(gfx, a, x, y + art_h, kDvTile, f);
    }
    gfx.pop_clip();
    gfx.set_layer();
}

/* ---- Their card, first in the row of what else they made ------------------------------------ */

void Store::draw_dev_tile(Gfx &gfx, const Developer &d, float x, float y, float w, float k)
{
    const float z = 1 + 0.05f * k, cw = w * z, cx = x + (w - cw) / 2, cy = y + (w - cw) / 2 - 8 * k;
    if (k > 0.01f) focus_shape(gfx, cx, cy, cw, cw, 12 * z, k);
    gfx.panel(cx, cy, cw, cw, C(0x141F33), 0.8f, 12 * z, C(kFrost, 0.12f), 1.f);
    const float p = cw * 0.5f;
    draw_dev_pic(gfx, d, cx + (cw - p) / 2, cy + (cw - p) / 2, p);
    const std::string name = fit(gfx, body_font(700), 19 * kBodyK, w - 4 - (d.verified ? 26 : 0), d.name);
    const float nw = body(gfx, 700, 19, x + 2, y + w + 25.3f, C(kFrost), name);
    if (d.verified) draw_seal(gfx, x + 2 + nw + 14, y + w + 25.3f, 18, C(kCyan));
    body(gfx, 400, 16, x + 2, y + w + 53.8f, C(kMuted), tr("Developer"));
}
} // namespace recomp
