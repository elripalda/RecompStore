/* RecompStore 4.0 - every frame: what the buttons do, what finished jobs have to say, and the order
 * the screen is drawn in.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "porpoise_sound.hpp"

#include <algorithm>
#include <cstdio>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

/* ---- What a job has to say --------------------------------------------------------------- */

/* On the app's own page (or its Easy Setup) in full; anywhere else as a note at the top. */
void Store::say(const std::string &app, const std::string &full, const std::string &brief, bool bad, bool warn)
{
    if ((page_open_ && page_id_ == app) || (easy_ && easy_app_ == app))
    {
        notice_ = full;
        notice_bad_ = bad;
        notice_warn_ = warn ? full : std::string();
    }
    else
        toast(brief, bad);
}

/* A job turning into its result. */
void Store::take_job()
{
    const JobState job = engine().job();
    /* How fast it's going: measured over about a second, smoothed a little. */
    if (job.phase == Phase::Working)
    {
        if (job.step != speed_step_ || job.done < speed_done_)
        {
            speed_step_ = job.step;
            speed_t_ = time_;
            speed_done_ = job.done;
            speed_ = 0;
        }
        else if (time_ - speed_t_ >= 1.0)
        {
            const float now = float(double(job.done - speed_done_) / 1048576.0 / (time_ - speed_t_));
            speed_ = speed_ <= 0 ? now : speed_ * 0.5f + now * 0.5f;
            speed_t_ = time_;
            speed_done_ = job.done;
        }
    }
    else
        speed_step_.clear();
    phone_job_seen(job); /* a phone's Delete or Move: how it went, back to the phone */
    const bool ended = job.phase == Phase::Done || job.phase == Phase::Failed, done = job.phase == Phase::Done;
    if (take_23_result(job)) return; /* a backup, a restore, a mod */
    if (!ended) return;
    if (job.kind == "files")
    {
        files_finished(job);
        return;
    }
    if (job.kind == "storeupdate")
    {
        /* The store's own update: downloaded and checked, it goes to the installer. */
        store_dl_asked_ = false;
        engine().acknowledge();
        std::string why;
        if (done && update_store(why))
        {
            store_updating_ = true;
            store_upd_t_ = 0;
            store_upd_poll_ = 0;
            store_note_ = tr("Downloaded. The store closes, updates itself and opens again.");
            store_note_bad_ = false;
            play(int(Sfx::Install));
        }
        else
        {
            store_note_ = done ? why : job.error;
            store_note_bad_ = true;
            if (tab_ != Updates || page_open_) toast(store_note_, true);
            play(int(Sfx::Error));
        }
        return;
    }
    if (take_manage_result(job)) return; /* Move, New Title ID, Delete: said in Storage */
    if (job.kind == "smpget")
    {
        /* Get ShadowMountPlus: saved and chosen, then loaded the one way that's safe (the launcher,
         * with the store closed). */
        engine().acknowledge();
        if (done)
        {
            play(int(Sfx::Complete));
            start_reload_smp(false);
            settings_note_ = job.note + " " + (settings_note_bad_ ? settings_note_ : std::string(tr("Closing the store for a moment while it starts\xE2\x80\xA6")));
        }
        else
        {
            settings_note_ = job.error;
            settings_note_bad_ = true;
            play(int(Sfx::Error));
        }
        return;
    }
    if (job.kind == "bench")
    {
        play(int(done ? Sfx::Complete : Sfx::Error));
        engine().acknowledge();
        return;
    }
    const App *a = find(job.app_id);
    const std::string name = a ? a->name : job.app_id;
    if (done)
    {
        play(int(Sfx::Complete));
        if (job.kind == "install") /* Downloads lists it */
            finished(job.app_id, 0, job.installed_version.empty() ? std::string(tr("Installed")) : trf("Installed {version}", {{"version", job.installed_version}}));
        const std::string pre = std::string(job.kind == "setup" ? tr("Game files are ready.") : tr("Installed.")) + " ";
        std::string full;
        bool warn = false;
        if (!job.note.empty())
            full = job.note;
        else if (job.kind == "delete")
            full = job.home == 2   ? tr("Deleted. Its folder and everything in it are gone, and ShadowMountPlus took it off your home screen.")
                   : job.home == 3 ? tr("Deleted. Its folder and everything in it are gone. Its tile comes off your home screen once the store closes.")
                                   : tr("Deleted. Its folder and everything in it are gone. If its tile is still on your home screen, delete it there.");
        else if (job.kind == "install" && a && !a->manual.empty())
        {
            full = pre + tr("There's one more step before it plays: About has it.");
            warn = true;
        }
        /* ShadowMountPlus 1.7 adds nothing while an app is open, and the store is one: opening it closes
         * the store, and the launcher waits for the tile, then opens it. */
        else if (job.kind == "install" && a && !game_ready(*a))
            full = pre + tr("Easy Setup is next: it needs your own copy.");
        else if (job.home == 2 || job.home == 1)
            full = pre + trf("Press {button}: the store closes, ShadowMountPlus puts it on your home screen, and it opens.",
                             {{"button", a && tall(*a) ? tr("Play") : trc("button", "Open")}});
        else
            full = pre + tr("Start ShadowMountPlus to see it on your home screen, or choose its file in Settings > ShadowMountPlus and the store starts it.");
        say(job.app_id, full, job.kind == "delete" ? trf("{name} is gone", {{"name", name}}) : job.kind == "setup" ? trf("{name} is ready to play", {{"name", name}}) : trf("{name} is installed", {{"name", name}}), false, warn);
        engine().acknowledge();
        if (job.kind != "setup") return;
        /* More files chosen for this game: on to the next, one after another. */
        chosen_.erase(job.app_id + "/" + job.slot);
        if (a)
            for (const Slot &sl : a->slots)
                if (chosen_.count(a->id + "/" + sl.key))
                {
                    const std::string keep = notice_;
                    press_setup(*a);
                    notice_ = keep;
                    break;
                }
        return;
    }
    if (!queue_now_.empty() && job.app_id == queue_now_) queue_failed_.push_back(job.app_id); /* Update All counts it */
    if (job.clash || job.source_moved)
    {
        /* Nothing was written: another app has the game's title ID, or where it downloads from changed.
         * The question comes up over its page when that's open; otherwise it waits in Downloads (the
         * download is kept for the answer) and the rest go on. */
        engine().acknowledge();
        if (!a) { toast(job.error, true); play(int(Sfx::Error)); return; }
        if (!page_open_ || page_id_ != job.app_id || modal_open())
        {
            Finished f{job.app_id, 2, job.clash ? tr("Needs your answer: another app has its title ID") : tr("Needs your answer: where it downloads from changed"), job};
            finished_.erase(std::remove_if(finished_.begin(), finished_.end(), [&](const Finished &x) { return x.id == job.app_id; }), finished_.end());
            finished_.insert(finished_.begin(), f);
            toast(trf("{name} needs your answer. Downloads shows it.", {{"name", name}}), true);
            play(int(Sfx::Error));
            return;
        }
        if (job.clash) { clash_ = true; clash_t_ = 0; clash_job_ = job; clash_sel_ = 0; }
        else { moved_ = true; moved_t_ = 0; moved_job_ = job; moved_sel_ = 1; /* Cancel first: the new place is the player's to trust */ }
        notice_.clear();
        play(int(Sfx::Open));
        return;
    }
    if (job.cancelled)
    {
        finished(job.app_id, 1, tr("Cancelled"));
        say(job.app_id, job.error, trf("Cancelled {name}", {{"name", name}}), false, false);
        play(int(Sfx::Back));
        engine().acknowledge();
        return;
    }
    const std::string why = engine().storage_lost() ? std::string(tr(kStorageLost)) : job.error; /* not each file it couldn't write */
    if (job.kind == "install") finished(job.app_id, 1, why);
    say(job.app_id, why, job.kind == "install" ? trf("{name} didn't install. Downloads says why.", {{"name", name}}) : name + ": " + why, true, false);
    play(int(Sfx::Error));
    engine().acknowledge();
}

/* Back from a game that wouldn't open: its page, saying why (once). */
void Store::take_failure()
{
    open_checked_ = true;
    std::string id;
    unsigned result = 0;
    if (!open_game_failure(id, result)) return;
    char code[16];
    std::snprintf(code, sizeof code, "0x%08X", result);
    const App *a = find(id);
    if (!a)
    {
        /* An app the store didn't install, opened from Storage. */
        std::string name = id;
        for (const ConsoleApp &c : engine().console_apps())
            if (c.title_id == id) name = c.name;
        go_tab(Settings, 1);
        open_sub(SetSmp);
        settings_note_ = trf("{name} didn't open ({code}), and ShadowMountPlus didn't add it to your home screen in time. "
                        "Press Refresh the Home Screen, then try again.", {{"name", name}, {"code", code}});
        settings_note_bad_ = true;
        return;
    }
    open(id);
    /* Most often it isn't on the home screen yet: ShadowMountPlus is asked to add it now (and again in
     * a moment), rather than the player going to Settings for it. */
    std::string why;
    const int home = refresh_smp(why); /* asks a running one; never starts one */
    if (home == 2) smp_scan_later();
    if (home == 2)
        notice_ = trf("{name} didn't open ({code}), and ShadowMountPlus didn't add it to your home screen in time. "
                      "Try again, or close the store and look for its tile.", {{"name", a->name}, {"code", code}});
    else if (home > 0)
        notice_ = trf("{name} didn't open ({code}), and ShadowMountPlus wasn't running to add it to your home screen in time. "
                      "Try again, or close the store and look for its tile.", {{"name", a->name}, {"code", code}});
    else
        notice_ = trf("{name} didn't open ({code}).", {{"name", a->name}, {"code", code}}) + " " +
                  (why.empty() || why == tr("ShadowMountPlus isn't running, and no file is chosen to start it.") || why.find("no file is chosen") != std::string::npos
                       ? std::string(tr("ShadowMountPlus isn't running. Choose its file in Settings > ShadowMountPlus, and the store starts it when you play."))
                       : why);
    notice_bad_ = true;
}

/* What the site said: a code redeemed, logs sent. */
void Store::take_answers()
{
    std::string msg, app;
    int st = engine().redeem_state(msg, app);
    if (st == 2 || st == 3)
    {
        /* In the keypad, or on Redeem a Code when the keypad was closed while it was checking. */
        engine().redeem_ack();
        redeem_note_ = msg;
        redeem_note_bad_ = st == 3;
        if (keypad_ && key_view_ == 1)
        {
            key_msg_ = msg;
            key_bad_ = st == 3;
            key_view_ = st == 2 ? 2 : 0;
            key_app_ = app;
            key_done_sel_ = st == 2 && find(app) ? 0 : 1;
            if (st == 2) key_digits_.clear();
        }
        play(int(st == 2 ? Sfx::Complete : Sfx::Error));
    }
    msg.clear();
    st = engine().logs_state(msg);
    if (st == 2 || st == 3)
    {
        engine().logs_ack();
        if (logs_ && logs_view_ == 1)
        {
            logs_view_ = st;
            logs_result_ = msg;
            logs_sel_ = st == 2 ? 2 : 3; /* Done, or Send again */
        }
        else
            toast(msg, st == 3);
        play(int(st == 2 ? Sfx::Complete : Sfx::Error));
    }
    /* A phone linked while Link a Phone is open: said straight away. */
    const bool there = booted_ && tab_ == Settings && sub_ == SetLink && !page_open_;
    const LinkInfo li = engine().link_info();
    if (li.known)
    {
        if (link_devices_ != std::size_t(-1) && li.devices.size() > link_devices_ && there)
        {
            toast(trf("Linked {device}", {{"device", li.devices.back().label}}));
            play(int(Sfx::Complete));
        }
        link_devices_ = li.devices.size();
    }
    /* The site is asked every few seconds only while that's on screen. */
    engine().link_screen(there);
}

/* Something of the store's own is starting as it closes: a game, ShadowMountPlus, the store's update.
 * 0 the store closes now, 1 nothing else while it waits, 2 nothing's starting. */
int Store::tick_leaving(float dt)
{
    if (opening_)
    {
        opening_t_ += dt;
        opening_poll_ -= dt;
        if (opening_poll_ <= 0)
        {
            opening_poll_ = 0.15f;
            const int s = open_game_state();
            if (s > 0 && !open_card_.on) return 0;
            if (s > 0) open_card_.ready = true; /* it closes below, once the screen can be read */
            if (s < 0 || (opening_t_ > 10.f && !open_card_.ready))
            {
                if (s == 0) open_game_cancel();
                opening_ = false;
                const bool game = open_card_.on;
                open_card_.on = false;
                const std::string why = game ? tr("The launcher didn't start, so the game wasn't opened. Check that your payload loader (etaHEN or elfldr) is running, then try again.")
                                             : tr("The launcher didn't start, so nothing happened. Check that your payload loader (etaHEN or elfldr) is running, then try again.");
                if (page_open_) { notice_ = why; notice_bad_ = true; }
                else if (opening_lib_ && tab_ == Settings) { lib_note_ = why; lib_note_bad_ = true; }
                else if (tab_ == Settings) { settings_note_ = why; settings_note_bad_ = true; }
                else toast(why, true);
                opening_lib_ = false;
                play(int(Sfx::Error));
            }
        }
        /* Up a second when it's being added to the home screen, half one otherwise. */
        if (opening_ && open_card_.ready && opening_t_ >= (open_card_.home == 0 ? 1.1f : 0.5f)) return 0;
        if (opening_) return 1;
    }
    if (store_updating_)
    {
        store_upd_t_ += dt;
        store_upd_poll_ -= dt;
        if (store_upd_poll_ <= 0)
        {
            store_upd_poll_ = 0.15f;
            const int s = update_store_state();
            if (s > 0) return 0;
            if (s < 0 || store_upd_t_ > 10.f)
            {
                if (s == 0) update_store_cancel();
                store_updating_ = false;
                store_note_ = tr("The installer didn't start, so nothing changed. Check that your payload loader is running, then try again.");
                store_note_bad_ = true;
                play(int(Sfx::Error));
            }
        }
        if (store_updating_) return 1;
    }
    return 2;
}

/* ---- The buttons --------------------------------------------------------------------------- */

bool Store::update(const pad::State &p, float dt)
{
    /* Animations step at most a 30th of a second: a slow frame (a page's art arriving, a sound
     * starting) slows them for that frame instead of making them jump. */
    dt = std::min(dt, 1.f / 30.f);
    const bool stay = step(p, dt);
    /* What eases on its own, whichever screen has the buttons. */
    tick_look(dt);
    trim_art();
    badge_n_ = nav_badge();
    side_t_ = prefs_.reduced_motion ? (side_ ? 1.f : 0.f) : std::clamp(side_t_ + (side_ ? dt : -dt) * 5.f, 0.f, 1.f);
    return stay;
}

bool Store::step(const pad::State &p, float dt)
{
    prev_ = held_;
    held_ = p.buttons;
    /* The left stick moves like the D-pad. */
    if (p.left_x < -20000) held_ |= pad::BtnLeft;
    if (p.left_x > 20000) held_ |= pad::BtnRight;
    if (p.left_y < -20000) held_ |= pad::BtnUp;
    if (p.left_y > 20000) held_ |= pad::BtnDown;
    time_ += dt;
    sync_catalog();
    inst_tick();
    watch_usb();

    if (!booted_)
    {
        /* The sound starts once the first frames are out of the way, kBootLead in: started on the very
         * first frame, its start was sometimes cut off. */
        if (!boot_sound_started_ && boot_t_ >= kBootLead)
        {
            boot_sound_started_ = true;
            if (prefs_.boot_sound && sounds_on_ && gfx_)
                porpoise::sound::play_wav_jingle(gfx_->asset_dir() + "/sounds/boot.wav");
        }
        boot_t_ += dt;
        /* The boot plays at least through its logo, its name and "Loading the Store", and stays
         * while the catalog loads. Then the logo flies up into the bar (fly_t_) and the store comes in
         * under it, 0.3 s into the flight (ent_t_). */
        if (boot_t_ > 3.5f + kBootLead && (!catalog_.apps.empty() || !engine().loading()))
        {
            booted_ = true;
            fly_t_ = prefs_.reduced_motion ? 9.f : 0.f;
            ent_t_ = prefs_.reduced_motion ? 99.f : -0.3f;
        }
        return !(pressed(pad::BtnCircle) && boot_t_ > 0.5f && catalog_.apps.empty() && !engine().loading());
    }
    /* The flight, the entrance, and icons on their way to Downloads. */
    fly_t_ = std::min(9.f, fly_t_ + dt);
    ent_t_ = std::min(99.f, ent_t_ + dt);
    enter_t_ = clamp01(ent_t_ / 2.5f); /* What's New waits for it */
    for (Fly &fl : flies_)
    {
        const bool was = fl.t < 0.75f;
        fl.t += dt;
        if (was && fl.t >= 0.75f) dl_pulse_ = 1;
    }
    flies_.erase(std::remove_if(flies_.begin(), flies_.end(), [](const Fly &fl) { return fl.t > 0.8f; }), flies_.end());
    dl_pulse_ = std::max(0.f, dl_pulse_ - dt * 1.6f);
    /* The section chosen in Customization, once the catalog is in. */
    if (!start_applied_ && !catalog_.apps.empty())
    {
        start_applied_ = true;
        const auto order = tab_order();
        if (tab_ == Discover && prefs_.start_tab != Discover && std::find(order.begin(), order.end(), prefs_.start_tab) != order.end())
        {
            tab_ = prefs_.start_tab;
            flow_new_ = true;
        }
    }
    toast_t_ += dt;
    page_t_ = approach(page_t_, page_open_ ? 1.f : 0.f, dt, 9.f);
    open_t_ = std::min(9.f, open_t_ + dt);   /* the page coming in, in seconds */
    close_t_ = std::min(9.f, close_t_ + dt); /* and the sections coming back after it */
    notes_t_ = prefs_.reduced_motion ? (notes_open_ ? 1.f : 0.f) : std::clamp(notes_t_ + (notes_open_ ? dt : -dt) * 5.f, 0.f, 1.f);
    tab_t_ = std::min(1.f, tab_t_ + dt * 3.2f);
    /* A game's page: ShadowMountPlus asked again every few seconds while it isn't green, so starting
     * it shows without leaving the page. */
    if (page_open_ || easy_)
    {
        smp_ask_t_ += dt;
        std::string v;
        if (smp_ask_t_ > 4.f && engine().smp_state(v) != 1)
        {
            smp_ask_t_ = 0;
            engine().ask_smp();
        }
    }

    if (const int go = tick_leaving(dt); go != 2) return go != 0;

    /* Installed from the copy built into an installer that couldn't reach GitHub: the newest version,
     * straight away, as soon as the store has found it. */
    std::string v;
    if (engine().take_auto_update(v))
    {
        picker_ = confirm_ = vers_ = vers_ask_ = easy_ = false; /* a question about an app stays */
        page_open_ = notes_open_ = false;
        side_ = SideNone;
        if (tab_ != Updates) go_tab(Updates, 1);
        dl_key_.clear();
        dl_at_ = 0;
        start_store_update();
        if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
        if (!store_note_bad_)
            store_note_ = trf("Getting the newest version, {version}, for you. The store closes, updates itself and opens again.", {{"version", v}});
        return true;
    }
    /* Back from Refresh Home Screen: how it went (once). */
    if (!refresh_checked_)
    {
        refresh_checked_ = true;
        std::string what;
        if (refresh_result(what)) toast(what);
    }
    if (!open_checked_ && !catalog_.apps.empty()) take_failure();
    take_job();
    tick_queue(); /* the next download, once nothing else is going */
    take_answers();
    take_link_actions(); /* what a linked phone sent */
    tick_auto_update();
    tick_clear();
    if ((prefs_sync_t_ -= dt) <= 0) { prefs_sync_t_ = 1; sync_phone_prefs(); }
    check_setup(dt); /* a store installed just now: what's missing, once */
    check_news();
    if (!lost_told_ && engine().storage_lost())
    {
        /* The console's storage gone mid-session (ShadowMountPlus restarted while the store was open):
         * said once, over everything. */
        lost_told_ = true;
        lost_ = true;
        lost_t_ = 0;
        play(int(Sfx::Error));
    }

    /* Whatever's over everything else has the buttons. */
    if (lost_) return update_lost(dt);
    if (picker_ && !kb_) return update_picker(dt); /* Files' keyboard (a name) is over it */
    if (sheet_) return update_sheet(dt);
    if (mng_) return update_manage(dt);
    if (drv_menu_) return update_drive_menu(dt);
    if (lang_open_) return update_language(dt);
    if (panel_) return update_panel(dt);
    if (keypad_) return update_keypad(dt);
    if (kb_) return update_keyboard(dt);
    if (logs_) return update_logs(dt);
    if (clash_) return update_clash(dt);
    if (moved_) return update_moved(dt);
    if (vers_) return update_versions(dt);
    if (confirm_) return update_confirm(dt);
    build_home();
    if (update_side(dt)) return true;
    if (easy_) return update_easy(dt);

    /* Options (the button): Downloads, from anywhere. */
    if (pressed(pad::BtnOptions) && !notes_open_ && (tab_ != Updates || page_open_))
    {
        show_download("");
        return true;
    }
    if (page_open_)
    {
        if (const App *a = find(page_id_)) update_page(dt, *a);
        else close();
        return true;
    }
    if (pressed(pad::BtnR3) && !sub_page()) { open_find(); return true; }
    if (!sub_page() && (pressed(pad::BtnL1) || pressed(pad::BtnR1)))
    {
        const auto order = tab_order();
        const int n = int(order.size()), at = std::min(n - 1, int(std::find(order.begin(), order.end(), tab_) - order.begin()));
        const int to = std::clamp(at + (pressed(pad::BtnR1) ? 1 : -1), 0, n - 1);
        if (to != at) go_tab(order[std::size_t(to)], to > at ? 1 : -1);
        return true;
    }
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    const int moves = (r ? 1 : 0) - (l ? 1 : 0);
    switch (tab_)
    {
    case AllApps: update_catalog(dt, moves, u, d); break;
    case Library: update_shelf(dt, moves, u, d); break;
    case Updates: update_downloads40(dt, u, d); break;
    case Settings: update_settings40(dt, l, r, u, d); break;
    default: update_home(dt, moves, u, d); break;
    }
    return true;
}

/* "Uninstall?": Cancel, Delete; or, for a game whose saves the store knows, Cancel, Keep My Saves,
 * Delete Everything. */
bool Store::update_confirm(float dt)
{
    confirm_t_ = std::min(1.f, confirm_t_ + dt * 5.f);
    const App *a = find(page_id_);
    const bool saves = a && !a->saves.empty();
    if (saves != confirm_saves_)
    {
        /* The catalog changed under it (the choices with it): back to Cancel. */
        confirm_saves_ = saves;
        confirm_sel_ = 0;
    }
    const int last = saves ? 2 : 1;
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const int sel = std::clamp(confirm_sel_ + (r ? 1 : 0) - (l ? 1 : 0), 0, last);
    if (sel != confirm_sel_) { confirm_sel_ = sel; play(int(Sfx::Move)); }
    if (saves && pressed(pad::BtnTriangle))
    {
        backup_first_ = !backup_first_; /* Back up its saves first */
        play(int(Sfx::Select));
    }
    if (pressed(pad::BtnCircle) || (pressed(pad::BtnCross) && confirm_sel_ == 0))
    {
        confirm_ = false;
        play(int(Sfx::Back));
    }
    else if (pressed(pad::BtnCross))
    {
        confirm_ = false;
        const bool keep = saves && confirm_sel_ == 1, first = saves && !keep && backup_first_ && engine().saves_here(page_id_);
        const bool ok = engine().remove(page_id_, keep, first);
        if (ok) { notice_.clear(); page_at_ = 0; }
        play(int(ok ? Sfx::Install : Sfx::Error));
    }
    return true;
}

/* ---- The hints along the bottom --------------------------------------------------------------- */

/* A popup's own, from what's on top. */
std::vector<Store::Hint> Store::popup_hints() const
{
    std::vector<Hint> h;
    auto cross = [&](const std::string &s) { h.push_back({0, Ico::BtnCross, s}); };
    auto square = [&](const std::string &s) { h.push_back({1, Ico::BtnSquare, s}); };
    auto circle = [&](const std::string &s) { h.push_back({2, Ico::BtnCircle, s}); };
    auto triangle = [&](const std::string &s) { h.push_back({3, Ico::BtnTriangle, s}); };
    if (lost_) { cross(tr("OK")); return h; }
    if (kb_)
    {
        cross(tr("Type"));
        circle(kb_mode_ == 0 ? tr("Done") : tr("Back")); /* a source or a report: Done is on the keyboard */
        return h;
    }
    if (picker_)
    {
        if (files_menu_) { cross(tr("Choose")); circle(tr("Back")); return h; }
        const FsEntry *e = picker_col_ == 1 && picker_sel_ >= 0 && picker_sel_ < int(entries_.size()) ? &entries_[std::size_t(picker_sel_)] : nullptr;
        const bool special = e && (e->path == kPhoneChoice || e->path == kUseFolder || e->path == kUpFolder);
        const bool own = std::size_t(picker_place_) < look_kind_.size() && look_kind_[std::size_t(picker_place_)] != 0;
        if (picker_mode_ == 2)
        {
            if (e) cross(e->path == kUpFolder ? tr("Back") : e->is_dir ? tr("Open") : tr("Options"));
            triangle(tr("Options"));
        }
        else if (picker_col_ == 0) cross(tr("Open"));
        else if (e) cross(e->is_dir && !special ? tr("Open") : tr("Choose"));
        if (picker_col_ == 0 && own) square(look_kind_[std::size_t(picker_place_)] == 1 ? tr("Unpin") : tr("Pin"));
        else if (picker_col_ == 1 && e && e->is_dir && !special) square(dir_pinned(e->path) ? tr("Unpin Folder") : tr("Pin Folder"));
        else if (picker_col_ == 1 && (picker_path_ != picker_root_ || own)) square(dir_pinned(picker_path_) ? tr("Unpin This Folder") : tr("Pin This Folder"));
        circle(tr("Back"));
        return h;
    }
    if (sheet_) { cross(tr("Choose")); circle(tr("Close")); return h; }
    if (mng_) { cross(tr("Choose")); circle(mng_stage_ == 0 || mng_direct_ ? tr("Close") : tr("Back")); return h; }
    if (drv_menu_ || lang_open_) { cross(tr("Choose")); circle(tr("Back")); return h; }
    if (panel_)
    {
        cross(panel_ == PanelPlace ? tr("Install Here") : panel_ == PanelNews ? tr("Got It") : panel_ == PanelUpload ? tr("Close") : panel_ == PanelDev ? tr("Open") : tr("Choose"));
        if (panel_ == PanelSetup) triangle(tr("Check Again"));
        circle(tr("Close"));
        return h;
    }
    if (keypad_)
    {
        if (key_view_ != 1) cross(key_view_ == 2 ? tr("Choose") : tr("Press"));
        circle(key_view_ == 0 ? tr("Cancel") : tr("Close"));
        return h;
    }
    if (logs_)
    {
        if (logs_view_ != 1) cross(tr("Choose"));
        circle(logs_view_ == 2 ? tr("Close") : tr("Cancel"));
        return h;
    }
    if (vers_ && !vers_ask_)
    {
        int state = 0;
        if (const App *a = find(vers_app_); a && !version_rows(*a, state).empty()) cross(tr("Install"));
        circle(tr("Close"));
        return h;
    }
    cross(tr("Choose")); /* a question: clash_, moved_, confirm_, vers_ask_ */
    if (confirm_ && confirm_saves_ && !clash_ && !moved_ && !vers_) triangle(tr("Back Up Its Saves First"));
    circle(tr("Cancel"));
    return h;
}

/* What the buttons do on an app's tile. */
void Store::app_hints(std::vector<Hint> &h, const App &a) const
{
    h.push_back({0, Ico::BtnCross, tall(a) ? tr("Game Page") : tr("App Page")});
    if (!a.soon) h.push_back({1, Ico::BtnSquare, tr("Options")});
    if (can_start(a)) h.push_back({3, Ico::BtnTriangle, primary_word(a)});
}

std::vector<Store::Hint> Store::section_hints()
{
    std::vector<Hint> h;
    auto cross = [&](const std::string &s) { h.push_back({0, Ico::BtnCross, s}); };
    const Hint search{4, Ico::BtnStick, tr("Search")};
    if (page_open_)
    {
        const App *a = find(page_id_);
        const App *t = a;
        if (a && page_rel_ >= 0)
        {
            t = nullptr;
            const auto rows = related_rows(*a);
            if (page_rel_ < int(rows.size()) && !rows[std::size_t(page_rel_)].apps.empty())
                t = rows[std::size_t(page_rel_)].apps[std::size_t(std::clamp(page_rel_col_, 0, int(rows[std::size_t(page_rel_)].apps.size()) - 1))];
        }
        const std::string word = a && !a->soon && page_rel_ < 0 && page_at_ == 0 ? primary_word(*a) : page_rel_ < 0 && page_at_ == 1 ? std::string(tr("Options")) : std::string(trc("button", "Open"));
        cross(word);
        if (t && !t->soon) h.push_back({1, Ico::BtnSquare, tr("Options")});
        h.push_back({2, Ico::BtnCircle, tr("Back")});
        return h;
    }
    const App *a = find(focus_id_);
    if ((tab_ == Discover || tab_ == AllApps) && catalog_.apps.empty())
    {
        if (no_catalog()) cross(tr("Try Again"));
    }
    else if (tab_ == Discover)
    {
        const Shelf *s = home_row_ >= 0 && home_row_ < int(shelves_.size()) ? &shelves_[std::size_t(home_row_)] : nullptr;
        const App *t = home_app();
        if (s && t)
        {
            app_hints(h, *t);
            if (!s->coll.empty())
            {
                /* A collection's row: Triangle shows the whole of it. */
                h.erase(std::remove_if(h.begin(), h.end(), [](const Hint &x) { return x.icon == Ico::BtnTriangle; }), h.end());
                h.push_back({3, Ico::BtnTriangle, tr("Collection")});
            }
        }
        else if (s) cross(trc("button", "Open"));
        h.push_back(search);
    }
    else if (tab_ == AllApps)
    {
        const auto &list = cat_apps();
        const App *t = !cat_chips_ && cat_at_ < int(list.size()) ? list[std::size_t(cat_at_)] : nullptr;
        if (cat_chips_) cross(tr("Choose"));
        else if (t) app_hints(h, *t);
        else cross(trc("button", "Open"));
        if (!search_.empty() || !cat_console_.empty() || cat_new_) h.push_back({2, Ico::BtnCircle, tr("Clear")});
        h.push_back(search);
    }
    else if (tab_ == Library)
    {
        if (a && !lib_key_.empty()) app_hints(h, *a);
        else cross(tr("Open the Catalog"));
        h.push_back(search);
    }
    else if (tab_ == Updates)
    {
        const auto &rows = dl_rows();
        if (rows.empty()) cross(tr("Open the Catalog"));
        else
        {
            const DlRow &r = rows[std::size_t(std::clamp(dl_at_, 0, int(rows.size()) - 1))];
            const bool sure = dl_ask_ == r.id;
            cross(r.kind == DlRow::All ? tr("Update All") : r.kind == DlRow::Store || r.kind == DlRow::Update ? trc("button", "Update")
                  : r.kind == DlRow::Going && engine().job().kind == "setup" ? trc("button", "Open")
                  : r.kind == DlRow::Going || r.kind == DlRow::Waiting ? (sure ? tr("Press Again to Cancel") : tr("Cancel")) : trc("button", "Open"));
            if (find(r.id)) h.push_back({1, Ico::BtnSquare, tr("Options")});
        }
        h.push_back({3, Ico::BtnTriangle, tr("Check for Updates")});
    }
    else if (sub_ == SetStorage)
    {
        const bool some = !console_list().empty();
        if (con_select_)
        {
            if (some) cross(tr("Mark"));
            h.push_back({1, Ico::BtnSquare, tr("Options")});
            h.push_back({2, Ico::BtnCircle, tr("Stop Choosing")});
        }
        else
        {
            cross(tr("Options"));
            h.push_back({2, Ico::BtnCircle, tr("Back")});
        }
    }
    else
    {
        if (sub_lists())
        {
            const auto rows = set_rows(sub_);
            const auto at = set_spot_.find(sub_);
            if (!rows.empty())
            {
                const SetRow &r = rows[std::size_t(std::clamp(at == set_spot_.end() ? 0 : at->second.at, 0, int(rows.size()) - 1))];
                if (r.kind == SetRow::Choice || r.kind == SetRow::Level) h.push_back({0, Ico::BtnPad, tr("Change")});
                else cross(r.kind == SetRow::Go ? trc("button", "Open") : r.kind == SetRow::Switch ? (r.value ? tr("Turn Off") : tr("Turn On")) : tr("Choose"));
                if (r.kind == SetRow::Level) cross(r.value ? tr("Turn Off") : tr("Turn On"));
                if (r.id == SetHomeRow)
                {
                    h.clear();
                    cross(home_moving_ ? tr("Done") : r.value ? tr("Hide") : tr("Show"));
                    h.push_back({1, home_moving_ ? Ico::BtnPad : Ico::BtnSquare, tr("Move")});
                }
            }
        }
        else if (sub_ == SetFiles) cross(drv_col_ ? tr("Options") : trc("button", "Open"));
        else if (sub_ == SetAbout) cross(tr("What's New"));
        else if (sub_ == SetLink) cross(tr("Choose"));
        if (sub_ != SetNone) h.push_back({2, Ico::BtnCircle, tr("Back")});
        else h.push_back(search);
    }
    return h;
}

/* ---- The frame ---------------------------------------------------------------------------------- */

void Store::draw_boot(Gfx &gfx)
{
    /* The aurora lights up out of black, the logo builds itself (arrow, bowl, leg, each with a note),
     * the name comes in under it, then "Loading the Store" while the catalog loads. */
    gfx.panel(0, 0, gfx.design_w(), gfx.design_h(), C(0x000000), 1.f, 0);
    draw_aurora(gfx, prefs_.reduced_motion ? 1.f : ease_out(clamp01((boot_t_ - kBootLead - 0.06f) / 1.2f)));
    draw_brand(gfx);
}

void Store::draw_section(Gfx &gfx)
{
    switch (tab_)
    {
    case AllApps: draw_catalog(gfx); break;
    case Library: draw_shelf(gfx); break;
    case Updates: draw_downloads40(gfx); break;
    case Settings: draw_settings40(gfx); break;
    default: draw_home(gfx); break;
    }
}

void Store::draw(Gfx &gfx)
{
    ++frame_no_;
    /* How large everything is: on a larger page, the same things are smaller. */
    static const float wide[3] = {2400, 2133.3333f, 1920};
    canvas_w = wide[std::clamp(prefs_.ui_size, 0, 2)];
    canvas_h = canvas_w * 0.5625f;
    gfx.set_design(canvas_w);
    /* The fonts the language needs: Japanese, Chinese, Korean or Arabic letters, and Onest for Russian
     * and Vietnamese. Made on a worker when the language changes, swapped in when ready. */
    static const std::string names = language_names();
    gfx.set_cjk_font(fallback_font(), names);
    gfx.set_theme_fonts(latin_fonts());
    gfx.set_rtl(language_rtl());
    if (!booted_)
    {
        draw_boot(gfx);
        return;
    }
    /* Out of the boot: its lights turn into the store's own background. */
    const float fly = clamp01(fly_t_ / 0.9f);
    if (fly < 1) draw_aurora(gfx, 1.f);
    draw_backdrop(gfx, ease_out(fly));

    /* The section, moving aside as another comes in or a page opens over it. */
    const StoreUnder su = store_under();
    const float t = ease_out(tab_t_), in = ease_out(ent(0.15f, 0.7f));
    under_dx_ = (1 - t) * (prefs_.reduced_motion ? 0.f : 60.f) * float(tab_dir_) + su.dx;
    under_a_ = t * su.a * in;
    if (under_a_ > 0.003f)
    {
        gfx.set_layer(under_dx_, 0, under_a_);
        draw_section(gfx);
        gfx.set_layer();
    }
    draw_page(gfx);

    /* The bar: the sections, or Back on a page. It comes down as the store opens. */
    const float bar = ease_out(ent(0.35f, 0.7f)), foot = ease_out(ent(0.5f, 0.7f));
    const float back = sub_page() ? 1.f : ease_out(page_t_);
    if (back < 0.997f)
    {
        gfx.set_layer(0, -44 * (1 - bar), bar * (1 - back));
        draw_nav(gfx);
        gfx.set_layer();
    }
    if (back > 0.003f) draw_back_pill(gfx, back);
    if (back > 0.003f) draw_clock(gfx, back);
    draw_brand(gfx);
    draw_flies(gfx);
    const bool popup = modal_open();
    gfx.set_layer(0, 60 * (1 - foot), foot);
    foot_fade(gfx, 1.f);
    if (!popup) draw_foot(gfx, section_hints(), !page_open_ && !sub_page());
    gfx.set_layer();

    /* What's over it. */
    if (const App *a = find(page_id_); a && page_open_) draw_about_sheet(gfx, *a);
    draw_easy(gfx);
    draw_sides(gfx);
    draw_drive_menu(gfx);
    draw_language(gfx);
    draw_picker(gfx);
    draw_confirm(gfx);
    draw_clash(gfx);
    draw_moved(gfx);
    draw_versions(gfx);
    draw_sheet(gfx);
    draw_manage(gfx);
    draw_panel(gfx);
    draw_keypad(gfx);
    draw_logs(gfx);
    draw_keyboard(gfx);
    draw_lost(gfx);
    if (popup && panel_ != PanelSetup) draw_foot(gfx, popup_hints(), false);
    draw_toast(gfx);
    draw_open_card(gfx); /* over everything: the store is about to close */
}

/* ---- An icon's flight to Downloads ------------------------------------------------------------- */

void Store::launch_fly(const App &a)
{
    if (prefs_.reduced_motion) { dl_pulse_ = 1; return; }
    Fly f;
    f.id = a.id;
    auto it = icon_at_.find(a.id);
    if (it != icon_at_.end() && frame_no_ - it->second.frame <= 3 && it->second.s > 4)
    {
        f.x = it->second.x;
        f.y = it->second.y;
        f.s = it->second.s;
    }
    else
    {
        f.s = 160;
        f.x = canvas_w / 2 - f.s / 2;
        f.y = canvas_h / 2 - f.s / 2;
    }
    /* Several at once (Update All): one after another, a moment apart. */
    int waiting = 0;
    for (const Fly &o : flies_) waiting += o.t < 0.05f ? 1 : 0;
    f.t = -0.08f * float(waiting);
    flies_.push_back(f);
}

void Store::draw_flies(Gfx &gfx)
{
    /* Up in an arc to Downloads in the bar, shrinking, a faint trail behind; its number lights up as it
     * lands. */
    const float tx = dl_pill_x_ + 24, ty = 72;
    for (const Fly &f : flies_)
    {
        const App *a = f.t > 0 ? find(f.id) : nullptr;
        if (!a) continue;
        const float shape = tall(*a) && !a->cover_file.empty() ? 1.5f : 1.f;
        for (int ghost = 2; ghost >= 0; --ghost)
        {
            const float p = clamp01((f.t - 0.035f * float(ghost)) / 0.75f);
            if (p <= 0) continue;
            const float e = p < 0.5f ? 4 * p * p * p : 1 - std::pow(-2 * p + 2, 3.f) / 2, v = 1 - e;
            const float sx = f.x + f.s / 2, sy = f.y + f.s * shape / 2, cx = (sx + tx) / 2, cy = std::min(sy, ty) - 180;
            const float x = v * v * sx + 2 * v * e * cx + e * e * tx, y = v * v * sy + 2 * v * e * cy + e * e * ty;
            const float s = f.s + (30 - f.s) * e;
            const float al = (p > 0.82f ? (1 - p) / 0.18f : 1.f) * (ghost == 0 ? 1.f : 0.22f / float(ghost));
            draw_art(gfx, *a, x - s / 2, y - s * shape / 2, s, s * shape, std::max(4.f, 12 * s / 212), al);
        }
    }
}
} // namespace recomp
