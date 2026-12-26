/* RecompStore - the app's screens and state.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "porpoise_pad.hpp"
#include "store_engine.hpp"
#include "store_i18n.hpp"
#include "store_prefs.hpp"
#include "store_look.hpp"
#include "ui_gfx.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace recomp
{
/* (1.0.8) What chosen_ holds for a Title Update the store downloads itself: never a path. */
constexpr const char *kDownloadChoice = "\x01" "download";
/* (2.3.0) The file chooser's first row: Upload from your phone (never a path). */
constexpr const char *kPhoneChoice = "\x01" "phone";
constexpr const char *kUseFolder = "\x01" "folder"; /* (2.6) a "folder" slot's first row: the folder open now */
/* How long ago an ISO time was, in words ("" when it can't be read). */
std::string ago(const std::string &iso);
constexpr const char *kUpFolder = "\x01" "up";       /* (2.6) Files' first row below a place: back up a folder */
class Store
{
public:
    /* px_scale: screen pixels per design pixel (2 at 4K), so pictures load at the size they're drawn. */
    void start(porpoise::ui::Gfx &gfx, const std::string &data_dir, bool freed, float px_scale);
    /* false: leave the app. */
    bool update(const porpoise::pad::State &pad, float dt);
    void draw(porpoise::ui::Gfx &gfx);
    void set_display(unsigned w, unsigned h) { disp_w_ = w; disp_h_ = h; }
    /* (4.0) The time in the bar: minutes from UTC, 24 hours or 12, as the PS5 is set. */
    void set_clock(int minutes, bool h24) { tz_min_ = minutes; h24_ = h24; }

    friend struct StorePreview; /* tools/store-preview: puts the store in a state, then draws it */

private:
    /* The sections, as tab_ holds them (their numbers are kept in prefs.json): Home, the Library (what's
     * on this PS5), Downloads, Settings, and the Catalog (the whole store). */
    enum Tab { Discover = 0, Library = 1, Updates = 2, Settings = 3, AllApps = 8 };
    std::vector<int> tab_order() const;
    std::string tab_name(int kind) const;
    void go_tab(int kind, int dir);

    /* (2.0) What the player chose to keep: Settings > Customize, the favorites, menu sounds, (2.2.2)
     * the Library's views, the tabs, auto-update. /data/recompstore/prefs.json (store_prefs.cpp). */
    using Prefs = StorePrefs;
    void load_prefs();
    void save_prefs();
    bool pinned(const std::string &id) const;
    void toggle_pin(const std::string &id);

    /* What's installed, what has an update, and Update All (store_app_library.cpp). */
    std::vector<const App *> library_apps() const;  /* My Apps, in the chosen order, pins first */
    std::vector<const App *> update_apps() const;   /* installed, with an update ready */
    /* (2.1) Apps of one part of the store in the order the catalog says for it (Catalog::cat_sort). */
    void sort_apps(const std::string &category, std::vector<const App *> &apps) const;
    void sort_by(const std::string &mode, std::vector<const App *> &apps) const; /* (2.2.3) */
    /* (2.2.3) My Apps > Drives: each drive and what's at its top (read-only); a USB drive coming or
     * going while the store is open. */
    bool update_drives(float dt, bool l, bool r, bool u, bool d);
    void draw_drives(porpoise::ui::Gfx &gfx, float slide);
    void watch_usb();
    int drv_sel_ = 0;
    int drv_col_ = 0, drv_app_ = 0; /* (2.3.0) 1: the drive's apps (Cross moves one) */
    std::vector<const ConsoleApp *> drive_apps(const std::string &homebrew) const;
    std::string move_saves_app() const;
    bool mng_direct_ = false; /* (2.3.0) the sheet opened straight on Move (from Drives): Circle closes it */
    float drv_scroll_ = 0;
    unsigned usb_mask_ = 0;
    bool usb_known_ = false;
    void start_update_all();
    void tick_queue();
    std::string install_label() const; /* (2.0) where new apps install, by name */
    const std::vector<Place> &install_places_now() const;
    mutable std::vector<Place> places_now_;
    mutable float places_t_ = -1;
    /* (4.0) An app's pictures (Pic), each with when it was last drawn. */
    struct Shown
    {
        porpoise::ui::Texture *tex = nullptr;
        std::string file;
        bool wait = false;
        unsigned used = 0;
    };
    struct Art
    {
        Shown pic[7];
    };
    bool pressed(std::uint32_t bits) const { return (held_ & ~prev_ & bits) != 0; }
    bool nav(std::uint32_t bit, float &timer, float dt);
    void sync_catalog();
    const App *find(const std::string &id) const; /* a game, or a Coming soon entry */
    std::string state_of(const App &a, bool *update_ready) const;
    /* (2.2.3) What's installed and when, as the engine last said. Asking the engine for each tile
     * every frame was hundreds of file reads a frame on the PS5 (a stat and a read each), which
     * made every screen lag, worst while a download kept the drive busy. Kept until something
     * changes (the catalog, a job, the console's apps); a few stale ones looked at again each frame. */
    std::string tile_line(const App &a, bool *update_ready = nullptr) const; /* (2.2.3) */
    const std::string &inst_v(const std::string &id) const;
    long long inst_time(const std::string &id) const;
    void inst_tick();
    struct Inst
    {
        std::string v;
        long long when = -2; /* -2 not asked yet */
        float at = 0;
    };
    mutable std::map<std::string, Inst> inst_;
    unsigned long long inst_key_ = ~0ull;
    std::string inst_last_app_; /* (2.2.3) the job's app when inst_key_ was made */
    std::string version_of(const App &a) const;
    /* (2.1) Kept at an older version the player picked: that version ("" when it isn't); and a
     * newer version than the one installed is out. */
    std::string kept_at(const App &a) const;
    bool newer_out(const App &a) const;
    void open(const std::string &id);
    void close();
    void press_primary();
    void press_setup(const App &a);
    void start_store_update();
    void play(int effect);
    bool show_setup(const App &a) const;

    void open_picker(const App &a, int slot);
    void picker_go(const std::string &path);
    bool update_picker(float dt);

    void draw_backdrop(porpoise::ui::Gfx &gfx, float alpha = 1.f, bool hero = true);
    /* The boot's lights: deep navy, soft cyan and blue rising slowly through it. */
    void draw_aurora(porpoise::ui::Gfx &gfx, float alpha = 1.f);
    /* (2.7) Text in the brand gradient (#34f2e8 at the top, #377bb6 at the bottom), drawn in thin
     * slices; and the logo as the brand draws it: its mark, then "Recomp" and "Store". */
    void grad_text(porpoise::ui::Gfx &gfx, porpoise::ui::Font f, float size, float x, float cy, float alpha,
                   const std::string &s, float spacing = 0);
    void draw_wordmark(porpoise::ui::Gfx &gfx, float x, float cy, float size, float alpha, bool centre);
    /* (2.7) The way in after the boot: the logo flies up to the bar (fly_t_, seconds), then the
     * pieces come in one after another (ent_t_, seconds since they began; big when it's over). */
    float fly_t_ = 9, ent_t_ = 99;
    static constexpr float kBootLead = 0.25f; /* (2.7.1) the boot's timeline starts this far in */
    bool boot_sound_started_ = false;
    /* How far an entrance piece is in (0..1), starting delay seconds in and taking dur. */
    float ent(float delay, float dur) const;
    /* (2.7) Where each app's icon was drawn last frame (screen space): a page grows out of it, and an
     * install's icon flies from it up to Downloads. */
    struct IconAt
    {
        float x = 0, y = 0, s = 0;
        unsigned frame = 0;
    };
    std::map<std::string, IconAt> icon_at_;
    unsigned frame_no_ = 0;
    void note_icon(porpoise::ui::Gfx &gfx, const std::string &id, float x, float y, float s);
    /* (2.7.1) A page opening from the store slides in (open_t_, seconds; 9 when it didn't), the store
     * sliding away left under it; closing, the page fades and the store fades back (close_t_). */
    float open_t_ = 9, close_t_ = 9;
    bool open_over_ = false;         /* (4.0) the page came in over another page, from the right (open_side_ 1) or going back (-1) */
    float open_side_ = 1;
    struct PageSlide
    {
        float bg_dx = 0, bg_a = 1, left_dx = 0, left_a = 1, panel_dx = 0, panel_a = 1, panel_dx_was = 0;
    };
    PageSlide page_slide() const;
    struct StoreUnder
    {
        float dx = 0, a = 1;
    };
    StoreUnder store_under() const;
    struct Fly
    {
        std::string id;
        float x = 0, y = 0, s = 0, t = 0;
    };
    std::vector<Fly> flies_;
    float dl_pulse_ = 0; /* the Downloads pill's glow as an icon lands in it */
    void launch_fly(const App &a);
    void draw_flies(porpoise::ui::Gfx &gfx);
    void draw_brand(porpoise::ui::Gfx &gfx); /* (2.7) the logo and the name: building, flying, in the bar */
    void draw_page(porpoise::ui::Gfx &gfx);
    void draw_picker(porpoise::ui::Gfx &gfx);
    void draw_boot(porpoise::ui::Gfx &gfx);
    /* glow: the cyan outline with a soft glow (buttons on the game page, which can be white). */
    void ring(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float r, float amount, bool glow = false);
    void draw_confirm(porpoise::ui::Gfx &gfx);
    /* (2.0) The title ID guard's question: Keep both, Install over it, Cancel. */
    std::vector<int> clash_choices() const;
    bool update_clash(float dt);
    void draw_clash(porpoise::ui::Gfx &gfx);
    /* The game's logo in a box (fitted, then sized and nudged as the catalog says):
     * the height it takes, or -1 when there's no logo (yet) and the name is drawn. */
    float draw_logo(porpoise::ui::Gfx &gfx, const App &a, const LogoPlace &place, float x, float y, float box_w,
                    float box_h, float alpha);
    /* The game page's What's new box opens into every release's notes from GitHub. (2.1) A
     * beta's: what's new in each of its builds. */
    bool has_notes_box(const App &a) const
    {
        return !a.news.empty() || (a.source == "github" && !a.repo.empty()) || (a.beta && !a.beta_notes.empty());
    }
    /* (2.1) The releases the page's notes show, as Engine::notes says (1, 0 coming, -1 none): a
     * GitHub app's, or a beta's builds. */
    int page_notes(const App &a, std::vector<Release> &out) const;
    bool game_ready(const App &a) const;
    void open_smp_picker();
    /* (1.1.0) Settings > Redeem a code. */
    void open_keypad();
    /* (1.1.0) Send logs, and the keyboard for its message. */
    void open_logs(const std::string &id);
    bool update_logs(float dt);
    void draw_logs(porpoise::ui::Gfx &gfx);
    bool update_keyboard(float dt);
    void draw_keyboard(porpoise::ui::Gfx &gfx);
    bool update_keypad(float dt);
    void draw_keypad(porpoise::ui::Gfx &gfx);
    void redeem_typed();
    std::vector<std::string> wrap(porpoise::ui::Gfx &gfx, porpoise::ui::Font f, float size, float width,
                                  const std::string &text, int max_lines) const;
    float draw_lines(porpoise::ui::Gfx &gfx, porpoise::ui::Font f, float size, float x, float y, float line_h,
                     porpoise::ui::Color c, const std::vector<std::string> &lines);
    std::string fit(porpoise::ui::Gfx &gfx, porpoise::ui::Font f, float size, float width, const std::string &s) const;

    porpoise::ui::Gfx *gfx_ = nullptr;
    std::string data_;
    bool freed_ = false;
    float px_scale_ = 1;
    unsigned disp_w_ = 0, disp_h_ = 0;
    std::uint32_t held_ = 0, prev_ = 0;
    float time_ = 0;

    Catalog catalog_;
    unsigned revision_ = ~0u;
    std::map<std::string, Art> art_;
    porpoise::ui::Texture *logo_ = nullptr, *mark_[3] = {}, *mark_glow_ = nullptr;
    porpoise::ui::Texture *hfade_ = nullptr;  /* (2.0) white fading out to the right */
    porpoise::ui::Texture *vfade_ = nullptr;  /* (2.1) clear at the top to white at the bottom: a shade under words on art */

    bool booted_ = false;
    float boot_t_ = 0;
    float enter_t_ = 0; /* the store fading in after the boot */

    int tab_ = Discover;
    int tab_dir_ = 1;
    float tab_t_ = 1; /* 0..1 since the tab changed */
    bool sounds_on_ = true;
    float nav_left_ = 0, nav_right_ = 0, nav_up_ = 0, nav_down_ = 0;
    std::string focus_id_;
    float dl_pill_x_ = 1200; /* where an install's icon flies to: Downloads in the bar */
    porpoise::ui::Color accent(float a = 1.f) const;
    /* (2.6) The menu music's level for the mixer: the setting (0..100) scaled so 100 is what 40 was. */
    float music_level() const { return float(prefs_.music_volume) / 100.f * 0.4f; }
    float smp_ask_t_ = 0; /* (2.6) a game's page asks ShadowMountPlus again while it isn't green */
    void draw_shimmer(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float r);
    /* A key of the keypad and the keyboard. */
    void key_cap(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, bool on, bool main, float alpha = 1.f);
    void draw_switch(porpoise::ui::Gfx &gfx, float x, float cy, bool on, bool focus);

    std::string page_id_;
    float page_t_ = 0;   /* 0..1 open */
    bool page_open_ = false;
    std::string notice_; /* a line under the button after an install or setup */
    bool notice_bad_ = false;
    std::string notice_warn_; /* (2.6) the notice, when it's one in amber (a step the player does) */
    std::map<std::string, std::string> chosen_; /* "<id>/<slot>" -> the disc image picked, or kDownloadChoice */

    /* The file browser for a slot's disc image. */
    bool picker_ = false;
    float picker_t_ = 0;
    int picker_slot_ = -1;
    int picker_col_ = 1; /* 0 the places, 1 the files */
    int picker_place_ = 0, picker_sel_ = 0, picker_top_ = 0;
    std::string picker_root_, picker_path_;
    std::vector<Place> places_;
    std::vector<FsEntry> entries_;
    bool picker_err_ = false;
    int picker_mode_ = 0; /* 0 a game's disc image, 1 the ShadowMountPlus payload */
    std::string picker_ext_; /* a "file" slot's extensions, for list_dir */
    /* (2.6) A "folder" slot: the folder open now has the slot's marker file (or it needs none). */
    bool picker_marker_ = false;
    const Slot *picker_folder_slot() const;
    /* (2.6) Files (picker_mode_ 2): My Apps > Drives' file manager, the same browser with more it can
     * do (store_app_files.cpp). places_ is Look in's list: the places, then pinned folders, then
     * recent ones (look_kind_: 0, 1, 2). */
    std::vector<int> look_kind_;
    float look_scroll_ = 0;
    void build_look();
    int picker_rows() const { return picker_mode_ == 2 ? 10 + int((sui::canvas_h - 1080) / 68) : 7; }
    /* (2.6) The browser's box: Files fills the screen; choosing a game's file is the smaller one.
     * lw: Look in's width. */
    struct PickBox { float x, y, w, h, lw; };
    PickBox picker_box() const
    {
        if (picker_mode_ == 2) return {60, 36, sui::canvas_w - 120, sui::canvas_h - 130, 380};
        return {(sui::canvas_w - 1420) / 2, 78 + (sui::canvas_h - 1080) / 2, 1420, 832, 380};
    }
    bool picker_up(); /* (2.6) up a folder, the one left focused; false at Look in's place */
    void open_files(const std::string &start);
    bool dir_pinned(const std::string &path) const;
    void toggle_dir_pin(const std::string &path);
    void remember_dir(const std::string &path);
    std::string files_clip_;          /* a file or folder to paste */
    bool files_clip_move_ = false;    /* moved there, not copied */
    std::string files_note_;
    bool files_note_bad_ = false;
    bool files_menu_ = false, files_confirm_ = false;
    float files_menu_t_ = 0;
    int files_menu_sel_ = 0;
    std::vector<int> files_menu_items_;
    FsEntry files_target_;            /* what the menu is for (path empty: the folder open) */
    int files_kb_what_ = 0;           /* the keyboard (kb_mode_ 4): 1 a new name, 2 a new folder's */
    std::string files_name_;
    void open_files_menu();
    bool update_files_menu(float dt);
    void files_action(int code);
    void files_name_done();
    void files_finished(const JobState &job);
    void draw_files_parts(porpoise::ui::Gfx &gfx, float bx, float by, float bw, float bh);
    /* (2.6) A card of choices (Files' Options, a drive's folder): its title, a line under it (red
     * for a question that can't be undone), the choices (danger: red), centred on cx, cy. */
    void draw_menu_card(porpoise::ui::Gfx &gfx, const std::string &head, const std::string &sub, bool sub_bad,
                        const std::vector<std::string> &labels, const std::vector<bool> &danger, int sel, float k);
    /* (2.6) My Apps > Drives: what's on the focused drive, its apps first, then what's at its top
     * (as Drives sorts them); Cross on one of those: Open in Files, Copy, Move, Delete. */
    struct DriveItem
    {
        const ConsoleApp *app = nullptr;
        FolderSize f;
    };
    std::vector<DriveItem> drive_items(const DriveSpace &s) const;
    bool drv_menu_ = false, drv_menu_confirm_ = false;
    float drv_menu_t_ = 0;
    int drv_menu_sel_ = 0;
    std::vector<int> drv_menu_items_;
    FolderSize drv_target_;
    std::string drv_mount_; /* the drive it's on */
    void open_drive_menu(const FolderSize &f, const std::string &mount);
    bool update_drive_menu(float dt);
    void draw_drive_menu(porpoise::ui::Gfx &gfx);
    /* (2.6) Settings > General > Language: every language by its own name, in two columns. */
    bool lang_open_ = false;
    float lang_t_ = 0;
    int lang_sel_ = 0; /* in language_order() */
    void open_language();
    bool update_language(float dt);
    void draw_language(porpoise::ui::Gfx &gfx);
    void set_language(int setting);
    /* (2.6) Text a person wrote (a description, a blurb, patch notes) in the store's language, once
     * recompstore.com has it translated; as written until then, or when it's off. Patch notes are
     * also put into English when they're written in another language (notes: true). */
    std::string written(const std::string &text, bool notes = false) const;

    /* "Delete this game?" */
    bool confirm_ = false;
    int confirm_sel_ = 0; /* 0 Cancel, 1 Delete; a game with saves: 0 Cancel, 1 Keep my saves, 2 Delete everything */
    bool confirm_saves_ = false; /* whether it offered Keep my saves when it opened */
    float confirm_t_ = 0;

    /* How fast the current job goes: MB/s over the last second or so. */
    std::string speed_step_;
    double speed_t_ = 0;
    std::uint64_t speed_done_ = 0;
    float speed_ = 0;

    /* About, opened over the page; and release notes laid out as lines. */
    bool notes_open_ = false;
    float notes_t_ = 0;
    struct NoteLine
    {
        int kind; /* 0 a release's title, 1 its date, 2 a heading, 3 text, 4 a bullet, 5 a gap */
        std::string text;
    };
    /* (2.6) Release notes as lines (layout_notes' way), into out: kinds as NoteLine's, 6 a bullet's
     * next line, 7 a line to say there's more. */
    void notes_lines_for(porpoise::ui::Gfx &gfx, const std::vector<Release> &rel, float width, std::vector<NoteLine> &out) const;
    int update_notes(const App *a, std::vector<Release> &out) const;
    const std::vector<NoteLine> &update_note_lines(porpoise::ui::Gfx &gfx, const std::string &key, const std::vector<Release> &rel, float width);
    static float note_lines_height(const std::vector<NoteLine> &lines);
    void draw_note_lines(porpoise::ui::Gfx &gfx, const std::vector<NoteLine> &lines, float x, float y, float alpha);
    /* (2.7.2) Notes that don't have the version an update brings (kept from before it came out): asked
     * for again; repo -> the fetches seen then and when (time_). */
    mutable std::map<std::string, std::pair<long long, float>> notes_force_;
    int fresh_notes_state(const std::string &repo, const std::string &want, const std::vector<Release> &all) const;
    std::map<std::string, std::vector<NoteLine>> upd_notes_;

    /* Updating the store itself (Latest Updates): waiting for its installer to start. */
    bool store_updating_ = false;
    bool store_dl_asked_ = false; /* (2.6) Update pressed: the download asked for, not started yet */
    float store_upd_t_ = 0, store_upd_poll_ = 0;
    std::string store_note_;
    bool store_note_bad_ = false;

    /* Open pressed: waiting for the launcher to start (then the store closes). */
    bool opening_ = false;
    float opening_t_ = 0, opening_poll_ = 0;
    /* (2.6) Open on a game: a screen of its own while the store hands it over, "Adding it to your
     * home screen" when the system doesn't know it yet. ready: the launcher is running; the store
     * closes once the screen has been up long enough to read. */
    struct OpenCard
    {
        bool on = false, ready = false;
        std::string name, app_id;
        int home = -1; /* title_on_home */
    } open_card_;
    void show_open_card(const std::string &name, const std::string &app_id, const std::string &title_id);
    void draw_open_card(porpoise::ui::Gfx &gfx);
    bool open_checked_ = false;

    std::string settings_note_;
    bool settings_note_bad_ = false;

    /* (1.1.0) Settings > Redeem a code: the keypad over the store. key_sel_ is the key
     * focused, 1 2 3 / 4 5 6 / 7 8 9 / Delete 0 Redeem (0..11); key_view_ 0 typing, 1 the
     * site is checking it, 2 unlocked (Open it, Done). redeem_note_: how the last code
     * went, shown in Settings after the keypad has closed. */
    bool keypad_ = false;
    float keypad_t_ = 0;
    int key_sel_ = 0, key_view_ = 0, key_done_sel_ = 0;
    std::string key_digits_, key_msg_, key_app_;
    bool key_bad_ = false;
    std::string redeem_note_;
    bool redeem_note_bad_ = false;

    /* (1.1.0) Send logs: the box over a game's page. logs_sel_ 0 the message, 1 Cancel, 2 Send;
     * logs_view_ 0 ready, 1 sending, 2 sent, 3 didn't go (logs_result_ says why). The files it
     * takes are found once, when it opens. */
    bool logs_ = false;
    float logs_t_ = 0;
    int logs_sel_ = 0, logs_view_ = 0;
    std::string logs_app_, logs_msg_, logs_result_;
    std::vector<LogFile> logs_files_;
    /* The keyboard for the message: the key focused (rows 0-3 of 11 keys, row 4 Shift, Space,
     * Delete, Done), and a capital next. */
    bool kb_ = false;
    float kb_t_ = 0;
    int kb_row_ = 1, kb_col_ = 0;
    bool kb_caps_ = false;

    /* (2.0) The title ID guard: an install stopped because another app has the game's title
     * ID. The question over its page; clash_job_ is the job that stopped (who, which new ID);
     * clash_sel_ the choice focused, in clash_choices() (1 Keep both, 2 Install over it, 0 Cancel). */
    bool clash_ = false;
    float clash_t_ = 0;
    int clash_sel_ = 0;
    JobState clash_job_;
    /* (2.1) Versions, on an app's page: each version it can install, newest first, and the
     * question before one installs (vers_ask_: Cancel 0, Install 1). */
    struct VersionRow
    {
        std::string key;               /* what install() is given: a release's tag, a beta build's file ("" its current build) */
        std::string label, date, size; /* as shown */
        bool pre = false, installed = false, newest = false;
    };
    bool has_versions(const App &a) const;
    /* state as Engine::notes: 1 here they are, 0 still coming, -1 none to show. */
    std::vector<VersionRow> version_rows(const App &a, int &state) const;
    void open_versions(const App &a);
    bool update_versions(float dt);
    void draw_versions(porpoise::ui::Gfx &gfx);
    bool vers_ = false, vers_ask_ = false;
    float vers_t_ = 0, vers_ask_t_ = 0;
    int vers_sel_ = 0, vers_top_ = 0, vers_ask_sel_ = 1;
    std::string vers_app_;
    VersionRow vers_pick_;
    /* (2.1) Where an app downloads from changed (JobState::source_moved): the question over its
     * page; moved_sel_ 0 Update from the new place, 1 Cancel. */
    bool moved_ = false;
    float moved_t_ = 0;
    int moved_sel_ = 1;
    JobState moved_job_;
    bool update_moved(float dt);
    void draw_moved(porpoise::ui::Gfx &gfx);
    Prefs prefs_;
    /* What there is to say in Storage and Downloads. */
    std::string lib_note_;
    bool lib_note_bad_ = false;
    /* Update All: how many in all, how many done, which failed; (2.2.2) the waiting ones are the
     * engine's queue (Engine::queue). */
    int queue_total_ = 0, queue_done_ = 0;
    std::string queue_now_;
    std::vector<std::string> queue_failed_;
    /* (2.0) A short note at the top right ("Pinned"), for a couple of seconds. */
    std::string toast_;
    float toast_t_ = 9;
    bool toast_bad_ = false;
    void toast(const std::string &t, bool bad = false) { toast_ = t; toast_t_ = 0; toast_bad_ = bad; }
    bool start_applied_ = false; /* the start tab, once the catalog is in */

    /* (2.0) The rest of 2.0's screens (store_app_link.cpp). */
    Charts charts_;
    /* The keyboard types into one of three things (kb_mode_): 0 the logs' message, 1 a source to
     * add (a repo or a list's address), 2 why a source is reported. */
    int kb_mode_ = 0;
    std::string src_text_, src_why_;
    std::string &kb_text() { return kb_mode_ == 1 ? src_text_ : kb_mode_ == 2 ? src_why_ : kb_mode_ == 3 ? search_ : kb_mode_ == 4 ? files_name_ : logs_msg_; }
    void open_kb(int mode);
    void kb_finished(); /* Done on the keyboard: what its text was for */
    /* Settings > Sources: how the last thing done there went. A report is about src_report_value_; from a game page it says how it
     * went there (src_report_page_). */
    std::string src_note_;
    bool src_note_bad_ = false;
    std::string src_report_value_;
    bool src_report_page_ = false;
    void report_source(const std::string &value, bool from_page);
    /* Settings > Link a phone: the row focused (0 New code, then the devices), a device asked
     * to be unlinked (Cross again unlinks it), and the QR code's texture for the text it shows. */
    int link_row_ = 0;
    std::string link_armed_;
    porpoise::ui::Texture *qr_ = nullptr;
    std::string qr_text_;
    void draw_qr(porpoise::ui::Gfx &gfx, const std::string &text, float x, float y, float size);
    bool update_link(float dt, bool u, bool d);
    /* A sheet over the store: 1 "add this source?" (a phone sent it), 2 a source's choices
     * (Report, Remove, Close). sheet_sel_: the button focused. */
    bool sheet_ = false;
    float sheet_t_ = 0;
    int sheet_kind_ = 0, sheet_sel_ = 0;
    std::string sheet_value_;
    bool update_sheet(float dt);
    void draw_sheet(porpoise::ui::Gfx &gfx);
    /* What linked phones sent, waiting for a moment nothing else is open over the store. */
    std::vector<LinkAction> link_waiting_;
    void take_link_actions();
    bool queue_fresh_ = false; /* the queue has installs, not only updates (a phone sent them) */
    void draw_toast(porpoise::ui::Gfx &gfx);
    std::size_t link_devices_ = std::size_t(-1); /* how many were linked (once known), to say when one more is */
    bool modal_open() const { return picker_ || keypad_ || kb_ || logs_ || clash_ || confirm_ || sheet_ || vers_ || moved_ || mng_ || lost_ || panel_ || drv_menu_ || lang_open_; } /* a popup over everything */
    bool logs_ready() const; /* (2.3.0) a category and a few words */
    /* (2.2) Library > On this PS5 (store_app_manager.cpp): every folder in the homebrew folders
     * (Engine::console_apps); (2.2.2) as a grid or a list, sorted and filtered (Prefs::con_*). */
    std::vector<ConsoleApp> console_;
    unsigned console_rev_ = ~0u;
    bool console_looking_ = false, console_asked_ = false;
    std::map<std::string, std::pair<porpoise::ui::Texture *, bool>> con_icons_; /* icon0.png -> its texture, still loading */
    void sync_console();
    std::vector<const ConsoleApp *> console_list() const;
    porpoise::ui::Texture *console_icon(const ConsoleApp &c);
    /* Refresh home screen (the Library's row, Settings > General): the launcher does it once the
     * store has closed, then opens the store again. Its words go in the Library or in Settings. */
    void start_refresh_home(bool from_lib);
    /* (2.2.1) Reload ShadowMountPlus (the Library's second row): through the launcher too, so the
     * store is closed when the new copy replaces the running one. */
    void start_reload_smp(bool from_lib = true);
    /* (2.2.1) The store lost the console's storage mid-session (Engine::storage_lost): said once,
     * in a box over everything; after that, where it matters (the Library's On this PS5). */
    bool lost_ = false, lost_told_ = false;
    float lost_t_ = 0;
    bool update_lost(float dt);
    void draw_lost(porpoise::ui::Gfx &gfx);
    /* The App manager's sheet over it: mng_stage_ 0 what to do (Open, Move, New ID, Delete), 1 where
     * to move it, 2 the new title ID's question, 3 Delete's. mng_job_: a job it started is going
     * (its result goes in the Library); mng_delete_name_: the app a store delete is for. */
    bool mng_ = false, mng_job_ = false;
    float mng_t_ = 0;
    int mng_stage_ = 0, mng_sel_ = 0;
    ConsoleApp mng_app_;
    std::string mng_fresh_, mng_delete_name_;
    std::vector<Place> mng_places_;
    void open_manage(const ConsoleApp &c);
    std::vector<std::string> manage_buttons() const;
    void manage_first(const std::string &pick); /* (4.0) one of the first stage's buttons, by its words */
    bool update_manage(float dt);
    void draw_manage(porpoise::ui::Gfx &gfx);
    bool take_manage_result(const JobState &job);
    /* Open (or Refresh home screen) started from the Library: what happens is said there. */
    bool opening_lib_ = false;
    bool refresh_checked_ = false; /* back from Refresh home screen: said once */
    /* A game page's line for an app from a custom source. */
    std::string source_line(const App &a) const;

    /* ---- (2.2.2) store_app_more.cpp ---- */
    /* Sheets over the store (panel_): where to install, What's new, deleting what's selected.
     * panel_sel_: the row or button focused. */
    enum PanelKind { PanelNone = 0, PanelPlace, PanelNews, PanelDelete,
                     PanelUpload /* (2.3.0) */, PanelSaves, PanelAsk, PanelCollection, PanelMyApps, PanelMods,
                     PanelDev /* (2.7.2) a developer's page */, PanelSetup /* (3.0.1) Check your setup */ };
    int panel_ = 0;
    float panel_t_ = 0;
    int panel_sel_ = 0, panel_top_ = 0;
    void open_panel(int kind);
    bool update_panel(float dt);
    void draw_panel(porpoise::ui::Gfx &gfx);
    /* The queue: Install, Update and Update all add to it (the engine's, kept between launches); what
     * finished this session, newest first (state 0 done, 1 didn't finish, 2 needs the player's answer). */
    struct Finished
    {
        std::string id;
        int state = 0;
        std::string text;
        JobState job; /* state 2: the question it stopped on, asked again from Downloads */
    };
    std::vector<Finished> finished_;
    void finished(const std::string &id, int state, const std::string &text);
    /* Add an install to the queue (it starts at once when nothing else is going). false: it's there
     * already, or couldn't be added (said with a toast unless quiet). */
    bool enqueue(const App &a, const std::string &version, const std::string &root, bool quiet = false);
    /* Where an app is in the queue: 0 not in it, 1 going now, 2 the next, ... */
    int queue_place(const std::string &id) const;
    static std::string ordinal(int n);
    /* Where to install a new app: the places with their free space, the last one picked first. */
    std::string place_app_, place_version_;
    std::vector<Place> place_list_;
    /* Install pressed on a new app: the chooser when there's more than one place, else straight in. */
    void start_install(const App &a, const std::string &version);
    bool update_place_panel(float dt);
    void draw_place_panel(porpoise::ui::Gfx &gfx, float k);
    /* The download cache: how big it is, and Clear. */
    std::uint64_t cache_now_ = 0;
    std::size_t cache_files_ = 0;
    void cache_look(bool now);
    void clear_cache(std::string &note, bool &bad);
    /* What's new: the site's notes for this version (else GitHub's), shown on their own once. */
    bool news_checked_ = false, fresh_ = false;
    void check_news();
    /* One line of Ready to play, or of Check your setup: 1 there, 0 missing (why says what to do), 2 not known. */
    struct Need
    {
        std::string label, why;
        int state = 2;
        int icon = 0; /* Check your setup's: an Ico */
    };
    /* (3.0.1) Check your setup (store_app_setup.cpp): on its own once, on a store installed just now. */
    bool setup_checked_ = false;
    float setup_wait_ = 0, setup_ask_ = 0;
    void check_setup(float dt);
    std::vector<Need> setup_items() const;
    bool setup_acted_ = false; /* its button had the focus by itself, once */
    int setup_smp_act() const;
    bool update_setup_panel(float dt);
    void draw_setup_panel(porpoise::ui::Gfx &gfx, float k);
    std::vector<NewsPiece> news_now(std::string &title, int &state) const;
    bool update_news_panel(float dt);
    void draw_news_panel(porpoise::ui::Gfx &gfx, float k);
    /* Storage: choosing several (the folders marked), sorted and filtered. */
    bool con_select_ = false;
    std::vector<std::string> con_marked_;
    std::vector<std::string> console_filters() const;
    std::string filter_label(const std::string &f) const;
    bool console_match(const ConsoleApp &c) const;
    bool update_delete_panel(float dt);
    void draw_delete_panel(porpoise::ui::Gfx &gfx, float k);
    std::string smp_warning() const; /* what's wrong with the running ShadowMountPlus, "" nothing */
    /* Auto-update: looked at each time the store has checked for updates. */
    unsigned auto_checks_ = 0;
    void tick_auto_update();
    bool auto_on(const std::string &id) const;
    void toggle_auto(const std::string &id);
    /* The app page's rows under it: More like this, People also installed, More from <author>. */
    struct RelRow
    {
        std::string title;
        std::vector<const App *> apps;
        std::string dev; /* (2.7.2) More from a developer: their card comes first in the row */
    };
    std::vector<RelRow> related_rows(const App &a) const;
    int page_rel_ = -1, page_rel_col_ = 0;
    float page_scroll_ = 0, page_scroll_to_ = 0;
    std::vector<std::string> page_back_; /* apps opened from those rows: Circle goes back to the one before */
    bool update_related(float dt, const App &a, bool l, bool r, bool u, bool d);
    mutable std::string rel_key_; /* related_rows' last answer, for this app and catalog */
    mutable std::vector<RelRow> rel_cache_;

    /* ---- (2.3.0) store_app_23.cpp ---- */
    /* Upload from your phone (the receiver): 0 a game's file slot, 1 any file (Settings > Storage),
     * 2 a game's backups to and from the phone, 3 a list of apps. */
    int up_mode_ = 0, up_slot_ = -1, up_files_ = 0;
    std::string up_app_, up_code_, up_why_, up_last_;
    ReceiverStatus up_st_;
    float up_poll_ = 0;
    void open_upload(int mode, const std::string &app, int slot);
    void close_upload();
    bool update_upload_panel(float dt);
    void draw_upload_panel(porpoise::ui::Gfx &gfx, float k);
    /* A game's saves: its backups, and the question over one (1 restore, 2 delete, 3 which). */
    std::string sv_app_, sv_note_;
    bool sv_note_bad_ = false;
    std::vector<Backup> sv_list_;
    int sv_ask_ = 0, sv_ask_sel_ = 0;
    void open_saves(const std::string &id);
    std::vector<std::string> saves_buttons() const;
    bool update_saves_panel(float dt);
    void draw_saves_panel(porpoise::ui::Gfx &gfx, float k);
    /* Delete and Move: the saves backed up first (on unless the player turns it off). */
    bool backup_first_ = true;
    /* What a linked phone asks: Delete / Move wait for Delete or Ignore here; the job's result goes
     * back to the phone. */
    LinkAction rq_;
    ConsoleApp rq_app_;
    long long phone_req_ = 0;
    std::string phone_req_kind_, phone_req_app_;
    bool phone_action(const LinkAction &a);
    bool update_ask_panel(float dt);
    void draw_ask_panel(porpoise::ui::Gfx &gfx, float k);
    void phone_job_seen(const JobState &job);
    bool take_23_result(const JobState &job);
    float prefs_sync_t_ = 0;
    void sync_phone_prefs();
    /* Clear download cache, on the engine's thread: where its words go. */
    bool clearing_ = false;
    std::string *clear_note_ = nullptr;
    bool *clear_bad_ = nullptr;
    void tick_clear();
    /* Send logs: what happened (0 Bug .. 4 Other, -1 not picked yet), the chip focused; a beta's
     * Feedback (Works, Crashes, Slow, Other) instead. */
    int logs_cat_ = -1, logs_chip_ = 0;
    bool logs_fb_ = false;
    std::string ma_note_;
    void open_feedback(const std::string &id);
    /* Ready to play: what the game needs, each 1 ready, 0 not yet, 2 can't be told here. */
    std::vector<Need> ready_items(const App &a) const;
    /* Collections: the one open, and (stage 1) where Install all puts them. */
    std::string co_id_;
    int co_stage_ = 0;
    std::vector<Place> co_places_;
    const Collection *collection(const std::string &id) const;
    void open_collection(const std::string &id);
    void install_all(const std::string &root);
    bool update_collection_panel(float dt);
    void draw_collection_panel(porpoise::ui::Gfx &gfx, float k);
    /* What's typed in Search, and whether an app matches it. */
    std::string search_;
    bool search_match(const App &a) const;
    /* Restore my apps: 0 where from, 1 the list. */
    int ma_stage_ = 0;
    MyAppsList ma_list_;
    bool ma_note_bad_ = false, ma_waiting_ = false;
    void open_myapps();
    std::vector<std::string> myapps_sources() const;
    bool update_myapps_panel(float dt);
    void draw_myapps_panel(porpoise::ui::Gfx &gfx, float k);
    /* Mods: the app's, and the question over one (its actions). */
    std::string md_app_, md_note_;
    bool md_note_bad_ = false;
    int md_ask_ = 0, md_ask_sel_ = 0;
    void open_mods(const std::string &id);
    std::vector<std::string> mod_actions(const App &a, const App::Mod &m) const;
    bool update_mods_panel(float dt);
    void draw_mods_panel(porpoise::ui::Gfx &gfx, float k);

    /* ---- (2.7.2) store_app_272.cpp: developers ---- */
    /* Who made an app: its developer's page (Catalog::developers) when it names one. maker(): the name
     * to show (the developer's, else the author, else RecompStore for its own); verified: the badge. */
    const Developer *dev_of(const App &a) const;
    const Developer *dev_by_slug(const std::string &slug) const;
    std::string maker(const App &a) const;
    bool maker_verified(const App &a) const;
    std::vector<const App *> dev_apps(const std::string &slug) const;
    /* The Verified badge: a seal with a check cut out of it (made once, white; drawn in a colour). */
    porpoise::ui::Texture *seal_ = nullptr;
    void draw_seal(porpoise::ui::Gfx &gfx, float cx, float cy, float size, porpoise::ui::Color c);
    /* A developer's picture (their avatar, else their initial on the brand's colours). */
    std::map<std::string, std::pair<porpoise::ui::Texture *, bool>> dev_pics_;
    void draw_dev_pic(porpoise::ui::Gfx &gfx, const Developer &d, float x, float y, float size, float alpha = 1.f);
    /* The developer's page, over the store: their picture, name, badge, about, links, their apps. */
    std::string dv_slug_;
    float dv_scroll_ = 0;
    void open_dev(const std::string &slug);
    bool update_dev_panel(float dt);
    void draw_dev_panel(porpoise::ui::Gfx &gfx, float k);
    std::string for_game_name(const App &a) const; /* a mod's game */

    /* ---- (4.0) store_app_main.cpp: every frame ---------------------------------------------- */
    bool step(const porpoise::pad::State &pad, float dt);
    int tick_leaving(float dt);
    void take_job();
    void take_failure();
    void take_answers();
    void say(const std::string &app, const std::string &full, const std::string &brief, bool bad, bool warn);
    bool update_confirm(float dt);
    void draw_section(porpoise::ui::Gfx &gfx);

    /* ---- (4.0) store_app_40.cpp: what every screen is made of ------------------------------- */
    using Ico = sui::Ico;
    porpoise::ui::Texture *atlas40_ = nullptr;                       /* the icons (tools/make-store-icons.py) */
    porpoise::ui::Texture *shade_l_ = nullptr, *shade_v_ = nullptr, *shade_f_ = nullptr; /* over a game's art: from the left, down the page, under Cover Flow */
    void load_look(porpoise::ui::Gfx &gfx);
    void ico(porpoise::ui::Gfx &gfx, Ico i, float cx, float cy, float size, porpoise::ui::Color c);
    /* The colour of buttons and highlights: the focused game's own (from its cover), eased from one
     * to the next, or the one picked in Customization; and a deep shade of it, under a game's art. */
    porpoise::ui::Color tone(float a = 1.f) const { return {tone_[0], tone_[1], tone_[2], a}; }
    porpoise::ui::Color deep(float a = 1.f) const { return {deep_[0], deep_[1], deep_[2], a}; }
    float tone_[3] = {0.204f, 0.949f, 0.910f}, deep_[3] = {0.043f, 0.071f, 0.125f};
    void tick_look(float dt);
    /* A game's art behind the page: Home (its first screen), a game's page and Cover Flow. */
    enum HeroUse { HeroNone, HeroPage, HeroFlow };
    int hero_use() const;
    struct HeroArt { std::string id; float share, speed; }; /* how much of the backdrop is this one, 0 to 1000 */
    std::vector<HeroArt> heroes_;   /* the art shown is the last one; the others are on their way out */
    std::string hero_next_;         /* the one asked for */
    std::string hero_where_;        /* (4.0.2) it and its row, as hero_beside_ was read */
    std::vector<std::string> hero_beside_; /* (4.0.2) the games left and right of it: their art is fetched ahead */
    std::vector<std::string> beside_focus() const;
    float hero_k_ = 0, hero_rest_ = 0;
    float tone_to_[3] = {0.204f, 0.949f, 0.910f}, deep_to_[3] = {0.043f, 0.071f, 0.125f}; /* where the colours are going */
    int hero_mode_ = HeroNone;
    void draw_hero(porpoise::ui::Gfx &gfx, float alpha);
    /* Pictures, each asked for when it's drawn and let go when it hasn't been for a while (trim_art). */
    enum Pic { PicIcon, PicHero, PicLogo, PicBlur, PicCover, PicCoverBig, PicWide /* a game's art, small */, PicCount };
    porpoise::ui::Texture *pic(const App &a, int kind);
    void trim_art();
    /* A tile: a game's tall cover (its icon on a card of its colour when it has none), else its icon.
     * k: how focused it is (0..1), which lifts it, rings it in white and lights it in its colour. */
    static bool tall(const App &a) { return a.category == "games"; }
    void focus_shape(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float r, float k, bool shadow = true);
    void draw_art(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float h, float r, float alpha = 1.f, bool big = false);
    void draw_card(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float h, float k, const std::string &badge = "");
    void draw_card_text(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float k);
    void draw_badge(porpoise::ui::Gfx &gfx, float x, float y, const std::string &s, bool light = false);
    std::string badge_of(const App &a) const;      /* Installed, Update, Beta, ... "" for none */
    std::string kind_line(const App &a, std::uint32_t *dot = nullptr) const; /* its console, else who made it */
    std::string kind_word(const App &a) const;     /* Game, Emulator, App, Tool */
    /* A button: main in the game's colour, else dark glass. Its width (h 60). */
    float button_w(porpoise::ui::Gfx &gfx, const std::string &label, Ico i, bool main) const;
    float draw_button(porpoise::ui::Gfx &gfx, float x, float y, const std::string &label, Ico i, bool main, float k, float alpha = 1.f, bool off = false);
    /* A box over the store, and what's in one: its buttons (kind: 0 plain, 1 the main one, 2 deletes) and rows. */
    void pop_box(porpoise::ui::Gfx &gfx, float k, float x, float y, float w, float h, float zoom = 1.28f);
    void pop_panel(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float r = 22);
    void pop_button(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, const std::string &label, bool on, int kind = 0, float alpha = 1.f);
    void pop_row(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, bool on, float alpha = 1.f);
    float draw_chip40(porpoise::ui::Gfx &gfx, float x, float y, const std::string &label, Ico i, bool on, float k);
    float chip40_w(porpoise::ui::Gfx &gfx, const std::string &label, Ico i) const;
    /* A row of a list: its box, lit when focused. */
    void draw_line(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float k);
    void draw_title(porpoise::ui::Gfx &gfx, const std::string &title, const std::string &sub, float dy = 0);
    void draw_bar40(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float part, bool moving = false);
    void draw_spinner(porpoise::ui::Gfx &gfx, float cx, float cy, float r, float alpha = 1.f);
    /* A sheet over the right of the screen (Options, Sort & Filter, Search): the rest dimmed. Its left edge. */
    float draw_side(porpoise::ui::Gfx &gfx, float w, float k);
    struct SideRow
    {
        int id = 0;
        Ico icon = Ico::None;
        std::string title, sub;
        bool gap = false;    /* a line above it: another group */
        bool danger = false;
    };
    void draw_side_rows(porpoise::ui::Gfx &gfx, const std::vector<SideRow> &rows, int sel, float x, float y, float w, float bottom, float &scroll, float alpha);
    /* The top bar: the logo, the sections (L1 and R1), the time; or the logo and Back. */
    void draw_nav(porpoise::ui::Gfx &gfx);
    void draw_back_pill(porpoise::ui::Gfx &gfx, float alpha);
    void draw_clock(porpoise::ui::Gfx &gfx, float alpha);
    std::string clock_text() const;
    float nav_x_ = -1, nav_w_ = 0;
    int badge_n_ = 0;                /* nav_badge(), worked out once a frame */
    int nav_badge() const;           /* what's going and waiting in Downloads */
    int tz_min_ = 0; bool h24_ = false; bool fixed_clock_ = false;
    /* The hints along the bottom, from the left. */
    struct Hint { int rank; Ico icon; std::string label; };
    void draw_foot(porpoise::ui::Gfx &gfx, std::vector<Hint> hints, bool sections);
    std::vector<Hint> popup_hints() const;
    std::vector<Hint> section_hints();
    void app_hints(std::vector<Hint> &h, const App &a) const;
    void foot_fade(porpoise::ui::Gfx &gfx, float k);
    float dt_ = 0;                   /* the last update's step, for what eases while it's drawn */
    std::map<std::string, float> k_; /* how focused each thing is, by its key; and what else eases */
    float focus_k(const std::string &key, bool on);
    /* A page or a row on its way to where it's going (sui::glide); at once with Reduce Motion. */
    void ease_to(float &x, float to, float dt, float quick = 15);
    std::map<const float *, float> glide_v_; /* ease_to()'s: how fast each one's going */

    /* ---- (4.0) store_app_home.cpp ---- */
    struct Shelf
    {
        enum Kind { Parts /* the categories */, Tiles, Soon, Custom /* Customize Home */ } kind = Tiles;
        std::string key, title;
        std::vector<const App *> apps;
        std::string coll, dev;       /* a collection's row; a developer's (their badge after the title) */
        bool tall = false;           /* its tiles are covers */
        bool request = false;        /* ends with Request a Game */
        bool ranked = false;         /* a top ten: each tile's place beside it */
        bool first = false;          /* on the first screen */
        bool names = true;           /* each tile's name under it */
        float y = 0, h = 0;          /* its title's top, and its height with it */
        float tw = 212, th = 212, lead = 0, step = 238; /* a tile, the room for its number before it, one to the next */
        int count() const { return kind == Parts ? 4 : kind == Custom ? 1 : int(apps.size()) + (request ? 1 : 0); }
        float mid(int i) const { return float(i) * step + lead + tw / 2; }
    };
    std::vector<Shelf> shelves_;
    void build_home();
    int home_row_ = 0;
    std::string home_key_;           /* the row focused, kept when rows come and go */
    std::map<std::string, int> home_col_;
    float home_y_ = 0, home_to_ = 0, home_top_ = 0; /* scrolled this far, going there; where the first row starts */
    int home_firsts_ = 2;            /* how many rows make the first screen */
    float shelf_to(const Shelf &s, int col) const;
    unsigned home_rev_ = ~0u;        /* the catalog shelves_ was made from, and when */
    float home_at_ = -1;
    std::string hero_txt_id_;        /* the words at the top: whose, and how far in */
    float hero_txt_ = 1, hero_logo_ = 1, logo_wait_ = 0, page_logo_ = 1; /* and a logo's own, once it's loaded */
    void update_home(float dt, int moves, bool u, bool d);
    void draw_home(porpoise::ui::Gfx &gfx);
    bool no_catalog() const;
    void retry_catalog();
    void draw_no_catalog(porpoise::ui::Gfx &gfx);
    void draw_part(porpoise::ui::Gfx &gfx, int i, float x, float y, float w, float h, float k);
    void draw_rank(porpoise::ui::Gfx &gfx, int n, float x, float base, float w, float k);
    bool logo_or_name(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float h, float &in); /* false: write its name */
    struct HomeRow { std::string key, title; bool on = true; };
    std::vector<HomeRow> home_rows() const;  /* every row Home can have, in the player's order */
    void keep_home_rows(const std::vector<HomeRow> &rows);
    int home_moving_ = 0;                    /* Home Rows: 1 the focused one is being moved */
    bool sub_home_ = false;                  /* Home Rows was opened from Home: Circle goes back there */
    float under_dx_ = 0, under_a_ = 1; /* where the sections are drawn, as a page opens over them */
    const App *home_app() const;
    std::vector<const App *> popular(const std::string &category, std::size_t most) const;
    std::vector<const App *> latest(const std::string &chart, const std::string &cats) const;
    std::vector<const App *> yours(bool games) const; /* installed, the newest first */
    std::string hero_kicker(const App &a) const;
    std::string hero_meta(const App &a) const;
    std::string primary_word(const App &a) const; /* Install, Play, Open, Update, ... what Cross does */
    Ico primary_icon(const App &a) const;

    /* ---- (4.0) store_app_catalog.cpp ---- */
    enum Part { PartGames, PartEmulators, PartApps, PartTools, PartSoon, PartBetas, PartSources, PartAll };
    int cat_part_ = PartGames;
    enum { ChipSearch = 100, ChipFilter = 101 };
    enum { FilterSort = 1, FilterConsole, FilterShow, FilterNew, FilterFind, FilterClear };
    std::string cat_console_;        /* only this console's games */
    bool cat_new_ = false;           /* Hide Installed */
    int cat_at_ = 0;                 /* the tile focused; the chips: cat_chips_ */
    bool cat_chips_ = false;
    int cat_chip40_ = 2;
    float cat_y_ = 0, cat_to_ = 0, chips_x_ = 0;
    struct CatChip { int id; std::string label; Ico icon; bool on; };
    std::vector<CatChip> cat_chip_list() const;
    std::vector<const App *> cat_list() const;
    const std::vector<const App *> &cat_apps(); /* (a null is where Request a Game goes) */
    float cat_grid_top() const;
    std::vector<const App *> cat_cache_;
    int cat_games_ = 0;              /* how many of them, from the first, are covers */
    /* A grid of tiles, sui::cols() across: the covers, then the icons. */
    struct GridAt { float x = 0, y = 0, w = 0, h = 0; };
    static constexpr float kUnderTile = 65; /* the words under a tile */
    GridAt grid_at(int i, int games) const;
    float grid_height(int games, int n) const;
    int grid_move(int &at, int games, int n, int moves, bool u, bool d);
    void draw_grid(porpoise::ui::Gfx &gfx, const std::vector<const App *> &list, int games, float top, int sel, const std::string &key,
                   const std::string &second);
    std::string cat_cache_key_;
    void show_part(int part);        /* the Catalog, at that part */
    void update_catalog(float dt, int moves, bool u, bool d);
    void draw_catalog(porpoise::ui::Gfx &gfx);
    void draw_request(porpoise::ui::Gfx &gfx, float x, float y, float w, float h, float k);
    /* The sheets over it: Sort & Filter (its rows, and a row's choices), Search (its keys). */
    enum Side { SideNone, SideFilter, SideChoices, SideFind, SideOptions, SideRequest, SideStorage };
    int side_ = SideNone, side_was_ = SideNone;
    float side_t_ = 0, side_scroll_ = 0;
    int side_sel_ = 0, side_pick_ = 0, side_back_ = 0;
    int find_key_ = 0, find_part_ = 0;
    void open_find();                /* Search, from any section (R3) */
    void open_side(int which);
    void close_side();
    bool update_side(float dt);
    void draw_sides(porpoise::ui::Gfx &gfx);
    std::vector<SideRow> filter_rows() const;
    std::vector<std::pair<std::string, std::string>> choices_for(int row) const; /* value, label */
    void choose(int row, const std::string &value);
    std::vector<std::string> consoles_here() const;
    bool update_find(float dt);
    void draw_find(porpoise::ui::Gfx &gfx, float k);
    void draw_request_sheet(porpoise::ui::Gfx &gfx, float k);

    /* ---- (4.0) store_app_page.cpp: a game's page, Options, Easy Setup ---- */
    std::string opt_app_;
    void open_options(const std::string &id);
    std::vector<SideRow> option_rows(const App &a) const;
    void press_option(int id);
    void draw_options(porpoise::ui::Gfx &gfx, float k);
    std::string opt_line(const App &a) const;
    void press_app(const std::string &id); /* what its main button does: Play, Open, Install... without its page */
    void tile_buttons(const App &a);       /* the buttons on a tile, in every section: Cross opens its page */
    bool can_start(const App &a) const;    /* installed, up to date and ready: Triangle starts it */
    int page_at_ = 0;                /* 0 the main button, 1 Options, 2 the About card */
    void update_page(float dt, const App &a);
    /* What's under the page's buttons: tone 0 plain, 1 a step to do, 2 a problem. */
    std::string page_word(const App &a, int &tone) const;
    void draw_page_word(porpoise::ui::Gfx &gfx, const App &a, float x, float y);
    bool page_busy(const App &a) const;
    std::string job_line(const JobState &j) const;
    float draw_big(porpoise::ui::Gfx &gfx, float x, float y, const std::string &label, Ico i, bool main, float k);
    bool rel_tall(const RelRow &r) const;
    void draw_dev_tile(porpoise::ui::Gfx &gfx, const Developer &d, float x, float y, float w, float k);
    /* About: the card beside it, and the sheet it opens with everything about the app. */
    std::string about_title(const App &a) const;
    void draw_about(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float k);
    void layout_about(porpoise::ui::Gfx &gfx, const App &a, float w);
    void draw_about_sheet(porpoise::ui::Gfx &gfx, const App &a);
    std::string about_key_;
    std::vector<NoteLine> about_lines_;
    float about_y_ = 0, about_to_ = 0, about_most_ = 0;
    /* Easy Setup: the player's own files, over everything. */
    bool easy_ = false;
    float easy_t_ = 0;
    int easy_sel_ = 0;
    std::string easy_app_;
    void open_easy(const std::string &id);
    bool easy_working(const App &a) const;
    int easy_left(const App &a) const; /* the needed files not chosen yet */
    int easy_chosen(const App &a) const;
    void easy_next(const App &a);
    std::string slot_what(const App &a, const Slot &s) const;
    std::string slot_status(const App &a, const Slot &s) const;
    bool easy_done_ = false, easy_was_ = false;
    float easy_y_ = 0, easy_spin_ = 0;
    bool update_easy(float dt);
    void draw_easy(porpoise::ui::Gfx &gfx);
    void draw_disc(porpoise::ui::Gfx &gfx, const App &a, float cx, float cy, float r, float spin, float alpha);

    /* ---- (4.0) store_app_shelf.cpp: the Library and its Cover Flow ---- */
    struct Mine { std::vector<const App *> games, apps; };
    Mine mine() const;
    int lib_at_ = 0;                 /* games first, then the emulators and apps */
    float lib_y_ = 0, lib_to_ = 0;
    int lib_game_ = 0;               /* the game last in front, for coming back up to it */
    std::string lib_key_;            /* the app focused, kept as the list changes */
    float flow_x_ = 0, flow_v_ = 0;  /* Cover Flow: where the row is, and how fast it moves (a spring) */
    float flow_glow_ = 0;            /* the light round the one in front, back once the row has landed */
    bool flow_new_ = true;           /* just opened: the row starts where it should be */
    std::string version_line(const App &a) const;
    void draw_app_line(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float k, const std::string &sub, const std::string &right);
    void draw_wide40(porpoise::ui::Gfx &gfx, const App &a, float x, float y, float w, float h, float k);
    void update_shelf(float dt, int moves, bool u, bool d);
    void draw_shelf(porpoise::ui::Gfx &gfx);
    void draw_flow(porpoise::ui::Gfx &gfx, const std::vector<const App *> &list);
    void draw_case(porpoise::ui::Gfx &gfx, const App &a, float d, float alpha);
    void draw_empty(porpoise::ui::Gfx &gfx, Ico i, const std::string &title, const std::string &sub, const std::string &button, float k);

    /* ---- (4.0) store_app_downloads.cpp ---- */
    struct DlRow
    {
        enum Kind { Store, Going, Waiting, Update, Ready, All } kind = Ready;
        std::string id, title, sub;
        int state = 0;               /* Ready: a Finished's */
    };
    const std::vector<DlRow> &dl_rows() const;
    mutable std::vector<DlRow> dl_cache_;
    mutable unsigned dl_frame_ = ~0u; /* the frame dl_cache_ was made in */
    int dl_at_ = 0;
    std::string dl_key_;
    float dl_y_ = 0, dl_to_ = 0;
    void show_download(const std::string &id); /* Downloads, with that app's row focused */
    void update_downloads40(float dt, bool u, bool d);
    void draw_downloads40(porpoise::ui::Gfx &gfx);
    std::string dl_ask_;             /* the row whose Cancel waits for a second press, and for how long */
    float dl_ask_t_ = 0;
    float draw_pill40(porpoise::ui::Gfx &gfx, float right, float cy, const std::string &s, bool lit, bool warn);
    void draw_dl_row(porpoise::ui::Gfx &gfx, const DlRow &r, float y, float k, const JobState &j);
    void draw_dl_notes(porpoise::ui::Gfx &gfx, const DlRow &r, float x, float y, float w);

    /* ---- (4.0) store_app_settings.cpp ---- */
    enum SetId { SetNone, SetCheck, SetStorage, SetFiles, SetSaves, SetSmp, SetLook, SetLanguage, SetClock, SetSounds, SetMusic, SetBootSound,
                 SetPlace, SetAuto, SetRefresh, SetRestore, SetCache, SetRepair, SetLink, SetUpload, SetSources, SetRedeem, SetTesters,
                 SetNews, SetHow, SetAbout,
                 SetBackdrop, SetAccent, SetTheme, SetSize, SetStart, SetHome, SetHomeRow, SetHomeReset, SetLibView, SetLibOrder, SetCase, SetMotion, SetAdvanced,
                 SmpGet, SmpFile, SmpReload, SmpHome, SrcAdd, SrcOne, CodeEnter, CodeApp, SaveApp };
    struct SetRow
    {
        int id = SetNone;
        std::string group;           /* the heading above it, "" in the same one */
        std::string title, sub;
        enum Kind { Go, Button, Switch, Choice, Level } kind = Go;
        std::string button;          /* Button: its words */
        std::vector<std::string> choices;
        int value = 0;               /* Switch: 1 on; Choice: which; Level: 0 to 10 */
        std::string about;           /* the panel beside it */
        std::string arg;             /* an app's ID (its picture at the row's left), a source's address */
        bool warn = false;           /* the line under it says something's wrong */
    };
    /* Settings' own list (0), and the pages under it that are lists too (SetLook, SetSmp, SetSources,
     * SetRedeem, SetSaves). */
    std::vector<SetRow> set_rows(int page) const;
    std::vector<SetRow> set_main() const, set_look() const, set_home() const, set_smp() const, set_sources() const, set_codes() const, set_saves() const;
    void set_change(const SetRow &r, int step);
    void set_press(const SetRow &r);
    struct SetSpot { int at = 0; float y = 0, to = 0; };
    std::map<int, SetSpot> set_spot_; /* each page's focused row, and how far it's scrolled */
    /* A page of its own under Settings: 0 the list, else a SetId (Storage, Files, Customization, ...). */
    int sub_ = SetNone, sub_was_ = SetNone;
    float sub_t_ = 1;
    void open_sub(int id);
    bool sub_lists() const { return sub_ == SetNone || sub_ == SetLook || sub_ == SetHome || sub_ == SetSmp || sub_ == SetSources || sub_ == SetRedeem || sub_ == SetSaves; }
    /* The bar at the top shows Back, not the sections: every page under Settings but
     * Customization and its Home Rows. */
    bool sub_page() const { return tab_ == Settings && sub_ != SetNone && sub_ != SetLook && sub_ != SetHome; }
    std::map<std::string, std::pair<int, std::string>> save_counts_; /* Saves: each app's backups, and the newest one's date */
    bool sv_seen_ = false; /* a game's saves were opened from there: counted again after */
    void count_saves();
    void sub_title(std::string &title, std::string &line) const;
    void update_settings40(float dt, bool l, bool r, bool u, bool d);
    void draw_settings40(porpoise::ui::Gfx &gfx);
    void draw_set_list(porpoise::ui::Gfx &gfx, int page, float slide);
    void draw_set_row(porpoise::ui::Gfx &gfx, const SetRow &r, float y, float k);
    void draw_set_panel(porpoise::ui::Gfx &gfx, const SetRow &r, int page);
    void draw_group(porpoise::ui::Gfx &gfx, const std::string &s, float x, float cy);
    void draw_switch40(porpoise::ui::Gfx &gfx, float right, float cy, bool on);
    void draw_link40(porpoise::ui::Gfx &gfx);
    void draw_how(porpoise::ui::Gfx &gfx);
    void draw_about_store(porpoise::ui::Gfx &gfx);

    /* ---- (4.0) store_app_storage.cpp: Settings > Storage, and Files' drives ---- */
    enum Sto { StoOpen = 1, StoPage, StoMove, StoFiles, StoNewId, StoDelete, StoMark, StoAll, StoDone, StoSort, StoShow };
    int sto_at_ = 0;
    float sto_y_ = 0, sto_to_ = 0;
    std::vector<SideRow> storage_rows() const;
    void press_storage(int id);
    void update_storage40(float dt, bool u, bool d);
    void draw_storage40(porpoise::ui::Gfx &gfx);

};
} // namespace recomp
