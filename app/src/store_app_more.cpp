/* RecompStore 2.2.2 - the download queue and its sheet, where to install a new app, the storage
 * view and the download cache, What's new, the tabs, deleting several apps at once, Settings >
 * ShadowMountPlus and Storage, auto-update, and the rows under an app's page.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_ui.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"
#include "ui_app_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
constexpr const char *kStoreRepo = "elripalda/RecompStore";

std::string lower_ascii(std::string s)
{
    for (char &c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

/* "476 MB", "1.2 GB": what the catalog says an app's download is, in bytes (0 when it doesn't say). */
std::uint64_t size_of_text(const std::string &s)
{
    char *end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (!end || end == s.c_str() || v <= 0) return 0;
    std::string unit = lower_ascii(std::string(end));
    while (!unit.empty() && unit[0] == ' ') unit.erase(0, 1);
    const double mul = unit.rfind("gb", 0) == 0 ? 1073741824.0 : unit.rfind("mb", 0) == 0 ? 1048576.0 : unit.rfind("kb", 0) == 0 ? 1024.0 : 0;
    return std::uint64_t(v * mul);
}

/* A sheet over the store: its box, centred. */
void sheet_box(Gfx &gfx, float bw, float bh, float &bx, float &by)
{
    const float W = gfx.design_w(), H = gfx.design_h();
    bx = (W - bw) / 2;
    by = (H - bh) / 2;
}
} // namespace

/* ---- The download queue -------------------------------------------------------------------- */

std::string Store::ordinal(int n)
{
    /* (2.6) Each language's own way of writing it: the four English endings are four texts. */
    const int t = n % 100;
    const std::string v = std::to_string(n);
    if (t >= 11 && t <= 13) return trf("{n}th", {{"n", v}});
    if (n % 10 == 1) return trf("{n}st", {{"n", v}});
    if (n % 10 == 2) return trf("{n}nd", {{"n", v}});
    if (n % 10 == 3) return trf("{n}rd", {{"n", v}});
    return trf("{n}th", {{"n", v}});
}

int Store::queue_place(const std::string &id) const
{
    const JobState j = engine().job();
    const bool going = j.phase != Phase::Idle && j.kind == "install";
    if (going && j.app_id == id) return 1;
    const auto q = engine().queue();
    for (std::size_t i = 0; i < q.size(); ++i)
        if (q[i].id == id) return int(i) + 1 + (j.phase != Phase::Idle ? 1 : 0);
    return 0;
}

void Store::finished(const std::string &id, int state, const std::string &text)
{
    finished_.erase(std::remove_if(finished_.begin(), finished_.end(), [&](const Finished &f) { return f.id == id; }), finished_.end());
    finished_.insert(finished_.begin(), Finished{id, state, text, JobState()});
    if (finished_.size() > 12) finished_.pop_back();
}

bool Store::enqueue(const App &a, const std::string &version, const std::string &root, bool quiet)
{
    if (!freed_)
    {
        notice_ = tr("RecompStore can't write to /data. Start etaHEN, then open the store again.");
        notice_bad_ = true;
        play(int(Sfx::Error));
        return false;
    }
    const bool busy = engine().job().phase != Phase::Idle || !engine().queue().empty();
    if (!engine().queue_add(a.id, version, root))
    {
        if (!quiet) toast(trf("{name} is in Downloads already", {{"name", a.name}}));
        play(int(Sfx::Error));
        return false;
    }
    ++queue_total_;
    launch_fly(a); /* (2.7) its icon flies up to Downloads */
    finished_.erase(std::remove_if(finished_.begin(), finished_.end(), [&](const Finished &f) { return f.id == a.id; }), finished_.end());
    notice_.clear();
    if (busy) toast(trf("Queued {name} ({place})", {{"name", a.name}, {"place", ordinal(queue_place(a.id))}}));
    play(int(Sfx::Install));
    tick_queue(); /* at once, when nothing else is going */
    return true;
}

/* ---- The sheets ---------------------------------------------------------------------------- */

void Store::open_panel(int kind)
{
    panel_ = kind;
    panel_t_ = 0;
    panel_sel_ = 0;
    panel_top_ = 0;
    if (kind == PanelPlace)
    {
        places_t_ = -1; /* looked for again now */
        place_list_ = install_places_now();
        const std::string want = !prefs_.last_root.empty() ? prefs_.last_root : engine().install_root();
        bool found = false;
        for (int i = 0; i < int(place_list_.size()); ++i)
            if (place_list_[std::size_t(i)].path == want) { panel_sel_ = i; found = true; }
        if (!found)
            for (int i = 0; i < int(place_list_.size()); ++i)
                if (place_list_[std::size_t(i)].path == engine().install_root()) panel_sel_ = i;
    }
    else if (kind == PanelNews)
    {
        if (catalog_.whats_new_version.empty() || !whats_new_due(kVersion, catalog_.whats_new_version, {}, false))
            engine().want_notes(kStoreRepo); /* GitHub's notes, when the site has none for this version */
    }
    else if (kind == PanelSetup)
        setup_ask_ = 0; /* asked as it opens */
    play(int(Sfx::Open));
}

bool Store::update_panel(float dt)
{
    panel_t_ = std::min(1.f, panel_t_ + dt * 5.f);
    switch (panel_)
    {
    case PanelPlace: return update_place_panel(dt);
    case PanelNews: return update_news_panel(dt);
    case PanelDelete: return update_delete_panel(dt);
    case PanelUpload: return update_upload_panel(dt); /* (2.3.0) */
    case PanelSaves: return update_saves_panel(dt);
    case PanelAsk: return update_ask_panel(dt);
    case PanelCollection: return update_collection_panel(dt);
    case PanelMyApps: return update_myapps_panel(dt);
    case PanelMods: return update_mods_panel(dt);
    case PanelDev: return update_dev_panel(dt); /* (2.7.2) */
    case PanelSetup: return update_setup_panel(dt); /* (3.0.1) */
    default: panel_ = 0; return true;
    }
}

void Store::draw_panel(Gfx &gfx)
{
    if (!panel_) return;
    const float k = ease_out(panel_t_);
    switch (panel_)
    {
    case PanelPlace: draw_place_panel(gfx, k); break;
    case PanelNews: draw_news_panel(gfx, k); break;
    case PanelDelete: draw_delete_panel(gfx, k); break;
    case PanelUpload: draw_upload_panel(gfx, k); break; /* (2.3.0) */
    case PanelSaves: draw_saves_panel(gfx, k); break;
    case PanelAsk: draw_ask_panel(gfx, k); break;
    case PanelCollection: draw_collection_panel(gfx, k); break;
    case PanelMyApps: draw_myapps_panel(gfx, k); break;
    case PanelMods: draw_mods_panel(gfx, k); break;
    case PanelDev: draw_dev_panel(gfx, k); break;
    case PanelSetup: draw_setup_panel(gfx, k); break;
    default: break;
    }
    gfx.set_layer();
}

/* ---- Where to install ---------------------------------------------------------------------- */

void Store::start_install(const App &a, const std::string &version)
{
    places_t_ = -1;
    const auto places = install_places_now();
    if (places.size() < 2)
    {
        enqueue(a, version, ""); /* one place: straight in, as before */
        return;
    }
    place_app_ = a.id;
    place_version_ = version;
    open_panel(PanelPlace);
}

/* Room an app needs where it goes: a drive holds the download twice over while it unpacks; the
 * console's own storage the download, its unpacked files and what's taken out of it. */
static std::uint64_t room_needed(const App &a, const std::string &root)
{
    const std::uint64_t size = a.bytes ? a.bytes : size_of_text(a.size);
    if (!size) return 0;
    return root == kHomebrew ? size * 3 + (512ull << 20) : size * 2 + (64ull << 20);
}

bool Store::update_place_panel(float dt)
{
    const App *a = find(place_app_);
    const int n = int(place_list_.size());
    if (!a || n == 0) { panel_ = 0; return true; }
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    const int s = std::clamp(panel_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n);
    if (s != panel_sel_) { panel_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle) || (pressed(pad::BtnCross) && panel_sel_ == n))
    {
        panel_ = 0;
        play(int(Sfx::Back));
        return true;
    }
    if (!pressed(pad::BtnCross)) return true;
    const Place &p = place_list_[std::size_t(panel_sel_)];
    const std::uint64_t need = room_needed(*a, p.path);
    if (need && p.free && p.free < need)
    {
        toast(trf("Not enough room on {drive}", {{"drive", p.label}}));
        play(int(Sfx::Error));
        return true;
    }
    prefs_.last_root = p.path; /* picked first next time */
    save_prefs();
    panel_ = 0;
    enqueue(*a, place_version_, p.path);
    return true;
}

void Store::draw_place_panel(Gfx &gfx, float k)
{
    const App *a = find(place_app_);
    if (!a) return;
    const int n = int(place_list_.size());
    const float bw = 900, pad = 48, row_h = 92;
    const float bh = pad + 44 + 12 + 30 + 24 + row_h * float(n) + 12 + 64 + pad;
    float bx, by;
    sheet_box(gfx, bw, bh, bx, by);
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 20, C(kFrost), Align::Left, fit(gfx, Font::ExtraBold, 32, bw - pad * 2, trf("Install {name} to", {{"name", a->name}})));
    y += 44 + 12;
    const std::uint64_t size = a->bytes ? a->bytes : size_of_text(a->size);
    gfx.text_mid(Font::Regular, 19, bx + pad, y + 14, C(kSoft), Align::Left,
                 size ? trf("The download is {size}. ShadowMountPlus finds it in any of these.", {{"size", size_text(size)}})
                      : std::string(tr("ShadowMountPlus finds it in any of these.")));
    y += 30 + 24;
    for (int i = 0; i < n; ++i)
    {
        const Place &p = place_list_[std::size_t(i)];
        const bool on = i == panel_sel_;
        const float ry = y + float(i) * row_h;
        const std::uint64_t need = room_needed(*a, p.path);
        const bool tight = need && p.free && p.free < need;
        pop_row(gfx, bx + pad, ry, bw - pad * 2, row_h - 12, on);
        const float tx = bx + pad + 26;
        gfx.text_mid(Font::Bold, 22, tx, ry + 28, tight ? C(kMuted) : C(kFrost), Align::Left, p.label);
        if (p.path == engine().install_root())
        {
            const float lw = gfx.measure(Font::Bold, 22, p.label);
            gfx.text_mid(Font::SemiBold, 15, tx + lw + 14, ry + 29, C(kCyan), Align::Left, tr("Settings' choice"));
        }
        std::string free_line = p.total ? trf("{free} free of {total}", {{"free", space_text(p.free)}, {"total", space_text(p.total)}})
                                : p.free ? trf("{free} free", {{"free", space_text(p.free)}}) : std::string(tr("Free space unknown"));
        if (tight) free_line += std::string("  \xC2\xB7  ") + tr("not enough room");
        gfx.text_mid(Font::Regular, 17, tx, ry + 58, tight ? C(0xFFB4A8) : C(kSoft), Align::Left, free_line);
        if (p.total)
        {
            /* how full it is */
            const float bw2 = 260, bx2 = bx + bw - pad - 26 - bw2, by2 = ry + (row_h - 12) / 2 - 4;
            const float used = clamp01(1.f - float(double(p.free) / double(p.total)));
            gfx.panel(bx2, by2, bw2, 8, C(kFrost, 0.12f), 1.f, 4);
            gfx.panel(bx2, by2, std::max(8.f, bw2 * used), 8, used > 0.9f ? C(0xFF8A80) : C(kCyan), 1.f, 4);
        }
    }
    y += row_h * float(n) + 12;
    const bool on = panel_sel_ == n;
    const float cw = 220;
    pop_button(gfx, bx + pad, y, cw, 64, tr("Cancel"), on);
}

/* ---- Storage ------------------------------------------------------------------------------- */

void Store::cache_look(bool now)
{
    /* (2.2.3) As the engine's own thread last saw it: never a wait on the disk here. */
    cache_now_ = engine().cache_seen(&cache_files_, now);
}

/* (2.3.0) clear_cache: store_app_23.cpp (on the engine's thread, with progress). */

/* ---- What's new ---------------------------------------------------------------------------- */

void Store::check_news()
{
    if (news_checked_ || !booted_ || catalog_.apps.empty() || engine().loading() || modal_open() || opening_ || store_updating_ ||
        page_open_ || enter_t_ < 1)
        return;
    news_checked_ = true;
    const std::string v = catalog_.whats_new_version;
    if (v.empty()) return;
    const bool due = whats_new_due(kVersion, v, prefs_.seen_news, fresh_);
    if (!due && !(fresh_ && whats_new_due(kVersion, v, prefs_.seen_news, false))) return;
    prefs_.seen_news.push_back(v); /* once */
    if (prefs_.seen_news.size() > 32) prefs_.seen_news.erase(prefs_.seen_news.begin());
    save_prefs();
    if (due) open_panel(PanelNews);
}

std::vector<NewsPiece> Store::news_now(std::string &title, int &state) const
{
    /* The site's notes for this version, else this version's release on GitHub. */
    if (!catalog_.whats_new_version.empty() && whats_new_due(kVersion, catalog_.whats_new_version, {}, false))
    {
        title = catalog_.whats_new_title.empty() ? trf("What's New in {version}", {{"version", kVersion}}) : catalog_.whats_new_title;
        state = 1;
        return news_pieces(catalog_.whats_new_body);
    }
    title = trf("What's New in {version}", {{"version", kVersion}});
    std::vector<Release> rel;
    state = engine().notes(kStoreRepo, rel);
    if (state <= 0) return {};
    for (const Release &r : rel)
    {
        if (!whats_new_due(kVersion, r.tag, {}, false)) continue;
        /* GitHub's Markdown, made plain: headings are lines, "* " is a bullet as "- " is. */
        std::string body;
        std::size_t at = 0;
        while (at <= r.body.size())
        {
            std::size_t end = r.body.find('\n', at);
            if (end == std::string::npos) end = r.body.size();
            std::string line = r.body.substr(at, end - at);
            at = end + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::size_t lead = 0;
            while (lead < line.size() && line[lead] == ' ') ++lead;
            line.erase(0, lead);
            if (line.rfind("* ", 0) == 0) line = "- " + line.substr(2);
            while (!line.empty() && line[0] == '#') line.erase(0, 1);
            if (!line.empty() && line[0] == ' ' && line.rfind("- ", 0) != 0) line.erase(0, 1);
            body += (line.rfind("- ", 0) == 0 ? "- " + md_inline(line.substr(2)) : md_inline(line)) + "\n";
            if (end == r.body.size()) break;
        }
        state = 1;
        return news_pieces(body);
    }
    state = -1;
    return {};
}

bool Store::update_news_panel(float dt)
{
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    panel_top_ = std::max(0, panel_top_ + (d ? 3 : 0) - (u ? 3 : 0));
    if (pressed(pad::BtnCircle) || pressed(pad::BtnCross))
    {
        panel_ = 0;
        play(int(Sfx::Back));
    }
    return true;
}

void Store::draw_news_panel(Gfx &gfx, float k)
{
    std::string title;
    int state = 0;
    const auto pieces = news_now(title, state);
    const float bw = 1000, pad = 56, iw = bw - pad * 2;
    /* The words laid out first: each line, and whether it's a bullet's first line. */
    struct L
    {
        std::string text;
        int kind; /* 0 text, 1 a bullet's first line, 2 a bullet's next line, 3 a gap */
    };
    std::vector<L> lines;
    for (const NewsPiece &p : pieces)
    {
        if (p.kind == 2) { lines.push_back({"", 3}); continue; }
        const auto w = wrap(gfx, Font::Regular, 21, p.kind == 1 ? iw - 30 : iw, p.text, 12);
        for (std::size_t i = 0; i < w.size(); ++i) lines.push_back({w[i], p.kind == 1 ? (i ? 2 : 1) : 0});
    }
    const float lh = 32, gap = 14;
    const int most = 18;
    const int nlines = int(lines.size());
    panel_top_ = std::clamp(panel_top_, 0, std::max(0, nlines - most));
    float body_h = 0;
    for (int i = panel_top_; i < nlines && i < panel_top_ + most; ++i) body_h += lines[std::size_t(i)].kind == 3 ? gap : lh;
    if (lines.empty()) body_h = lh;
    const float bh = pad + 46 + 16 + 26 + 24 + body_h + 34 + 64 + pad;
    float bx, by;
    sheet_box(gfx, bw, bh, bx, by);
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 36, bx + pad, y + 22, C(kFrost), Align::Left, fit(gfx, Font::ExtraBold, 36, iw, title));
    y += 46 + 16;
    gfx.text_mid(Font::Bold, 15, bx + pad, y + 10, C(kCyan), Align::Left,
                 trf("RECOMPSTORE {version} \xC2\xB7 BUILD {build}", {{"version", kVersion}, {"build", std::to_string(kBuild)}}), 2);
    y += 26 + 24;
    if (lines.empty())
    {
        gfx.text_mid(Font::Regular, 21, bx + pad, y + 15, C(kMuted), Align::Left,
                     state == 0 ? tr("Getting the notes from GitHub\xE2\x80\xA6") : tr("No notes for this version yet."));
        y += lh;
    }
    for (int i = panel_top_; i < nlines && i < panel_top_ + most; ++i)
    {
        const L &l = lines[std::size_t(i)];
        if (l.kind == 3) { y += gap; continue; }
        if (l.kind == 1) gfx.panel(bx + pad + 6, y + 15 - 4, 8, 8, C(kCyan), 1.f, 4);
        gfx.text_mid(Font::Regular, 21, bx + pad + (l.kind ? 30.f : 0.f), y + 15, C(kBody), Align::Left, l.text);
        y += lh;
    }
    if (panel_top_ + most < nlines) gfx.glyph(Glyph::Arrow, bx + bw / 2, y + 12, 13, C(kFrost, 0.5f), 3.14159265f);
    y += 34;
    pop_button(gfx, bx + pad, y, 200, 64, tr("Got It"), true);
}

/* ---- On this PS5's row, My Apps' row ----------------------------------------------------- */

bool Store::update_delete_panel(float dt)
{
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const int s = std::clamp(panel_sel_ + (r ? 1 : 0) - (l ? 1 : 0), 0, 1);
    if (s != panel_sel_) { panel_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle) || (pressed(pad::BtnCross) && panel_sel_ == 0))
    {
        panel_ = 0;
        play(int(Sfx::Back));
        return true;
    }
    if (!pressed(pad::BtnCross)) return true;
    panel_ = 0;
    /* Never the store: it can't be marked, and the engine refuses it again. */
    std::vector<std::string> folders;
    for (const std::string &f : con_marked_)
        for (const ConsoleApp &c : console_)
            if (c.folder == f && !c.store) folders.push_back(f);
    if (folders.empty() || !engine().manage_many(folders))
    {
        lib_note_ = tr("The store is busy. Try again in a moment.");
        lib_note_bad_ = true;
        play(int(Sfx::Error));
        return true;
    }
    lib_note_ = plural((long long)folders.size(), "Deleting 1 app\xE2\x80\xA6", "Deleting {n} apps\xE2\x80\xA6");
    lib_note_bad_ = false;
    mng_job_ = true;
    play(int(Sfx::Install));
    return true;
}

void Store::draw_delete_panel(Gfx &gfx, float k)
{
    std::vector<const ConsoleApp *> picked;
    long long all = 0;
    bool sized = true, saves = false;
    for (const std::string &f : con_marked_)
        for (const ConsoleApp &c : console_)
            if (c.folder == f && !c.store)
            {
                picked.push_back(&c);
                if (c.size >= 0) all += c.size;
                else sized = false;
                if (!c.store_id.empty()) saves = true;
            }
    const int shown = std::min(int(picked.size()), 8);
    const float bw = 900, pad = 48, iw = bw - pad * 2;
    const std::string body = saves ? std::string(tr("Everything in their folders goes, saves kept there too. Their tiles come off your home screen once the store closes. Apps from RecompStore go as from their page."))
                                   : std::string(tr("Everything in their folders goes, saves kept there too. Their tiles come off your home screen once the store closes."));
    const auto lines = wrap(gfx, Font::Regular, 20, iw, body, 4);
    const float bh = pad + 44 + 14 + 30 + 18 + 40 * float(shown) + (int(picked.size()) > shown ? 34.f : 0.f) + 18 + 30 * float(lines.size()) + 34 + 64 + pad;
    float bx, by;
    sheet_box(gfx, bw, bh, bx, by);
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    const std::string title = plural((long long)picked.size(), "Delete 1 app?", "Delete {n} apps?");
    gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 20, C(kFrost), Align::Left, title);
    y += 44 + 14;
    gfx.text_mid(Font::SemiBold, 20, bx + pad, y + 15, C(kCyan), Align::Left,
                 sized ? trf("{size} in all", {{"size", size_text(std::uint64_t(all))}}) : trf("At least {size} in all", {{"size", size_text(std::uint64_t(all))}}));
    y += 30 + 18;
    for (int i = 0; i < shown; ++i)
    {
        const ConsoleApp &c = *picked[std::size_t(i)];
        gfx.panel(bx + pad, y, iw, 1.25f, kLine, 1.f, 0);
        gfx.text_mid(Font::SemiBold, 19, bx + pad + 4, y + 20, C(kFrost), Align::Left, fit(gfx, Font::SemiBold, 19, iw * 0.55f, c.name));
        gfx.text_mid(Font::Regular, 17, bx + pad + iw * 0.6f, y + 20, C(kMuted), Align::Left, c.place);
        gfx.text_mid(Font::SemiBold, 19, bx + pad + iw - 4, y + 20, C(kFrost), Align::Right, c.size >= 0 ? size_text(std::uint64_t(c.size)) : std::string("\xE2\x80\xA6"));
        y += 40;
    }
    if (int(picked.size()) > shown)
    {
        gfx.text_mid(Font::Regular, 18, bx + pad + 4, y + 16, C(kMuted), Align::Left, trf("and {n} more", {{"n", std::to_string(picked.size() - std::size_t(shown))}}));
        y += 34;
    }
    y += 18;
    y += draw_lines(gfx, Font::Regular, 20, bx + pad, y, 30, C(kSoft), lines);
    y += 34;
    const float gap = 16, w = (iw - gap) / 2;
    for (int i = 0; i < 2; ++i)
    {
        const float x = bx + pad + float(i) * (w + gap);
        const bool on = panel_sel_ == i;
        pop_button(gfx, x, y, w, 64, i == 0 ? std::string(tr("Cancel")) : trf("Delete {n}", {{"n", std::to_string(picked.size())}}), on, i == 1 ? 2 : 0);
    }
}

/* ---- Settings > ShadowMountPlus ------------------------------------------------------------ */

std::string Store::smp_warning() const
{
    std::string ver;
    const int st = engine().smp_state(ver);
    if (st == 0)
        return smp_path().empty() ? tr("ShadowMountPlus isn't answering, and no file is chosen. Get it below.")
                                  : tr("ShadowMountPlus isn't answering. Reload starts your file.");
    if (st == 1 && !catalog_.smp_min.empty() && smp_version_cmp(ver, catalog_.smp_min) == -1)
        return trf("Your ShadowMountPlus ({version}) is older than {needed}, which the store needs. Get a newer one below.",
                   {{"version", ver}, {"needed", catalog_.smp_min}});
    return "";
}

/* ---- Settings > Storage -------------------------------------------------------------------- */

/* ---- Auto-update --------------------------------------------------------------------------- */

bool Store::auto_on(const std::string &id) const
{
    return std::find(prefs_.auto_ids.begin(), prefs_.auto_ids.end(), id) != prefs_.auto_ids.end();
}

void Store::toggle_auto(const std::string &id)
{
    const App *a = find(id);
    if (!a) return;
    auto it = std::find(prefs_.auto_ids.begin(), prefs_.auto_ids.end(), id);
    if (it != prefs_.auto_ids.end())
    {
        prefs_.auto_ids.erase(it);
        toast(prefs_.auto_all ? trf("Off for {name}, but Update everything automatically is on", {{"name", a->name}})
                              : trf("Auto-update off for {name}", {{"name", a->name}}));
    }
    else
    {
        prefs_.auto_ids.push_back(id);
        toast(trf("Auto-update on for {name}", {{"name", a->name}}));
        auto_checks_ = 0; /* looked at now */
    }
    save_prefs();
    play(int(Sfx::Select));
}

void Store::tick_auto_update()
{
    if (!booted_ || catalog_.apps.empty() || !freed_) return;
    const unsigned n = engine().checks_done();
    if (n == 0 || n == auto_checks_) return;
    auto_checks_ = n;
    if (!prefs_.auto_all && prefs_.auto_ids.empty()) return;
    int added = 0;
    std::string first;
    for (const std::string &id : engine().auto_update_picks(prefs_.auto_ids, prefs_.auto_all))
    {
        if (queue_place(id) || !engine().queue_add(id)) continue;
        ++added;
        if (first.empty())
            if (const App *a = find(id)) first = a->name;
    }
    if (!added) return;
    queue_total_ += added;
    toast(added == 1 ? trf("Updating {name} on its own", {{"name", first}}) : trf("Updating {n} apps on their own", {{"n", std::to_string(added)}}));
}

/* ---- The rows under an app's page ---------------------------------------------------------- */

std::vector<Store::RelRow> Store::related_rows(const App &a) const
{
    const std::string key = a.id + "#" + std::to_string(revision_) + "#" + std::to_string(charts_.also.size()) + "#" + language_code(language());
    if (key == rel_key_) return rel_cache_;
    rel_key_ = key;
    rel_cache_.clear();
    if (a.soon) return rel_cache_;
    auto ok = [&](const App &x) { return x.id != a.id && !x.beta && !x.soon; };
    /* More from its author: (2.7.2) its developer's apps when it has a page, their card first. */
    std::vector<const App *> from;
    const Developer *dv = dev_of(a);
    const std::string author = lower_ascii(a.author);
    if (dv)
    {
        for (const App &x : catalog_.apps)
            if (ok(x) && x.dev == dv->slug && from.size() < 14) from.push_back(&x);
    }
    else if (!author.empty())
        for (const App &x : catalog_.apps)
            if (ok(x) && lower_ascii(x.author) == author && from.size() < 14) from.push_back(&x);
    /* More like this: the same part of the store, the most labels in common first, then the same
     * GitHub owner; what's installed already after the rest. Not the author's again. */
    const std::string owner = a.repo.empty() ? std::string() : lower_ascii(a.repo.substr(0, a.repo.find('/')));
    struct Score
    {
        const App *app;
        int score;
        bool inst;
    };
    std::vector<Score> like;
    for (const App &x : catalog_.apps)
    {
        if (!ok(x) || x.category != a.category || std::find(from.begin(), from.end(), &x) != from.end()) continue;
        int score = 0;
        for (const std::string &t : x.tags)
            if (std::find(a.tags.begin(), a.tags.end(), t) != a.tags.end()) score += 2;
        if (!owner.empty() && lower_ascii(x.repo).rfind(owner + "/", 0) == 0) score += 1;
        like.push_back({&x, score, !inst_v(x.id).empty()});
    }
    std::stable_sort(like.begin(), like.end(), [](const Score &p, const Score &q) {
        if (p.inst != q.inst) return !p.inst;
        return p.score > q.score;
    });
    RelRow r1{tr("More Like This"), {}, {}};
    for (const Score &s : like)
        if (r1.apps.size() < 14) r1.apps.push_back(s.app);
    /* People also installed (the charts): apps of the signed catalog only. */
    RelRow r2{tr("People Also Installed"), {}, {}};
    if (const std::vector<std::string> *also = charts_.also_for(a.id))
        for (const std::string &id : *also)
            for (const App &x : catalog_.apps)
                if (x.id == id && ok(x) && !x.custom && r2.apps.size() < 8) { r2.apps.push_back(&x); break; }
    RelRow r3{trf("More from {name}", {{"name", dv ? dv->name : a.author}}), from, dv ? dv->slug : std::string()};
    if (dv) r3.apps.insert(r3.apps.begin(), nullptr); /* (2.7.2) nullptr: the developer's card, first */
    for (RelRow *r : {&r1, &r2, &r3})
        if (!r->apps.empty()) rel_cache_.push_back(*r);
    return rel_cache_;
}

bool Store::update_related(float dt, const App &a, bool l, bool r, bool u, bool d)
{
    (void)dt;
    const auto rows = related_rows(a);
    if (rows.empty()) { page_rel_ = -1; return true; }
    page_rel_ = std::clamp(page_rel_, 0, int(rows.size()) - 1);
    const int n = int(rows[std::size_t(page_rel_)].apps.size());
    page_rel_col_ = std::clamp(page_rel_col_, 0, n - 1);
    const int c = std::clamp(page_rel_col_ + (r ? 1 : 0) - (l ? 1 : 0), 0, n - 1);
    if (c != page_rel_col_) { page_rel_col_ = c; play(int(Sfx::Move)); }
    if (u)
    {
        if (page_rel_ == 0) page_rel_ = -1; /* back up to the page */
        else --page_rel_;
        play(int(Sfx::Move));
        return true;
    }
    if (d && page_rel_ + 1 < int(rows.size()))
    {
        ++page_rel_;
        play(int(Sfx::Move));
        return true;
    }
    const App *pick = rows[std::size_t(page_rel_)].apps[std::size_t(page_rel_col_)];
    if (pressed(pad::BtnCross) && !pick && !rows[std::size_t(page_rel_)].dev.empty())
    {
        open_dev(rows[std::size_t(page_rel_)].dev); /* (2.7.2) the developer's card */
        return true;
    }
    if (pressed(pad::BtnCross) && pick)
    {
        /* Its page; Circle comes back to this one. */
        page_back_.push_back(a.id);
        if (page_back_.size() > 16) page_back_.erase(page_back_.begin());
        open(pick->id);
        return true;
    }
    if (pressed(pad::BtnSquare) && pick && !pick->soon) toggle_pin(pick->id);
    return true;
}
} // namespace recomp
