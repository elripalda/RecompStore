/* RecompStore 2.6 - Files: My Apps > Drives' file manager, and Look in's pinned and recent folders.
 * The file browser that chooses a game's files (picker_mode_ 0) does more here (picker_mode_ 2):
 * every file shown, and Options (Triangle) copies, moves, pastes, duplicates, renames, makes a
 * folder, pins one to Look in, or deletes. Copies, moves and deletes are the engine's "files" job,
 * in the background; renames and new folders happen at once. Paths the store keeps its hands off
 * (its own, a homebrew folder, an app's folder) are refused by the engine (files_may_change).
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_ui.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"

#include <algorithm>
#include <cstdio>
#include <sys/stat.h>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
enum FileAction { kCopy = 1, kMove, kPaste, kDuplicate, kRename, kNewFolder, kPin, kDelete, kStop, kDeleteYes, kDeleteNo };
const char *action_label(int code, bool pinned)
{
    switch (code)
    {
    case kCopy: return tr("Copy");
    case kMove: return tr("Move");
    case kPaste: return tr("Paste here");
    case kDuplicate: return tr("Duplicate");
    case kRename: return tr("Rename");
    case kNewFolder: return tr("New folder");
    case kPin: return pinned ? tr("Unpin from Look in") : tr("Pin to Look in");
    case kDelete: return tr("Delete");
    case kStop: return tr("Stop");
    case kDeleteYes: return tr("Delete");
    default: return tr("Cancel");
    }
}
/* The engine's step while it deletes (in English, or as it's shown). */
bool deleting(const std::string &step) { return step == "Deleting" || step == tr("Deleting"); }
std::string leaf_name(const std::string &p) { return p.substr(p.find_last_of('/') + 1); }
std::string parent_of(const std::string &p)
{
    const std::size_t s = p.find_last_of('/');
    return s == 0 ? std::string("/") : s == std::string::npos ? p : p.substr(0, s);
}
} // namespace

/* Look in: the places (Uploads, Console storage, each drive), then pinned folders, then the ones
 * used last, each only once and only while it's there. */
void Store::build_look()
{
    std::vector<Place> base;
    for (std::size_t i = 0; i < places_.size(); ++i)
        if (i >= look_kind_.size() || look_kind_[i] == 0) base.push_back(places_[i]);
    places_ = base;
    look_kind_.assign(places_.size(), 0);
    auto shown = [&](const std::string &p) {
        for (const Place &x : places_) if (x.path == p) return true;
        return false;
    };
    auto there = [](const std::string &p) {
        struct stat st;
        return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
    };
    for (const std::string &p : prefs_.pin_dirs)
        if (!shown(p) && there(p)) { places_.push_back({leaf_name(p), p}); look_kind_.push_back(1); }
    for (const std::string &p : prefs_.recent_dirs)
        if (!shown(p) && there(p)) { places_.push_back({leaf_name(p), p}); look_kind_.push_back(2); }
}

bool Store::dir_pinned(const std::string &path) const
{
    return std::find(prefs_.pin_dirs.begin(), prefs_.pin_dirs.end(), path) != prefs_.pin_dirs.end();
}

void Store::toggle_dir_pin(const std::string &path)
{
    if (path.empty() || path == "/") { play(int(Sfx::Error)); return; }
    for (std::size_t i = 0; i < places_.size(); ++i)
        if (places_[i].path == path && (i >= look_kind_.size() || look_kind_[i] == 0))
        {
            play(int(Sfx::Error)); /* a place is always there */
            return;
        }
    const std::string at = picker_place_ >= 0 && picker_place_ < int(places_.size()) ? places_[std::size_t(picker_place_)].path : "";
    auto it = std::find(prefs_.pin_dirs.begin(), prefs_.pin_dirs.end(), path);
    if (it != prefs_.pin_dirs.end())
    {
        prefs_.pin_dirs.erase(it);
        toast(trf("Unpinned {name} from Look in.", {{"name", leaf_name(path)}}));
    }
    else
    {
        if (prefs_.pin_dirs.size() >= 12) { toast(tr("Look in holds 12 pinned folders. Unpin one first.")); play(int(Sfx::Error)); return; }
        prefs_.pin_dirs.push_back(path);
        prefs_.recent_dirs.erase(std::remove(prefs_.recent_dirs.begin(), prefs_.recent_dirs.end(), path), prefs_.recent_dirs.end());
        toast(trf("Pinned {name} to Look in.", {{"name", leaf_name(path)}}));
    }
    save_prefs();
    build_look();
    picker_place_ = 0;
    for (int i = 0; i < int(places_.size()); ++i)
        if (places_[std::size_t(i)].path == at) picker_place_ = i;
    play(int(Sfx::Select));
}

/* A folder used (a file chosen from it, or left open in Files): first among Recent, four at most,
 * never a place itself or a pinned one. */
void Store::remember_dir(const std::string &path)
{
    if (path.empty() || path == "/" || dir_pinned(path)) return;
    for (std::size_t i = 0; i < places_.size(); ++i)
        if (places_[i].path == path && (i >= look_kind_.size() || look_kind_[i] == 0)) return;
    auto &r = prefs_.recent_dirs;
    r.erase(std::remove(r.begin(), r.end(), path), r.end());
    r.insert(r.begin(), path);
    if (r.size() > 4) r.resize(4);
    save_prefs();
}

void Store::open_files(const std::string &start)
{
    picker_mode_ = 2;
    picker_ = true;
    picker_t_ = 0;
    picker_col_ = 1;
    files_menu_ = files_confirm_ = false;
    places_ = places();
    look_kind_.clear();
    build_look();
    look_scroll_ = 0;
    /* The place it's in (the longest that holds it), else the first. */
    picker_place_ = 0;
    std::size_t best = 0;
    for (int i = 0; i < int(places_.size()); ++i)
    {
        const std::string &p = places_[std::size_t(i)].path;
        if ((start == p || start.rfind(p + "/", 0) == 0) && p.size() > best) { best = p.size(); picker_place_ = i; }
    }
    picker_root_ = places_.empty() ? "/data" : places_[std::size_t(picker_place_)].path;
    picker_go(best ? start : picker_root_);
    play(int(Sfx::Open));
}

/* Options: what can be done with the file or folder focused (or, with nothing there, the folder
 * open). What may not be changed isn't offered. */
void Store::open_files_menu()
{
    files_menu_items_.clear();
    files_target_ = FsEntry();
    const JobState job = engine().job();
    if (job.phase == Phase::Working && job.kind == "files")
    {
        if (!deleting(job.step)) files_menu_items_.push_back(kStop);
    }
    else
    {
        if (picker_col_ == 1 && picker_sel_ >= 0 && picker_sel_ < int(entries_.size()))
            files_target_ = entries_[std::size_t(picker_sel_)];
        std::string why;
        if (!files_target_.path.empty())
        {
            const bool may = files_may_change(files_target_.path, why);
            files_menu_items_.push_back(kCopy);
            if (may) files_menu_items_.push_back(kMove);
            if (files_may_write_in(picker_path_)) files_menu_items_.push_back(kDuplicate);
            if (may) files_menu_items_.push_back(kRename);
            if (files_target_.is_dir) files_menu_items_.push_back(kPin);
            if (may) files_menu_items_.push_back(kDelete);
        }
        if (!files_clip_.empty() && files_may_write_in(picker_path_)) files_menu_items_.insert(files_menu_items_.begin(), kPaste);
        if (files_may_write_in(picker_path_)) files_menu_items_.push_back(kNewFolder);
        if (files_target_.path.empty() && picker_path_ != picker_root_) files_menu_items_.push_back(kPin);
    }
    if (files_menu_items_.empty()) { play(int(Sfx::Error)); return; }
    files_menu_ = true;
    files_confirm_ = false;
    files_menu_t_ = 0;
    files_menu_sel_ = 0;
    play(int(Sfx::Open));
}

bool Store::update_files_menu(float dt)
{
    files_menu_t_ = std::min(1.f, files_menu_t_ + dt * 6.f);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    const int n = int(files_menu_items_.size());
    const int s = std::clamp(files_menu_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
    if (s != files_menu_sel_) { files_menu_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle) || pressed(pad::BtnTriangle))
    {
        files_menu_ = files_confirm_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (pressed(pad::BtnCross) && n > 0) files_action(files_menu_items_[std::size_t(files_menu_sel_)]);
    return true;
}

void Store::files_action(int code)
{
    const std::string target = files_target_.path.empty() ? picker_path_ : files_target_.path;
    const std::string name = leaf_name(target);
    std::string why;
    auto close = [&] { files_menu_ = files_confirm_ = false; };
    auto start = [&](const std::string &kind, const std::string &src, const std::string &dir) {
        if (engine().files_job(kind, src, dir, why))
        {
            files_note_.clear();
            play(int(Sfx::Select));
            return true;
        }
        files_note_ = why.empty() ? std::string(tr("That can't be done here.")) : why;
        files_note_bad_ = true;
        play(int(Sfx::Error));
        return false;
    };
    switch (code)
    {
    case kCopy:
    case kMove:
        files_clip_ = target;
        files_clip_move_ = code == kMove;
        files_note_.clear();
        close();
        play(int(Sfx::Select));
        break;
    case kPaste:
        close();
        if (start(files_clip_move_ ? "fmove" : "fcopy", files_clip_, picker_path_) && files_clip_move_) files_clip_.clear();
        break;
    case kDuplicate:
        close();
        start("fcopy", target, parent_of(target));
        break;
    case kRename:
    case kNewFolder:
        close();
        if (engine().job().phase == Phase::Working)
        {
            /* Nothing renamed or made while something's being copied, moved or installed. */
            files_note_ = tr("Wait for what's going to finish first.");
            files_note_bad_ = true;
            play(int(Sfx::Error));
            break;
        }
        files_kb_what_ = code == kRename ? 1 : 2;
        files_name_ = code == kRename ? name : std::string();
        open_kb(4);
        break;
    case kPin:
        close();
        toggle_dir_pin(target);
        break;
    case kDelete:
        /* Asked first: Cancel is where the focus starts. */
        files_menu_items_ = {kDeleteNo, kDeleteYes};
        files_menu_sel_ = 0;
        files_confirm_ = true;
        play(int(Sfx::Move));
        break;
    case kDeleteYes:
        close();
        if (start("fdelete", target, "") && files_clip_ == target) files_clip_.clear();
        break;
    case kStop:
        close();
        if (engine().cancel_job()) { files_note_ = tr("Stopping\xE2\x80\xA6"); files_note_bad_ = false; play(int(Sfx::Back)); }
        else play(int(Sfx::Error));
        break;
    default:
        close();
        play(int(Sfx::Back));
        break;
    }
}

/* Done on the keyboard (kb_mode_ 4): the new name, or the new folder. */
void Store::files_name_done()
{
    std::string name = files_name_;
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!name.empty() && name.front() == ' ') name.erase(0, 1);
    std::string why;
    const std::string target = files_target_.path.empty() ? picker_path_ : files_target_.path;
    bool ok = false;
    std::string made;
    if (files_kb_what_ == 1)
    {
        ok = !name.empty() && files_rename(target, name, why);
        made = parent_of(target) + "/" + name;
        if (ok)
        {
            /* What pointed at the old name points at the new one. */
            for (std::string &p : prefs_.pin_dirs) if (p == target) p = made;
            for (std::string &p : prefs_.recent_dirs) if (p == target) p = made;
            if (files_clip_ == target) files_clip_ = made;
            save_prefs();
        }
        files_note_ = ok ? trf("Renamed to {name}.", {{"name", name}}) : why.empty() ? std::string(tr("Type a name first.")) : why;
    }
    else
    {
        ok = !name.empty() && files_mkdir(picker_path_, name, why);
        made = picker_path_ + "/" + name;
        files_note_ = ok ? trf("Made {name}.", {{"name", name}}) : why.empty() ? std::string(tr("Type a name first.")) : why;
    }
    files_note_bad_ = !ok;
    files_kb_what_ = 0;
    if (ok)
    {
        build_look();
        picker_go(picker_path_);
        for (int i = 0; i < int(entries_.size()); ++i)
            if (entries_[std::size_t(i)].path == made) picker_sel_ = i;
    }
    play(int(ok ? Sfx::Complete : Sfx::Error));
}

/* A copy, move or delete finished: how it went, and the folder looked at again. */
void Store::files_finished(const JobState &job)
{
    engine().acknowledge();
    const bool ok = job.phase == Phase::Done;
    files_note_ = ok ? job.note : job.error;
    files_note_bad_ = !ok;
    if (picker_ && picker_mode_ == 2)
    {
        const std::string keep = picker_sel_ >= 0 && picker_sel_ < int(entries_.size()) ? entries_[std::size_t(picker_sel_)].path : "";
        build_look();
        picker_go(picker_path_);
        for (int i = 0; i < int(entries_.size()); ++i)
            if (entries_[std::size_t(i)].path == keep) picker_sel_ = i;
    }
    else
        toast(files_note_);
    play(int(ok ? Sfx::Complete : Sfx::Error));
}

/* Files' own parts of the browser: what's being copied or moved (a bar), what's waiting to be
 * pasted, how the last thing went; and Options over it. */
void Store::draw_files_parts(Gfx &gfx, float bx, float by, float bw, float bh)
{
    const float lw = picker_box().lw;
    const float rx = bx + lw + 40, rw = bw - lw - 80, y = by + bh - 52;
    const JobState job = engine().job();
    if (job.phase == Phase::Working && job.kind == "files")
    {
        const std::string what = leaf_name(job.app_id);
        std::string line = trf("{step} {name}", {{"step", step_text(job.step)}, {"name", what}});
        if (job.total) line += "  \xC2\xB7  " + trf("{done} of {total}", {{"done", size_text(job.done)}, {"total", size_text(job.total)}});
        else if (deleting(job.step) && job.done) line += "  \xC2\xB7  " + plural((long long)job.done, "1 file", "{n} files");
        gfx.text_mid(Font::SemiBold, 17, rx, y + 8, C(kFrost), Align::Left, fit(gfx, Font::SemiBold, 17, rw - 160, line + "\xE2\x80\xA6"));
        gfx.text_mid(Font::Regular, 15, rx + rw, y + 8, C(kDim), Align::Right, deleting(job.step) ? "" : tr("Options to stop"));
        gfx.panel(rx, y + 24, rw, 6, C(kFrost, 0.12f), 1.f, 3);
        const float frac = job.total ? float(double(job.done) / double(job.total)) : 0.f;
        if (job.total) gfx.panel(rx, y + 24, std::max(6.f, rw * std::min(1.f, frac)), 6, accent(), 1.f, 3);
    }
    else if (!files_note_.empty())
        gfx.text_mid(Font::SemiBold, 17, rx, y + 14, files_note_bad_ ? C(0xFFB4A8) : C(0x9FF0C6), Align::Left, fit(gfx, Font::SemiBold, 17, rw, files_note_));
    else if (!files_clip_.empty())
    {
        const std::string line = files_clip_move_
                                     ? trf("Moving {name}: open the folder it goes in, then Options > Paste here.", {{"name", leaf_name(files_clip_)}})
                                     : trf("Copying {name}: open the folder it goes in, then Options > Paste here.", {{"name", leaf_name(files_clip_)}});
        gfx.text_mid(Font::SemiBold, 17, rx, y + 14, accent(), Align::Left, fit(gfx, Font::SemiBold, 17, rw, line));
    }
    else
        gfx.text_mid(Font::Regular, 16, rx, y + 14, C(kDim), Align::Left,
                     tr("Options copies, moves, renames or deletes. Square pins a folder to Look in."));

    if (!files_menu_) return;
    /* Options: a card over the files, what it's for at its top. */
    const float k = ease_out(files_menu_t_);
    const std::string target = files_target_.path.empty() ? picker_path_ : files_target_.path;
    const std::string head = files_confirm_ ? trf("Delete {name}?", {{"name", leaf_name(target)}}) : leaf_name(target).empty() ? target : leaf_name(target);
    const std::string sub = files_confirm_ ? std::string(files_target_.is_dir ? tr("The folder and everything in it go. It can't be undone.")
                                                                                : tr("It can't be undone."))
                            : files_target_.path.empty() ? tr("This folder") : files_target_.is_dir ? tr("Folder") : size_text(files_target_.size);
    std::vector<std::string> labels;
    std::vector<bool> danger;
    for (const int code : files_menu_items_)
    {
        labels.push_back(action_label(code, dir_pinned(target)));
        danger.push_back(code == kDelete || code == kDeleteYes);
    }
    gfx.panel(bx, by, bw, bh, C(kMidnight, 0.45f * k), 1.f, 36);
    draw_menu_card(gfx, rx + rw / 2, by + bh / 2, head, sub, files_confirm_, labels, danger, files_menu_sel_, k);
}

void Store::draw_menu_card(Gfx &gfx, float cx, float cy, const std::string &head, const std::string &sub, bool sub_bad,
                           const std::vector<std::string> &labels, const std::vector<bool> &danger, int sel, float k)
{
    const int n = int(labels.size());
    const float row = 56, mw = 470;
    const float mh = 30 + 34 + 26 + 18 + float(n) * (row + 6) + 24;
    const float mx = cx - mw / 2, my = cy - mh / 2 + (1 - k) * 16;
    glass(gfx, mx, my, mw, mh, 28, C(0x111B2E, 0.98f * k), true);
    float yy = my + 30;
    gfx.text_mid(Font::ExtraBold, 24, mx + 32, yy + 15, C(kFrost, k), Align::Left, fit(gfx, Font::ExtraBold, 24, mw - 64, head));
    yy += 34;
    gfx.text_mid(Font::Regular, 16, mx + 32, yy + 11, sub_bad ? C(0xFFB4A8, k) : C(kMuted, k), Align::Left, fit(gfx, Font::Regular, 16, mw - 64, sub));
    yy += 26 + 18;
    for (int i = 0; i < n; ++i)
    {
        const bool f = i == sel;
        const bool bad = i < int(danger.size()) && danger[std::size_t(i)];
        gfx.panel(mx + 20, yy, mw - 40, row, f ? (bad ? C(0xE5484D, 0.9f * k) : C(kFrost, 0.95f * k)) : C(kFrost, 0.06f * k), 1.f, 16);
        const Color fg = f ? (bad ? C(kFrost, k) : C(kMidnight, k)) : bad ? C(0xFFB4A8, k) : C(kFrost, k);
        gfx.text_mid(Font::SemiBold, 19, mx + 20 + 24, yy + row / 2, fg, Align::Left, labels[std::size_t(i)]);
        yy += row + 6;
    }
}

/* ---- (2.6) My Apps > Drives: what's on a drive, each a press away from Files ------------------- */

namespace
{
enum DriveAction { kDOpen = 1, kDCopy, kDMove, kDDelete, kDDeleteYes, kDCancel };
} // namespace

std::vector<Store::DriveItem> Store::drive_items(const DriveSpace &s) const
{
    std::vector<DriveItem> out;
    for (const ConsoleApp *c : drive_apps(s.homebrew))
    {
        DriveItem d;
        d.app = c;
        out.push_back(d);
    }
    auto items = engine().drive_folders(s.mount, nullptr);
    std::stable_sort(items.begin(), items.end(), [](const FolderSize &a, const FolderSize &b) {
        if ((a.size < 0) != (b.size < 0)) return a.size >= 0;
        return a.size > b.size;
    });
    for (const FolderSize &f : items)
    {
        DriveItem d;
        d.f = f;
        if (d.f.path.empty()) d.f.path = s.mount + "/" + f.name;
        out.push_back(d);
    }
    return out;
}

void Store::open_drive_menu(const FolderSize &f, const std::string &mount)
{
    drv_target_ = f;
    drv_mount_ = mount;
    drv_menu_items_ = {kDOpen, kDCopy};
    std::string why;
    if (files_may_change(f.path, why)) { drv_menu_items_.push_back(kDMove); drv_menu_items_.push_back(kDDelete); }
    drv_menu_ = true;
    drv_menu_confirm_ = false;
    drv_menu_t_ = 0;
    drv_menu_sel_ = 0;
    play(int(Sfx::Open));
}

bool Store::update_drive_menu(float dt)
{
    drv_menu_t_ = std::min(1.f, drv_menu_t_ + dt * 6.f);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    const int n = int(drv_menu_items_.size());
    const int s = std::clamp(drv_menu_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
    if (s != drv_menu_sel_) { drv_menu_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle))
    {
        drv_menu_ = drv_menu_confirm_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (!pressed(pad::BtnCross) || n == 0) return true;
    const int code = drv_menu_items_[std::size_t(drv_menu_sel_)];
    const std::string path = drv_target_.path, name = leaf_name(path);
    switch (code)
    {
    case kDOpen:
        /* A folder opened; a file shown in its folder. */
        drv_menu_ = false;
        if (drv_target_.dir) open_files(path);
        else
        {
            open_files(parent_of(path));
            for (int i = 0; i < int(entries_.size()); ++i)
                if (entries_[std::size_t(i)].path == path) picker_sel_ = i;
        }
        break;
    case kDCopy:
    case kDMove:
        /* On to Files to say where: Look in focused, to pick the drive or folder it goes in. */
        drv_menu_ = false;
        files_clip_ = path;
        files_clip_move_ = code == kDMove;
        open_files(drv_mount_);
        picker_col_ = 0;
        files_note_ = code == kDMove ? trf("Moving {name}: pick where it goes, open that folder, then Options > Paste here.", {{"name", name}})
                                     : trf("Copying {name}: pick where it goes, open that folder, then Options > Paste here.", {{"name", name}});
        files_note_bad_ = false;
        break;
    case kDDelete:
        drv_menu_items_ = {kDCancel, kDDeleteYes};
        drv_menu_sel_ = 0; /* Cancel first */
        drv_menu_confirm_ = true;
        play(int(Sfx::Move));
        break;
    case kDDeleteYes:
    {
        drv_menu_ = drv_menu_confirm_ = false;
        std::string why;
        if (engine().files_job("fdelete", path, "", why))
        {
            if (files_clip_ == path) files_clip_.clear();
            lib_note_ = trf("Deleting {name}\xE2\x80\xA6", {{"name", name}});
            lib_note_bad_ = false;
            play(int(Sfx::Select));
        }
        else
        {
            lib_note_ = why.empty() ? std::string(tr("That can't be deleted here.")) : why;
            lib_note_bad_ = true;
            play(int(Sfx::Error));
        }
        break;
    }
    default:
        drv_menu_ = drv_menu_confirm_ = false;
        play(int(Sfx::Back));
        break;
    }
    return true;
}

void Store::draw_drive_menu(Gfx &gfx)
{
    if (!drv_menu_) return;
    const float k = ease_out(drv_menu_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    gfx.panel(0, 0, W, H, C(kMidnight, 0.6f * k), 1.f, 0);
    const std::string name = leaf_name(drv_target_.path);
    const std::string head = drv_menu_confirm_ ? trf("Delete {name}?", {{"name", name}}) : name;
    const std::string sub = drv_menu_confirm_ ? std::string(drv_target_.dir ? tr("The folder and everything in it go. It can't be undone.") : tr("It can't be undone."))
                            : std::string(drv_target_.dir ? tr("Folder") : tr("File")) +
                                  (drv_target_.size >= 0 ? "  \xC2\xB7  " + size_text(std::uint64_t(drv_target_.size)) : std::string());
    std::vector<std::string> labels;
    std::vector<bool> danger;
    for (const int code : drv_menu_items_)
    {
        labels.push_back(code == kDOpen ? (drv_target_.dir ? tr("Open in Files") : tr("Show in Files")) : code == kDCopy ? tr("Copy to\xE2\x80\xA6")
                         : code == kDMove ? tr("Move to\xE2\x80\xA6") : code == kDDelete || code == kDDeleteYes ? tr("Delete") : tr("Cancel"));
        danger.push_back(code == kDDelete || code == kDDeleteYes);
    }
    draw_menu_card(gfx, W / 2, H / 2, head, sub, drv_menu_confirm_, labels, danger, drv_menu_sel_, k);
}

} // namespace recomp
