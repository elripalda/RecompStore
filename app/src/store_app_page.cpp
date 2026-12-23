/* RecompStore 4.0 - a game's page, the Options sheet, and Easy Setup (the player's own files).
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
constexpr float kAboutY = 326, kAboutW = 600; /* the About card */
float about_x() { return kX + page_w() - kAboutW; }

enum Opt { OptPage = 1, OptPin, OptLike, OptSaves, OptCopy, OptMods, OptAuto, OptVersions, OptLogs, OptFeedback, OptSource, OptDev, OptDelete };

struct AboutStyle
{
    int weight; /* 900 the heading font */
    float px, height;
    std::uint32_t color;
};
AboutStyle about_style(int kind)
{
    switch (kind)
    {
    case 0: return {900, 26, 44, kFrost};
    case 1: return {400, 18, 32, kMuted};
    case 2: return {700, 21, 40, kFrost};
    case 5: return {400, 20, 20, 0};
    case 7: return {400, 19, 44, kMuted};      /* a name and its value */
    case 8: return {400, 20, 31, 0xFFD9A0};    /* a step the player does */
    case 9: return {700, 15, 40, kCyan};       /* a part's small heading */
    default: return {400, 20, 31, 0xD5DCE6};
    }
}
} // namespace

/* ---- What a tile does ----------------------------------------------------------------------- */

/* Cross opens its page, wherever the tile is: nothing installs, updates or starts from a tile alone.
 * Triangle starts what's installed and ready (its hint says Play, Open or Send); Square is Options. */
void Store::tile_buttons(const App &a)
{
    if (pressed(pad::BtnCross)) open(a.id);
    else if (pressed(pad::BtnTriangle) && can_start(a)) press_app(a.id);
    else if (pressed(pad::BtnSquare) && !a.soon) open_options(a.id);
    else if (pressed(pad::BtnTriangle) || pressed(pad::BtnSquare)) play(int(Sfx::Error));
}

bool Store::can_start(const App &a) const
{
    const std::string inst = a.soon ? std::string() : inst_v(a.id);
    bool up = false;
    if (inst.empty() || inst == "?") return false;
    state_of(a, &up);
    return !up && game_ready(a) && !queue_place(a.id) && !page_busy(a);
}

/* What its main button does (the page's, Easy Setup's, an update's row in Downloads). */

void Store::press_app(const std::string &id)
{
    const App *a = find(id);
    if (!a) { play(int(Sfx::Error)); return; }
    if (a->soon) { open(id); return; }
    page_id_ = id;
    if (!page_open_) page_t_ = 0;
    notice_.clear();
    press_primary();
    if (!page_open_ && !notice_.empty())
    {
        if (!opening_) toast(notice_, notice_bad_);
        notice_.clear();
    }
}

/* ---- Options -------------------------------------------------------------------------------- */

void Store::open_options(const std::string &id)
{
    const App *a = find(id);
    if (!a || a->soon) { play(int(Sfx::Error)); return; }
    opt_app_ = id;
    side_ = side_was_ = SideOptions;
    side_sel_ = 0;
    side_scroll_ = 0;
    play(int(Sfx::Open));
}

std::string Store::opt_line(const App &a) const
{
    const std::string inst = inst_v(a.id);
    std::string out;
    if (!inst.empty() && inst != "?") out = version_line(a);
    else if (!version_of(a).empty()) out = trf("Version {version}", {{"version", version_of(a).substr(version_start(version_of(a)))}});
    if (!a.size.empty()) out += (out.empty() ? "" : " \xC2\xB7 ") + a.size;
    return out.empty() ? kind_word(a) : out;
}

std::vector<Store::SideRow> Store::option_rows(const App &a) const
{
    std::vector<SideRow> out;
    bool gap = false;
    auto add = [&](int id, Ico i, const std::string &title, const std::string &sub) {
        SideRow r{id, i, title, sub};
        r.gap = gap && !out.empty();
        gap = false;
        out.push_back(r);
    };
    const std::string inst = inst_v(a.id);
    const bool here = !inst.empty() && inst != "?";
    if (!page_open_ || page_id_ != a.id)
        add(OptPage, Ico::Page, tall(a) ? tr("Game Page") : tr("App Page"), a.blurb.empty() ? kind_line(a) : written(a.blurb));
    if (pinned(a.id)) add(OptPin, Ico::PinOff, tr("Unpin from Home"), tr("It stays in your Library"));
    else add(OptPin, Ico::Pin, tr("Pin to Home"), tr("Keep it on Home, in the order you like"));
    if (!a.custom)
    {
        const long long n = engine().like_count(a.id);
        add(OptLike, Ico::Heart, engine().liked(a.id) ? tr("Liked") : tr("Like"), n > 0 ? plural(n, N_("1 like"), N_("{n} likes")) : std::string(tr("Tell its developer it's good")));
    }
    gap = true;
    if (here && !a.saves.empty() && !a.custom) add(OptSaves, Ico::Saves, tr("Saves"), tr("Back them up, or restore an older one"));
    if (show_setup(a))
    {
        std::string names;
        for (const Slot &s : a.slots) names += (names.empty() ? "" : ", ") + s.label;
        add(OptCopy, Ico::GameFiles, game_ready(a) ? tr("Change Your Copy") : tr("Easy Setup"), names);
    }
    if (here && !a.mods.empty())
    {
        int on = 0;
        for (const App::Mod &m : a.mods) on += engine().mod_state(a, m) == 1;
        add(OptMods, Ico::Package, tr("Mods"), trf("{on} of {total} on", {{"on", std::to_string(on)}, {"total", std::to_string(a.mods.size())}}));
    }
    gap = true;
    if (here && !(a.beta && a.sig.empty()))
    {
        const bool on = auto_on(a.id) || prefs_.auto_all;
        add(OptAuto, Ico::Update, on ? tr("Updates on Its Own") : tr("Update Automatically"),
            prefs_.auto_all ? tr("On for every app, in Settings") : on ? tr("On. New releases install as soon as the store finds them")
                                                                       : tr("Installs new releases as soon as the store finds them"));
    }
    if (has_versions(a)) add(OptVersions, Ico::OlderVersions, tr("Older Releases"), tr("Go back to a version that worked"));
    if (a.custom) add(OptSource, Ico::Report, tr("Report Its Source"), source_line(a));
    else if (a.beta) add(OptFeedback, Ico::Chat, tr("Send Feedback"), tr("Tell its developer how this build runs"));
    else add(OptLogs, Ico::Report, tr("Report a Problem"), tr("Tell its developer what went wrong"));
    if (const Developer *d = dev_of(a)) add(OptDev, Ico::User, d->name, d->verified ? tr("Verified developer") : tr("Developer"));
    gap = true;
    if (here) add(OptDelete, Ico::Uninstall, tr("Uninstall"), a.saves.empty() ? tr("Its folder and everything in it go") : tr("You choose whether its saves stay"));
    return out;
}

void Store::press_option(int id)
{
    const std::string app = opt_app_;
    const App *a = find(app);
    if (!a) return;
    if (id == OptPin) { toggle_pin(app); return; }
    if (id == OptAuto) { toggle_auto(app); return; }
    if (id == OptLike)
    {
        const bool on = !engine().liked(app);
        engine().like(app, on);
        play(int(Sfx::Select));
        return;
    }
    if (id == OptDelete && engine().job().phase == Phase::Working)
    {
        toast(tr("Wait for the current job to finish first."), true);
        play(int(Sfx::Error));
        return;
    }
    side_ = SideNone;
    if (id == OptPage) { open(app); return; }
    if (!page_open_) page_id_ = app; /* what the questions below ask about */
    if (id == OptSaves) open_saves(app);
    else if (id == OptCopy) open_easy(app);
    else if (id == OptMods) open_mods(app);
    else if (id == OptVersions) open_versions(*a);
    else if (id == OptLogs) open_logs(app);
    else if (id == OptFeedback) open_feedback(app);
    else if (id == OptSource) report_source(a->source_value, true);
    else if (id == OptDev) open_dev(a->dev);
    else if (id == OptDelete)
    {
        confirm_ = true;
        confirm_sel_ = 0; /* Cancel first: deleting takes a deliberate move */
        confirm_saves_ = !a->saves.empty();
        confirm_t_ = 0;
        play(int(Sfx::Open));
    }
}

void Store::draw_options(Gfx &gfx, float k)
{
    const App *a = find(opt_app_);
    if (!a) return;
    const float x = draw_side(gfx, 660, k) + 49, w = 563;
    const float aw = tall(*a) ? 86.f : 96.f, ah = tall(*a) ? 122.f : 96.f, ay = tall(*a) ? 104.f : 117.f;
    soft_shadow(gfx, x, ay, aw, ah, 12, 10, 14, 0.5f);
    draw_art(gfx, *a, x, ay, aw, ah, tall(*a) ? 12.f : 20.f);
    const float tx = x + aw + 22, tw = w - aw - 22;
    const auto name = wrap(gfx, Font::ExtraBold, 28 * kHeadK, tw, a->name, 2);
    const float cy = name.size() > 1 ? 133.f : 148.f;
    for (std::size_t i = 0; i < name.size(); ++i) head(gfx, 28, tx, cy + float(i) * 32, C(kFrost), name[i]);
    body(gfx, 400, 19, tx, name.size() > 1 ? 200.f : 184.f, C(kMuted), fit(gfx, body_font(400), 19 * kBodyK, tw, opt_line(*a)));
    draw_side_rows(gfx, option_rows(*a), side_ == SideOptions ? side_sel_ : -1, x, 246, w, gfx.design_h() - 34, side_scroll_, 1.f);
}

/* ---- The page ------------------------------------------------------------------------------- */

Store::PageSlide Store::page_slide() const
{
    /* Coming in, the words from a little to the left, the card from a little to the right (from another
     * page, both from the right, and from the left going back to it); closing, everything fades. */
    PageSlide s;
    const float k = ease_out(page_t_);
    s.bg_a = s.left_a = s.panel_a = page_open_ ? k : k * k;
    if (!page_open_ || open_t_ >= 0.6f || prefs_.reduced_motion) return s;
    auto seg = [&](float delay, float dur) { const float q = clamp01((open_t_ - delay) / dur); return 1 - std::pow(1 - q, 3.f); };
    const float l = seg(0.04f, 0.40f), p = seg(0.10f, 0.42f);
    s.left_dx = (open_over_ ? 60 * open_side_ : -46.f) * (1 - l), s.left_a = l;
    s.panel_dx = 70 * (open_over_ ? open_side_ : 1.f) * (1 - p), s.panel_a = p;
    return s;
}

Store::StoreUnder Store::store_under() const
{
    StoreUnder u;
    if (page_open_)
    {
        const float q = prefs_.reduced_motion ? 1.f : clamp01(open_t_ / 0.16f);
        u.a = open_over_ ? 0.f : 1 - q;
        u.dx = -24 * q;
    }
    else if (close_t_ < 0.26f && !prefs_.reduced_motion)
    {
        u.a = ease_out(close_t_ / 0.26f);
        u.dx = -24 * (1 - u.a);
    }
    return u;
}

/* What's under the buttons: how the last thing went, else what's still in the way of playing it. */
std::string Store::page_word(const App &a, int &tone) const
{
    tone = 0;
    if (!notice_.empty())
    {
        tone = notice_bad_ ? 2 : notice_ == notice_warn_ ? 1 : 0;
        return notice_;
    }
    if (a.soon) return "";
    const std::string inst = inst_v(a.id);
    tone = 1;
    if (inst == "?") { tone = 0; return tr("It's on this PS5 already. RecompStore can look after it, without downloading it again."); }
    if (!inst.empty() && !a.payload)
        for (const Need &n : ready_items(a))
            if (n.state == 0 && !n.why.empty() && n.why != tr("Not set up yet.")) return n.label + ": " + n.why;
    if (!a.manual.empty())
        return inst.empty() ? tr("After installing, there's a step you do yourself: About has it.") : tr("There's one more step before it plays: About has it.");
    if (a.custom) return source_line(a);
    return "";
}

void Store::update_page(float dt, const App &a)
{
    /* About, opened: everything about it, scrolled. */
    if (notes_open_)
    {
        if (pressed(pad::BtnCircle) || pressed(pad::BtnCross))
        {
            notes_open_ = false;
            play(int(Sfx::Back));
            return;
        }
        const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
        const float step = pressed(pad::BtnL2) || pressed(pad::BtnR2) ? 640.f : 124.f;
        const float to = std::clamp(about_to_ + (d || pressed(pad::BtnR2) ? step : 0.f) - (u || pressed(pad::BtnL2) ? step : 0.f), 0.f, about_most_);
        if (to != about_to_) { about_to_ = to; play(int(Sfx::Move)); }
        return;
    }
    if (pressed(pad::BtnCircle))
    {
        if (!page_back_.empty() && find(page_back_.back()))
        {
            const std::string back = page_back_.back();
            page_back_.pop_back();
            open(back);
            open_side_ = -1;
            play(int(Sfx::Back));
            return;
        }
        close();
        return;
    }
    if (pressed(pad::BtnSquare))
    {
        const App *t = &a;
        if (page_rel_ >= 0)
        {
            const auto rows = related_rows(a);
            if (page_rel_ < int(rows.size()) && !rows[std::size_t(page_rel_)].apps.empty())
                t = rows[std::size_t(page_rel_)].apps[std::size_t(std::clamp(page_rel_col_, 0, int(rows[std::size_t(page_rel_)].apps.size()) - 1))];
        }
        if (t && !t->soon) open_options(t->id);
        else play(int(Sfx::Error));
        return;
    }
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    if (page_rel_ >= 0)
    {
        update_related(dt, a, l, r, u, d);
        return;
    }
    if (a.soon) page_at_ = 2;
    const int at = a.soon ? 2 : std::clamp(page_at_ + (r ? 1 : 0) - (l ? 1 : 0), 0, 2);
    if (at != page_at_) { page_at_ = at; play(int(Sfx::Move)); }
    if (d && !related_rows(a).empty())
    {
        page_rel_ = 0;
        page_rel_col_ = 0;
        play(int(Sfx::Move));
        return;
    }
    if (!pressed(pad::BtnCross)) return;
    if (page_at_ == 0) press_primary();
    else if (page_at_ == 1) open_options(a.id);
    else
    {
        notes_open_ = true;
        about_y_ = about_to_ = 0;
        play(int(Sfx::Open));
    }
}

void Store::draw_page(Gfx &gfx)
{
    const App *ap = find(page_id_);
    if (!ap || page_t_ < 0.01f) return;
    const App &a = *ap;
    const PageSlide sl = page_slide();
    const auto related = related_rows(a);
    const bool game = tall(a);
    const float wide = about_x() - kX - 72; /* the room beside the About card */

    /* Where the rows under it start: under the About card when that's the longer. */
    const float below = game ? 841.f : 779.f;
    std::vector<float> row_y;
    float end = below;
    for (const RelRow &r : related)
    {
        row_y.push_back(end);
        end += 54.f + (rel_tall(r) ? 318 : 212) + kUnderTile + 44;
    }
    page_rel_ = related.empty() ? -1 : std::min(page_rel_, int(related.size()) - 1);
    if (page_rel_ < 0) page_scroll_to_ = 0;
    else
    {
        const float y = row_y[std::size_t(page_rel_)], h = 54.f + (rel_tall(related[std::size_t(page_rel_)]) ? 318 : 212) + kUnderTile;
        page_scroll_to_ = std::clamp(y + h / 2 - (kTopEnd + foot_y()) / 2, 0.f, std::max(0.f, end - foot_y()));
    }
    ease_to(page_scroll_, page_scroll_to_, dt_, 13);
    const float sy = page_scroll_;
    const bool on = page_open_ && page_rel_ < 0 && !notes_open_;

    gfx.push_clip(0, kTopEnd - 8, gfx.design_w(), foot_y() - kTopEnd + 8, kTopFade);
    gfx.set_layer(sl.left_dx, -sy, sl.left_a * clamp01(1 - sy / 520));
    /* Its console and labels, small over its name. */
    {
        const ConsoleName *c = game ? console_name(a.console) : nullptr;
        std::string line = a.soon ? std::string(tr("Coming Soon")) : c ? std::string() : kind_word(a);
        if (c) line += (line.empty() ? "" : " \xC2\xB7 ") + std::string(tr(c->name));
        int n = 0;
        for (const std::string &t : a.tags)
            if (n < 2 && (!c || t != c->name)) { line += " \xC2\xB7 " + t; ++n; }
        const std::string up = caps(line);
        gfx.panel(kX, 329, 10, 10, c ? C(c->dot) : tone(), 1.f, 5);
        float x = kX + 20;
        x += body(gfx, 700, 15, x, 334, tone(), gfx.can_draw(up) ? up : line, Align::Left, 2.1f) + 18;
        auto mark = [&](const std::string &s) {
            draw_badge(gfx, x, 319.5f, s);
            x += body_w(gfx, 700, 15, s) + 30;
        };
        if (a.beta) mark(tr("Beta"));
        if (a.testing) mark(tr("Testers Only"));
        if (a.custom) mark(tr("From a source you added"));
        if (a.payload) mark(tr("Payload"));
    }
    /* Its logo, else its icon and its name. */
    float by;
    if (game)
    {
        if (!logo_or_name(gfx, a, kX, 364, 900, 176, page_logo_))
        {
            float px = 84;
            while (px > 52 && head_w(gfx, px, a.name) > wide - 16) px -= 4;
            const auto name = wrap(gfx, Font::ExtraBold, px * kHeadK, wide, a.name, 2);
            for (std::size_t i = 0; i < name.size(); ++i)
                head(gfx, px, kX, 364 + 88 + (float(i) - float(name.size() - 1) / 2) * px * 1.05f, C(kFrost), name[i]);
        }
        const ConsoleName *c = console_name(a.console);
        std::string s = c ? std::string(tr(c->name)) : kind_word(a);
        std::string own = a.soon ? a.date : a.payload ? std::string() : !a.needs.empty() ? trf("You bring: {thing}", {{"thing", a.needs}}) : a.has_setup ? std::string(tr("You bring your own copy")) : std::string();
        ico(gfx, Ico::Games, kX + 12, 590, 24, C(kDim));
        float x = kX + 34;
        x += body(gfx, 600, 23, x, 590, C(kFrost), s);
        /* The dot on its own, so it stays between the two in Arabic too. */
        if (!own.empty())
        {
            x += body(gfx, 500, 23, x, 590, C(kSoft), " \xC2\xB7 ");
            body(gfx, 500, 23, x, 590, C(kSoft), fit(gfx, body_font(500), 23 * kBodyK, kX + wide - x, own));
        }
        by = 638;
    }
    else
    {
        soft_shadow(gfx, kX, 364, 200, 200, 20, 14, 22, 0.5f);
        draw_art(gfx, a, kX, 364, 200, 200, 20);
        const float x = kX + 232, room = about_x() - 60 - x;
        const float lh = a.logo_url.empty() ? -1.f : draw_logo(gfx, a, LogoPlace{}, x, 364 + 30, room, 140, 0.f);
        if (lh >= 0) draw_logo(gfx, a, LogoPlace{}, x, 464 - lh / 2, room, 140, 1.f);
        else
        {
            float px = 84;
            while (px > 48 && head_w(gfx, px, a.name) > room) px -= 4;
            const auto name = wrap(gfx, Font::ExtraBold, px * kHeadK, room, a.name, 2);
            for (std::size_t i = 0; i < name.size(); ++i)
                head(gfx, px, x, 464 + (float(i) - float(name.size() - 1) / 2) * px * 1.05f, C(kFrost), name[i]);
        }
        by = 610;
    }
    /* Who made it. */
    {
        const Developer *d = dev_of(a);
        const std::string who = maker(a);
        float x = kX;
        if (!who.empty())
        {
            const std::string line = trf("By {author}", {{"author", "\x01"}});
            const std::size_t p = line.find('\x01');
            std::string pre = p == std::string::npos ? std::string() : line.substr(0, p);
            const std::string post = p == std::string::npos ? std::string() : line.substr(p + 1);
            /* The space is added by hand: at the end of Arabic it would land on the far side. */
            const bool gap = !pre.empty() && pre.back() == ' ';
            if (gap) pre.pop_back();
            if (!pre.empty()) x += body(gfx, 400, 23, x, by, C(kSoft), pre) + (gap ? 6.f : 0.f);
            x += body(gfx, 600, 23, x, by, C(kFrost), fit(gfx, body_font(600), 23 * kBodyK, 700, who));
            if (!post.empty()) x += body(gfx, 400, 23, x, by, C(kSoft), post);
            if (d && d->verified) { draw_seal(gfx, x + 20, by, 22, C(kCyan)); x += 32; }
        }
        if (!a.credits.empty() && x < kX + 860)
            body(gfx, 400, 23, x, by, C(kSoft), fit(gfx, body_font(400), 23 * kBodyK, kX + wide - x, (x > kX ? " \xC2\xB7 " : "") + a.credits));
    }
    /* What to do. */
    const float bty = game ? 692.4f : 664.2f;
    float w1 = 0;
    if (!a.soon)
    {
        const bool busy = page_busy(a);
        w1 = draw_big(gfx, kX, bty, primary_word(a), busy ? Ico::None : on && page_at_ == 0 ? Ico::BtnCross : primary_icon(a), true, focus_k("pg0", on && page_at_ == 0));
        draw_big(gfx, kX + w1 + 22, bty, tr("Options"), Ico::BtnSquare, false, focus_k("pg1", on && page_at_ == 1));
    }
    draw_page_word(gfx, a, kX, bty + 74 + 22);
    gfx.set_layer(sl.panel_dx, -sy, sl.panel_a * clamp01(1 - sy / 520));
    draw_about(gfx, a, about_x(), kAboutY, kAboutW, focus_k("pg2", on && page_at_ == 2));

    /* The rows under it. */
    gfx.set_layer(sl.left_dx * 0.4f, 0, sl.left_a);
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < int(related.size()); ++i)
        {
            if ((i == page_rel_) != (pass == 1)) continue;
            const RelRow &r = related[std::size_t(i)];
            const bool covers = rel_tall(r);
            const float y = row_y[std::size_t(i)] - sy, th = covers ? 318.f : 212.f, ty = y + 54.f, tw = 212, step = 238;
            if (y > foot_y() || ty + th + kUnderTile < kTopEnd - 40) continue;
            head(gfx, 27, kX, y + 14.9f, C(kFrost), r.title);
            if (const Developer *d = dev_by_slug(r.dev); d && d->verified) draw_seal(gfx, kX + head_w(gfx, 27, r.title) + 20, y + 14.9f, 22, C(kCyan));
            const int n = int(r.apps.size()), col = i == page_rel_ ? std::clamp(page_rel_col_, 0, n - 1) : 0;
            const float all = float(n) * step - (step - tw), to = std::clamp(float(col) * step + tw / 2 - page_w() / 2, 0.f, std::max(0.f, all - page_w()));
            float &off = k_["rx/" + a.id + "/" + std::to_string(i)];
            ease_to(off, to, dt_, 18);
            for (int step2 = 0; step2 < 2; ++step2)
                for (int j = 0; j < n; ++j)
                {
                    const bool here = page_open_ && i == page_rel_ && j == col;
                    if (here != (step2 == 1)) continue;
                    const float x = kX + float(j) * step - off;
                    if (x > gfx.design_w() || x + tw < 0) continue;
                    const float k = focus_k("rel" + std::to_string(i) + "/" + std::to_string(j), here && !notes_open_);
                    if (const App *ra = r.apps[std::size_t(j)])
                    {
                        const bool c = tall(*ra);
                        const float h = c ? th : tw, yy = ty + (covers && !c ? th - tw : 0);
                        draw_card(gfx, *ra, x, yy, tw, c && !covers ? tw : h, k, badge_of(*ra));
                        draw_card_text(gfx, *ra, x, ty + th, tw, k);
                    }
                    else if (const Developer *dv = dev_by_slug(r.dev))
                        draw_dev_tile(gfx, *dv, x, ty + (covers ? th - tw : 0), tw, k);
                }
        }
    gfx.set_layer();
    gfx.pop_clip();
}

/* A row of covers, or of square icons: covers when its first ones are games. */
bool Store::rel_tall(const RelRow &r) const
{
    int games = 0, n = 0;
    for (const App *a : r.apps)
        if (a) { ++n; games += tall(*a); }
    return games * 2 > n;
}

bool Store::page_busy(const App &a) const
{
    const JobState j = engine().job();
    return j.phase == Phase::Working && j.app_id == a.id;
}

/* The page's buttons, 74 high. */
float Store::draw_big(Gfx &gfx, float x, float y, const std::string &label, Ico i, bool main, float k)
{
    const float px = main ? 25.f : 22.f, h = 74;
    const float w = 25 + (i == Ico::None ? 0.f : 28 + 12) + (main ? body_w(gfx, 800, px, label) : body_w(gfx, 500, px, label)) + (i == Ico::None ? 25 : 27);
    const float z = 1 + 0.04f * k, cw = w * z, ch = h * z, cx = x - (cw - w) / 2, cy = y - (ch - h) / 2;
    focus_shape(gfx, cx, cy, cw, ch, 12, k);
    if (main) gfx.panel(cx, cy, cw, ch, tone(), 1.f, 12);
    else gfx.panel(cx, cy, cw, ch, C(kMidnight, 0.82f), 1.f, 12, C(kFrost, 0.16f), 1.f);
    const Color ink = main ? C(0x08101C) : C(kFrost);
    float tx = x + 25;
    if (i != Ico::None)
    {
        ico(gfx, i, tx + 14, y + h / 2, 28, ink);
        tx += 40;
    }
    body(gfx, main ? 800 : 500, px, tx, y + h / 2, ink, label);
    return w;
}

/* Under the buttons: how far the install is, or a line about how things stand. */
void Store::draw_page_word(Gfx &gfx, const App &a, float x, float y)
{
    const JobState j = engine().job();
    if (page_busy(a) && j.kind != "delete")
    {
        const float frac = j.total ? float(double(j.done) / double(j.total)) : 0.f;
        draw_bar40(gfx, x, y, 420, 8, frac, j.total == 0);
        body(gfx, 400, 18, x + 442, y + 4, C(kSoft), job_line(j));
        return;
    }
    int t = 0;
    const std::string s = page_word(a, t);
    if (s.empty()) return;
    const Color c = t == 2 ? C(0xFFB4A8) : t == 1 ? C(kAmber) : C(kSoft);
    const auto lines = wrap(gfx, body_font(500), 19 * kBodyK, 1010, s, 2);
    ico(gfx, t == 2 ? Ico::Alert : t == 1 ? Ico::Info : Ico::Ready, x + 11, y + 9, 22, c);
    for (std::size_t i = 0; i < lines.size(); ++i) body(gfx, 500, 19, x + 34, y + 9 + float(i) * 27, c, lines[i]);
}

/* "Downloading · 312 MB of 476 MB · 5.6 MB/s" */
std::string Store::job_line(const JobState &j) const
{
    std::string s = step_text(j.step);
    if (j.total && (j.step.rfind("Download", 0) == 0 || j.step.rfind("Copying", 0) == 0 || j.step == "Installing"))
        s += " \xC2\xB7 " + trf("{done} of {total}", {{"done", size_text(j.done)}, {"total", size_text(j.total)}});
    else if (j.total)
        s += " \xC2\xB7 " + std::to_string(int(100.0 * double(j.done) / double(j.total))) + "%";
    else if (j.done && j.step.rfind("Download", 0) == 0)
        s += " \xC2\xB7 " + size_text(j.done);
    if (speed_ > 0.05f && j.total)
    {
        char sp[32];
        std::snprintf(sp, sizeof sp, speed_ < 10 ? "%.1f MB/s" : "%.0f MB/s", double(speed_));
        s += std::string(" \xC2\xB7 ") + sp;
    }
    return s;
}

std::string Store::about_title(const App &a) const
{
    static const char *const names[4] = {N_("About This Recomp"), N_("About This Emulator"), N_("About This App"), N_("About This Tool")};
    const int c = category_index(a.category);
    bool recomp = false;
    for (const std::string &t : a.tags) recomp = recomp || t.rfind("Recomp", 0) == 0;
    return c == 0 && !recomp ? tr("About This Game") : tr(names[c]);
}

/* The card on the page: what it is, what it needs, and its numbers. */
void Store::draw_about(Gfx &gfx, const App &a, float x, float y, float w, float k)
{
    const float in = 35, iw = w - 70;
    const auto text = wrap(gfx, body_font(400), 20 * kBodyK, iw, written(a.description.empty() ? a.blurb : a.description), 3);
    std::string label, value;
    std::uint32_t tone_c = kFrost;
    int have = 0;
    const bool setup = show_setup(a);
    if (setup)
        for (const Slot &s : a.slots) have += slot_ready(a, s);
    if (a.soon) { label = tr("Coming"); value = a.date.empty() ? std::string(tr("No date yet")) : a.date; }
    else if (!a.manual.empty()) { label = tr("Manual Setup"); value = a.manual; tone_c = 0xFFD9A0; }
    else if (setup && !game_ready(a)) { label = tr("Your files"); value = trf("{n} of {total} in place", {{"n", std::to_string(have)}, {"total", std::to_string(a.slots.size())}}); tone_c = 0xFFD9A0; }
    else if (setup) { label = tr("Your files"); value = tr("Ready"); }
    else if (!a.needs.empty()) { label = tr("You bring"); value = a.needs; }
    else if (a.payload) { label = tr("How It Works"); value = tr("Send runs it with your payload loader"); }
    else if (a.has_setup || a.category == "games") { label = tr("You bring"); value = a.has_setup ? tr("Your own copy of the game") : tr("Nothing: install it and play"); if (!a.has_setup) label = tr("Setup"); }
    else if (a.category == "emulators") { label = tr("You bring"); value = tr("Your own games"); }
    else { label = tr("Setup"); value = tr("Plug and play"); }

    std::vector<std::pair<std::string, std::string>> rows;
    const ChartStat *cs = charts_.stat(a.id);
    const std::string v = version_of(a);
    if (!v.empty() && !a.soon) rows.push_back({tr("Version"), v.substr(version_start(v))});
    if (!a.size.empty()) rows.push_back({tr("Size"), a.size});
    if (cs && cs->installs > 0) rows.push_back({tr("Installs"), grouped(cs->installs)});
    if (const long long n = engine().like_count(a.id); n > 0) rows.push_back({tr("Likes"), grouped(n)});
    if (const long long n = cs && cs->stars >= 0 ? cs->stars : a.stars; n > 0) rows.push_back({tr("Stars on GitHub"), grouped(n)});
    if (a.soon && !a.repo.empty()) rows.push_back({tr("Follow it"), "github.com/" + a.repo});
    else if (a.soon && !a.url.empty()) rows.push_back({tr("Follow it"), a.url});
    if (rows.size() > 3) rows.resize(3);

    const float h = 71.8f + 31 * float(text.size()) + 14 + 88.2f + (rows.empty() ? 24.f : 10 + 64 * float(rows.size()));
    if (k > 0.01f) focus_shape(gfx, x, y, w, h, 12, k);
    else soft_shadow(gfx, x, y, w, h, 12, 14, 34, 0.4f);
    gfx.panel(x, y, w, h, C(0x0B0E1C, 0.84f), 1.f, 12, C(kFrost, 0.14f), 1.f);
    head(gfx, 28, x + in, y + 46.4f, C(kFrost), about_title(a));
    ico(gfx, Ico::ChevronRight, x + w - in - 8, y + 46.4f, 24, C(kMuted, 0.5f + 0.5f * k));
    float ty = y + 71.8f;
    for (std::size_t i = 0; i < text.size(); ++i) body(gfx, 400, 20, x + in, ty + 15.5f + 31 * float(i), C(0xD5DCE6), text[i]);
    ty += 31 * float(text.size()) + 14;
    gfx.panel(x + in, ty, iw, 88.2f, C(kFrost, 0.06f), 1.f, 8);
    const std::string up = caps(label);
    body(gfx, 700, 14, x + in + 18, ty + 25.8f, C(kDim), gfx.can_draw(up) ? up : label, Align::Left, 1.68f);
    body(gfx, 600, 19, x + in + 18, ty + 58.9f, C(tone_c), fit(gfx, body_font(600), 19 * kBodyK, iw - 36, value));
    ty += 88.2f + 10;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const float ry = ty + 64 * float(i);
        if (i) gfx.panel(x + in, ry - 6, iw, 1, C(kFrost, 0.08f), 1.f, 0);
        const float lw = body(gfx, 400, 19, x + in, ry + 27.5f, C(kMuted), rows[i].first);
        body(gfx, 600, 19, x + w - in, ry + 27.5f, C(kFrost), fit(gfx, body_font(600), 19 * kBodyK, iw - lw - 24, rows[i].second), Align::Right);
    }
}

/* Everything about it, over the page: what it is, what it needs, the details, who made it, and every
 * release's notes. */
std::string Store::for_game_name(const App &a) const
{
    if (a.for_game.empty()) return "";
    if (const App *g = find(a.for_game)) return g->name;
    return a.for_game;
}

void Store::layout_about(Gfx &gfx, const App &a, float w)
{
    std::vector<Release> rel;
    const int st = page_notes(a, rel);
    const std::string key = a.id + "#" + std::to_string(revision_) + "#" + inst_v(a.id) + "#" + std::to_string(st) + "#" + std::to_string(rel.size()) + "#" + language_code(language()) +
                            std::to_string(engine().translations_seen()) + (prefs_.tr_written ? "t" : "o") + (prefs_.advanced ? "a" : "");
    if (key == about_key_) return;
    about_key_ = key;
    std::vector<NoteLine> &out = about_lines_;
    out.clear();
    auto text = [&](int kind, const std::string &s) {
        const AboutStyle f = about_style(kind);
        std::size_t at = 0;
        while (at <= s.size())
        {
            const std::size_t end = std::min(s.find('\n', at), s.size());
            const std::string line = s.substr(at, end - at);
            if (line.empty()) { if (!out.empty() && out.back().kind != 5) out.push_back({5, ""}); }
            else
                for (const std::string &l : wrap(gfx, body_font(f.weight), f.px * kBodyK, w, line, 60)) out.push_back({kind, l});
            if (end == s.size()) break;
            at = end + 1;
        }
    };
    auto part = [&](const std::string &s) {
        if (!out.empty()) { out.push_back({5, ""}); out.push_back({5, ""}); }
        const std::string up = caps(s);
        out.push_back({9, gfx.can_draw(up) ? up : s});
    };
    auto row = [&](const std::string &l, const std::string &v) { if (!v.empty()) out.push_back({7, l + "\t" + v}); };
    const std::string about = written(a.description.empty() ? a.blurb : a.description);
    text(3, about);
    if (about != (a.description.empty() ? a.blurb : a.description)) out.push_back({1, tr("Translated automatically")});
    if (!a.manual.empty()) { part(tr("Not plug and play")); text(8, a.manual); }
    if (!a.soon && !a.custom && (a.category == "games" || a.category == "emulators" || !a.needs.empty()) && !a.payload)
    {
        part(tr("What You Need"));
        for (const Need &n : ready_items(a)) row(n.label, n.state == 1 ? std::string(tr("Ready")) : n.why.empty() ? std::string(tr("The store can't tell")) : n.why);
        if (!a.needs.empty()) row(tr("You bring"), trf("Your {thing}", {{"thing", a.needs}}));
        text(1, a.category == "emulators" && a.needs.empty()
                    ? tr("RecompStore doesn't host any games. Play your own legally obtained copies.")
                    : tr("RecompStore doesn't host any game files. Set it up from your own legally obtained copy."));
    }
    part(tr("Details"));
    {
        std::string kind = kind_word(a);
        for (const std::string &t : a.tags) kind += " \xC2\xB7 " + t;
        const std::string moved = moved_id(a.id);
        std::string tid = !moved.empty() ? trf("{id} ({old} was taken on this PS5)", {{"id", moved}, {"old", own_id(a.id)}})
                          : a.custom ? (own_id(a.id).rfind("gh-", 0) != 0 ? own_id(a.id) : a.title_id) : a.id;
        const std::string inst = inst_v(a.id);
        row(tr("Version"), version_of(a));
        if (!inst.empty() && inst != "?") row(tr("On this PS5"), inst);
        row(tr("Kind"), kind);
        row(trc("size", "Download"), a.size);
        if (!a.soon) row(tr("Installs to"), a.payload ? std::string(tr("A payload: Send runs it"))
                                            : a.custom && installed_id(a.id).rfind("gh-", 0) == 0 ? std::string(kHomebrew) + "/" + (a.title_id.empty() ? std::string(tr("<its title ID>")) : a.title_id) : app_folder(a.id));
        if (!a.payload && !a.soon) row(tr("Title ID"), tid);
        row(tr("For"), for_game_name(a));
        row(tr("Source"), a.beta ? std::string("recompstore.com (beta)") : !a.repo.empty() ? "github.com/" + a.repo : a.url);
        row(tr("Added from"), a.custom ? (a.source_name.empty() ? a.source_value : a.source_name) : std::string());
        const ChartStat *cs = charts_.stat(a.id);
        if (cs && cs->installs > 0) row(tr("Installs"), grouped(cs->installs));
        if (const long long n = cs && cs->stars >= 0 ? cs->stars : a.stars; n > 0) row(tr("Stars on GitHub"), grouped(n));
    }
    if (!a.credits.empty()) { part(tr("Credits")); text(3, a.credits); }
    if (has_notes_box(a) && !a.soon)
    {
        part(tr("What's New"));
        if (st > 0)
        {
            std::vector<NoteLine> notes;
            notes_lines_for(gfx, rel, w, notes);
            out.insert(out.end(), notes.begin(), notes.end());
        }
        else
        {
            if (!a.news.empty()) text(3, written(a.news, true));
            text(1, st == 0 ? tr("Loading the notes from GitHub\xE2\x80\xA6") : tr("GitHub's notes couldn't be loaded right now. Check back when the PS5 is online."));
        }
    }
}

void Store::draw_about_sheet(Gfx &gfx, const App &a)
{
    if (notes_t_ < 0.01f) return;
    const float W = 980, H = gfx.design_h(), k = notes_t_, x = draw_side(gfx, W, k) + 60, w = W - 120, top = 156;
    layout_about(gfx, a, w);
    const float al = 1;
    float total = 0;
    for (const NoteLine &l : about_lines_) total += about_style(l.kind).height;
    about_most_ = std::max(0.f, total + 40 - (H - top));
    about_to_ = std::clamp(about_to_, 0.f, about_most_);
    ease_to(about_y_, about_to_, dt_, 18);
    gfx.push_clip(x - 60, top - 16, W, H - top + 16);
    float y = top - about_y_;
    for (const NoteLine &l : about_lines_)
    {
        const AboutStyle s = about_style(l.kind);
        if (y > H) break;
        if (y + s.height > top - 30 && l.kind != 5)
        {
            const float cy = y + s.height / 2;
            if (l.kind == 7)
            {
                const std::size_t t = l.text.find('\t');
                const float lw = body(gfx, 400, s.px, x, cy, C(kMuted, al), l.text.substr(0, t));
                body(gfx, 600, s.px, x + w, cy, C(kFrost, al), fit(gfx, body_font(600), s.px * kBodyK, w - lw - 30, l.text.substr(t + 1)), Align::Right);
                gfx.panel(x, y + s.height - 1, w, 1, C(kFrost, 0.07f * al), 1.f, 0);
            }
            else if (s.weight == 900) head(gfx, s.px, x, cy, C(s.color, al), l.text);
            else
            {
                if (l.kind == 4) gfx.panel(x + 5, cy - 3, 6, 6, C(kCyan, al), 1.f, 3);
                body(gfx, s.weight, s.px, x + (l.kind == 4 || l.kind == 6 ? 24.f : 0.f), cy, C(s.color, al), l.text, Align::Left, l.kind == 9 ? 2.1f : 0.f);
            }
        }
        y += s.height;
    }
    gfx.pop_clip();
    /* Its name stays at the top; what scrolls under it fades. */
    head(gfx, 34, x, 96, C(kFrost, al), fit(gfx, Font::ExtraBold, 34 * kHeadK, w, a.name));
    gfx.panel(x, top - 18, w, 1, C(kFrost, (about_y_ > 2 ? 0.16f : 0.08f) * al), 1.f, 0);
}

/* ---- Easy Setup ------------------------------------------------------------------------------ */

void Store::open_easy(const std::string &id)
{
    const App *a = find(id);
    if (!a || !show_setup(*a)) { play(int(Sfx::Error)); return; }
    page_id_ = id; /* the file browser's app */
    easy_app_ = id;
    easy_ = true;
    easy_done_ = false;
    easy_t_ = 0;
    easy_y_ = 0;
    easy_sel_ = 0;
    notice_.clear();
    for (int i = 0; i < int(a->slots.size()); ++i)
        if (const Slot &s = a->slots[std::size_t(i)]; s.required && !slot_ready(*a, s) && !chosen_.count(a->id + "/" + s.key)) { easy_sel_ = i; break; }
    play(int(Sfx::Open));
}

bool Store::easy_working(const App &a) const
{
    const JobState j = engine().job();
    return j.phase != Phase::Idle && j.kind == "setup" && j.app_id == a.id;
}

int Store::easy_left(const App &a) const
{
    int n = 0;
    for (const Slot &s : a.slots) n += s.required && slot_kind_known(s.kind) && !slot_ready(a, s) && !chosen_.count(a.id + "/" + s.key);
    return n;
}

int Store::easy_chosen(const App &a) const
{
    int n = 0;
    for (const Slot &s : a.slots) n += chosen_.count(a.id + "/" + s.key) ? 1 : 0;
    return n;
}

bool Store::update_easy(float dt)
{
    const App *a = find(easy_app_);
    if (!a || !show_setup(*a)) { easy_ = false; return true; }
    const int n = int(a->slots.size());
    if (pressed(pad::BtnCircle))
    {
        easy_ = false; /* what's going goes on: Downloads shows it */
        play(int(Sfx::Back));
        return true;
    }
    if (easy_working(*a))
    {
        easy_was_ = true;
        if (pressed(pad::BtnCross))
        {
            easy_ = false;
            toast(trf("{name} is being set up. Downloads shows how far it is.", {{"name", a->name}}));
            play(int(Sfx::Back));
        }
        return true;
    }
    if (easy_was_)
    {
        /* It just finished: ready to play, or what went wrong is under the list. */
        easy_was_ = false;
        easy_done_ = game_ready(*a) && !notice_bad_;
        easy_sel_ = easy_done_ ? 0 : easy_sel_;
    }
    if (easy_done_)
    {
        const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
        const int s = std::clamp(easy_sel_ + (r ? 1 : 0) - (l ? 1 : 0), 0, 1);
        if (s != easy_sel_) { easy_sel_ = s; play(int(Sfx::Move)); }
        if (pressed(pad::BtnCross))
        {
            const bool go = easy_sel_ == 0;
            easy_ = easy_done_ = false;
            if (go) press_app(a->id);
            else play(int(Sfx::Back));
        }
        return true;
    }
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    const int s = std::clamp(easy_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n);
    if (s != easy_sel_) { easy_sel_ = s; play(int(Sfx::Move)); }
    if (!pressed(pad::BtnCross)) return true;
    if (easy_sel_ < n)
    {
        const Slot &sl = a->slots[std::size_t(easy_sel_)];
        const std::string key = a->id + "/" + sl.key;
        if (!slot_kind_known(sl.kind)) play(int(Sfx::Error));
        else if (slot_fetchable(sl) && !chosen_.count(key) && !slot_ready(*a, sl))
        {
            /* A Title Update the store downloads itself: Change picks a file instead. */
            chosen_[key] = kDownloadChoice;
            notice_.clear();
            easy_next(*a);
            play(int(Sfx::Select));
        }
        else open_picker(*a, easy_sel_);
        return true;
    }
    if (easy_chosen(*a) == 0)
    {
        if (game_ready(*a)) { easy_ = false; press_app(a->id); }
        else play(int(Sfx::Error));
        return true;
    }
    if (engine().job().phase == Phase::Working)
    {
        notice_ = tr("Wait for the current install or setup to finish first.");
        notice_bad_ = true;
        play(int(Sfx::Error));
        return true;
    }
    press_setup(*a);
    return true;
}

/* On to the next file that's needed, else the button. */
void Store::easy_next(const App &a)
{
    for (int i = 0; i < int(a.slots.size()); ++i)
        if (const Slot &s = a.slots[std::size_t(i)]; s.required && slot_kind_known(s.kind) && !slot_ready(a, s) && !chosen_.count(a.id + "/" + s.key)) { easy_sel_ = i; return; }
    easy_sel_ = int(a.slots.size());
}

/* A disc with the game's logo on it, turned by spin (radians). */
void Store::draw_disc(Gfx &gfx, const App &a, float cx, float cy, float r, float spin, float alpha)
{
    if (alpha <= 0.003f) return;
    const float c = std::cos(spin), s = std::sin(spin);
    auto at = [&](float x, float y) { return Corner{cx + x * c - y * s, cy + x * s + y * c, 1}; };
    auto quad = [&](float x0, float y0, float x1, float y1, Corner q[4]) { q[0] = at(x0, y0), q[1] = at(x1, y0), q[2] = at(x1, y1), q[3] = at(x0, y1); };
    Corner q[4];
    soft_shadow(gfx, cx - r, cy - r, 2 * r, 2 * r, r, 18, 30, 0.6f * alpha);
    gfx.panel(cx - r, cy - r, 2 * r, 2 * r, C(0x34467A, alpha), 0.45f, r, C(0xC9D3E0, 0.75f * alpha), 2.f);
    const float in = r - 4;
    if (Texture *t = pic(a, PicBlur))
    {
        float uv[4];
        cover_uv(t, 1, 1, 0.5f, 0.5f, 1.f, uv);
        quad(-in, -in, in, in, q);
        gfx.quad3d(t, q, 2 * in, 2 * in, {0.75f, 0.8f, 1.f, 0.45f * alpha}, in, false, false, uv);
    }
    if (Texture *l = pic(a, PicLogo))
    {
        const float as = float(l->width) / float(std::max(1, l->height));
        float w = r * 1.0f, h = w / as;
        if (h > r * 0.36f) { h = r * 0.36f; w = h * as; }
        quad(-w / 2, -r * 0.64f - h / 2, w / 2, -r * 0.64f + h / 2, q);
        gfx.quad3d(l, q, w, h, {1, 1, 1, alpha}, 0, false, false);
    }
    else
    {
        const std::string name = fit(gfx, Font::ExtraBold, r * 0.15f, r * 1.1f, a.name);
        gfx.text_mapped(Font::ExtraBold, r * 0.15f, name, C(kFrost, alpha), Align::Center, [&](float x, float y) { return at(x, y - r * 0.64f); });
    }
    /* The light across it stays still as it turns. */
    gfx.blob(cx + r * 0.42f, cy + r * 0.42f, r * 0.9f, r * 0.9f, {1, 1, 1, 0.10f * alpha});
    const float rings[4][2] = {{0.36f, 0.9f}, {0.30f, 1.f}, {0.22f, 1.f}, {0.125f, 1.f}};
    const std::uint32_t cols[4] = {0xE6DCC8, 0x5B6473, 0xCBD3DF, 0x05080F};
    for (int i = 0; i < 4; ++i)
        gfx.panel(cx - r * rings[i][0], cy - r * rings[i][0], 2 * r * rings[i][0], 2 * r * rings[i][0], C(cols[i], rings[i][1] * alpha), i == 2 ? 0.55f : 0.8f, r * rings[i][0]);
}

void Store::draw_easy(Gfx &gfx)
{
    const App *ap = find(easy_app_);
    easy_t_ = prefs_.reduced_motion ? (easy_ ? 1.f : 0.f) : std::clamp(easy_t_ + (easy_ ? dt_ : -dt_) * 5.f, 0.f, 1.f);
    if (!ap || easy_t_ <= 0.003f) return;
    const App &a = *ap;
    const float k = ease_out(easy_t_);
    gfx.set_layer(0, 0, 1);
    /* Its own room: midnight, two soft lights. */
    const float pw = gfx.design_w(), ph = gfx.design_h();
    gfx.panel(0, 0, pw, ph, C(prefs_.oled ? 0x000000 : kMidnight, k), 1.f, 0);
    gfx.blob(pw * 0.24f, ph * 0.45f, pw * 0.62f, ph * 0.95f, {0.27f, 0.38f, 0.41f, (prefs_.oled ? 0.3f : 0.6f) * k});
    gfx.blob(pw * 0.52f, ph * 0.2f, pw * 0.55f, ph * 0.8f, {0.35f, 0.19f, 0.16f, (prefs_.oled ? 0.2f : 0.45f) * k});
    /* What's on it is laid out 1920x1080, in the middle of the page. */
    const float W = 1920, H = 1080;
    gfx.set_layer((pw - W) / 2, (ph - H) / 2 + (prefs_.reduced_motion ? 0.f : 16 * (1 - k)), k);
    const JobState j = engine().job();
    const bool working = easy_working(a);
    bool disc = false;
    for (const Slot &s : a.slots) disc = disc || s.kind == "iso" || s.kind == "image";
    easy_spin_ += dt_ * (working ? 3.4f : 0.f);
    auto art = [&](float cx, float cy, float r) {
        if (disc) { draw_disc(gfx, a, cx, cy, r, prefs_.reduced_motion ? 0.f : easy_spin_, 1.f); return; }
        const float h = r * 2.1f, w = h * 2 / 3;
        soft_shadow(gfx, cx - w / 2, cy - h / 2, w, h, 12, 16, 28, 0.6f);
        if (tall(a)) draw_art(gfx, a, cx - w / 2, cy - h / 2, w, h, 12);
        else draw_art(gfx, a, cx - r, cy - r, 2 * r, 2 * r, 28);
    };
    if (working || easy_done_)
    {
        /* Being set up: how far, and what it's on; then ready. */
        art(W / 2, 316, 170);
        const std::string st = j.step;
        const bool reading = working && (st.rfind("Reading", 0) == 0 || st.rfind("Finding", 0) == 0 || st.rfind("Starting", 0) == 0 || st.empty());
        const bool checking = working && st.rfind("Checking", 0) == 0;
        const int at = easy_done_ ? 3 : reading ? 0 : checking ? 2 : 1;
        const float part = j.total ? clamp01(float(double(j.done) / double(j.total))) : 0.f;
        const std::string big = easy_done_ ? std::string(tr("Ready to Play")) : at == 0 && !j.total ? std::string(tr("Reading")) : std::to_string(int(part * 100)) + "%";
        head(gfx, 88 * (easy_done_ ? 0.72f : 1.f), W / 2, 596, C(kFrost), big, Align::Center);
        body(gfx, 400, 24, W / 2, 671, C(kSoft), easy_done_ ? trf("{name} is set up. You only do this once.", {{"name", a.name}}) : trf("Setting up {name}", {{"name", a.name}}), Align::Center);
        std::string file;
        if (auto it = chosen_.find(a.id + "/" + j.slot); it != chosen_.end() && it->second != kDownloadChoice) file = base_name(it->second);
        const std::string titles[3] = {tr("Reading your copy"), at == 1 && working ? step_text(st) : std::string(tr("Copying its files")), tr("Checking them")};
        const std::string subs[3] = {file.empty() ? std::string(tr("The file you chose")) : file,
                                     at == 1 && j.total ? trf("{done} of {total}", {{"done", size_text(j.done)}, {"total", size_text(j.total)}}) : std::string(tr("They go where the game looks for them")),
                                     tr("Each one, once")};
        for (int i = 0; i < 3; ++i)
        {
            const float x = 310 + 441.3f * float(i), w = 417.3f;
            draw_bar40(gfx, x, 725.6f, w, 6, i < at ? 1.f : i == at ? part : 0.f, i == at && !j.total && working);
            body(gfx, 700, 22, x, 761, C(i <= at ? kFrost : kDim), fit(gfx, body_font(700), 22 * kBodyK, w, titles[i]));
            body(gfx, 400, 18, x, 797, C(kDim), fit(gfx, body_font(400), 18 * kBodyK, w, subs[i]));
        }
        auto big_button = [&](float x, float w, const std::string &s, bool main, float f) {
            const float z = 1 + 0.04f * f, cw = w * z, ch = 84 * z, cx = x - (cw - w) / 2, cy = 867.6f - (ch - 84) / 2;
            focus_shape(gfx, cx, cy, cw, ch, 12, f);
            if (main) gfx.panel(cx, cy, cw, ch, tone(), 1.f, 12);
            else gfx.panel(cx, cy, cw, ch, C(kMidnight, 0.82f), 1.f, 12, C(kFrost, 0.16f), 1.f);
            body(gfx, main ? 700 : 500, 26, x + w / 2, 909.6f, C(main ? 0x08101C : kFrost), fit(gfx, body_font(700), 26 * kBodyK, w - 40, s), Align::Center);
        };
        if (easy_done_)
        {
            big_button(580, 370, tall(a) ? tr("Play") : trc("button", "Open"), true, focus_k("ez0", easy_sel_ == 0));
            big_button(970, 370, tr("Done"), false, focus_k("ez1", easy_sel_ == 1));
        }
        else big_button(W / 2 - 185, 370, tr("Run in Background"), false, focus_k("ez0", true));
        gfx.set_layer();
        return;
    }
    /* The files to choose. */
    art(320, 540, 140);
    const std::string kicker = std::string(tr("Easy Setup")) + " \xC2\xB7 " + a.name, up = caps(kicker);
    body(gfx, 700, 18, 610, 109, C(kCyan), fit(gfx, body_font(700), 18 * kBodyK, 960, gfx.can_draw(up) ? up : kicker), Align::Left, 2.52f);
    head(gfx, 46, 610, 152.5f, C(kFrost), disc ? tr("Insert Your Copy") : tr("Add Your Files"));
    body(gfx, 400, 21, 610, 201.6f, C(kMuted), fit(gfx, body_font(400), 21 * kBodyK, 1172, tr("Checked once when it's set up. After that, you just press Play.")));
    const int n = int(a.slots.size());
    const float x = 610, y = 240, w = 1172, rh = 123, view = std::min(float(n) * rh, 5 * rh);
    const float to = std::clamp(float(std::min(easy_sel_, n - 1)) * rh + rh / 2 - view / 2, 0.f, float(n) * rh - view);
    ease_to(easy_y_, to, dt_, 18);
    gfx.panel(x, y, w, view + 2, C(kFrost, 0.04f), 1.f, 24, C(kFrost, 0.16f), 1.f);
    gfx.push_clip(x - 30, y, w + 60, view + 2);
    for (int i = 0; i < n; ++i)
    {
        const Slot &s = a.slots[std::size_t(i)];
        const float ry = y + float(i) * rh - easy_y_;
        if (ry > y + view || ry + rh < y) continue;
        const bool ready = slot_ready(a, s), can = slot_kind_known(s.kind);
        const auto ch = chosen_.find(a.id + "/" + s.key);
        const bool chosen = ch != chosen_.end();
        if (i) gfx.panel(x, ry, w, 1, C(kFrost, 0.10f), 1.f, 0);
        if (ready || chosen)
        {
            gfx.panel(x + 21, ry + 44, 36, 36, C(kCyan, 0.24f), 1.f, 18);
            draw_check(gfx, x + 39, ry + 62, 18, C(kFrost));
        }
        else gfx.panel(x + 21, ry + 44, 36, 36, C(kFrost, 0.05f), 1.f, 18, C(kFrost, 0.55f), 2.f);
        const std::string label = !can ? tr("Later") : chosen || ready ? (s.multiple && !chosen ? tr("Add") : tr("Change")) : slot_fetchable(s) ? tr("Download") : tr("Choose");
        const float bw = std::max(130.f, body_w(gfx, 500, 20, label) + 48), bx = x + w - 21 - bw, tw = bx - x - 77 - 24;
        body(gfx, 700, 23, x + 77, ry + 33, C(kFrost), fit(gfx, body_font(700), 23 * kBodyK, tw, s.label));
        body(gfx, 400, 19, x + 77, ry + 64.5f, C(kMuted), fit(gfx, body_font(400), 19 * kBodyK, tw, slot_what(a, s)));
        body(gfx, 400, 19, x + 77, ry + 93, C(chosen ? kFrost : kMuted), fit(gfx, body_font(400), 19 * kBodyK, tw, slot_status(a, s)));
        const float f = focus_k("ezs" + std::to_string(i), easy_ && i == easy_sel_ && !picker_);
        focus_shape(gfx, bx, ry + 34, bw, 56, 12, f);
        gfx.panel(bx, ry + 34, bw, 56, C(0x141F33, can ? 1.f : 0.5f), 1.f, 12, C(kFrost, 0.16f), 1.f);
        body(gfx, 500, 20, bx + bw / 2, ry + 62, C(can ? kFrost : kDim), label, Align::Center);
    }
    gfx.pop_clip();
    if (to < float(n) * rh - view - 1) ico(gfx, Ico::ChevronDown, x + w / 2, y + view + 24, 26, C(kFrost, 0.6f));
    /* How many are left, and Set Up. */
    const int left = easy_left(a), have = easy_chosen(a);
    gfx.panel(610, 891, 1190, 1, C(kFrost, 0.16f), 1.f, 0);
    const bool go = have > 0 && left == 0, play_it = have == 0 && game_ready(a);
    const std::string word = !notice_.empty() ? notice_ : left > 0 ? plural(left, N_("Choose 1 more file to go on."), N_("Choose {n} more files to go on."))
                             : have > 0 ? std::string(tr("That's everything. Set it up now.")) : std::string(tr("Everything's in place. Choose a file to change it."));
    const auto lines = wrap(gfx, body_font(400), 21 * kBodyK, 880, word, 3);
    const Color wc = notice_.empty() ? C(kMuted) : notice_bad_ ? C(0xFFB4A8) : C(kSoft);
    for (std::size_t i = 0; i < lines.size(); ++i) body(gfx, 400, 21, 610, 952 + (float(i) - float(lines.size() - 1) / 2) * 30, wc, lines[i]);
    const float f = focus_k("ezgo", easy_ && easy_sel_ == n && !picker_);
    const std::string bl = play_it ? (tall(a) ? tr("Play") : trc("button", "Open")) : tr("Set Up");
    const float bw = std::max(260.f, body_w(gfx, 700, 25, bl) + 70), bx = 1800 - bw;
    focus_shape(gfx, bx, 914, bw, 76, 20, f);
    gfx.panel(bx, 914, bw, 76, go || play_it || (have > 0 && !a.slots.empty()) ? C(kCyan) : C(0x1F7F7D), 1.f, 20);
    body(gfx, 700, 25, bx + bw / 2, 952, C(kMidnight), bl, Align::Center);
    gfx.set_layer();
}

/* What a file is, in the player's words. */
std::string Store::slot_what(const App &a, const Slot &s) const
{
    if (!slot_kind_known(s.kind)) return tr("Not something this version of the store sets up");
    std::string t;
    if (s.kind == "iso" || s.kind == "image" || s.kind == "arcade") t = trf("Your own copy of {name}", {{"name", a.name}});
    else if (s.kind == "stfs") t = slot_fetchable(s) ? tr("The store can download it for you") : tr("The package from your own console");
    else if (s.kind == "folder") t = s.pick.empty() ? std::string(tr("The whole folder")) : trf("The whole folder, with {file} in it", {{"file", s.pick}});
    else t = s.pick.empty() ? std::string(tr("One of your own files")) : trf("Your own file: {file}", {{"file", s.pick}});
    if (!s.required) t += std::string(" \xC2\xB7 ") + tr("Optional");
    return t;
}

/* How it stands: chosen, in place, or not yet. */
std::string Store::slot_status(const App &a, const Slot &s) const
{
    const auto ch = chosen_.find(a.id + "/" + s.key);
    const bool ready = slot_ready(a, s);
    if (ch != chosen_.end()) return ch->second == kDownloadChoice ? std::string(tr("Downloaded when you set up")) : base_name(ch->second);
    if (ready && s.multiple)
    {
        int packs = 0; /* each package in a folder of its own */
        std::vector<FsEntry> sub;
        if (list_dir(slot_target(a, s), sub, "\x01"))
            for (const FsEntry &e : sub) packs += e.is_dir ? 1 : 0;
        return plural(packs, "1 package in place", "{n} packages in place");
    }
    if (ready)
    {
        const std::string src = slot_source(a, s);
        return src.empty() ? std::string(tr("Ready")) : store_downloaded(src) ? std::string(tr("Ready \xC2\xB7 downloaded")) : trf("Ready \xC2\xB7 from {file}", {{"file", base_name(src)}});
    }
    return tr("Not chosen yet");
}
} // namespace recomp
