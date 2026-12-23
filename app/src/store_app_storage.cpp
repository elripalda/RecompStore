/* RecompStore 4.0 - Settings > Storage: every game and app on this PS5 and its drives, with its size
 * and what can be done with it; and Settings > Files: the drives, what's using them, and the way in
 * to the file manager (store_app_files.cpp). Moving, a new title ID and Delete are in
 * store_app_manager.cpp.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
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
constexpr float kRowW = 1300, kRowH = 116, kPitch = 128, kFirst = 281;
constexpr float kDriveW = 660, kDriveH = 138, kDrivePitch = 156;

const char *const kSorts[4] = {N_("Name"), N_("Biggest"), N_("Newest"), N_("Location")};

const App *in_catalog(const std::vector<App> &apps, const ConsoleApp &c)
{
    for (const App &a : apps)
        if (!c.store_id.empty() && a.id == c.store_id) return &a;
    return nullptr;
}
} // namespace

/* ---- Storage ---------------------------------------------------------------------------------- */

std::vector<Store::SideRow> Store::storage_rows() const
{
    std::vector<SideRow> out;
    bool gap = false;
    auto add = [&](int id, Ico i, const std::string &title, const std::string &sub) {
        SideRow r{id, i, title, sub};
        r.gap = gap && !out.empty();
        gap = false;
        out.push_back(r);
    };
    const auto list = console_list();
    if (con_select_)
    {
        long long size = 0;
        for (const ConsoleApp &c : console_)
            if (std::find(con_marked_.begin(), con_marked_.end(), c.folder) != con_marked_.end() && c.size > 0) size += c.size;
        std::size_t can = 0;
        for (const ConsoleApp *c : list) can += c->store ? 0 : 1;
        const std::size_t n = con_marked_.size();
        add(StoDelete, Ico::Uninstall, n ? trf("Delete {n}", {{"n", std::to_string(n)}}) : std::string(tr("Delete")), n ? size_text(std::uint64_t(size)) : std::string(tr("Mark the apps to delete first")));
        add(StoAll, Ico::Ready, n >= can && can ? tr("Mark None") : tr("Mark All"), "");
        add(StoDone, Ico::Close, tr("Stop Choosing"), "");
        return out;
    }
    if (sto_at_ >= 0 && sto_at_ < int(list.size()))
    {
        const ConsoleApp &c = *list[std::size_t(sto_at_)];
        const App *a = in_catalog(catalog_.apps, c);
        if (c.app && !c.store) add(StoOpen, a && tall(*a) ? Ico::Play : Ico::Power, a && tall(*a) ? tr("Play") : tr("Open"), c.title_id);
        if (a) add(StoPage, Ico::Page, tall(*a) ? tr("Game Page") : tr("App Page"), kind_line(*a));
        gap = true;
        if (c.app && !c.store) add(StoMove, Ico::Move, tr("Move"), trf("Now on {place}", {{"place", c.place}}));
        add(StoFiles, Ico::Folder, tr("Look at Its Files"), c.folder);
        if (c.app && !c.store) add(StoNewId, Ico::Edit, tr("New Title ID"), tr("For two apps that share one"));
        if (!c.store) add(StoDelete, Ico::Uninstall, tr("Delete"), c.size > 0 ? trf("Frees {size}", {{"size", size_text(std::uint64_t(c.size))}}) : std::string());
    }
    gap = true;
    if (list.size() > 1) add(StoMark, Ico::Ready, tr("Choose Several"), tr("Then delete them together"));
    add(StoSort, Ico::Sort, tr("Sort"), tr(kSorts[std::clamp(prefs_.con_sort, 0, 3)]));
    add(StoShow, Ico::SortFilter, tr("Show"), filter_label(prefs_.con_filter));
    return out;
}

void Store::press_storage(int id)
{
    const auto list = console_list();
    const ConsoleApp *c = sto_at_ >= 0 && sto_at_ < int(list.size()) ? list[std::size_t(sto_at_)] : nullptr;
    if (id == StoSort)
    {
        prefs_.con_sort = (prefs_.con_sort + 1) % 4;
        save_prefs();
        play(int(Sfx::Select));
        return;
    }
    if (id == StoShow)
    {
        const auto fs = console_filters();
        const auto at = std::find(fs.begin(), fs.end(), prefs_.con_filter);
        prefs_.con_filter = at == fs.end() || at + 1 == fs.end() ? fs.front() : *(at + 1);
        sto_at_ = 0;
        save_prefs();
        play(int(Sfx::Select));
        return;
    }
    if (id == StoAll)
    {
        std::vector<std::string> all;
        for (const ConsoleApp *x : list)
            if (!x->store) all.push_back(x->folder);
        con_marked_ = con_marked_.size() >= all.size() ? std::vector<std::string>{} : all;
        play(int(Sfx::Select));
        return;
    }
    if (id == StoDelete && con_select_)
    {
        if (con_marked_.empty()) { toast(tr("Mark the apps to delete first")); play(int(Sfx::Error)); return; }
        if (engine().job().phase == Phase::Working) { toast(tr("Wait for the current job to finish first."), true); play(int(Sfx::Error)); return; }
        side_ = SideNone;
        open_panel(PanelDelete);
        return;
    }
    side_ = SideNone;
    if (id == StoMark || id == StoDone)
    {
        con_select_ = id == StoMark;
        con_marked_.clear();
        if (con_select_ && c && !c->store) con_marked_.push_back(c->folder);
        play(int(Sfx::Select));
        return;
    }
    if (!c) return;
    if (id == StoPage) { open(c->store_id); return; }
    if (id == StoFiles) { open_files(c->folder); return; }
    open_manage(*c);
    if (!mng_) return;
    mng_direct_ = true; /* straight on the question: Circle leaves it */
    manage_first(id == StoOpen ? tr("Open") : id == StoMove ? tr("Move") : id == StoNewId ? tr("New ID") : tr("Delete"));
}

void Store::update_storage40(float, bool u, bool d)
{
    if (engine().storage_lost()) return;
    sync_console();
    const auto list = console_list();
    const int n = int(list.size());
    const int at = std::clamp(sto_at_ + (d ? 1 : 0) - (u ? 1 : 0), 0, std::max(0, n - 1));
    if (at != sto_at_ && (u || d)) play(int(Sfx::Move));
    sto_at_ = at;
    if (pressed(pad::BtnCross) && con_select_ && n)
    {
        /* Marked to go together; never the store itself. */
        const ConsoleApp &c = *list[std::size_t(at)];
        if (c.store) { toast(tr("RecompStore can't be deleted from here")); play(int(Sfx::Error)); return; }
        const auto m = std::find(con_marked_.begin(), con_marked_.end(), c.folder);
        if (m != con_marked_.end()) con_marked_.erase(m);
        else con_marked_.push_back(c.folder);
        play(int(Sfx::Select));
        return;
    }
    if (pressed(pad::BtnSquare) || pressed(pad::BtnCross))
    {
        side_ = side_was_ = SideStorage;
        side_sel_ = 0;
        side_scroll_ = 0;
        play(int(Sfx::Open));
    }
}

void Store::draw_storage40(Gfx &gfx)
{
    sync_console();
    const auto list = console_list();
    const int n = int(list.size());
    if (engine().storage_lost())
    {
        /* Not "nothing here": the store can't see the console's storage any more. */
        draw_title(gfx, tr("Storage"), "");
        const auto lines = wrap(gfx, body_font(500), 22 * kBodyK, 1200, tr(kStorageLost), 4);
        gfx.panel(kX, 288, 1300, 60 + 33 * float(lines.size()), C(0xE5484D, 0.16f), 1.f, 22, C(0xFFB4A8, 0.3f), 1.f);
        for (std::size_t i = 0; i < lines.size(); ++i) body(gfx, 500, 22, kX + 36, 288 + 46 + 33 * float(i), C(0xFFD5CC), lines[i]);
        return;
    }
    sto_at_ = std::clamp(sto_at_, 0, std::max(0, n - 1));
    sto_to_ = std::clamp(kFirst + float(sto_at_) * kPitch + kRowH / 2 - (kTopEnd + kFootY) / 2, 0.f, std::max(0.f, kFirst + float(n) * kPitch + 12 - kFootY));
    sto_y_ = prefs_.reduced_motion ? sto_to_ : approach(sto_y_, sto_to_, dt_, 12.f);
    const float dy = -sto_y_;
    gfx.push_clip(0, kTopEnd - 8, gfx.design_w(), kFootY - kTopEnd + 8, kTopFade);
    /* What it all comes to, and how much room there is; or how the last thing done here went. */
    long long all = 0, most = 1;
    for (const ConsoleApp *c : list)
        if (c->size > 0) { all += c->size; most = std::max(most, c->size); }
    std::string line = trf("Your games and apps take {size}", {{"size", size_text(std::uint64_t(all))}});
    for (const DriveSpace &d : engine().drives())
        if (d.sized && line.size() < 200) line += " \xC2\xB7 " + trf("{place} has {size} free", {{"place", d.label}, {"size", space_text(d.free)}});
    if (con_select_) line = con_marked_.empty() ? std::string(tr("Cross marks an app. Options deletes what's marked.")) : plural((long long)con_marked_.size(), N_("1 marked. Options deletes it."), N_("{n} marked. Options deletes them."));
    draw_title(gfx, tr("Storage"), "", dy);
    const std::string &under = !lib_note_.empty() && !con_select_ ? lib_note_ : line;
    body(gfx, 400, 21, kX, 236.3f + dy, !lib_note_.empty() && !con_select_ ? lib_note_bad_ ? C(0xFFC2A8) : C(0x9FF0C6) : C(kMuted), fit(gfx, body_font(400), 21 * kBodyK, kPageW, under));
    if (n == 0)
    {
        body(gfx, 400, 22, kX, 330, C(kMuted), console_looking_ ? tr("Looking in your homebrew folders\xE2\x80\xA6") : console_.empty() ? tr("Nothing in your homebrew folders.") : tr("Nothing here. Options changes what's shown."));
        gfx.pop_clip();
        return;
    }
    const JobState job = engine().job();
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i)
        {
            if ((i == sto_at_) != (pass == 1)) continue;
            const float y = kFirst + float(i) * kPitch + dy;
            if (y > kFootY + 30 || y + kRowH < kTopEnd - 40) continue;
            const ConsoleApp &c = *list[std::size_t(i)];
            const float k = focus_k("sto" + c.folder, i == sto_at_ && !page_open_);
            draw_line(gfx, kX, y, kRowW, kRowH, k);
            const float x = kX + 6 * k, mid = y + kRowH / 2, right = x + kRowW - 27;
            const App *a = in_catalog(catalog_.apps, c);
            if (a && tall(*a)) draw_art(gfx, *a, x + 27, y + 15, 58, 86, 8);
            else if (a) draw_art(gfx, *a, x + 27, mid - 29, 58, 58, 12);
            else if (Texture *t = console_icon(c)) gfx.image(t, x + 27, mid - 29, 58, 58, {}, 12);
            else
            {
                gfx.panel(x + 27, mid - 29, 58, 58, C(0x141F33), 0.8f, 12, C(kFrost, 0.1f), 1.f);
                ico(gfx, c.app ? Ico::Package : Ico::Folder, x + 56, mid, 28, C(kMuted));
            }
            if (con_select_ && !c.store)
            {
                const bool on = std::find(con_marked_.begin(), con_marked_.end(), c.folder) != con_marked_.end();
                gfx.panel(x + 72, y + 10, 30, 30, on ? C(0xE5484D) : C(kMidnight, 0.85f), 1.f, 15, C(kFrost, 0.9f), 2.f);
                if (on) draw_check(gfx, x + 87, y + 25, 17, C(0xFFFFFF));
            }
            /* What's happening to it now, else where it is. */
            const bool busy = job.phase == Phase::Working && (job.app_id == c.folder || (!c.store_id.empty() && job.kind == "delete" && job.app_id == c.store_id));
            std::string sub = c.store ? std::string(tr("This store")) + " \xC2\xB7 " + c.folder : !c.app ? std::string(tr("Left behind: there's no app in it")) + " \xC2\xB7 " + c.folder : c.folder;
            if (busy) sub = step_text(job.step) + (job.total ? "  " + trf("{percent}%", {{"percent", std::to_string(int(100.0 * double(job.done) / double(job.total)))}}) : std::string("\xE2\x80\xA6"));
            const float tx = x + 107, room = kRowW - 107 - 27 - 280 - 30;
            body(gfx, 500, 22, tx, y + 45, C(kFrost), fit(gfx, body_font(500), 22 * kBodyK, room, c.name.empty() ? base_name(c.folder) : c.name));
            body(gfx, 400, 18, tx, y + 72.8f, busy ? C(kCyan) : C(kMuted), fit(gfx, body_font(400), 18 * kBodyK, room, sub));
            body(gfx, 700, 22, right, y + 48, C(kFrost), c.size >= 0 ? size_text(std::uint64_t(c.size)) : std::string("\xE2\x80\xA6"), Align::Right);
            draw_bar40(gfx, right - 280, y + 75.4f, 280, 8, c.size > 0 ? float(double(c.size) / double(most)) : 0.f);
        }
    gfx.pop_clip();
}

/* ---- Files: the drives ------------------------------------------------------------------------- */

bool Store::update_drives(float, bool l, bool r, bool u, bool d)
{
    const auto dr = engine().drives();
    const int n = int(dr.size());
    if (n == 0) return true;
    sync_console();
    drv_sel_ = std::clamp(drv_sel_, 0, n - 1);
    const DriveSpace &s = dr[std::size_t(drv_sel_)];
    /* Right: everything on the drive, its apps first, then what's at its top. Cross: an app's sheet
     * (Open, Move, Files, New ID, Delete), else Open in Files, Copy to, Move to, Delete. */
    const auto items = drive_items(s);
    if (drv_col_ == 1)
    {
        if (items.empty() || l) { drv_col_ = 0; if (l) play(int(Sfx::Move)); return true; }
        const int to = std::clamp(drv_app_ + (d ? 1 : 0) - (u ? 1 : 0), 0, int(items.size()) - 1);
        if (to != drv_app_) { drv_app_ = to; play(int(Sfx::Move)); }
        if (pressed(pad::BtnCross))
        {
            const DriveItem &it = items[std::size_t(drv_app_)];
            if (it.app) open_manage(*it.app);
            else open_drive_menu(it.f, s.mount);
        }
        return true;
    }
    if (r && !items.empty()) { drv_col_ = 1; drv_app_ = 0; drv_scroll_ = 0; play(int(Sfx::Move)); return true; }
    const int to = std::clamp(drv_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
    if (to != drv_sel_) { drv_sel_ = to; drv_scroll_ = 0; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCross)) open_files(dr[std::size_t(drv_sel_)].mount);
    return true;
}

void Store::draw_drives(Gfx &gfx, float slide)
{
    draw_title(gfx, tr("Files"), !lib_note_.empty() ? lib_note_ : std::string(tr("Pick a drive to look through its files. Right shows what's using the space.")), slide);
    const auto dr = engine().drives();
    const float top = 288 + slide;
    if (dr.empty())
    {
        body(gfx, 400, 22, kX, top + 40, C(kMuted), tr("Looking at your drives\xE2\x80\xA6"));
        return;
    }
    drv_sel_ = std::clamp(drv_sel_, 0, int(dr.size()) - 1);
    /* The drives, down the left: each one's name, where it is, and a bar of what's used. */
    const bool here = !page_open_;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < int(dr.size()); ++i)
        {
            if ((i == drv_sel_) != (pass == 1)) continue;
            const DriveSpace &s = dr[std::size_t(i)];
            const float y = top + float(i) * kDrivePitch;
            if (y > kFootY - 40) break;
            const float k = focus_k("drv" + s.mount, i == drv_sel_ && drv_col_ == 0 && here);
            draw_line(gfx, kX, y, kDriveW, kDriveH, k);
            if (i == drv_sel_ && drv_col_ == 1) gfx.panel(kX, y, kDriveW, kDriveH, {0, 0, 0, 0}, 1.f, 22, C(kFrost, 0.5f), 2.f);
            const float x = kX + 6 * k;
            ico(gfx, s.mount.rfind("/mnt/usb", 0) == 0 ? Ico::Usb : Ico::Storage, x + 46, y + 40, 32, C(kFrost));
            body(gfx, 600, 23, x + 78, y + 40, C(kFrost), s.label);
            body(gfx, 400, 17, x + kDriveW - 28, y + 40, C(kDim), s.mount, Align::Right);
            const double used = s.total > s.free ? double(s.total - s.free) : 0, total = double(std::max<std::uint64_t>(1, s.total));
            /* What's known to be on it: its apps, and for the one shown, its top folders. More than the
             * drive's size means the size is wrong: "Size unknown", no bar. */
            std::uint64_t listed = 0, folders = 0;
            for (const ConsoleApp &c : console_)
                if (c.root == s.homebrew && c.size > 0) listed += std::uint64_t(c.size);
            if (i == drv_sel_)
                for (const FolderSize &f : engine().drive_folders(s.mount, nullptr))
                    if (f.size > 0) folders += std::uint64_t(f.size);
            const bool sized = s.sized && s.total && std::max(listed, folders) <= s.total;
            const float part = sized ? float(std::clamp(used / total, 0.0, 1.0)) : 0.f;
            gfx.panel(x + 28, y + 74, kDriveW - 56, 10, C(kFrost, 0.12f), 1.f, 5);
            if (part > 0) gfx.panel(x + 28, y + 74, std::max(10.f, (kDriveW - 56) * part), 10, C(part > 0.92f ? 0xFF9A8A : kCyan), 1.f, 5);
            body(gfx, 400, 18, x + 28, y + 108, C(kMuted), sized ? trf("{free} free of {total}", {{"free", space_text(s.free)}, {"total", space_text(s.total)}}) : std::string(tr("Size unknown")));
        }
    /* What's on the focused one, and what each takes. */
    const DriveSpace &s = dr[std::size_t(drv_sel_)];
    const float rx = kX + kDriveW + 48, rw = kX + kPageW - rx, rh = kFootY - 28 - top;
    gfx.panel(rx, top, rw, rh, prefs_.oled ? C(0x0B0F18, 0.94f) : C(0x14283C, 0.92f), 0.72f, 28, C(kFrost, 0.1f), 1.f);
    const auto items = drive_items(s);
    bool looking = false;
    (void)engine().drive_folders(s.mount, &looking);
    std::size_t napps = 0;
    for (const DriveItem &it : items) napps += it.app ? 1 : 0;
    const float head_h = 52, row = 56;
    std::vector<float> ys(items.size());
    float yy = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        if (i == 0 || (i == napps && napps > 0)) yy += head_h;
        ys[i] = yy;
        yy += row;
    }
    const float view_top = top + 14, view_h = rh - 28;
    float to = drv_scroll_;
    if (drv_col_ == 1 && !items.empty())
    {
        drv_app_ = std::clamp(drv_app_, 0, int(items.size()) - 1);
        to = std::clamp(ys[std::size_t(drv_app_)] + row / 2 - view_h / 2, 0.f, std::max(0.f, yy - view_h));
    }
    else to = 0;
    drv_scroll_ = prefs_.reduced_motion ? to : approach(drv_scroll_, to, dt_, 14.f);
    long long most = 1;
    for (const DriveItem &it : items) most = std::max(most, it.app ? it.app->size : it.f.size);
    if (items.empty()) body(gfx, 400, 20, rx + 36, top + 48, C(kMuted), looking ? tr("Looking\xE2\x80\xA6") : tr("Nothing at its top."));
    gfx.push_clip(rx + 1, view_top, rw - 2, view_h);
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const DriveItem &it = items[i];
        const float y = view_top + ys[i] - drv_scroll_;
        if ((i == 0 || (i == napps && napps > 0)) && y > view_top - 10 && y < view_top + view_h) draw_group(gfx, it.app ? tr("Apps on It") : tr("What's on It"), rx + 36, y - head_h / 2 + 2);
        /* Whole rows only: one that's cut off fades out. */
        const float al = clamp01(std::min(view_top + view_h - (y + row), y - view_top) / 12 + 1);
        if (al <= 0) continue;
        const bool on = drv_col_ == 1 && int(i) == drv_app_ && here;
        if (on) pop_row(gfx, rx + 16, y + 2, rw - 32, row - 4, true, al);
        const float cy = y + row / 2;
        const App *a = it.app ? in_catalog(catalog_.apps, *it.app) : nullptr;
        if (a) draw_art(gfx, *a, rx + 34, cy - 18, 36, 36, 8, al);
        else ico(gfx, it.app ? Ico::Package : it.f.dir ? Ico::Folder : Ico::Page, rx + 52, cy, 26, C(kSoft, al));
        const std::string name = it.app ? (it.app->name.empty() ? it.app->title_id : it.app->name) : it.f.name;
        const long long size = it.app ? it.app->size : it.f.size;
        body(gfx, 500, 20, rx + 88, cy, C(kFrost, al), fit(gfx, body_font(500), 20 * kBodyK, rw - 88 - 36 - 130 - 220, name));
        body(gfx, 600, 19, rx + rw - 36, cy, C(kMuted, al), size > 0 || (size == 0 && !it.app) ? size_text(std::uint64_t(size)) : std::string("\xE2\x80\xA6"), Align::Right);
        if (size > 0)
        {
            const float bar = 180;
            gfx.panel(rx + rw - 36 - 130 - bar, cy - 3, bar, 6, C(kFrost, 0.14f * al), 1.f, 3);
            gfx.panel(rx + rw - 36 - 130 - bar, cy - 3, std::max(6.f, bar * float(double(size) / double(most))), 6, C(kCyan, al), 1.f, 3);
        }
    }
    gfx.pop_clip();
}
} // namespace recomp
