/* RecompStore 2.2 - every app in the console's homebrew folders and the drives', whether the store put
 * it there or not (4.0: shown in Settings > Storage, store_app_storage.cpp), and the App manager
 * over it: Open, Move to another homebrew folder, a new title ID, Delete.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_ui.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"

#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>
#include <cmath>
#include <cstdio>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
std::string lower_name(std::string s)
{
    for (char &c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

/* ---- The list ------------------------------------------------------------------------------ */

void Store::sync_console()
{
    if (!console_asked_)
    {
        console_asked_ = true; /* the first time it's shown: looked for now */
        engine().look_console();
    }
    const unsigned rev = engine().console_revision();
    if (rev == console_rev_) return;
    console_rev_ = rev;
    console_ = engine().console_apps(&console_looking_);
}

/* (2.2.2) Where a homebrew folder comes in the list of drives: the console's, the M.2 SSD's, extended
 * storage's, then the USB drives'. */
static int root_rank(const std::string &root)
{
    if (root == "/data/homebrew") return 0;
    if (root.rfind("/mnt/ext1", 0) == 0) return 1;
    if (root.rfind("/mnt/ext0", 0) == 0) return 2;
    if (root.rfind("/mnt/usb", 0) == 0 && root.size() > 8) return 3 + (root[8] - '0');
    return 20;
}

std::vector<const ConsoleApp *> Store::console_list() const
{
    std::vector<const ConsoleApp *> out;
    for (const ConsoleApp &c : console_)
        if (console_match(c)) out.push_back(&c);
    auto by_name = [](const ConsoleApp *a, const ConsoleApp *b) { return lower_name(a->name) < lower_name(b->name); };
    std::stable_sort(out.begin(), out.end(), by_name);
    if (prefs_.con_sort == 1)
        std::stable_sort(out.begin(), out.end(), [](const ConsoleApp *a, const ConsoleApp *b) { return a->size > b->size; });
    else if (prefs_.con_sort == 2)
        std::stable_sort(out.begin(), out.end(), [](const ConsoleApp *a, const ConsoleApp *b) { return a->mtime > b->mtime; });
    else if (prefs_.con_sort == 3)
        std::stable_sort(out.begin(), out.end(), [](const ConsoleApp *a, const ConsoleApp *b) { return root_rank(a->root) < root_rank(b->root); });
    return out;
}

bool Store::console_match(const ConsoleApp &c) const
{
    const std::string &f = prefs_.con_filter;
    if (f == "store") return c.store || !c.store_id.empty();
    if (f == "other") return !c.store && c.store_id.empty();
    if (f.rfind("/", 0) == 0) return c.root == f;
    return true;
}

std::vector<std::string> Store::console_filters() const
{
    std::vector<std::string> out{"all", "store", "other"};
    std::vector<std::string> roots;
    for (const ConsoleApp &c : console_)
        if (std::find(roots.begin(), roots.end(), c.root) == roots.end()) roots.push_back(c.root);
    std::stable_sort(roots.begin(), roots.end(), [](const std::string &a, const std::string &b) { return root_rank(a) < root_rank(b); });
    if (roots.size() > 1 || (prefs_.con_filter.rfind("/", 0) == 0))
        for (const std::string &r : roots) out.push_back(r);
    if (prefs_.con_filter.rfind("/", 0) == 0 && std::find(out.begin(), out.end(), prefs_.con_filter) == out.end())
        out.push_back(prefs_.con_filter); /* a drive that's gone since: still there to move off */
    return out;
}

std::string Store::filter_label(const std::string &f) const
{
    if (f == "store") return tr("From RecompStore");
    if (f == "other") return tr("Not from the store");
    if (f.rfind("/", 0) == 0)
    {
        for (const ConsoleApp &c : console_)
            if (c.root == f) return c.place;
        return f.rfind("/mnt/usb", 0) == 0 && f.size() > 8 ? trf("USB drive {n}", {{"n", std::string(1, char(f[8] + 1))}}) : f;
    }
    return tr("All");
}

Texture *Store::console_icon(const ConsoleApp &c)
{
    if (c.icon.empty() || !gfx_) return nullptr;
    auto it = con_icons_.find(c.icon);
    if (it == con_icons_.end()) it = con_icons_.emplace(c.icon, std::make_pair<Texture *, bool>(nullptr, true)).first;
    if (!it->second.first && it->second.second)
        it->second.first = gfx_->texture_file_async(c.icon, &it->second.second, int(std::ceil(272 * px_scale_)));
    return it->second.first;
}

/* The app the store knows this folder as (its page, its saves), when it's in the catalog. */
static const App *catalog_app(const std::vector<App> &apps, const ConsoleApp &c)
{
    if (c.store_id.empty()) return nullptr;
    for (const App &a : apps)
        if (a.id == c.store_id) return &a;
    return nullptr;
}

void Store::start_refresh_home(bool from_lib)
{
    std::string &note = from_lib ? lib_note_ : settings_note_;
    bool &bad = from_lib ? lib_note_bad_ : settings_note_bad_;
    if (engine().job().phase == Phase::Working)
    {
        note = tr("Wait for the current job to finish first.");
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    if (engine().storage_lost())
    {
        note = tr(kStorageLost);
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    std::string why;
    /* 2 running: it has a look queued for when the store closes; 1 not running: the launcher
     * starts it once the store has closed (2.2.1: never from here); 0 neither. */
    const int r = refresh_smp(why);
    if (r == 0)
    {
        note = why;
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    if (!refresh_home(why))
    {
        note = trf("Couldn't refresh your home screen. {why}", {{"why", why}});
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    /* The launcher does it once the store has closed, then opens the store again. */
    opening_ = true;
    opening_lib_ = from_lib;
    opening_t_ = 0;
    opening_poll_ = 0;
    note = tr("Closing the store for a moment\xE2\x80\xA6");
    bad = false;
    play(int(Sfx::Select));
}

void Store::start_reload_smp(bool from_lib)
{
    std::string &note = from_lib ? lib_note_ : settings_note_;
    bool &bad = from_lib ? lib_note_bad_ : settings_note_bad_;
    if (engine().storage_lost())
    {
        note = tr(kStorageLost);
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    if (smp_path().empty())
    {
        note = tr("Choose your ShadowMountPlus file in Settings > ShadowMountPlus first.");
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    if (engine().job().phase == Phase::Working)
    {
        note = tr("Wait for the current job to finish first.");
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    /* (2.2.1) A new copy replaces the running one, whose exit takes /data away from every app
     * that's open: the launcher sends it once the store has closed, then opens the store again. */
    std::string why;
    if (!engine().reload_smp(why))
    {
        note = trf("Couldn't reload ShadowMountPlus. {why}", {{"why", why}});
        bad = true;
        play(int(Sfx::Error));
        return;
    }
    opening_ = true;
    opening_lib_ = from_lib;
    opening_t_ = 0;
    opening_poll_ = 0;
    note = tr("Closing the store for a moment\xE2\x80\xA6");
    bad = false;
    play(int(Sfx::Select));
}

/* ---- The App manager ------------------------------------------------------------------------ */

void Store::open_manage(const ConsoleApp &c)
{
    if (engine().job().phase == Phase::Working)
    {
        toast(tr("Wait for the current job to finish first."), true);
        play(int(Sfx::Error));
        return;
    }
    mng_ = true;
    mng_direct_ = false;
    mng_t_ = 0;
    mng_stage_ = 0;
    mng_sel_ = 0;
    mng_app_ = c;
    mng_fresh_.clear();
    mng_places_.clear();
    play(int(Sfx::Open));
}

/* The buttons of the sheet's stage, left to right (Move's: top to bottom). */
std::vector<std::string> Store::manage_buttons() const
{
    const ConsoleApp &c = mng_app_;
    switch (mng_stage_)
    {
    case 0:
        if (c.store) return {tr("Files"), tr("Close")};
        if (!c.app) return {tr("Files"), tr("Delete"), tr("Close")};
        return {tr("Open"), tr("Move"), tr("Files"), tr("New ID"), tr("Delete")}; /* (2.6) Files: its folder, in Files */
    case 1:
    {
        std::vector<std::string> b;
        for (const Place &p : mng_places_) b.push_back(p.label);
        b.push_back(mng_places_.empty() ? tr("Close") : tr("Cancel"));
        return b;
    }
    case 2:
        return {trf("Give it {title_id}", {{"title_id", mng_fresh_}}), tr("Cancel")};
    default:
    {
        const App *a = catalog_app(catalog_.apps, c);
        if (a && !a->saves.empty() && app_folder(a->id) == c.folder) return {tr("Cancel"), tr("Keep My Saves"), tr("Delete Everything")};
        return {tr("Cancel"), tr("Delete")};
    }
    }
}

/* One of the sheet's first buttons: Open, Move, Files, New ID, Delete, Close. */
void Store::manage_first(const std::string &pick)
{
    const ConsoleApp c = mng_app_;
    auto is = [&](const char *en) { return pick == tr(en); };
    if (is("Close")) { mng_ = false; play(int(Sfx::Back)); return; }
    if (is("Files"))
    {
        mng_ = false;
        open_files(c.folder); /* (2.6) what's in its folder */
        return;
    }
    if (is("Open"))
    {
        mng_ = false;
        std::string why;
        if (!open_game(c.title_id, why))
        {
            lib_note_ = trf("Couldn't open {name}. {why}", {{"name", c.name}, {"why", why}});
            lib_note_bad_ = true;
            play(int(Sfx::Error));
            return;
        }
        opening_ = true;
        opening_lib_ = true;
        opening_t_ = 0;
        opening_poll_ = 0;
        {
            std::string id; /* (2.6) its art, when it's one of the store's */
            for (const App &x : catalog_.apps)
                if (installed_id(x.id) == c.title_id) { id = x.id; break; }
            show_open_card(c.name, id, c.title_id);
        }
        lib_note_ = trf("Opening {name}\xE2\x80\xA6", {{"name", c.name}});
        lib_note_bad_ = false;
        play(int(Sfx::Select));
        return;
    }
    if (is("Move"))
    {
        mng_places_.clear();
        places_t_ = -1; /* the drives looked for again now */
        for (const Place &p : install_places_now())
            if (p.path != c.root) mng_places_.push_back(p);
        mng_stage_ = 1;
    }
    else if (is("New ID"))
    {
        mng_fresh_ = engine().free_title_id();
        if (mng_fresh_.empty())
        {
            mng_ = false;
            lib_note_ = tr("There's no free title ID left to give it.");
            lib_note_bad_ = true;
            play(int(Sfx::Error));
            return;
        }
        mng_stage_ = 2;
    }
    else
        mng_stage_ = 3;
    mng_sel_ = mng_stage_ == 1 ? 0 : mng_stage_ == 2 ? 1 : 0; /* the question: Cancel first */
    mng_t_ = 0.6f;
    play(int(Sfx::Select));
}

bool Store::update_manage(float dt)
{
    mng_t_ = std::min(1.f, mng_t_ + dt * 5.f);
    const auto buttons = manage_buttons();
    const int nb = int(buttons.size());
    const bool vertical = mng_stage_ == 1;
    const bool back = nav(vertical ? pad::BtnUp : pad::BtnLeft, vertical ? nav_up_ : nav_left_, dt);
    const bool fwd = nav(vertical ? pad::BtnDown : pad::BtnRight, vertical ? nav_down_ : nav_right_, dt);
    const int s = std::clamp(mng_sel_ + (fwd ? 1 : 0) - (back ? 1 : 0), 0, nb - 1);
    if (s != mng_sel_) { mng_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle))
    {
        if (mng_stage_ == 0 || mng_direct_) mng_ = false;
        else { mng_stage_ = 0; mng_sel_ = 0; }
        mng_direct_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (mng_stage_ == 1 && move_saves_app().size() && pressed(pad::BtnTriangle))
    {
        backup_first_ = !backup_first_; /* (2.3.0) Back up saves first */
        play(int(Sfx::Select));
        return true;
    }
    if (!pressed(pad::BtnCross)) return true;
    const ConsoleApp c = mng_app_;
    const std::string pick = buttons[std::size_t(mng_sel_)];
    auto is = [&](const char *en) { return pick == tr(en); }; /* the buttons are found by what they say */
    auto busy = [&]() {
        if (engine().job().phase != Phase::Working) return false;
        lib_note_ = tr("Wait for the current job to finish first.");
        lib_note_bad_ = true;
        mng_ = false;
        play(int(Sfx::Error));
        return true;
    };
    if (mng_stage_ == 0)
    {
        manage_first(pick);
        return true;
    }
    if (is("Cancel") || is("Close"))
    {
        mng_stage_ = 0;
        mng_sel_ = 0;
        if (is("Close") || mng_direct_) mng_ = false;
        mng_direct_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (busy()) return true;
    mng_ = false;
    bool started = false;
    if (mng_stage_ == 1)
    {
        const Place &to = mng_places_[std::size_t(mng_sel_)];
        const std::string saves_app = move_saves_app(); /* (2.3.0) backed up first, when asked */
        started = engine().manage("mmove", c.folder, to.path, backup_first_ ? saves_app : std::string());
        lib_note_ = trf("Moving {name} to {place}\xE2\x80\xA6", {{"name", c.name}, {"place", to.label}});
    }
    else if (mng_stage_ == 2)
    {
        started = engine().manage("mretitle", c.folder);
        lib_note_ = trf("Giving {name} {title_id}\xE2\x80\xA6", {{"name", c.name}, {"title_id", mng_fresh_}});
    }
    else
    {
        const App *a = catalog_app(catalog_.apps, c);
        if (a && app_folder(a->id) == c.folder)
        {
            /* The store's own install: its game files and records go with it, as from its page. */
            started = engine().remove(a->id, is("Keep My Saves"));
            mng_delete_name_ = c.name;
        }
        else
            started = engine().manage("mdelete", c.folder);
        lib_note_ = trf("Deleting {name}\xE2\x80\xA6", {{"name", c.name}});
    }
    lib_note_bad_ = false;
    if (started)
    {
        mng_job_ = true;
        play(int(Sfx::Install));
    }
    else
    {
        lib_note_ = tr("The store is busy. Try again in a moment.");
        lib_note_bad_ = true;
        play(int(Sfx::Error));
    }
    return true;
}

void Store::draw_manage(Gfx &gfx)
{
    if (!mng_) return;
    const float k = ease_out(mng_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const ConsoleApp &c = mng_app_;
    const float bw = 900, bx = (W - bw) / 2, pad = 48, iw = bw - pad * 2;
    const std::string size = c.size >= 0 ? size_text(std::uint64_t(c.size)) : std::string(tr("its size isn't worked out yet"));
    const App *a = catalog_app(catalog_.apps, c);
    std::string title, value, body;
    switch (mng_stage_)
    {
    case 0:
        title = c.name;
        value = (c.title_id.empty() ? std::string(tr("No title ID")) : c.title_id) + "  \xC2\xB7  " + c.folder;
        if (c.store)
            body = tr("This is RecompStore itself. It isn't moved, renamed or deleted from here.");
        else if (!c.app)
            body = trf("This folder has no eboot.bin, so it isn't an app: something left behind. {place}, {size}.", {{"place", c.place}, {"size", size}});
        else
            body = (c.version.empty() ? std::string() : trf("Version {version}.", {{"version", c.version}}) + " ") +
                   trf("{place}, {size}.", {{"place", c.place}, {"size", size}}) + " " +
                   (c.store_id.empty() ? tr("Put there some other way than RecompStore.") : tr("Installed by RecompStore."));
        break;
    case 1:
        title = trf("Move {name}", {{"name", c.name}});
        value = trf("From {place}", {{"place", c.place}}) + "  \xC2\xB7  " + size;
        body = mng_places_.empty() ? tr("There's nowhere else to move it. Connect a USB drive or an M.2 SSD, then try again.")
                                   : tr("It's copied there, every file is checked, then the copy here is deleted. Its tile follows it once the store closes.");
        break;
    case 2:
        title = trf("Give {name} a new title ID?", {{"name", c.name}});
        value = trf("From {old_id} to {new_id}", {{"old_id", c.title_id}, {"new_id", mng_fresh_}});
        body = trf("Its param.json and its folder change to {new_id}, and its tile changes once the store closes. Saves it made as {old_id} stay with {old_id}.",
                   {{"new_id", mng_fresh_}, {"old_id", c.title_id}});
        if (a) body += std::string(" ") + tr("RecompStore keeps updating it under the new ID.");
        break;
    default:
        title = trf("Delete {name}?", {{"name", c.name}});
        value = c.folder;
        body = trf("Everything in its folder goes ({size}), saves kept there too. Its tile comes off your home screen once the store closes.", {{"size", size}});
        if (a && !a->saves.empty() && app_folder(a->id) == c.folder)
            body = trf("Everything in its folder goes ({size}). Keep my saves leaves its save folders. Its tile comes off your home screen once the store closes.",
                       {{"size", size}});
        break;
    }
    const auto lines = wrap(gfx, Font::Regular, 20, iw, body, 4);
    const auto buttons = manage_buttons();
    const bool vertical = mng_stage_ == 1;
    const bool saves_row = mng_stage_ == 1 && !mng_places_.empty() && !move_saves_app().empty(); /* (2.3.0) */
    const float btn_h = vertical ? 64.f * float(buttons.size()) + 12.f * float(buttons.size() - 1) : 64.f;
    const float bh = pad + 40 + 16 + 30 + 18 + 30 * float(lines.size()) + 34 + (saves_row ? 56 + 20 : 0) + btn_h + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 20, C(kFrost), Align::Left, fit(gfx, Font::ExtraBold, 32, iw, title));
    y += 40 + 16;
    gfx.text_mid(Font::SemiBold, 20, bx + pad, y + 15, C(kCyan), Align::Left, fit(gfx, Font::SemiBold, 20, iw, value));
    y += 30 + 18;
    y += draw_lines(gfx, Font::Regular, 20, bx + pad, y, 30, C(kSoft), lines);
    y += 34;
    if (saves_row)
    {
        pop_row(gfx, bx + pad, y, iw, 56, false);
        gfx.text_mid(Font::SemiBold, 19, bx + pad + 22, y + 28, C(kFrost), Align::Left, tr("Back Up Saves First"));
        gfx.text_mid(Font::Regular, 16, bx + pad + 22 + gfx.measure(Font::SemiBold, 19, tr("Back Up Saves First")) + 14, y + 28, C(kMuted), Align::Left,
                     tr("Triangle turns it on or off"));
        draw_switch(gfx, bx + pad + iw - 22 - 52, y + 28, backup_first_, false);
        y += 56 + 20;
    }
    const float gap = vertical ? 12.f : 16.f;
    const float w = vertical ? iw : (iw - gap * float(buttons.size() - 1)) / float(buttons.size());
    for (std::size_t i = 0; i < buttons.size(); ++i)
    {
        const float x = vertical ? bx + pad : bx + pad + float(i) * (w + gap);
        const float yy = vertical ? y + float(i) * (64 + gap) : y;
        const bool on = mng_sel_ == int(i);
        const std::string &label = buttons[i];
        const bool danger = label == tr("Delete") || label == tr("Delete Everything");
        const bool main = (mng_stage_ == 2 && i == 0) || (mng_stage_ == 1 && label != tr("Cancel") && label != tr("Close"));
        pop_button(gfx, x, yy, w, 64, label, on, main ? 1 : danger ? 2 : 0);
    }
    gfx.set_layer();
}

/* A job the App manager started, done: what it did, in the Library. */
bool Store::take_manage_result(const JobState &job)
{
    const bool mine = job.kind == "mdelete" || job.kind == "mmove" || job.kind == "mretitle" || job.kind == "mdeletes" /* (2.2.2) */ ||
                      (mng_job_ && job.kind == "delete");
    if (!mine || (job.phase != Phase::Done && job.phase != Phase::Failed)) return false;
    mng_job_ = false;
    if (job.kind == "mdeletes")
    {
        /* (2.2.2) Several at once: Select ends, and the note says how it went. */
        con_select_ = false;
        con_marked_.clear();
    }
    if (job.phase == Phase::Done)
    {
        if (!job.note.empty() && job.kind != "delete")
            lib_note_ = job.note;
        else
        {
            const std::string done = mng_delete_name_.empty() ? std::string(tr("Deleted it.")) : trf("Deleted {name}.", {{"name", mng_delete_name_}});
            lib_note_ = !job.note.empty() ? done + " " + job.note
                        : job.home == 3 ? done + " " + tr("Its tile comes off your home screen once the store closes.")
                        : job.home == 2 ? done + " " + tr("ShadowMountPlus took its tile off your home screen.")
                                        : done;
        }
        lib_note_bad_ = false;
        play(int(Sfx::Complete));
    }
    else
    {
        lib_note_ = engine().storage_lost() ? std::string(tr(kStorageLost)) : job.error; /* (2.2.1) */
        lib_note_bad_ = true;
        play(int(Sfx::Error));
    }
    mng_delete_name_.clear();
    engine().acknowledge();
    engine().look_console();
    return true;
}
/* (2.3.0) The apps on a drive (its homebrew folder), biggest first: the Drives view moves them. Never
 * RecompStore itself. */
std::vector<const ConsoleApp *> Store::drive_apps(const std::string &homebrew) const
{
    std::vector<const ConsoleApp *> out;
    for (const ConsoleApp &c : console_)
        if (c.root == homebrew && c.app && !c.store) out.push_back(&c);
    std::stable_sort(out.begin(), out.end(), [](const ConsoleApp *a, const ConsoleApp *b) { return a->size > b->size; });
    return out;
}

/* (2.3.0) The store app whose saves a Move would carry (its catalog entry lists saves and some are
 * on the console): "" when none. */
std::string Store::move_saves_app() const
{
    const App *a = catalog_app(catalog_.apps, mng_app_);
    if (!a || a->saves.empty() || app_folder(a->id) != mng_app_.folder) return "";
    return engine().saves_here(a->id) ? a->id : std::string();
}

/* A USB drive plugged in or taken out while the store is open: said, and looked at again. */
void Store::watch_usb()
{
    /* (2.2.3) The engine's own thread looks (every 2 s): only its answer is read here. */
    bool known = false;
    const unsigned mask = engine().usb_seen(&known);
    if (!known) return;
    if (!usb_known_) { usb_known_ = true; usb_mask_ = mask; return; }
    if (mask == usb_mask_) return;
    for (int i = 0; i < 8; ++i)
    {
        const bool was = usb_mask_ & (1u << i), now = mask & (1u << i);
        if (was != now)
            toast(now ? trf("USB drive {n} connected", {{"n", std::to_string(i + 1)}}) : trf("USB drive {n} removed", {{"n", std::to_string(i + 1)}}));
    }
    usb_mask_ = mask;
    engine().look_console();
}

} // namespace recomp
