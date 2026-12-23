/* RecompStore - what the screens share: starting up, the catalog and what's installed, Install and
 * Play, the file browser, the boot, and the questions and keyboards that come up over everything.
 * Sizes are the design's, in its 1920x1080 space; the screen draws them at its own resolution (4K:
 * twice as sharp). (4.0: store_app_main.cpp runs each frame; the screens have files of their own.)
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "store_ui.hpp"

#include "porpoise_pad.hpp"
#include "porpoise_paths.hpp"
#include "porpoise_sound.hpp"
#include "ui_app_common.hpp"

#include <cctype>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace recomp
{
using namespace porpoise::ui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

using namespace sui;

/* ---- Setup ------------------------------------------------------------------------- */

void Store::start(Gfx &gfx, const std::string &data_dir, bool freed, float px_scale)
{
    gfx_ = &gfx;
    /* (2.6) Russian's and Vietnamese's letters (Onest) before the first frame, so nothing shows as
     * "?" while they're made: a second or two the first time, read from the cache after. */
    if (*latin_fonts())
        for (int i = 0; i < 1000; ++i)
        {
            gfx.set_theme_fonts(latin_fonts());
            if (!gfx.theme_fonts_busy()) break;
            usleep(10000);
        }
    data_ = data_dir;
    freed_ = freed;
    px_scale_ = std::max(1.f, px_scale);
    const std::string assets = gfx.asset_dir();
    /* Each picture loaded no bigger than it is drawn (no mipmaps: a big picture drawn
     * small shimmers), at this screen's pixels. */
    auto side = [&](float design) { return int(std::ceil(design * px_scale_)); };
    logo_ = gfx.texture_file(assets + "/brand/logo-512.png", side(128));
    const char *pieces[3] = {"mark-arrow", "mark-bowl", "mark-leg"};
    for (int i = 0; i < 3; ++i)
        mark_[i] = gfx.texture_file(assets + "/brand/" + pieces[i] + ".png", side(320));
    mark_glow_ = gfx.texture_file(assets + "/brand/mark-glow.png", side(512));

    /* (2.0) White fading out to the right: a colour's wash across a button. */
    {
        const int w = 128;
        std::vector<std::uint8_t> px(std::size_t(w) * 4);
        for (int x = 0; x < w; ++x)
        {
            const float t = (x + 0.5f) / w;
            px[std::size_t(x) * 4 + 0] = px[std::size_t(x) * 4 + 1] = px[std::size_t(x) * 4 + 2] = 255;
            px[std::size_t(x) * 4 + 3] = std::uint8_t(std::lround(255.f * (1 - t) * (1 - t)));
        }
        hfade_ = gfx.texture_rgba(px.data(), w, 1);
    }
    /* Clear at the top to white at the bottom: a shade under words. */
    {
        const int h = 128;
        std::vector<std::uint8_t> px(std::size_t(h) * 4);
        for (int y = 0; y < h; ++y)
        {
            const float t = (y + 0.5f) / h;
            px[std::size_t(y) * 4 + 0] = px[std::size_t(y) * 4 + 1] = px[std::size_t(y) * 4 + 2] = 255;
            px[std::size_t(y) * 4 + 3] = std::uint8_t(std::lround(255.f * t * t * (3 - 2 * t)));
        }
        vfade_ = gfx.texture_rgba(px.data(), 1, h);
    }
    load_look(gfx);
    porpoise::sound::load(assets);
    porpoise::sound::set_effects(true, 0.8f);
    porpoise::sound::set_music(false, 0);
    {
        /* (2.2.2) A store installed just now (nothing of it here before): What's new isn't for it. */
        struct stat st;
        fresh_ = stat((data_dir + "/prefs.json").c_str(), &st) != 0 && stat((data_dir + "/logs/store.log").c_str(), &st) != 0;
    }
    engine().start(data_dir);
    load_prefs(); /* (2.0) Customize, pins, sounds */
    porpoise::sound::set_music(prefs_.music, music_level()); /* (2.5) the menu music */
}

void Store::play(int effect)
{
    if (sounds_on_)
        porpoise::sound::play(static_cast<Sfx>(effect));
}

bool Store::nav(std::uint32_t bit, float &timer, float dt)
{
    if (!(held_ & bit))
    {
        timer = 0;
        return false;
    }
    if (!(prev_ & bit))
    {
        timer = 0.38f;
        return true;
    }
    timer -= dt;
    if (timer <= 0)
    {
        timer = 0.085f;
        return true;
    }
    return false;
}

void Store::sync_catalog()
{
    const unsigned r = engine().revision();
    if (r == revision_)
        return;
    revision_ = r;
    Catalog c;
    if (engine().catalog(c))
        catalog_ = c;
    charts_ = engine().charts(); /* (2.0) */
}

const App *Store::find(const std::string &id) const
{
    for (const App &a : catalog_.apps)
        if (a.id == id)
            return &a;
    for (const App &a : catalog_.soon)
        if (a.id == id)
            return &a;
    return nullptr;
}


/* The version to have: the newest release on GitHub with the game's zip once the store
 * has looked, else the one the catalog names. */
std::string Store::version_of(const App &a) const
{
    std::string n = engine().newest_version(a);
    if (n.empty() || (!a.version.empty() && version_newer(a.version, n))) return a.version; /* the catalog may know first */
    n.erase(0, version_start(n)); /* "v1.0.4" reads 1.0.4, "V.1.1.1" reads 1.1.1 */
    return n;
}

std::string Store::state_of(const App &a, bool *update_ready) const
{
    const std::string v = inst_v(a.id);
    if (update_ready)
        *update_ready = false;
    if (store_too_old(a) && (v.empty() || v == "?"))
        return trf("Needs RecompStore {version}", {{"version", a.min_store}});
    if (v.empty())
        return a.kind == "original" ? tr("Not installed") + (a.size.empty() ? std::string() : " \xC2\xB7 " + a.size)
                                    : (maker(a).empty() ? std::string(tr("Not installed")) : maker(a)); /* (2.7.2) its developer's name */
    if (v == "?")
        return tr("On your PS5 \xC2\xB7 not managed yet");
    const std::string want = version_of(a);
    if (!want.empty() && version_key(v) != version_key(want) && !version_newer(v, want) && !store_too_old(a))
    {
        /* (2.1) Kept at an older version the player picked: not offered as an update here (Update
         * All leaves it); its page still offers the newest. */
        if (!kept_at(a).empty())
            return trf("Kept at {version}", {{"version", v.substr(version_start(v))}});
        if (update_ready)
            *update_ready = true;
        return trf("Update {version} ready", {{"version", want}});
    }
    return std::string(tr("Installed")) + " \xC2\xB7 " + v.substr(version_start(v));
}

/* (2.2.3) The one line under a tile: Installed or Update ready, Coming Soon, or else who made it
 * (no version numbers: the page and the list say those). */
std::string Store::tile_line(const App &a, bool *update_ready) const
{
    if (update_ready) *update_ready = false;
    if (a.soon) return tr("Coming Soon");
    bool up = false;
    state_of(a, &up);
    if (update_ready) *update_ready = up;
    if (up) return tr("Update ready");
    if (!inst_v(a.id).empty()) return tr("Installed");
    if (const std::string m = maker(a); !m.empty() && (a.kind != "original" || dev_of(a))) return m; /* (2.7.2) */
    const int c = category_index(a.category);
    static const char *const kinds[4] = {N_("Game"), N_("Emulator"), N_("App"), N_("Tool")};
    return tr(kinds[std::clamp(c, 0, 3)]);
}

const std::string &Store::inst_v(const std::string &id) const
{
    auto it = inst_.find(id);
    if (it == inst_.end())
    {
        Inst i;
        i.v = engine().installed(id);
        i.at = time_;
        it = inst_.emplace(id, std::move(i)).first;
    }
    return it->second.v;
}

long long Store::inst_time(const std::string &id) const
{
    inst_v(id);
    Inst &i = inst_[id];
    if (i.when == -2) i.when = installed_time(id);
    return i.when;
}

void Store::inst_tick()
{
    /* Anything that can change what's installed: the catalog, the job and the queue, the console's apps. */
    const JobState j = engine().job();
    const unsigned long long key = (unsigned long long)revision_ * 1000003ull ^ (unsigned long long)int(j.phase) * 7919ull ^
                                   std::hash<std::string>{}(j.kind + "|" + j.app_id) ^ (unsigned long long)engine().console_revision() << 20;
    if (key != inst_key_)
    {
        /* Not all at once (a frame of file reads): the job's app now, the rest a few a frame. */
        inst_key_ = key;
        for (auto &kv : inst_) kv.second.at = -100.f;
        for (const std::string &id : {j.app_id, inst_last_app_})
            if (!id.empty()) inst_.erase(id);
        inst_last_app_ = j.app_id;
        return;
    }
    /* Looked at again: what changed above, six a frame; changes made from outside the store (FTP),
     * the oldest one a frame, every 10 s. */
    int stale = 6, old = 1;
    for (auto &kv : inst_)
    {
        const bool was_stale = kv.second.at < -1.f;
        if (was_stale ? stale-- <= 0 : (time_ - kv.second.at <= 10.f || old-- <= 0)) continue;
        kv.second.v = engine().installed(kv.first);
        kv.second.when = -2;
        kv.second.at = time_;
    }
}

bool Store::newer_out(const App &a) const
{
    const std::string v = inst_v(a.id), want = version_of(a);
    return !v.empty() && v != "?" && !want.empty() && version_key(v) != version_key(want) && !version_newer(v, want) && !store_too_old(a);
}

std::string Store::kept_at(const App &a) const
{
    const std::string h = engine().held(a.id);
    if (h.empty()) return "";
    const std::string v = inst_v(a.id);
    return !v.empty() && v != "?" && version_key(h) == version_key(v) ? v : std::string(); /* still that one */
}

bool Store::show_setup(const App &a) const
{
    return a.has_setup && !a.slots.empty() && !inst_v(a.id).empty();
}

/* Installed, and every game file it needs in place: it can be opened. */
bool Store::game_ready(const App &a) const
{
    if (!show_setup(a))
        return true;
    for (const Slot &s : a.slots)
        if (s.required && !slot_ready(a, s))
            return false;
    return true;
}

void Store::open(const std::string &id)
{
    /* (2.7.1) The page slides in, over the store or over the page it was opened from. */
    open_over_ = page_open_;
    open_side_ = 1;
    open_t_ = 0;
    page_id_ = id;
    page_open_ = true;
    page_at_ = 0;
    page_rel_ = -1; /* (2.2.2) the rows under it: not focused, scrolled to the top */
    page_scroll_ = page_scroll_to_ = 0;
    glide_v_[&page_scroll_] = 0;
    page_logo_ = logo_wait_ = 0;
    if (const App *a = find(id); a && pic(*a, PicLogo)) page_logo_ = 1;
    notice_.clear();
    notes_open_ = false;
    about_y_ = about_to_ = 0;
    if (const App *a = find(id))
        if (!a->soon && a->source == "github" && !a->repo.empty())
            engine().want_notes(a->repo);
    engine().ask_smp(); /* (2.6) Ready to play's ShadowMountPlus, asked now */
    smp_ask_t_ = 0;
    play(int(Sfx::Open));
}

void Store::close()
{
    page_open_ = false;
    close_t_ = 0; /* (2.7.1) it fades away, and the store fades back in */
    page_back_.clear(); /* (2.2.2) */
    page_rel_ = -1;
    notes_open_ = false;
    play(int(Sfx::Back));
}

void Store::press_primary()
{
    const App *a = find(page_id_);
    if (!a)
        return;
    if (a->soon)
    {
        play(int(Sfx::Error)); /* not out yet */
        return;
    }
    const JobState job = engine().job();
    if (job.phase == Phase::Working && job.app_id == a->id)
    {
        /* Being set up: Easy Setup shows how far; anything else, Downloads. */
        if (job.kind == "setup") open_easy(a->id);
        else show_download(a->id);
        return;
    }
    if (queue_place(a->id) > 1)
    {
        show_download(a->id); /* waiting its turn */
        return;
    }
    /* A game this store is too old for: only one already here and set up opens. */
    if (store_too_old(*a) && !(game_ready(*a) && !inst_v(a->id).empty() && inst_v(a->id) != "?"))
    {
        notice_ = trf("{name} needs RecompStore {version} or newer. Update the store from Downloads first.", {{"name", a->name}, {"version", a->min_store}});
        notice_bad_ = true;
        play(int(Sfx::Error));
        return;
    }
    bool update = false;
    state_of(*a, &update);
    if (!update && !kept_at(*a).empty() && newer_out(*a))
        update = true; /* (2.1) kept at an older version: Update to the newest lets it go */
    const std::string inst = inst_v(a->id);
    if (a->payload && !inst.empty() && !update)
    {
        /* (3.0) A payload: Send hands its ELF to the payload loader. The store stays open. */
        std::string why;
        if (!send_payload(a->id, why))
        {
            notice_ = trf("Couldn't send {name}.", {{"name", a->name}}) + " " + why;
            notice_bad_ = true;
            play(int(Sfx::Error));
            return;
        }
        notice_ = trf("Sent {name} to your payload loader.", {{"name", a->name}});
        notice_bad_ = false;
        play(int(Sfx::Complete));
        return;
    }
    if (inst == "?")
    {
        /* Already on the console, put there by hand: take it over, no download. */
        std::string v;
        if (engine().adopt(a->id, v))
        {
            bool up2 = false;
            state_of(*a, &up2);
            notice_ = up2 ? trf("RecompStore now looks after {name}. Version {version} is on your PS5; {newest} is ready to install.",
                                {{"name", a->name}, {"version", v}, {"newest", version_of(*a)}})
                          : trf("RecompStore now looks after {name}. Its updates will show up here.", {{"name", a->name}});
            notice_bad_ = false;
            play(int(Sfx::Complete));
        }
        else
        {
            notice_ = trf("Couldn't take over {name}. Its folder may have moved.", {{"name", a->name}});
            notice_bad_ = true;
            play(int(Sfx::Error));
        }
        return;
    }
    if (inst.empty() || update)
    {
        if (!freed_)
        {
            notice_ = tr("RecompStore can't write to /data. Start etaHEN, then open the store again.");
            notice_bad_ = true;
            play(int(Sfx::Error));
            return;
        }
        /* (2.2.2) Into the download queue: at once when nothing else is going. A new app: where
         * to put it first, when there's more than one place. */
        if (inst.empty()) start_install(*a, "");
        else enqueue(*a, "", "");
        return;
    }
    if (!game_ready(*a))
    {
        open_easy(a->id); /* installed, but its game files aren't in place yet */
        return;
    }
    if (job.phase == Phase::Working)
    {
        /* (2.2.2) Open closes the store, which would stop what's going. */
        const App *w = find(job.app_id);
        notice_ = (w ? trf("Wait for {name} to finish first.", {{"name", w->name}}) : std::string(tr("Wait for the current job to finish first."))) +
                  " " + tr("Opening an app closes the store.");
        notice_bad_ = true;
        play(int(Sfx::Error));
        return;
    }
    std::string why;
    if (!open_game(installed_id(a->id), why)) /* (2.0) under its new title ID, if it was moved */
    {
        notice_ = trf("Couldn't open {name}.", {{"name", a->name}}) + " " + why;
        notice_bad_ = true;
        play(int(Sfx::Error));
        return;
    }
    /* The launcher opens it once the store has closed. */
    opening_ = true;
    opening_t_ = 0;
    opening_poll_ = 0;
    show_open_card(a->name, a->id, installed_id(a->id));
    notice_ = trf("Opening {name}\xE2\x80\xA6", {{"name", a->name}});
    notice_bad_ = false;
    play(int(Sfx::Select));
}

void Store::start_store_update()
{
    if (store_updating_ || store_dl_asked_ || engine().job().phase == Phase::Working)
    {
        if (!store_updating_)
        {
            store_note_ = tr("Wait for the current install or setup to finish first.");
            store_note_bad_ = true;
        }
        play(int(Sfx::Error));
        return;
    }
    if (!engine().download_store_update())
    {
        play(int(Sfx::Error));
        return;
    }
    store_dl_asked_ = true; /* (2.6) shown at once, before the download starts */
    store_note_.clear();
    store_note_bad_ = false;
    play(int(Sfx::Select));
}

void Store::press_setup(const App &a)
{
    if (engine().job().phase == Phase::Working)
    {
        play(int(Sfx::Error));
        return;
    }
    /* The first slot with a disc image picked and not yet in place. */
    for (const Slot &s : a.slots)
    {
        auto it = chosen_.find(a.id + "/" + s.key);
        if (it == chosen_.end() || !slot_kind_known(s.kind))
            continue;
        if (it->second == kDownloadChoice ? engine().fetch_update(a.id, s.key) : engine().setup(a.id, s.key, it->second))
        {
            notice_.clear();
            play(int(Sfx::Install));
        }
        return;
    }
    play(int(Sfx::Error));
}

/* ---- The file browser ------------------------------------------------------------- */

void Store::open_smp_picker()
{
    picker_mode_ = 1;
    picker_ = true;
    picker_t_ = 0;
    picker_col_ = 1;
    places_ = places();
    look_kind_.clear();
    build_look(); /* (2.6) pinned and recent folders too */
    look_scroll_ = 0;
    /* Where the file is now, else the console's storage. */
    picker_place_ = 0;
    for (int i = 0; i < int(places_.size()); ++i)
        if (places_[std::size_t(i)].path == "/data") picker_place_ = i;
    std::string start = places_.empty() ? std::string("/data") : places_[std::size_t(picker_place_)].path;
    const std::string last = smp_path();
    for (int i = 0; i < int(places_.size()); ++i)
        if (!last.empty() && last.rfind(places_[std::size_t(i)].path + "/", 0) == 0)
        {
            picker_place_ = i;
            start = last.substr(0, last.find_last_of('/'));
        }
    picker_root_ = places_.empty() ? "/data" : places_[std::size_t(picker_place_)].path;
    picker_go(start);
    play(int(Sfx::Open));
}

void Store::open_picker(const App &a, int slot)
{
    picker_mode_ = 0;
    picker_ = true;
    picker_t_ = 0;
    picker_slot_ = slot;
    picker_col_ = 1;
    places_ = places();
    look_kind_.clear();
    build_look(); /* (2.6) pinned and recent folders too */
    look_scroll_ = 0;
    /* Where the last image came from, or the first place. */
    picker_place_ = 0;
    std::string start = places_.empty() ? std::string("/data") : places_[0].path;
    const std::string last = slot < int(a.slots.size()) ? slot_source(a, a.slots[std::size_t(slot)]) : "";
    for (int i = 0; i < int(places_.size()); ++i)
        if (!last.empty() && last.rfind(places_[std::size_t(i)].path + "/", 0) == 0)
        {
            picker_place_ = i;
            start = last.substr(0, last.find_last_of('/'));
        }
    picker_root_ = places_.empty() ? "/data" : places_[std::size_t(picker_place_)].path;
    picker_go(start);
    play(int(Sfx::Open));
}

/* (2.6) The slot being chosen for, when it's a whole folder. */
const Slot *Store::picker_folder_slot() const
{
    if (picker_mode_ != 0) return nullptr;
    const App *a = find(page_id_);
    if (!a || picker_slot_ < 0 || picker_slot_ >= int(a->slots.size())) return nullptr;
    const Slot &sl = a->slots[std::size_t(picker_slot_)];
    return sl.kind == "folder" ? &sl : nullptr;
}

/* Own the path because list_dir clears entries_, which may contain the selected path. */
void Store::picker_go(std::string path)
{
    picker_path_ = path;
    picker_sel_ = 0;
    picker_top_ = 0;
    if (const Slot *fs = picker_folder_slot())
    {
        /* (2.6) A whole folder: only folders to open, and first, this one to use. */
        std::vector<FsEntry> all;
        picker_err_ = !list_dir(path, all, "*");
        std::string pick = fs->pick;
        for (char &c : pick) c = char(std::tolower(static_cast<unsigned char>(c)));
        picker_marker_ = pick.empty();
        entries_.clear();
        for (const FsEntry &e : all)
        {
            if (e.is_dir) entries_.push_back(e);
            else if (!pick.empty())
            {
                std::string low = e.name;
                for (char &c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
                picker_marker_ = picker_marker_ || asset_matches(pick, low);
            }
        }
        FsEntry use;
        use.name = tr("Use this folder");
        use.path = kUseFolder;
        if (!picker_err_) entries_.insert(entries_.begin(), use);
        return;
    }
    const char *ext = ".iso";
    if (picker_mode_ == 2)
        ext = "*"; /* (2.6) Files: everything */
    else if (picker_mode_ == 1)
        ext = ".elf";
    else if (const App *a = find(page_id_))
        if (picker_slot_ >= 0 && picker_slot_ < int(a->slots.size()))
        {
            const Slot &sl = a->slots[std::size_t(picker_slot_)];
            if (sl.kind == "stfs" || sl.kind == "arcade") ext = "stfs";
            else if (sl.kind == "image") ext = "image";
            else if (sl.kind == "file")
            {
                /* The slot's extensions, or every file. */
                picker_ext_ = sl.ext.empty() ? std::string("*") : sl.ext;
                for (char &c : picker_ext_) if (c == ',') c = ' ';
                ext = picker_ext_.c_str();
            }
        }
    picker_err_ = !list_dir(path, entries_, ext);
    /* (2.6) Files: below a place, the first row goes back up a folder. */
    if (picker_mode_ == 2 && path != picker_root_ && path.size() > picker_root_.size())
    {
        FsEntry up;
        const std::string parent = path.substr(0, path.find_last_of('/'));
        std::string pname = parent == picker_root_ && std::size_t(picker_place_) < places_.size() ? places_[std::size_t(picker_place_)].label
                                                                                                  : parent.substr(parent.find_last_of('/') + 1);
        up.name = trf("Back to {name}", {{"name", pname}});
        up.path = kUpFolder;
        entries_.insert(entries_.begin(), up);
    }
    /* (2.3.0) A game's file: from a phone on the same Wi-Fi, as the first row of every folder. */
    if (picker_mode_ == 0)
    {
        FsEntry phone;
        phone.name = tr("Upload From Your Phone");
        phone.path = kPhoneChoice;
        entries_.insert(entries_.begin(), phone);
    }
}

bool Store::picker_up()
{
    if (picker_path_ == picker_root_ || picker_path_.size() <= picker_root_.size()) return false;
    const std::string up = picker_path_.substr(0, picker_path_.find_last_of('/'));
    const std::string from = picker_path_;
    picker_go(up.empty() ? "/" : up);
    for (int i = 0; i < int(entries_.size()); ++i)
        if (entries_[std::size_t(i)].path == from) picker_sel_ = i;
    return true;
}

bool Store::update_picker(float dt)
{
    picker_t_ = std::min(1.f, picker_t_ + dt * 4.f);
    if (files_menu_) return update_files_menu(dt); /* (2.6) Files' Options */
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    if (l && picker_col_ == 1) { picker_col_ = 0; play(int(Sfx::Move)); }
    if (r && picker_col_ == 0) { picker_col_ = 1; play(int(Sfx::Move)); }
    if (picker_col_ == 0)
    {
        const int n = int(places_.size());
        const int p = std::clamp(picker_place_ + (d ? 1 : 0) - (u ? 1 : 0), 0, std::max(0, n - 1));
        if (p != picker_place_ && n > 0)
        {
            picker_place_ = p;
            picker_root_ = places_[std::size_t(p)].path;
            picker_go(picker_root_);
            play(int(Sfx::Move));
        }
        if (pressed(pad::BtnCross)) { picker_col_ = 1; play(int(Sfx::Select)); }
        /* (2.6) Square: a pinned folder unpinned, a recent one pinned. */
        if (pressed(pad::BtnSquare) && n > 0 && std::size_t(picker_place_) < look_kind_.size())
        {
            if (look_kind_[std::size_t(picker_place_)] == 0) play(int(Sfx::Error));
            else toggle_dir_pin(places_[std::size_t(picker_place_)].path);
        }
        if (picker_mode_ == 2 && pressed(pad::BtnTriangle)) open_files_menu();
    }
    else
    {
        const int n = int(entries_.size());
        const int s = std::clamp(picker_sel_ + (d ? 1 : 0) - (u ? 1 : 0), 0, std::max(0, n - 1));
        if (s != picker_sel_) { picker_sel_ = s; play(int(Sfx::Move)); }
        /* (2.6) Square pins the folder focused (or, on a file, the one open) to Look in. Files:
         * Triangle is Options, and Cross on a file too. */
        if (pressed(pad::BtnSquare))
        {
            const FsEntry *e = n > 0 ? &entries_[std::size_t(picker_sel_)] : nullptr;
            const bool special = e && (e->path == kPhoneChoice || e->path == kUseFolder || e->path == kUpFolder);
            if (e && e->is_dir && !special) toggle_dir_pin(e->path);
            else if (picker_path_ != picker_root_ || (std::size_t(picker_place_) < look_kind_.size() && look_kind_[std::size_t(picker_place_)] != 0))
                toggle_dir_pin(picker_path_);
            else play(int(Sfx::Error));
        }
        if (pressed(pad::BtnCross) && n > 0 && entries_[std::size_t(picker_sel_)].path == kUpFolder)
        {
            picker_up(); /* (2.6) */
            play(int(Sfx::Back));
        }
        else if (picker_mode_ == 2 && (pressed(pad::BtnTriangle) || (pressed(pad::BtnCross) && n > 0 && !entries_[std::size_t(picker_sel_)].is_dir)))
            open_files_menu();
        else if (pressed(pad::BtnCross) && n > 0)
        {
            const FsEntry &e = entries_[std::size_t(picker_sel_)];
            if (e.path == kPhoneChoice)
            {
                picker_ = false; /* (2.3.0) the receiver's sheet instead */
                open_upload(0, page_id_, picker_slot_);
            }
            else if (e.path == kUseFolder)
            {
                /* (2.6) The folder open now, once it has the slot's marker file. */
                const App *a = find(page_id_);
                if (!picker_marker_ || !a)
                    play(int(Sfx::Error));
                else
                {
                    const Slot &sl = a->slots[std::size_t(picker_slot_)];
                    chosen_[a->id + "/" + sl.key] = picker_path_;
                    remember_dir(picker_path_.substr(0, picker_path_.find_last_of('/'))); /* (2.6) Look in's Recent */
                    picker_ = false;
                    notice_.clear();
                    easy_next(*a);
                    play(int(Sfx::Select));
                }
            }
            else if (e.is_dir)
            {
                picker_go(e.path);
                play(int(Sfx::Select));
            }
            else if (picker_mode_ == 1)
            {
                set_smp_path(e.path);
                picker_ = false;
                settings_note_ = tr("ShadowMountPlus set. When it isn't running, the store starts it as it closes to open a game or refresh your home screen.");
                settings_note_bad_ = false;
                play(int(Sfx::Select));
            }
            else if (const App *a = find(page_id_))
            {
                const Slot &sl = a->slots[std::size_t(picker_slot_)];
                chosen_[a->id + "/" + sl.key] = e.path;
                remember_dir(picker_path_); /* (2.6) Look in's Recent */
                picker_ = false;
                notice_.clear();
                easy_next(*a); /* on to the next file, else Set Up */
                play(int(Sfx::Select));
            }
        }
    }
    if (pressed(pad::BtnCircle))
    {
        if (picker_col_ == 1 && picker_up()) {}
        else if (picker_mode_ == 2 && picker_col_ == 1)
        {
            picker_col_ = 0; /* (2.6) Files: at a place's top, Circle goes to Look in first */
        }
        else
        {
            if (picker_mode_ == 2) remember_dir(picker_path_); /* (2.6) Files: the folder left open is Recent */
            picker_ = false;
        }
        play(int(Sfx::Back));
    }
    /* Keep the chosen row in view. */
    const int rows = picker_rows();
    if (picker_sel_ < picker_top_) picker_top_ = picker_sel_;
    if (picker_sel_ >= picker_top_ + rows) picker_top_ = picker_sel_ - rows + 1;
    return true;
}

/* ---- Drawing helpers ---------------------------------------------------------------- */

std::vector<std::string> Store::wrap(Gfx &gfx, Font f, float size, float width, const std::string &text,
                                     int max_lines) const
{
    std::vector<std::string> lines;
    std::string line;
    std::size_t i = 0;
    /* (2.2.3) A word wider than the box (an address, a file name): broken after / . - _ ? & = where
     * it can be, else anywhere (never inside a character), so nothing runs past the edge. */
    auto run_on = [](const std::string &w, std::size_t at) { /* a Japanese or Chinese letter or mark */
        const auto b = static_cast<unsigned char>(w[at]);
        return (b >= 0xE3 && b <= 0xE9) || b == 0xEF;
    };
    /* `first` is the room for its first piece, on a line that has something already: that piece is
     * empty when it can't end next to a Japanese or Chinese letter there. */
    auto split_long = [&](const std::string &w, float first) {
        std::vector<std::string> parts;
        std::size_t from = 0;
        while (from < w.size())
        {
            const float room = parts.empty() ? first : width;
            std::size_t best = std::string::npos, last_fit = from, wide = std::string::npos;
            for (std::size_t k = from + 1; k <= w.size(); ++k)
            {
                if (k < w.size() && (static_cast<unsigned char>(w[k]) & 0xC0) == 0x80) continue; /* inside a character */
                /* (2.7.3) Never just before a Thai vowel or tone mark: it sits on the letter before it. */
                if (k + 2 < w.size() && static_cast<unsigned char>(w[k]) == 0xE0 && static_cast<unsigned char>(w[k + 1]) == 0xB8 &&
                    (static_cast<unsigned char>(w[k + 2]) == 0xB1 || (static_cast<unsigned char>(w[k + 2]) >= 0xB4 && static_cast<unsigned char>(w[k + 2]) <= 0xBA)))
                    continue;
                if (k + 2 < w.size() && static_cast<unsigned char>(w[k]) == 0xE0 && static_cast<unsigned char>(w[k + 1]) == 0xB9 &&
                    static_cast<unsigned char>(w[k + 2]) >= 0x87 && static_cast<unsigned char>(w[k + 2]) <= 0x8E)
                    continue;
                if (gfx.measure(f, size, w.substr(from, k - from)) > room) break;
                last_fit = k;
                const char c = w[k - 1];
                if (c == '/' || c == '.' || c == '-' || c == '_' || c == '?' || c == '&' || c == '=') best = k;
                /* (2.7.3) After a zero-width space: between two Thai words. */
                if (k >= 3 && static_cast<unsigned char>(w[k - 3]) == 0xE2 && static_cast<unsigned char>(w[k - 2]) == 0x80 &&
                    static_cast<unsigned char>(w[k - 1]) == 0x8B)
                    best = k;
                /* (4.0) Next to a Japanese or Chinese letter, so a name like ShadowMountPlus in the
                 * middle of the text stays in one piece. */
                std::size_t prev = k - 1;
                while (prev > from && (static_cast<unsigned char>(w[prev]) & 0xC0) == 0x80) --prev;
                if (k < w.size() && (run_on(w, k) || run_on(w, prev))) wide = k;
            }
            if (room < width && wide == std::string::npos)
            {
                parts.emplace_back();
                continue;
            }
            if (wide != std::string::npos) best = wide;
            std::size_t cut = (best != std::string::npos && best > from && last_fit < w.size()) ? best : last_fit;
            /* (2.6) Japanese and Chinese run on without spaces and break anywhere, but not just
             * before a closing mark (。、」 and the like), which goes with the letter before it. */
            auto closes = [&](std::size_t at) {
                static const char *const marks[] = {"\xE3\x80\x82", "\xE3\x80\x81", "\xEF\xBC\x8C", "\xEF\xBC\x81",
                                                    "\xEF\xBC\x9F", "\xEF\xBC\x89", "\xE3\x80\x8D", "\xE3\x80\x8F",
                                                    "\xEF\xBC\x9A", "\xEF\xBC\x9B", "\xE3\x83\xBC", "\xE2\x80\x9D"};
                for (const char *m : marks)
                    if (w.compare(at, 3, m) == 0) return true;
                return false;
            };
            if (cut < w.size() && cut > from && closes(cut))
            {
                std::size_t back = cut - 1;
                while (back > from && (static_cast<unsigned char>(w[back]) & 0xC0) == 0x80) --back;
                if (back > from) cut = back;
            }
            /* Nor just after an opening one (「（“), which goes with the letter after it. */
            if (cut < w.size() && cut >= from + 6 &&
                (w.compare(cut - 3, 3, "\xE3\x80\x8C") == 0 || w.compare(cut - 3, 3, "\xE3\x80\x8E") == 0 || w.compare(cut - 3, 3, "\xEF\xBC\x88") == 0 || w.compare(cut - 3, 3, "\xE2\x80\x9C") == 0))
                cut -= 3;
            if (cut <= from) /* not even one character fits: one anyway */
            {
                cut = from + 1;
                while (cut < w.size() && (static_cast<unsigned char>(w[cut]) & 0xC0) == 0x80) ++cut;
            }
            parts.push_back(w.substr(from, cut - from));
            from = cut;
        }
        return parts;
    };
    while (i < text.size())
    {
        std::size_t end = text.find_first_of(" \n", i);
        if (end == std::string::npos)
            end = text.size();
        const std::string word = text.substr(i, end - i);
        const std::string trial = line.empty() ? word : line + " " + word;
        const bool over = gfx.measure(f, size, trial) > width;
        /* Japanese and Chinese after a space: it starts on this line, not the next. */
        bool join = false;
        float left = width;
        if (over && !line.empty())
        {
            for (std::size_t k = 0; k < word.size(); ++k) join = join || run_on(word, k);
            left = width - gfx.measure(f, size, line + " ");
            join = join && left > size * 2;
        }
        if (join || gfx.measure(f, size, word) > width)
        {
            if (!line.empty() && !join) lines.push_back(line);
            auto parts = split_long(word, join ? left : width);
            if (join) parts[0] = parts[0].empty() ? line : line + " " + parts[0];
            for (std::size_t k = 0; k + 1 < parts.size(); ++k) lines.push_back(parts[k]);
            line = parts.empty() ? std::string() : parts.back();
        }
        else if (!line.empty() && over)
        {
            lines.push_back(line);
            line = word;
        }
        else
            line = trial;
        if (end < text.size() && text[end] == '\n')
        {
            lines.push_back(line);
            line.clear();
        }
        i = end + 1;
    }
    if (!line.empty())
        lines.push_back(line);
    if (int(lines.size()) > max_lines)
    {
        lines.resize(std::size_t(max_lines));
        std::string &last = lines.back();
        while (!last.empty() && gfx.measure(f, size, last + "\xE2\x80\xA6") > width)
        {
            while (!last.empty() && (static_cast<unsigned char>(last.back()) & 0xC0) == 0x80) last.pop_back(); /* a whole letter */
            if (!last.empty()) last.pop_back();
        }
        while (!last.empty() && last.back() == ' ')
            last.pop_back();
        last += "\xE2\x80\xA6";
    }
    return lines;
}

/* Lines laid as CSS lays them: each centred in its line box of line_h. Returns the height. */
float Store::draw_lines(Gfx &gfx, Font f, float size, float x, float y, float line_h, Color c,
                        const std::vector<std::string> &lines)
{
    for (std::size_t i = 0; i < lines.size(); ++i)
        gfx.text_mid(f, size, x, y + line_h * (float(i) + 0.5f), c, Align::Left, lines[i]);
    return line_h * float(lines.size());
}

std::string Store::fit(Gfx &gfx, Font f, float size, float width, const std::string &s) const
{
    if (gfx.measure(f, size, s) <= width)
        return s;
    /* (2.2.3) Shortened a whole letter at a time (never half of one), no space before the ellipsis. */
    std::string t = s;
    auto drop_one = [&] { /* the last letter: its continuation bytes, then its first */
        while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80)
            t.pop_back();
        if (!t.empty())
            t.pop_back();
    };
    while (!t.empty() && gfx.measure(f, size, t + "\xE2\x80\xA6") > width)
        drop_one();
    while (!t.empty() && (t.back() == ' ' || t.back() == '-' || t.back() == ':' || t.back() == ','))
        t.pop_back();
    return t + "\xE2\x80\xA6";
}

/* (2.2.3) A switch: a 52x30 track, the knob at the right and cyan when on. */
void Store::draw_switch(Gfx &gfx, float x, float cy, bool on, bool focus)
{
    const float w = 52, h = 30;
    gfx.panel(x, cy - h / 2, w, h, on ? C(kCyan, 0.9f) : C(kFrost, focus ? 0.22f : 0.16f), 1.f, h / 2, on ? C(kCyan) : C(kFrost, 0.25f), 1.f);
    const float kx = on ? x + w - 3 - 24 : x + 3;
    gfx.panel(kx, cy - 12, 24, 24, on ? C(kMidnight) : C(kFrost, 0.9f), 1.f, 12);
}

/* (2.2.3) While an icon loads: its place, with a soft light sweeping across (still, with Reduce
 * motion). The sweep is the same across the screen, so a row of them moves as one. */
void Store::draw_shimmer(Gfx &gfx, float x, float y, float w, float h, float r)
{
    gfx.panel(x, y, w, h, C(0x16233A, 0.92f), 1.f, r, kRim, 1.25f);
    if (prefs_.reduced_motion || !hfade_) return;
    const float period = 1.6f, span = gfx.design_w() + 600;
    const float p = time_ / period - float(int(time_ / period)); /* (no floor: the known imports) */
    const float bx = -600 + span * p; /* the light's left edge, across the whole screen */
    const float bw = 260;
    if (bx + bw < x || bx > x + w) return;
    gfx.push_clip(x + r * 0.3f, y, w - r * 0.6f, h);
    const float uv[4] = {1, 0, 0, 1}; /* hfade_ backwards: clear, then brightest at the light's front */
    gfx.image_part(hfade_, bx, y + 6, bw * 0.6f, h - 12, uv, C(kFrost, 0.07f));
    gfx.image(hfade_, bx + bw * 0.6f, y + 6, bw * 0.4f, h - 12, C(kFrost, 0.07f));
    gfx.pop_clip();
}

void Store::draw_brand(Gfx &gfx)
{
    /* (2.7) The logo and the name, wherever they are: building themselves in the middle of the boot
     * (each piece fading in out of a blur, a soft glow under them), then flying up into the bar,
     * the name shrinking beside the mark. (2.7.1) Bigger and closer together in the boot, bigger in
     * the bar, and the flight motion-blurred. The boot's clock starts kBootLead in, once the first
     * frames (and the sound) are going. */
    const float t = boot_t_ - kBootLead;
    auto ease_fly = [](float f) { return f < 0.5f ? 4 * f * f * f : 1 - std::pow(-2 * f + 2, 3.f) / 2; };
    const float fly = booted_ ? clamp01(fly_t_ / 0.9f) : 0.f;
    const float fe = ease_fly(fly);
    const float booting = booted_ ? 1.f : 0.f;
    const float midx = gfx.design_w() / 2, midy = gfx.design_h() / 2;
    /* The mark's box: 330 across in the middle of the boot, 44 at (96, 50) in the bar; the name 64
     * under it, 28 beside it in the bar. */
    auto place = [&](float e, float &bx, float &by, float &bs, float &left, float &wcy, float &size) {
        bx = midx - 165 + (kX - midx + 165) * e;
        by = midy - 239 + (50 - midy + 239) * e;
        bs = 330 + (44 - 330) * e;
        size = 64 + (26 * kHeadK - 64) * e;
        const float left0 = midx - (gfx.measure(Font::ExtraBold, 64, "Recomp", -0.768f) + gfx.measure(Font::ExtraBold, 64, "Store", -0.768f)) / 2;
        left = left0 + (154 - left0) * e;
        wcy = midy + 100 + (72 - midy - 100) * e;
    };
    float bx, by, bs, left, wcy, size;
    place(fe, bx, by, bs, left, wcy, size);
    /* The glow under it: in once the mark is whole, gone by the time it's in the bar. */
    const float glow = booted_ ? 0.32f * (1 - fe) : 0.32f * ease_out((t - 1.1f) / 0.9f);
    if (mark_glow_ && glow > 0.003f)
    {
        const float gs = bs * 1.6f;
        gfx.image(mark_glow_, bx + bs / 2 - gs / 2, by + bs / 2 - gs / 2, gs, gs, {1, 1, 1, glow});
    }
    /* Motion blur on the flight: where it was a moment ago, faint, behind it. */
    if (booted_ && fly > 0 && fly < 1 && !prefs_.reduced_motion)
        for (int j = 3; j >= 1; --j)
        {
            float gx_, gy_, gs_, gl_, gc_, gz_;
            place(ease_fly(clamp01((fly_t_ - 0.004f * float(j)) / 0.9f)), gx_, gy_, gs_, gl_, gc_, gz_);
            if (std::fabs(gx_ - bx) + std::fabs(gy_ - by) < 2) continue;
            for (int i = 0; i < 3; ++i)
                if (mark_[i]) gfx.image(mark_[i], gx_, gy_, gs_, gs_, {1, 1, 1, 0.22f / float(j)});
            draw_wordmark(gfx, gl_, gc_, gz_, 0.18f / float(j), false);
        }
    const float starts[3] = {0.6f, 0.85f, 1.1f};
    for (int i = 0; i < 3; ++i)
    {
        if (!mark_[i]) continue;
        const float p = booting > 0 ? 1.f : ease_out((t - starts[i]) / 0.8f);
        if (p <= 0) continue;
        /* Out of a blur: a few copies round a shrinking circle, averaged, then one. */
        const float r = 6.f * (1 - p) * (bs / 330.f);
        if (r < 0.3f)
            gfx.image(mark_[i], bx, by, bs, bs, {1, 1, 1, p});
        else
            for (int k = 0; k < 7; ++k)
            {
                const float ang = float(k) * 1.0472f;
                gfx.image(mark_[i], bx + (k ? std::cos(ang) * r : 0), by + (k ? std::sin(ang) * r : 0), bs, bs, {1, 1, 1, p / float(k + 1)});
            }
    }
    const float word = booting > 0 ? 1.f : ease_out((t - 1.5f) / 0.8f);
    if (word > 0)
    {
        if (word < 1)
        {
            /* fading in out of a blur, as the pieces do */
            const float r = 6.f * (1 - word);
            for (int k = 0; k < 5; ++k)
            {
                const float ang = float(k) * 1.2566f;
                draw_wordmark(gfx, left + (k ? std::cos(ang) * r : 0), wcy + (k ? std::sin(ang) * r : 0), size, word / float(k + 1), false);
            }
        }
        else
            draw_wordmark(gfx, left, wcy, size, 1.f, false);
    }
    /* "Loading the Store" under it, its dots bobbing; gone as the logo flies. */
    const float load = booted_ ? (1.f - clamp01(fly_t_ / 0.4f)) : ease_out((t - 2.0f) / 0.5f);
    if (load > 0.003f)
    {
        const bool offline = booted_ ? false : !freed_ || (catalog_.apps.empty() && !engine().loading() && t > 3.5f);
        std::string msg = !freed_ ? std::string(tr("RecompStore needs etaHEN to install games"))
                          : offline ? std::string(tr("Couldn't reach recompstore.com. Check your connection."))
                                    : caps(tr("Loading the Store"));
        const float mw = gfx.measure(Font::SemiBold, 20, msg, offline ? 0.f : 3.f);
        const bool dots = !offline;
        const float total = mw + (dots ? 8 + 6 * 3 + 8 * 2 : 0);
        const float tx = midx - total / 2, ty = midy + 196;
        gfx.text_mid(Font::SemiBold, 20, tx, ty, C(0xA9C1D4, load), Align::Left, msg, offline ? 0.f : 3.f);
        if (dots)
            for (int i = 0; i < 3; ++i)
            {
                const float ph = std::fmod(t + 12.f - 0.15f * float(i), 1.2f) / 1.2f;
                const float s = 0.5f - 0.5f * std::cos(ph * 6.2831853f);
                gfx.panel(tx + mw + 8 + float(i) * 14, ty - 3 - 5 * s, 6, 6, C(kCyan, load * (0.25f + 0.75f * s)), 1.f, 3);
            }
    }
}

float Store::draw_logo(Gfx &gfx, const App &a, const LogoPlace &place, float x, float y, float box_w, float box_h,
                       float alpha)
{
    if (a.logo_url.empty())
        return -1;
    Texture *t = pic(a, PicLogo);
    if (!t || t->width <= 0 || t->height <= 0)
        return -1;
    const float s = float(std::clamp(place.scale, 20, 300)) / 100.f;
    const float bw = box_w * s, bh = box_h * s;
    const float aspect = float(t->width) / float(t->height);
    float w = bw, h = bw / aspect;
    if (h > bh)
    {
        h = bh;
        w = h * aspect;
    }
    if (alpha > 0.001f)
        gfx.image(t, x + float(place.x), y + float(place.y), w, h, C(0xFFFFFF, alpha));
    return h;
}

void Store::notes_lines_for(Gfx &gfx, const std::vector<Release> &rel, float width, std::vector<NoteLine> &out) const
{
    std::vector<NoteLine> &notes_lines_ = out; /* (2.6) the same steps, into any list */
    notes_lines_.clear();
    auto add_wrapped = [&](int kind, Font f, float size, float w, const std::string &text) {
        bool first = true;
        for (const std::string &l : wrap(gfx, f, size, w, text, 40))
        {
            notes_lines_.push_back({kind == 4 && !first ? 6 : kind, l});
            first = false;
        }
    };
    for (std::size_t r = 0; r < rel.size(); ++r)
    {
        const Release &x = rel[r];
        if (r > 0) notes_lines_.push_back({5, ""});
        std::string title = md_inline(x.name.empty() ? x.tag : x.name);
        if (title.empty()) title = x.tag;
        add_wrapped(0, Font::ExtraBold, 26, width, title);
        std::string meta = long_date(x.date);
        if (x.prerelease) meta += meta.empty() ? std::string(tr("Pre-release")) : std::string(" \xC2\xB7 ") + tr("Pre-release");
        if (!x.tag.empty() && x.tag != title) meta += (meta.empty() ? "" : " \xC2\xB7 ") + x.tag;
        if (!meta.empty()) notes_lines_.push_back({1, meta});
        /* The body, a line at a time, its HTML made plain first (2.2.3: a tag over several lines,
         * a picture, an entity). */
        const std::string body = notes_text(written(x.body, true)); /* (2.6) in the store's language */
        bool gap = true, any = false;
        std::size_t at = 0;
        while (at <= body.size())
        {
            std::size_t end = body.find('\n', at);
            if (end == std::string::npos) end = body.size();
            std::string line = body.substr(at, end - at);
            at = end + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::size_t lead = 0;
            while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\t')) ++lead;
            line = line.substr(lead);
            if (line.empty() || line == "---" || line == "***" || line == "___")
            {
                if (!gap && any) { notes_lines_.push_back({5, ""}); gap = true; }
                continue;
            }
            if (line[0] == '>') line = line.substr(line.size() > 1 && line[1] == ' ' ? 2 : 1);
            if (line[0] == '#')
            {
                std::size_t h = 0;
                while (h < line.size() && line[h] == '#') ++h;
                const std::string t = md_inline(line.substr(h));
                if (!t.empty()) add_wrapped(2, Font::Bold, 20, width, t);
            }
            else if (line.size() > 1 && (line[0] == '-' || line[0] == '*' || line[0] == '+') && line[1] == ' ')
            {
                const std::string t = md_inline(line.substr(2));
                if (!t.empty()) add_wrapped(4, Font::Regular, 20, width - 24, t);
            }
            else
            {
                const std::string t = md_inline(line);
                if (!t.empty()) add_wrapped(3, Font::Regular, 20, width, t);
            }
            gap = false;
            any = true;
            if (end == body.size()) break;
        }
        while (!notes_lines_.empty() && notes_lines_.back().kind == 5) notes_lines_.pop_back();
        if (!any) notes_lines_.push_back({3, tr("No notes for this release.")});
    }
}

void Store::draw_picker(Gfx &gfx)
{
    if (!picker_)
        return;
    const App *a = find(page_id_);
    std::string title, hint_line;
    bool own_hint = false; /* a hint for the player's own copy: what the empty folder says */
    if (picker_mode_ == 2)
    {
        title = tr("Files"); /* (2.6) */
        hint_line = tr("Your files on the console and your drives");
    }
    else if (picker_mode_ == 1)
    {
        title = trf("Choose: {name}", {{"name", "ShadowMountPlus"}});
        hint_line = tr("Your shadowmountplus.elf, wherever you keep your payloads");
    }
    else
    {
        if (!a || picker_slot_ < 0 || picker_slot_ >= int(a->slots.size()))
            return;
        const Slot &slot = a->slots[std::size_t(picker_slot_)];
        title = trf("Choose: {name}", {{"name", slot.label}});
        if (slot.kind == "stfs")
            hint_line = slot.multiple ? tr("Any one of your DLC files from the console: every pack in that folder is set up")
                                      : tr("Your Title Update from the console: the file whose name starts with TU_");
        else if (slot.kind == "arcade")
            hint_line = tr("The game's own file from the console, in its 000D0000 folder");
        else if (slot.kind == "image")
        {
            hint_line = slot.disc_id.empty() ? trf("Your own {name} disc image (.iso, .gcm or .ciso)", {{"name", a->name}})
                                             : trf("Your own {name} disc image, {disc} (.iso, .gcm or .ciso)", {{"name", a->name}, {"disc", slot.disc_id}});
            own_hint = true;
        }
        else if (slot.kind == "folder")
        {
            hint_line = slot.pick.empty() ? trf("Your own {thing}: open it, then choose Use this folder. Everything in it is copied.", {{"thing", slot.label}})
                                          : trf("The folder with {file} in it: open it, then choose Use this folder. Everything in it is copied.", {{"file", slot.pick}});
            own_hint = slot.pick.empty();
        }
        else if (slot.kind == "file")
        {
            hint_line = slot.n64 ? trf("Your own {name} ROM (.z64, .n64 or .v64): the store checks it and turns it into a .z64", {{"name", a->name}})
                        : !slot.pick.empty() ? (slot.also.empty() ? trf("Your {file}", {{"file", slot.pick}})
                                                                  : trf("Your {file}: the files that go with it, from the same folder, are copied too", {{"file", slot.pick}}))
                        : slot.ext.empty() ? trf("Your own {thing}", {{"thing", slot.label}})
                                           : trf("Your own {thing} ({ext})", {{"thing", slot.label}, {"ext", slot.ext}});
            own_hint = slot.n64 || slot.pick.empty();
        }
        else
        {
            hint_line = slot.title_id.empty() ? std::string(tr("Your own Xbox 360 disc image (.iso)")) : trf("Your own {name} disc image (.iso)", {{"name", a->name}});
            own_hint = true;
        }
    }
    const float k = ease_out(picker_t_);
    const PickBox box = picker_box(); /* (2.6) Files: the whole screen */
    const float bw = box.w, bh = box.h, bx = box.x, by = box.y, lw = box.lw;
    pop_box(gfx, k, bx, by, bw, bh, 1.f);

    /* Left: where to look. (2.6) The places, then the pinned and recent folders (shorter rows, each
     * group under its heading), scrolled to keep the one focused in view. */
    gfx.panel(bx + lw, by + 1, 1.25f, bh - 2, C(kFrost, 0.12f), 1.f, 0);
    head(gfx, 26, bx + 34, by + 54, C(kFrost), tr("Look In"));
    {
        const float top = by + 92, bottom = by + bh - 18, head_h = 48;
        std::vector<float> ys(places_.size()), hs(places_.size());
        std::vector<int> heads(places_.size(), -1);
        float yy = 0;
        int last_kind = 0;
        for (std::size_t i = 0; i < places_.size(); ++i)
        {
            const int kind = i < look_kind_.size() ? look_kind_[i] : 0;
            if (kind != 0 && kind != last_kind) { heads[i] = kind; yy += head_h; }
            last_kind = kind;
            ys[i] = yy;
            hs[i] = kind == 0 ? 84.f : 70.f;
            yy += hs[i] + 6;
        }
        const float view = bottom - top;
        if (picker_place_ >= 0 && std::size_t(picker_place_) < places_.size())
        {
            const float fy = ys[std::size_t(picker_place_)], fh = hs[std::size_t(picker_place_)];
            const float hh = heads[std::size_t(picker_place_)] > 0 ? head_h : 0.f;
            if (fy - hh < look_scroll_) look_scroll_ = fy - hh;
            if (fy + fh > look_scroll_ + view) look_scroll_ = fy + fh - view;
        }
        look_scroll_ = std::clamp(look_scroll_, 0.f, std::max(0.f, yy - view));
        gfx.push_clip(bx + 2, top - 8, lw - 4, view + 16);
        for (int i = 0; i < int(places_.size()); ++i)
        {
            const Place &p = places_[std::size_t(i)];
            const float ly = top + ys[std::size_t(i)] - look_scroll_, lh = hs[std::size_t(i)];
            if (heads[std::size_t(i)] > 0)
                body(gfx, 600, 17, bx + 34, ly - 20, C(kDim), heads[std::size_t(i)] == 1 ? tr("Pinned") : tr("Recent"));
            if (ly > bottom || ly + lh < top) continue;
            const bool on = i == picker_place_, f = on && picker_col_ == 0;
            if (on && !f) gfx.panel(bx + 20, ly, lw - 40, lh, C(kFrost, 0.1f), 1.f, 16);
            if (f) pop_row(gfx, bx + 20, ly, lw - 40, lh, true);
            const bool small = lh < 80;
            const float tw = lw - 40 - 40;
            body(gfx, 600, small ? 18.f : 20.f, bx + 40, ly + (small ? 25 : 30), C(on ? kFrost : kSoft), fit(gfx, body_font(600), (small ? 18 : 20) * kBodyK, tw, p.label));
            body(gfx, 400, 15, bx + 40, ly + (small ? 49 : 59), C(on ? kMuted : kDim), fit(gfx, body_font(400), 15 * kBodyK, tw, p.path));
        }
        gfx.pop_clip();
    }

    /* Right: the folder. */
    const float rx = bx + lw + 40, rw = bw - lw - 80;
    float ry = by + 34;
    head(gfx, 34, rx, ry + 20, C(kFrost), fit(gfx, Font::ExtraBold, 34 * kHeadK, rw, title));
    body(gfx, 400, 18, rx, ry + 60, C(kMuted), fit(gfx, body_font(400), 18 * kBodyK, rw, hint_line));
    ry += 90;
    if (picker_mode_ == 2 && std::size_t(picker_place_) < places_.size() && picker_path_.rfind(picker_root_, 0) == 0)
    {
        /* (2.6) Files: where it is, as a trail from the place ("USB drive 1 / ROMs / N64"). */
        std::string trail = places_[std::size_t(picker_place_)].label;
        std::string rest = picker_path_.substr(picker_root_.size());
        for (std::size_t at = 0; at < rest.size();)
        {
            if (rest[at] == '/') { ++at; continue; }
            std::size_t e = rest.find('/', at);
            if (e == std::string::npos) e = rest.size();
            trail += "  /  " + rest.substr(at, e - at); /* (the fonts have no \xE2\x80\xBA) */
            at = e + 1;
        }
        body(gfx, 600, 18, rx, ry + 12, C(kSoft), fit(gfx, body_font(600), 18 * kBodyK, rw, trail));
    }
    else
        body(gfx, 400, 17, rx, ry + 12, C(kDim), fit(gfx, body_font(400), 17 * kBodyK, rw, picker_path_));
    ry += 38;

    const int rows = picker_rows();
    const float row_h = picker_mode_ == 2 ? 62.f : 76.f, gap = picker_mode_ == 2 ? 6.f : 8.f;
    for (int i = picker_top_; i < int(entries_.size()) && i < picker_top_ + rows; ++i)
    {
        const FsEntry &e = entries_[std::size_t(i)];
        const float my = ry + row_h / 2, ix = rx + 38, tx = rx + 72, ex = rx + rw - 24;
        pop_row(gfx, rx, ry, rw, row_h, i == picker_sel_ && picker_col_ == 1);
        ry += row_h + gap;
        if (e.path == kUpFolder) /* (2.6) Files: back up a folder */
        {
            ico(gfx, Ico::ChevronLeft, ix, my, 26, C(kSoft));
            body(gfx, 600, 20, tx, my, C(kSoft), fit(gfx, body_font(600), 20 * kBodyK, rw - 200, e.name));
            continue;
        }
        if (e.path == kUseFolder) /* (2.6) This folder: what the copy takes, and whether it's the right one. */
        {
            const Slot *fs = picker_folder_slot();
            const std::string here = picker_path_.substr(picker_path_.find_last_of('/') + 1);
            ico(gfx, picker_marker_ ? Ico::Ready : Ico::Folder, ix, my, 28, picker_marker_ ? C(kGreen) : C(kDim));
            const char *tag = picker_marker_ ? tr("Use This") : tr("Not This One");
            const float tw = rw - 72 - body_w(gfx, 600, 18, tag) - 60;
            body(gfx, 600, 20, tx, my - 14, C(kFrost), fit(gfx, body_font(600), 20 * kBodyK, tw, here.empty() ? std::string(tr("Use this folder")) : trf("Use this folder: {folder}", {{"folder", here}})));
            body(gfx, 400, 16, tx, my + 16, picker_marker_ ? C(kMuted) : C(0xFFB4A8),
                 fit(gfx, body_font(400), 16 * kBodyK, tw,
                     picker_marker_ ? (here.empty() ? std::string(tr("Everything in it is copied")) : trf("Everything in {folder} is copied", {{"folder", here}}))
                                    : trf("No {file} here: open the right folder", {{"file", fs ? fs->pick : std::string(tr("marker"))}})));
            body(gfx, 600, 18, ex, my, picker_marker_ ? C(kCyan) : C(kDim), tag, Align::Right);
            continue;
        }
        const bool phone = e.path == kPhoneChoice; /* (2.3.0) */
        ico(gfx, phone ? Ico::Phone : e.is_dir ? Ico::Folder : picker_mode_ == 0 ? Ico::GameFiles : Ico::Page, ix, my, 28, C(phone || (!e.is_dir && picker_mode_ != 2) ? kCyan : kSoft));
        float right = ex;
        if (e.is_dir)
        {
            ico(gfx, Ico::ChevronRight, right - 10, my, 22, C(kDim));
            right -= 34;
        }
        else if (phone || picker_mode_ != 2) /* (2.6) Files: no choosing */
        {
            const char *tag = phone ? tr("Same Wi-Fi") : tr("Use This");
            body(gfx, 600, 18, right, my, C(phone ? kMuted : kCyan), tag, Align::Right);
            right -= body_w(gfx, 600, 18, tag) + 26;
        }
        if (!e.is_dir && !phone)
        {
            const std::string sz = size_text(e.size);
            body(gfx, 400, 18, right, my, C(kMuted), sz, Align::Right);
            right -= body_w(gfx, 400, 18, sz) + 26;
        }
        if (e.is_dir && dir_pinned(e.path)) /* (2.6) pinned to Look In */
        {
            ico(gfx, Ico::Pin, right - 10, my, 22, tone());
            right -= 34;
        }
        if (picker_mode_ == 2 && !files_clip_.empty() && e.path == files_clip_) /* (2.6) waiting to be pasted */
        {
            const char *tag = files_clip_move_ ? tr("Moving") : tr("Copying");
            body(gfx, 600, 17, right, my, C(kCyan), tag, Align::Right);
            right -= body_w(gfx, 600, 17, tag) + 26;
        }
        body(gfx, 600, 20, tx, my, C(kFrost), fit(gfx, body_font(600), 20 * kBodyK, right - tx, e.name));
    }
    /* Nothing to pick: say so, under whatever rows there are. */
    const char *none = picker_err_ ? tr("This folder can't be opened.")
                       : picker_mode_ == 2 && entries_.empty() ? tr("Nothing in this folder. Options makes a new one or pastes here.")
                       : picker_mode_ != 2 && entries_.size() <= (picker_mode_ == 0 ? 1u : 0u) && !picker_folder_slot()
                           ? (picker_mode_ == 1 ? tr("No .elf files or folders here.") : own_hint ? tr("No disc images or folders here.") : tr("No Xbox 360 packages or folders here."))
                           : nullptr;
    if (none) body(gfx, 400, 20, rx, ry + 30, C(kMuted), fit(gfx, body_font(400), 20 * kBodyK, rw, none));
    /* More above or below. */
    if (picker_top_ + rows < int(entries_.size())) ico(gfx, Ico::ChevronDown, rx + rw / 2, ry + 10, 24, C(kFrost, 0.6f));
    if (picker_mode_ == 2)
        draw_files_parts(gfx, bx, by, bw, bh); /* (2.6) */
    gfx.set_layer();
}

/* "Delete <game>?": what goes, that it can't be undone, Cancel chosen first. */
/* ---- Settings > Redeem a code (1.1.0) ------------------------------------------------ */
namespace
{
/* The keypad's keys, left to right and top to bottom. */
const char *const kKeys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", N_("Delete"), "0", N_("Redeem")};
const int kKeyDelete = 9, kKeyZero = 10, kKeyRedeem = 11;
} // namespace

void Store::open_keypad()
{
    keypad_ = true;
    keypad_t_ = 0;
    key_sel_ = 0;
    key_digits_.clear();
    key_msg_.clear();
    key_bad_ = false;
    key_app_.clear();
    key_done_sel_ = 0;
    std::string m, app;
    key_view_ = engine().redeem_state(m, app) == 1 ? 1 : 0; /* one still being checked */
    play(int(Sfx::Open));
}

void Store::redeem_typed()
{
    if (key_digits_.size() != 8)
    {
        key_msg_ = tr("A code is 8 numbers, like 12-345-678.");
        key_bad_ = true;
        play(int(Sfx::Error));
        return;
    }
    if (!engine().redeem(key_digits_))
    {
        play(int(Sfx::Error));
        return;
    }
    key_view_ = 1;
    key_msg_.clear();
    key_bad_ = false;
    redeem_note_.clear();
    play(int(Sfx::Select));
}

bool Store::update_keypad(float dt)
{
    keypad_t_ = std::min(1.f, keypad_t_ + dt * 5.f);
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    if (key_view_ == 1)
    {
        /* Checking: Circle closes it; the answer then shows under Redeem a code. */
        if (pressed(pad::BtnCircle)) { keypad_ = false; play(int(Sfx::Back)); }
        return true;
    }
    if (key_view_ == 2)
    {
        /* Unlocked: Open it (the game's page, from the Library) or Done. */
        const App *a = find(key_app_);
        const int sel = std::clamp(key_done_sel_ + (r ? 1 : 0) - (l ? 1 : 0), a ? 0 : 1, 1);
        if (sel != key_done_sel_) { key_done_sel_ = sel; play(int(Sfx::Move)); }
        if (pressed(pad::BtnCircle) || (pressed(pad::BtnCross) && key_done_sel_ == 1))
        {
            keypad_ = false;
            play(int(Sfx::Back));
        }
        else if (pressed(pad::BtnCross) && a)
        {
            keypad_ = false;
            go_tab(Library, false); /* (2.0) with the betas among what's yours */
            focus_id_ = a->id;
            open(a->id);
        }
        return true;
    }
    if (pressed(pad::BtnCircle))
    {
        keypad_ = false;
        play(int(Sfx::Back));
        return true;
    }
    const int row = std::clamp(key_sel_ / 3 + (d ? 1 : 0) - (u ? 1 : 0), 0, 3);
    const int col = std::clamp(key_sel_ % 3 + (r ? 1 : 0) - (l ? 1 : 0), 0, 2);
    if (row * 3 + col != key_sel_) { key_sel_ = row * 3 + col; play(int(Sfx::Move)); }
    auto erase = [&] {
        if (key_digits_.empty()) { play(int(Sfx::Error)); return; }
        key_digits_.pop_back();
        key_msg_.clear();
        key_bad_ = false;
        play(int(Sfx::Move));
    };
    if (pressed(pad::BtnSquare))
        erase(); /* a shortcut for Delete */
    else if (pressed(pad::BtnCross))
    {
        if (key_sel_ == kKeyDelete)
            erase();
        else if (key_sel_ == kKeyRedeem)
            redeem_typed();
        else if (key_digits_.size() >= 8)
            play(int(Sfx::Error));
        else
        {
            key_digits_ += char('0' + (key_sel_ == kKeyZero ? 0 : key_sel_ + 1));
            key_msg_.clear();
            key_bad_ = false;
            play(int(Sfx::Select));
            if (key_digits_.size() == 8) key_sel_ = kKeyRedeem; /* all there: onto Redeem */
        }
    }
    return true;
}

void Store::key_cap(Gfx &gfx, float x, float y, float w, float h, bool on, bool main, float alpha)
{
    focus_shape(gfx, x, y, w, h, 12, on ? alpha : 0.f, false);
    gfx.panel(x, y, w, h, main ? tone(alpha) : C(kFrost, (on ? 0.2f : 0.07f) * alpha), 1.f, 12, C(kFrost, main ? 0.f : 0.13f * alpha), 1.f);
}

void Store::draw_keypad(Gfx &gfx)
{
    if (!keypad_)
        return;
    const float k = ease_out(keypad_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 720, bx = (W - bw) / 2, pad = 56, iw = bw - pad * 2;
    const float key_w = (iw - 2 * 14) / 3, key_h = 76, key_gap = 14;
    if (key_view_ == 2)
    {
        /* Unlocked. */
        const auto lines = wrap(gfx, Font::Regular, 22, iw, key_msg_, 4);
        const float bh = pad + 44 + 18 + 33 * float(lines.size()) + 36 + 64 + pad;
        const float by = (H - bh) / 2;
        pop_box(gfx, k, bx, by, bw, bh);
        float y = by + pad;
        gfx.text_mid(Font::ExtraBold, 34, bx + pad, y + 22, C(kFrost), Align::Left, tr("Unlocked"));
        y += 44 + 18;
        y += draw_lines(gfx, Font::Regular, 22, bx + pad, y, 33, C(kSoft), lines) + 36;
        const bool can_open = find(key_app_) != nullptr;
        const float gap = 16, w2 = (iw - gap) / 2;
        const char *labels[2] = {tr("Open it"), tr("Done")};
        for (int i = 0; i < 2; ++i)
        {
            const float x = bx + pad + float(i) * (w2 + gap);
            const bool on = key_done_sel_ == i;
            const bool dim = i == 0 && !can_open;
            pop_button(gfx, x, y, w2, 64, labels[i], on, i == 0 ? 1 : 0, dim ? 0.35f : 1.f);
        }
        gfx.set_layer();
        return;
    }
    const bool checking = key_view_ == 1;
    const float bh = pad + 44 + 10 + 30 + 30 + 80 + 20 + 28 + 26 + 4 * key_h + 3 * key_gap + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 34, bx + pad, y + 22, C(kFrost), Align::Left, tr("Redeem a Code"));
    y += 44 + 10;
    gfx.text_mid(Font::Regular, 20, bx + pad, y + 15, C(kSoft), Align::Left, tr("Enter the 8 numbers of your code."));
    y += 30 + 30;
    {
        /* The code as it's typed, 12-345-678, the next number's box lit. */
        const float cw = 60, ch = 80, cgap = 10, dash = 36;
        const float total = 8 * cw + 5 * cgap + 2 * dash;
        float x = bx + pad + (iw - total) / 2;
        const float blink = 0.55f + 0.45f * std::sin(time_ * 5.f);
        for (int i = 0; i < 8; ++i)
        {
            const bool next = !checking && i == int(key_digits_.size());
            gfx.panel(x, y, cw, ch, C(kFrost, i < int(key_digits_.size()) ? 0.12f : 0.06f), 1.f, 16,
                      next ? C(kCyan, blink) : kRim, next ? 2.5f : 1.25f);
            if (i < int(key_digits_.size()))
                gfx.text_mid(Font::ExtraBold, 40, x + cw / 2, y + ch / 2, C(kFrost, checking ? 0.6f : 1.f), Align::Center,
                             std::string(1, key_digits_[std::size_t(i)]));
            x += cw;
            if (i == 1 || i == 4)
            {
                gfx.text_mid(Font::Bold, 34, x + dash / 2, y + ch / 2, C(kDim), Align::Center, "\xE2\x80\x93");
                x += dash;
            }
            else if (i < 7)
                x += cgap;
        }
        y += ch + 20;
    }
    {
        /* What's going on: checking, or why the last try didn't work. */
        std::string line;
        Color c = C(kMuted);
        if (checking)
            line = engine().job().phase == Phase::Working ? tr("Checking your code once the download that's running is done\xE2\x80\xA6")
                                                          : tr("Checking your code with recompstore.com\xE2\x80\xA6");
        else if (!key_msg_.empty())
        {
            line = key_msg_;
            c = key_bad_ ? C(0xFFB4A8) : C(0x9FF0C6);
        }
        if (!line.empty())
            gfx.text_mid(Font::SemiBold, 19, bx + bw / 2, y + 14, c, Align::Center, fit(gfx, Font::SemiBold, 19, iw, line));
        y += 28 + 26;
    }
    for (int i = 0; i < 12; ++i)
    {
        const float x = bx + pad + float(i % 3) * (key_w + key_gap), ky = y + float(i / 3) * (key_h + key_gap);
        const bool on = !checking && key_sel_ == i;
        const bool redeem = i == kKeyRedeem, ready = key_digits_.size() == 8;
        const float a = checking ? 0.5f : 1.f;
        key_cap(gfx, x, ky, key_w, key_h, on, redeem && ready, a);
        const Color fg = redeem && ready ? C(0x08101C, a) : C(redeem ? kDim : kFrost, a);
        const bool word = i == kKeyDelete || redeem;
        gfx.text_mid(word ? Font::Bold : Font::ExtraBold, word ? 22 : 34, x + key_w / 2, ky + key_h / 2, fg, Align::Center, tr(kKeys[i]));
    }
    gfx.set_layer();
}

/* ---- Send logs, and the keyboard for its message (1.1.0) --------------------------- */
namespace
{
const char *const kKbRows[4] = {"1234567890-", "qwertyuiop'", "asdfghjkl?!", "zxcvbnm,./:"};
/* (2.0) For a source: what repo names and web addresses use. */
const char *const kKbUrlRows[4] = {"1234567890-", "qwertyuiop_", "asdfghjkl/.", "zxcvbnm:?=&"};
struct KbKey
{
    int start, len;
    const char *label;
};
/* The labels stay English here (update_keyboard tells the keys apart by them); drawn translated. */
const KbKey kKbBottom[4] = {{0, 2, N_("Shift")}, {2, 5, N_("Space")}, {7, 2, N_("Delete")}, {9, 2, N_("Done")}};
const KbKey kKbUrlBottom[5] = {{0, 2, N_("Shift")}, {2, 3, "https://"}, {5, 2, ".com"}, {7, 2, N_("Delete")}, {9, 2, N_("Done")}};
const std::size_t kMessageMax = 500;
/* The bottom row's keys in a mode, and how many. */
const KbKey *kb_bottom(int mode, int &n)
{
    n = mode == 1 ? 5 : 4;
    return mode == 1 ? kKbUrlBottom : kKbBottom;
}
const char *const *kb_rows(int mode) { return mode == 1 ? kKbUrlRows : kKbRows; }
int kb_key(int mode, int col)
{
    int n = 0;
    const KbKey *keys = kb_bottom(mode, n);
    for (int i = n - 1; i >= 0; --i)
        if (col >= keys[i].start) return i;
    return 0;
}
std::string kb_size(std::uint64_t b)
{
    return b >= (1u << 20) ? std::to_string(b >> 20) + " MB" : std::to_string(std::max<std::uint64_t>(1, (b + 512) >> 10)) + " KB";
}
} // namespace

void Store::open_logs(const std::string &id)
{
    logs_ = true;
    logs_t_ = 0;
    logs_app_ = id;
    logs_msg_.clear();
    logs_result_.clear();
    logs_sel_ = 0;
    logs_cat_ = -1; /* (2.3.0) what happened: picked first */
    logs_chip_ = 0;
    logs_fb_ = false;
    std::string m;
    logs_view_ = engine().logs_state(m) == 1 ? 1 : 0;
    App a;
    if (const App *f = find(id)) a = *f;
    else a.id = id;
    logs_files_ = game_log_files(a);
    kb_ = false;
    play(int(Sfx::Open));
}

bool Store::update_logs(float dt)
{
    logs_t_ = std::min(1.f, logs_t_ + dt * 5.f);
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    if (logs_view_ == 1 || logs_view_ == 2)
    {
        /* Sending (closing it leaves them going: how it went shows on the page), or sent. */
        if (pressed(pad::BtnCircle) || (logs_view_ == 2 && pressed(pad::BtnCross)))
        {
            logs_ = false;
            play(int(Sfx::Back));
        }
        return true;
    }
    if (pressed(pad::BtnCircle))
    {
        logs_ = false;
        play(int(Sfx::Back));
        return true;
    }
    /* (2.3.0) 0 what happened (the chips), 1 the message, 2 Cancel, 3 Send. */
    int sel = logs_sel_;
    if (sel == 0)
    {
        const int c = std::clamp(logs_chip_ + (r ? 1 : 0) - (l ? 1 : 0), 0, logs_fb_ ? 3 : 4);
        if (c != logs_chip_) { logs_chip_ = c; play(int(Sfx::Move)); }
        if (d) sel = 1;
    }
    else if (sel == 1)
    {
        if (u) sel = 0;
        if (d) sel = 3;
    }
    else
    {
        if (u) sel = 1;
        if (l) sel = 2;
        if (r) sel = 3;
    }
    if (sel != logs_sel_) { logs_sel_ = sel; play(int(Sfx::Move)); }
    static const char *kCats[5] = {"bug", "crash", "install", "slow", "other"};
    static const char *kVerdicts[4] = {"works", "crashes", "slow", "other"}; /* (2.3.0) a tester's Feedback */
    if (pressed(pad::BtnCross))
    {
        if (logs_sel_ == 0)
        {
            logs_cat_ = logs_chip_;
            logs_sel_ = 1;
            play(int(Sfx::Select));
        }
        else if (logs_sel_ == 1)
            open_kb(0);
        else if (logs_sel_ == 2)
        {
            logs_ = false;
            play(int(Sfx::Back));
        }
        else if (!logs_ready())
        {
            logs_view_ = 0;
            logs_sel_ = logs_cat_ < 0 ? 0 : 1;
            play(int(Sfx::Error));
        }
        else if (logs_fb_ ? engine().send_logs(logs_app_, logs_msg_, "", kVerdicts[std::clamp(logs_cat_, 0, 3)], inst_v(logs_app_))
                          : engine().send_logs(logs_app_, logs_msg_, kCats[std::clamp(logs_cat_, 0, 4)]))
        {
            logs_view_ = 1;
            logs_result_.clear();
            play(int(Sfx::Select));
        }
        else
            play(int(Sfx::Error));
    }
    return true;
}

/* (2.3.0) Send logs is ready: what happened is picked, and the message has 3 characters that aren't spaces. */
bool Store::logs_ready() const
{
    int n = 0;
    for (const char c : logs_msg_) n += c != ' ' && c != '\n' && c != '\t';
    return logs_cat_ >= 0 && n >= 3;
}

bool Store::update_keyboard(float dt)
{
    kb_t_ = std::min(1.f, kb_t_ + dt * 6.f);
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    /* (2.0) The same keyboard types a message, a source, or why a source is reported (kb_mode_). */
    std::string &text = kb_text();
    const bool url = kb_mode_ == 1;
    int nkeys = 0;
    const KbKey *keys = kb_bottom(kb_mode_, nkeys);
    if (kb_mode_ != 0 && pressed(pad::BtnCircle))
    {
        /* (2.0) A source or a report: Circle backs out without adding or sending (what's typed
         * stays, for next time). Done, Options or R2 finish it. */
        kb_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (pressed(pad::BtnCircle) || pressed(pad::BtnOptions) || pressed(pad::BtnR2))
    {
        kb_finished();
        return true;
    }
    int row = std::clamp(kb_row_ + (d ? 1 : 0) - (u ? 1 : 0), 0, 4), col = kb_col_;
    if (row == 4)
    {
        const int k = kb_key(kb_mode_, col);
        if (l && k > 0) col = keys[k - 1].start;
        if (r && k < nkeys - 1) col = keys[k + 1].start;
    }
    else
        col = std::clamp(col + (r ? 1 : 0) - (l ? 1 : 0), 0, 10);
    if (row != kb_row_ || col != kb_col_) { kb_row_ = row; kb_col_ = col; play(int(Sfx::Move)); }
    auto type = [&](const std::string &c) {
        if (text.size() + c.size() > kMessageMax) { play(int(Sfx::Error)); return; }
        /* A capital after the end of a sentence (not in an address). */
        if (!url && c == " " && !text.empty() && std::strchr(".?!", text.back())) kb_caps_ = true;
        text += c;
        play(int(Sfx::Select));
    };
    auto erase = [&] {
        if (text.empty()) { play(int(Sfx::Error)); return; }
        text.pop_back();
        kb_caps_ = !url && text.empty();
        play(int(Sfx::Move));
    };
    if (pressed(pad::BtnSquare))
        erase();
    else if (pressed(pad::BtnTriangle))
        type(url ? "/" : " ");
    else if (pressed(pad::BtnL2))
    {
        kb_caps_ = !kb_caps_;
        play(int(Sfx::Select));
    }
    else if (pressed(pad::BtnCross))
    {
        if (kb_row_ < 4)
        {
            char c = kb_rows(kb_mode_)[kb_row_][kb_col_];
            if (kb_caps_ && c >= 'a' && c <= 'z')
            {
                c = char(c - 'a' + 'A');
                kb_caps_ = false;
            }
            type(std::string(1, c));
        }
        else
        {
            const std::string label = keys[kb_key(kb_mode_, kb_col_)].label;
            if (label == "Shift") { kb_caps_ = !kb_caps_; play(int(Sfx::Select)); }
            else if (label == "Space") type(" ");
            else if (label == "Delete") erase();
            else if (label == "Done") kb_finished();
            else type(label); /* https://, .com */
        }
    }
    return true;
}

void Store::draw_logs(Gfx &gfx)
{
    if (!logs_)
        return;
    const App *a = find(logs_app_);
    const std::string name = a ? a->name : logs_app_;
    const float k = ease_out(logs_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 860, bx = (W - bw) / 2, pad = 48, iw = bw - pad * 2;
    const std::size_t game_files = logs_files_.empty() ? 0 : logs_files_.size() - 1;
    const std::string body =
        logs_fb_ ? (inst_v(logs_app_).empty()
                        ? std::string(tr("Tells the maker how this build runs on your PS5. Your logs go with it, so they can see what happened."))
                        : trf("Tells the maker how this build ({version}) runs on your PS5. Your logs go with it, so they can see what happened.",
                              {{"version", inst_v(logs_app_)}}))
        : !game_files ? std::string(tr("Sends the store's log to RecompStore, so we can see what went wrong. Your saves and game files aren't sent."))
        : game_files == 1
            ? trf("Sends the store's log and {name}'s log file to RecompStore, so we can see what went wrong. Your saves and game files aren't sent.",
                  {{"name", name}})
            : trf("Sends the store's log and {name}'s log files to RecompStore, so we can see what went wrong. Your saves and game files aren't sent.",
                  {{"name", name}});
    const auto lines = wrap(gfx, Font::Regular, 20, iw, body, 4);
    std::vector<std::string> files;
    for (std::size_t i = 0; i < logs_files_.size() && i < 4; ++i)
        files.push_back(logs_files_[i].name + "  \xC2\xB7  " + kb_size(logs_files_[i].size));
    if (logs_files_.size() > 4) files.push_back(plural((long long)(logs_files_.size() - 4), "and 1 more", "and {n} more"));
    const auto msg = logs_msg_.empty() ? std::vector<std::string>{} : wrap(gfx, Font::Regular, 21, iw - 48, logs_msg_, 3);
    const float msg_h = 28 + 16 + std::max(1.f, float(msg.size())) * 31 + 28;
    std::string result;
    Color result_c = C(kMuted);
    if (logs_view_ == 1 && engine().job().phase == Phase::Working)
        result = tr("Sending once the download that's running is done\xE2\x80\xA6");
    else if (logs_view_ == 2 || logs_view_ == 3)
    {
        result = logs_result_;
        result_c = logs_view_ == 2 ? C(0x9FF0C6) : C(0xFFB4A8);
    }
    /* (2.0) Sent: the report to finish on a phone (what happened, pictures), as a QR code. */
    std::string report_url;
    const std::string report = logs_view_ == 2 ? engine().logs_report(report_url) : std::string();
    const float report_h = report.empty() ? 0.f : 30 + 200;
    const bool ready = logs_ready();
    const bool asking = logs_view_ == 0 || logs_view_ == 3;
    const float chips_h = 22 + 10 + 52 + 26; /* (2.3.0) what happened */
    const float hint_h = asking && !ready ? 14 + 22 : 0;
    /* (2.7.2) From a verified developer: the logs go straight to them, said in a band of its own. */
    const Developer *ldev = a && !logs_fb_ && maker_verified(*a) ? dev_of(*a) : nullptr;
    const std::string ldev_line = ldev ? trf("Your logs go straight to {name}, and to RecompStore.", {{"name", ldev->name}}) : std::string();
    const float dev_h = ldev ? 76 + 18 : 0;
    const float bh = dev_h + pad + 44 + 14 + 30 * float(lines.size()) + 18 + 27 * float(files.size()) + 26 + chips_h + 22 + 10 + msg_h + hint_h +
                     (result.empty() ? 0.f : 18 + 26) + report_h + 30 + 64 + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 22, C(kFrost), Align::Left, logs_fb_ ? tr("Tester Feedback") : tr("Send Logs"));
    y += 44 + 14;
    if (ldev)
    {
        gfx.panel(bx + pad, y, iw, 76, C(kCyan, 0.10f), 1.f, 20, C(kCyan, 0.40f), 1.25f);
        draw_dev_pic(gfx, *ldev, bx + pad + 16, y + 16, 44);
        draw_seal(gfx, bx + pad + 16 + 40, y + 16 + 40, 20, C(kCyan));
        gfx.text_mid(Font::Bold, 15, bx + pad + 16 + 44 + 18, y + 26, C(kCyan), Align::Left, tr("FROM A VERIFIED DEVELOPER"), 2);
        gfx.text_mid(Font::Regular, 18, bx + pad + 16 + 44 + 18, y + 52, C(kFrost), Align::Left,
                     fit(gfx, Font::Regular, 18, iw - 16 - 44 - 18 - 16, ldev_line));
        y += 76 + 18;
    }
    y += draw_lines(gfx, Font::Regular, 20, bx + pad, y, 30, C(kSoft), lines) + 18;
    for (const std::string &f : files)
    {
        gfx.text_mid(Font::Regular, 17, bx + pad, y + 13, C(kDim), Align::Left, fit(gfx, Font::Regular, 17, iw, f));
        y += 27;
    }
    y += 26;
    {
        /* (2.3.0) What happened: one of five, picked first. */
        gfx.text_mid(Font::Bold, 15, bx + pad, y + 11, C(kCyan), Align::Left, logs_fb_ ? tr("HOW THIS BUILD RUNS") : tr("WHAT HAPPENED"), 2);
        y += 22 + 10;
        static const char *kNames[5] = {N_("Bug"), N_("Crash"), N_("Won't install"), N_("Slow"), N_("Other")};
        static const char *kVerdicts[4] = {N_("Works"), N_("Crashes"), N_("Slow"), N_("Other")}; /* (2.3.0) a tester's */
        const int nc = logs_fb_ ? 4 : 5;
        const float gap = 12, cw = (iw - gap * float(nc - 1)) / float(nc);
        for (int i = 0; i < nc; ++i)
        {
            const float x = bx + pad + float(i) * (cw + gap);
            const bool picked = logs_cat_ == i, on = asking && logs_sel_ == 0 && logs_chip_ == i;
            focus_shape(gfx, x, y, cw, 52, 10, on ? 1.f : 0.f, false);
            gfx.panel(x, y, cw, 52, picked ? C(kFrost) : C(kFrost, 0.06f), 1.f, 10, C(kFrost, picked ? 0.f : 0.15f), 1.f);
            gfx.text_mid(Font::SemiBold, 19, x + cw / 2, y + 26, picked ? C(kMidnight) : C(kFrost), Align::Center, tr(logs_fb_ ? kVerdicts[i] : kNames[i]));
        }
        y += 52 + 26;
    }
    gfx.text_mid(Font::Bold, 15, bx + pad, y + 11, C(kCyan), Align::Left, tr("YOUR MESSAGE"), 2);
    y += 22 + 10;
    {
        const bool on = logs_view_ != 1 && logs_view_ != 2 && logs_sel_ == 1;
        pop_row(gfx, bx + pad, y, iw, msg_h, on);
        if (msg.empty())
            gfx.text_mid(Font::Regular, 21, bx + pad + 24, y + msg_h / 2, C(kDim), Align::Left,
                         tr("What were you doing when it went wrong?"));
        else
            draw_lines(gfx, Font::Regular, 21, bx + pad + 24, y + 28, 31, C(kFrost), msg);
        y += msg_h;
    }
    if (hint_h > 0)
    {
        y += 14;
        gfx.text_mid(Font::SemiBold, 18, bx + pad, y + 11, C(kAmber), Align::Left, tr("Pick what happened and write a few words"));
        y += 22;
    }
    if (!result.empty())
    {
        y += 18;
        gfx.text_mid(Font::SemiBold, 19, bx + bw / 2, y + 13, result_c, Align::Center, fit(gfx, Font::SemiBold, 19, iw, result));
        y += 26;
    }
    if (!report.empty())
    {
        y += 30;
        draw_qr(gfx, report_url, bx + pad, y, 200);
        const float tx = bx + pad + 200 + 32, tw = iw - 200 - 32;
        gfx.text_mid(Font::Bold, 15, tx, y + 18, C(kCyan), Align::Left, tr("ADD PICTURES FROM YOUR PHONE"), 2);
        float ty = y + 40;
        ty += draw_lines(gfx, Font::Regular, 19, tx, ty, 28.5f, C(kSoft),
                         wrap(gfx, Font::Regular, 19, tw, tr("Scan this to tell us more and add screenshots or photos. Or go to recompstore.com/r and type:"), 3)) + 10;
        const std::string code = report.size() == 6 ? report.substr(0, 3) + "-" + report.substr(3) : report;
        gfx.text_mid(Font::ExtraBold, 40, tx, ty + 24, C(kFrost), Align::Left, code, 2);
        y += 200;
    }
    y += 30;
    if (logs_view_ == 2)
    {
        pop_button(gfx, bx + pad, y, iw, 64, tr("Done"), true);
    }
    else
    {
        const float gap = 16, w2 = (iw - gap) / 2;
        const bool sending = logs_view_ == 1;
        const char *labels[2] = {tr("Cancel"), sending ? tr("Sending\xE2\x80\xA6") : logs_view_ == 3 ? tr("Try Again") : tr("Send")};
        for (int i = 0; i < 2; ++i)
        {
            const float x = bx + pad + float(i) * (w2 + gap);
            const bool on = !sending && logs_sel_ == i + 2;
            pop_button(gfx, x, y, w2, 64, labels[i], on, i, sending || (i == 1 && !ready) ? 0.4f : 1.f); /* (2.3.0) Send stays off until it's ready */
        }
    }
    gfx.set_layer();
}

void Store::draw_keyboard(Gfx &gfx)
{
    if (!kb_)
        return;
    const float k = ease_out(kb_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 1240, bx = (W - bw) / 2, pad = 44, iw = bw - pad * 2;
    const float gap = 10, kw = (iw - gap * 10) / 11, kh = 72, field_h = 3 * 34 + 40;
    const float bh = pad + 40 + 18 + field_h + 26 + 5 * kh + 4 * gap + pad;
    const float by = H - 60 - bh;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    const std::string &text = kb_text();
    const char *title = kb_mode_ == 1 ? tr("A GitHub repo, or a list's address") : kb_mode_ == 2 ? tr("What's wrong with this source?")
                        : kb_mode_ == 3 ? tr("Search the store") : kb_mode_ == 4 ? (files_kb_what_ == 1 ? tr("Rename to") : tr("The New Folder's Name"))
                                                                                 : tr("Your Message");
    const char *empty = kb_mode_ == 1 ? tr("owner/name, or https://\xE2\x80\xA6")
                        : kb_mode_ == 2 ? tr("It's broken, it isn't what it says, or it shouldn't be here\xE2\x80\xA6")
                        : kb_mode_ == 3 ? tr("A name, a maker or a label")
                        : kb_mode_ == 4 ? tr("A name")
                                        : tr("What were you doing when it went wrong?");
    gfx.text_mid(Font::ExtraBold, 30, bx + pad, y + 20, C(kFrost), Align::Left, title);
    if (kb_mode_ == 3)
        gfx.text_mid(Font::Regular, 18, bx + bw - pad, y + 20, C(kDim), Align::Right,
                     engine().link_info().devices.empty() ? std::string(tr("Done shows the results"))
                                                          : std::string(tr("Or type it on your phone: My PS5 > Type on your PS5"))); /* (2.3.0) */
    else
        gfx.text_mid(Font::Regular, 18, bx + bw - pad, y + 20, text.size() >= kMessageMax ? C(0xFFB4A8) : C(kDim), Align::Right,
                     std::to_string(text.size()) + " / " + std::to_string(kMessageMax));
    y += 40 + 18;
    {
        /* The text, its last three lines, and where the next letter goes. An address breaks
         * anywhere, not only at spaces. */
        gfx.panel(bx + pad, y, iw, field_h, C(kFrost, 0.06f), 1.f, 20, kRim, 1.25f);
        std::vector<std::string> all;
        if (kb_mode_ == 1)
        {
            std::string line;
            for (const char ch : text)
            {
                if (gfx.measure(Font::Regular, 24, line + ch) > iw - 60) { all.push_back(line); line.clear(); }
                line += ch;
            }
            if (!line.empty() || all.empty()) all.push_back(line);
        }
        else
            all = wrap(gfx, Font::Regular, 24, iw - 60, text, 100);
        if (all.size() > 3) all.erase(all.begin(), all.end() - 3);
        const float tx = bx + pad + 24, ty = y + 20;
        gfx.clip(bx + pad + 8, y + 4, iw - 16, field_h - 8); /* a word longer than a line runs out of sight */
        if (text.empty())
            gfx.text_mid(Font::Regular, 24, tx, ty + 17, C(kDim), Align::Left, empty);
        else
            draw_lines(gfx, Font::Regular, 24, tx, ty, 34, C(kFrost), all);
        const std::string last = all.empty() ? std::string() : all.back();
        float cx = tx + gfx.measure(Font::Regular, 24, last) + (!text.empty() && text.back() == ' ' ? gfx.measure(Font::Regular, 24, " ") : 0);
        const float cy = ty + 34 * float(std::max<std::size_t>(1, all.size()) - 1);
        if (text.empty()) cx = tx;
        if (std::fmod(time_, 1.f) < 0.6f)
            gfx.panel(cx + 1, cy + 3, 2.5f, 28, C(kCyan), 1.f, 1);
        gfx.unclip();
        y += field_h + 26;
    }
    for (int row = 0; row < 5; ++row)
    {
        const float ky = y + float(row) * (kh + gap);
        if (row < 4)
            for (int col = 0; col < 11; ++col)
            {
                const float kx = bx + pad + float(col) * (kw + gap);
                const bool on = kb_row_ == row && kb_col_ == col;
                char c = kb_rows(kb_mode_)[row][col];
                if (kb_caps_ && c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
                key_cap(gfx, kx, ky, kw, kh, on, false);
                gfx.text_mid(Font::Bold, 28, kx + kw / 2, ky + kh / 2, C(kFrost), Align::Center, std::string(1, c));
            }
        else
        {
            int nkeys = 0;
            const KbKey *keys = kb_bottom(kb_mode_, nkeys);
            for (int i = 0; i < nkeys; ++i)
            {
                const KbKey &key = keys[i];
                const float kx = bx + pad + float(key.start) * (kw + gap), w = float(key.len) * kw + float(key.len - 1) * gap;
                const bool on = kb_row_ == 4 && kb_key(kb_mode_, kb_col_) == i;
                const bool last = i == nkeys - 1;
                key_cap(gfx, kx, ky, w, kh, on, last);
                if (i == 0 && kb_caps_) gfx.panel(kx, ky, w, kh, C(kFrost, 0.2f), 1.f, 12);
                gfx.text_mid(Font::Bold, 22, kx + w / 2, ky + kh / 2, C(last ? 0x08101C : kFrost), Align::Center, tr(key.label));
            }
        }
    }
    gfx.set_layer();
}

/* ---- (2.2.1) The console's storage, gone ------------------------------------------------------ */
bool Store::update_lost(float dt)
{
    lost_t_ = std::min(1.f, lost_t_ + dt * 4.f);
    if (pressed(pad::BtnCross) || pressed(pad::BtnCircle))
    {
        lost_ = false;
        play(int(Sfx::Back));
    }
    return true;
}

void Store::draw_lost(Gfx &gfx)
{
    if (!lost_)
        return;
    const float k = ease_out(lost_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 820, bx = (W - bw) / 2, pad = 48, iw = bw - pad * 2;
    const auto lines = wrap(gfx, Font::Bold, 26, iw, tr(kStorageLost), 5);
    const float bh = pad + 38 * float(lines.size()) + 36 + 64 + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    y += draw_lines(gfx, Font::Bold, 26, bx + pad, y, 38, C(kFrost), lines) + 36;
    pop_button(gfx, bx + pad, y, iw, 64, tr("OK"), true);
    gfx.set_layer();
}

void Store::draw_confirm(Gfx &gfx)
{
    if (!confirm_)
        return;
    const App *a = find(page_id_);
    if (!a)
        return;
    const float k = ease_out(confirm_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 820, bx = (W - bw) / 2, pad = 48, iw = bw - pad * 2;
    const std::string folder = app_folder(a->id);
    const bool saves = !a->saves.empty();
    std::string body = saves ? trf("This deletes {folder}: the game, the files from your disc and your mods.", {{"folder", folder}})
                             : trf("This deletes {folder} and everything in it: the game, the files from your disc, your saves and mods.", {{"folder", folder}});
    if (a->has_setup && !a->data_dir.empty() && a->data_dir.rfind(folder + "/", 0) != 0 && a->data_dir != folder)
        body += " " + trf("The game files the store set up in {folder} go too.", {{"folder", a->data_dir}});
    if (saves)
    {
        std::string where;
        for (std::size_t i = 0; i < a->saves.size() && i < 3; ++i) where += (i ? ", " : "") + a->saves[i];
        body += " " + trf("Keep my saves leaves your saves ({saves}) where they are, so installing it again picks up where you left off.", {{"saves", where}});
        body += std::string(" ") + tr("Delete everything takes them too, and that can't be undone.");
    }
    else
        body += std::string(" ") + tr("It can't be undone.");
    const auto title = wrap(gfx, Font::ExtraBold, 32, iw, trf("Delete {name}?", {{"name", a->name}}), 2);
    const auto lines = wrap(gfx, Font::Regular, 20, iw, body, saves ? 8 : 5);
    const float bh = pad + 40 * float(title.size()) + 18 + 30 * float(lines.size()) + 36 + (saves ? 56 + 24 : 0) + 64 + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    for (std::size_t i = 0; i < title.size(); ++i)
        gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 40 * (float(i) + 0.5f), C(kFrost), Align::Left, title[i]);
    y += 40 * float(title.size()) + 18;
    y += draw_lines(gfx, Font::Regular, 20, bx + pad, y, 30, C(kSoft), lines) + 36;
    if (saves)
    {
        /* (2.3.0) Back up saves first: Triangle turns it on or off. */
        pop_row(gfx, bx + pad, y, iw, 56, false);
        gfx.text_mid(Font::SemiBold, 19, bx + pad + 22, y + 28, C(kFrost), Align::Left, tr("Back Up Saves First"));
        gfx.text_mid(Font::Regular, 16, bx + pad + 22 + gfx.measure(Font::SemiBold, 19, tr("Back Up Saves First")) + 14, y + 28, C(kMuted), Align::Left,
                     tr("Triangle turns it on or off"));
        draw_switch(gfx, bx + pad + iw - 22 - 52, y + 28, backup_first_, false);
        y += 56 + 24;
    }
    const int n = saves ? 3 : 2;
    const float gap = 16, w2 = (iw - gap * float(n - 1)) / float(n);
    const char *labels2[2] = {tr("Cancel"), tr("Delete")};
    const char *labels3[3] = {tr("Cancel"), tr("Keep My Saves"), tr("Delete Everything")};
    for (int i = 0; i < n; ++i)
    {
        const float x = bx + pad + float(i) * (w2 + gap);
        const bool on = confirm_sel_ == i;
        const bool red = i == n - 1;
        const char *label = saves ? labels3[i] : labels2[i];
        pop_button(gfx, x, y, w2, 64, label, on, red ? 2 : 0);
    }
    gfx.set_layer();
}

/* ---- The title ID guard's question (2.0) -------------------------------------------- */
std::vector<int> Store::clash_choices() const
{
    std::vector<int> out;
    const App *a = find(clash_job_.app_id);
    if (a && a->can_move && !clash_job_.clash_new.empty()) out.push_back(1); /* Keep both */
    if (!clash_job_.clash_pkg) out.push_back(2);                              /* Install over it */
    out.push_back(0);                                                         /* Cancel */
    return out;
}

bool Store::update_clash(float dt)
{
    clash_t_ = std::min(1.f, clash_t_ + dt * 5.f);
    if (!find(clash_job_.app_id))
    {
        /* (2.0) The app left the catalog while the question was up: nothing to answer. */
        engine().resolve_clash(clash_job_.app_id, 0);
        clash_ = false;
        return true;
    }
    const auto ch = clash_choices();
    const int last = int(ch.size()) - 1;
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const int sel = std::clamp(clash_sel_ + (r ? 1 : 0) - (l ? 1 : 0), 0, last);
    if (sel != clash_sel_) { clash_sel_ = sel; play(int(Sfx::Move)); }
    int choice = -1;
    if (pressed(pad::BtnCircle))
        choice = 0;
    else if (pressed(pad::BtnCross))
        choice = ch[std::size_t(std::clamp(clash_sel_, 0, last))];
    if (choice < 0)
        return true;
    clash_ = false;
    const std::string id = clash_job_.app_id;
    if (choice == 0)
    {
        engine().resolve_clash(id, 0);
        notice_ = tr("Not installed. Nothing on your PS5 was changed.");
        notice_bad_ = false;
        play(int(Sfx::Back));
    }
    else if (engine().resolve_clash(id, choice, clash_job_.version, clash_job_.root)) /* (2.1) the version picked, (2.2.2) and place */
    {
        notice_.clear();
        page_at_ = 0;
        play(int(Sfx::Install));
    }
    else
        play(int(Sfx::Error));
    return true;
}

void Store::draw_clash(Gfx &gfx)
{
    if (!clash_)
        return;
    const App *a = find(clash_job_.app_id);
    if (!a)
        return;
    const float k = ease_out(clash_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 880, bx = (W - bw) / 2, pad = 48, iw = bw - pad * 2;
    const std::string other = clash_job_.clash_with.empty() ? std::string(tr("Another app")) : clash_job_.clash_with;
    const std::string &fresh = clash_job_.clash_new;
    const std::string tid = clash_job_.clash_tid.empty() ? a->id : clash_job_.clash_tid; /* (2.0) a custom app's real one */
    const auto ch = clash_choices();
    const bool keep_both = !ch.empty() && ch[0] == 1;
    std::string body;
    if (clash_job_.clash_pkg)
        body = trf("{other} is installed on your PS5 as a package with {name}'s title ID, {id}. Two apps can't share one.",
                   {{"other", other}, {"name", a->name}, {"id", tid}});
    else
        body = trf("{other} already uses {name}'s title ID, {id}, on your PS5. Installing {name} as it is would write over it.",
                   {{"other", other}, {"name", a->name}, {"id", tid}});
    if (keep_both)
        body += " " + trf("Keep both installs {name} as its own app under {new_id}. Its updates go there too, and {other} stays as it is.",
                          {{"name", a->name}, {"new_id", fresh},
                           {"other", clash_job_.clash_with.empty() ? std::string(tr("the other app")) : clash_job_.clash_with}});
    else if (clash_job_.clash_pkg)
        body += " " + trf("{name} has to keep its own title ID, so delete the other app first, then install it.", {{"name", a->name}});
    else
        body += " " + trf("{name} has to keep its own title ID, so delete the other app first, or install over it.", {{"name", a->name}});
    if (!clash_job_.clash_pkg)
        body += " " + trf("Install over it only if it's an older copy of {name}.", {{"name", a->name}});
    const auto title = wrap(gfx, Font::ExtraBold, 32, iw, tr("Another App Has This Title ID"), 2);
    const auto lines = wrap(gfx, Font::Regular, 20, iw, body, 8);
    const float chip_h = keep_both ? 44 + 24 : 0;
    const float bh = pad + 40 * float(title.size()) + 18 + 30 * float(lines.size()) + 24 + chip_h + 12 + 64 + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    for (std::size_t i = 0; i < title.size(); ++i)
        gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 40 * (float(i) + 0.5f), C(kFrost), Align::Left, title[i]);
    y += 40 * float(title.size()) + 18;
    y += draw_lines(gfx, Font::Regular, 20, bx + pad, y, 30, C(kSoft), lines) + 24;
    if (keep_both)
    {
        /* The move at a glance: its own ID, taken, and the one it gets. */
        auto chip = [&](float x, const std::string &t, bool on) {
            const float w = gfx.measure(Font::Bold, 20, t) + 36;
            gfx.panel(x, y, w, 44, on ? C(kCyan, 0.16f) : C(kFrost, 0.08f), 1.f, 22);
            if (on) ring(gfx, x, y, w, 44, 22, 0.55f);
            gfx.text_mid(Font::Bold, 20, x + w / 2, y + 22, on ? C(kCyan) : C(kMuted), Align::Center, t);
            return w;
        };
        float x = bx + pad;
        x += chip(x, tid, false) + 14;
        gfx.glyph(Glyph::Arrow, x + 12, y + 22, 13, C(kMuted), 1.5708f);
        x += 24 + 14;
        chip(x, fresh, true);
        y += chip_h;
    }
    y += 12;
    const int n = int(ch.size());
    const float gap = 16, w2 = (iw - gap * float(n - 1)) / float(n);
    for (int i = 0; i < n; ++i)
    {
        const float x = bx + pad + float(i) * (w2 + gap);
        const bool on = clash_sel_ == i;
        const int c = ch[std::size_t(i)];
        const char *label = c == 1 ? tr("Keep Both") : c == 2 ? tr("Install Over It") : tr("Cancel");
        pop_button(gfx, x, y, w2, 64, label, on, c == 1 ? 1 : 0);
    }
    gfx.set_layer();
}

/* (2.0) Refresh, at the top right: a turning ring of dots while it reads, then how it went. */
void Store::show_open_card(const std::string &name, const std::string &app_id, const std::string &title_id)
{
    open_card_ = {};
    open_card_.on = true;
    open_card_.name = name;
    open_card_.app_id = app_id;
    open_card_.home = title_on_home(title_id);
}

/* (2.6) Open: the game's art, its icon and name, and what happens next. Over everything, as
 * the store closes in a moment and nothing under it can be used. */
void Store::draw_open_card(Gfx &gfx)
{
    if (!open_card_.on || !opening_)
        return;
    const float W = gfx.design_w(), H = gfx.design_h();
    const float k = ease_out(std::clamp(opening_t_ / (prefs_.reduced_motion ? 0.01f : 0.22f), 0.f, 1.f));
    const App *a = open_card_.app_id.empty() ? nullptr : find(open_card_.app_id);
    gfx.panel(0, 0, W, H, C(kMidnight, k), 1.f, 0);
    Texture *back = a ? pic(*a, PicBlur) : nullptr;
    if (!back && a) back = pic(*a, PicHero);
    if (back)
        gfx.image(back, 0, 0, W, H, {1, 1, 1, 0.34f * k});
    gfx.blob(W / 2, 430, 1300, 900, tone(0.16f * k));
    gfx.set_layer(0, (1 - k) * (prefs_.reduced_motion ? 0.f : 18.f), k);
    /* Its cover (a game's is tall), its name, and what's happening. */
    const bool up = a && tall(*a);
    const float w = up ? 270 : 240, h = up ? 405 : 240, top = up ? 170 : 262, x = W / 2 - w / 2;
    soft_shadow(gfx, x, top, w, h, 16, 22, 40, 0.6f);
    if (a) draw_art(gfx, *a, x, top, w, h, 16, 1.f, true);
    else gfx.panel(x, top, w, h, C(kFrost, 0.08f), 1.f, 16);
    head(gfx, 52, W / 2, top + h + 72, C(kFrost), fit(gfx, Font::ExtraBold, 52 * kHeadK, W - 300, open_card_.name), Align::Center);
    const bool adding = open_card_.home == 0;
    const std::string line = adding ? tr("Adding it to your home screen") : tr("Opening\xE2\x80\xA6");
    const float ly = top + h + 140, lw = body_w(gfx, 600, 24, line);
    draw_spinner(gfx, W / 2 - lw / 2 - 28, ly, 11);
    body(gfx, 600, 24, W / 2 + 12, ly, C(kBody), line, Align::Center);
    body(gfx, 400, 20, W / 2, ly + 48, C(kMuted),
         adding ? tr("The store closes, and it opens on its own in a few seconds.") : tr("The store closes, and it opens in a moment."), Align::Center);
    gfx.set_layer();
}

/* ---- (2.6) Settings > Language ---------------------------------------------------- */

void Store::open_language()
{
    const std::vector<int> &order = language_order();
    lang_sel_ = int(std::find(order.begin(), order.end(), prefs_.language) - order.begin());
    if (lang_sel_ >= int(order.size())) lang_sel_ = 0;
    lang_open_ = true;
    lang_t_ = 0;
    play(int(Sfx::Select));
}

std::string Store::written(const std::string &text, bool notes) const
{
    if (text.empty() || !prefs_.tr_written) return text;
    const Lang l = language();
    if (!notes && (l == Lang::English || l == Lang::EnglishUK)) return text;
    std::string out;
    const int st = engine().translation(text, out);
    if (st == -2) engine().want_translation(text);
    /* (A Chinese, Japanese or Korean letter the store's cut of the font doesn't have: as written.) */
    return st == 1 && (!gfx_ || gfx_->can_draw(out)) ? out : text;
}

void Store::set_language(int setting)
{
    prefs_.language = setting;
    save_prefs();
    apply_language(setting, data_ + "/lang");
    /* What was laid out in the last language is laid out again. */
    inst_key_ = ~0ull;
    about_key_.clear();
}

bool Store::update_language(float dt)
{
    lang_t_ = std::min(1.f, lang_t_ + dt * 6.f);
    const std::vector<int> &order = language_order();
    const int n = int(order.size()), per = (n + 2) / 3; /* three columns, the last the shorter */
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    /* Below the columns, n: Translate descriptions and patch notes. */
    int s = lang_sel_;
    if (lang_sel_ == n)
    {
        if (u) s = per - 1;
    }
    else
    {
        int col = lang_sel_ / per, row = lang_sel_ % per;
        if (u) row = std::max(0, row - 1);
        if (d && (row == per - 1 || col * per + row + 1 >= n)) s = n;
        else
        {
            if (d) row = std::min(per - 1, row + 1);
            if (l) col = std::max(0, col - 1);
            if (r) col = std::min((n - 1) / per, col + 1);
            s = std::clamp(col * per + row, 0, n - 1);
        }
    }
    if (s != lang_sel_) { lang_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle))
    {
        lang_open_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (pressed(pad::BtnCross))
    {
        if (lang_sel_ == n)
        {
            prefs_.tr_written = !prefs_.tr_written;
            save_prefs();
            upd_notes_.clear();
            play(int(Sfx::Select));
            return true;
        }
        set_language(order[std::size_t(lang_sel_)]);
        lang_open_ = false;
        play(int(Sfx::Select));
    }
    return true;
}

void Store::draw_language(Gfx &gfx)
{
    if (!lang_open_) return;
    const float k = ease_out(lang_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const std::vector<int> &order = language_order();
    const int n = int(order.size()), per = (n + 2) / 3, cols = 3;
    const float row = 60, gap = 8, colw = 420, colgap = 18, tw = colw * float(cols) + colgap * float(cols - 1), mw = 44 * 2 + tw;
    const float mh = 118 + float(per) * (row + gap) + 14 + 92 + 40;
    const float mx = W / 2 - mw / 2, my = H / 2 - mh / 2;
    pop_box(gfx, k, mx, my, mw, mh, 1.12f);
    head(gfx, 32, mx + 44, my + 48, C(kFrost), tr("Language"));
    body(gfx, 400, 18, mx + 44, my + 86, C(kMuted), fit(gfx, body_font(400), 18 * kBodyK, tw, tr("The store's text. App names and what developers write stay as they are.")));
    const float yy = my + 118;
    for (int i = 0; i < n; ++i)
    {
        const int setting = order[std::size_t(i)];
        const float x = mx + 44 + float(i / per) * (colw + colgap), y = yy + float(i % per) * (row + gap);
        pop_row(gfx, x, y, colw, row, i == lang_sel_);
        body(gfx, 600, 20, x + 24, y + row / 2, C(kFrost), fit(gfx, body_font(600), 20 * kBodyK, colw - 90, language_choice(setting)));
        if (setting == prefs_.language) draw_check(gfx, x + colw - 34, y + row / 2, 22, C(kCyan));
    }
    /* Translate descriptions and patch notes: a switch. */
    const float ty = yy + float(per) * (row + gap) + 14, th = 92;
    pop_row(gfx, mx + 44, ty, tw, th, lang_sel_ == n);
    body(gfx, 600, 20, mx + 68, ty + 32, C(kFrost), fit(gfx, body_font(600), 20 * kBodyK, tw - 180, tr("Translate descriptions and patch notes")));
    body(gfx, 400, 17, mx + 68, ty + 63, C(kMuted), fit(gfx, body_font(400), 17 * kBodyK, tw - 180, tr("By recompstore.com, when it can. Notes in another language come out in yours.")));
    draw_switch40(gfx, mx + 44 + tw - 26, ty + th / 2, prefs_.tr_written);
    gfx.set_layer();
}
} // namespace recomp
