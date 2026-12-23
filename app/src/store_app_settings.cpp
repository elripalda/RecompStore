/* RecompStore 4.0 - Settings: one list with a card beside it that says what the focused row does,
 * and the pages under it (Customization, ShadowMountPlus, Saves, Link a Phone, Sources, Redeem a
 * Code, How It Works, About). Storage and Files are in store_app_storage.cpp.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "porpoise_sound.hpp"
#include "ui_app_common.hpp"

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
constexpr float kRowH = 88, kPitch = 98, kHeadH = 54; /* a group's heading, over its first row */
constexpr float kFirst = 258;                                      /* where the list starts: its first heading */
constexpr float kPanelW = 640, kPanelY = 274, kPanelGap = 56; /* what the focused row does, beside the list */
float row_w() { return page_w() - kPanelW - kPanelGap; }
float panel_x() { return kX + page_w() - kPanelW; }

/* The backdrops and the Library's views, in the order they're offered: the number each is kept as. */
constexpr int kBackdrops[4] = {1, 2, 3, 0};
constexpr int kLibViews[4] = {0, 2, 1, 3};
constexpr int kStarts[3] = {0, 8, 1};
int place_in(const int *list, int n, int value)
{
    for (int i = 0; i < n; ++i)
        if (list[i] == value) return i;
    return 0;
}
std::string bare(const std::string &v) { return v.substr(std::min(v.size(), std::size_t(version_start(v)))); }
} // namespace

/* ---- The rows ------------------------------------------------------------------------------- */

std::vector<Store::SetRow> Store::set_rows(int page) const
{
    return page == SetLook ? set_look() : page == SetHome ? set_home() : page == SetSmp ? set_smp() : page == SetSources ? set_sources() : page == SetRedeem ? set_codes()
           : page == SetSaves ? set_saves() : set_main();
}

std::vector<Store::SetRow> Store::set_main() const
{
    std::vector<SetRow> out;
    std::string group;
    auto add = [&](int id, SetRow::Kind kind, const std::string &title, const std::string &sub, const std::string &about) -> SetRow & {
        SetRow r;
        r.id = id;
        r.kind = kind;
        r.title = title;
        r.sub = sub;
        r.about = about;
        r.group = group;
        group.clear();
        out.push_back(r);
        return out.back();
    };

    group = tr("This PS5");
    {
        int bad = 0, looking = 0;
        for (const Need &n : setup_items()) { bad += n.state == 0; looking += n.state == 2; }
        SetRow &r = add(SetCheck, SetRow::Button, tr("Check This PS5"),
                        bad ? plural(bad, N_("1 thing needs a look"), N_("{n} things need a look")) : looking ? std::string(tr("Looking\xE2\x80\xA6")) : std::string(tr("Everything games need is running")),
                        tr("Looks at your jailbreak, the payload loader, ShadowMountPlus, the internet and the clock, and says how to fix what isn't right."));
        r.button = trc("button", "Check");
        r.warn = bad > 0;
    }
    add(SetStorage, SetRow::Go, tr("Storage"), tr("How much room each game takes"),
        tr("Every game and app on this PS5 and its drives, with its size. Move one to another drive, give it a new title ID, or delete it."));
    add(SetFiles, SetRow::Go, tr("Files"), tr("Each drive, and what's on it"),
        tr("How full each drive is and what's using the space. Copy, move, rename and delete files and folders."));
    add(SetSaves, SetRow::Go, tr("Saves"), tr("Copies of each game's saves"),
        tr("Back up a game's saves to this PS5, a USB drive or your phone, and put an older copy back."));
    {
        std::string ver;
        const int st = engine().smp_state(ver);
        const std::string warn = smp_warning();
        SetRow &r = add(SetSmp, SetRow::Go, "ShadowMountPlus",
                        !warn.empty() ? warn : st == 1 ? (ver.empty() ? std::string(tr("Running")) : trf("Running {version}", {{"version", ver}})) : std::string(tr("Looking\xE2\x80\xA6")),
                        tr("Puts your installed games on the home screen. Get the newest one, choose your own file, or start it again."));
        r.warn = !warn.empty();
    }

    group = tr("Display");
    add(SetLook, SetRow::Go, tr("Customization"), tr("How the store looks"), tr("Home's rows, how big everything is, the backdrop, the colors, and how your Library is laid out."));
    {
        const std::string now = prefs_.language == 0 ? std::string(tr("Same as your PS5")) + " (" + language_choice(int(language()) + 1) + ")" : language_choice(prefs_.language);
        add(SetLanguage, SetRow::Button, tr("Language"), now, tr("The store's text, and what developers write about their games when a translation is ready.")).button = trc("button", "Change");
    }
    {
        SetRow &r = add(SetClock, SetRow::Choice, tr("Clock"), tr("Auto shows the time the way your PS5 does"), tr("The time at the top right."));
        r.choices = {tr("Auto"), "3:30 PM", "15:30"};
        r.value = prefs_.clock;
    }

    group = tr("Sound");
    add(SetSounds, SetRow::Switch, tr("Menu Sounds"), tr("Soft clicks for moving, opening pages and installing"), tr("The sounds you hear while moving through the store.")).value = sounds_on_;
    add(SetMusic, SetRow::Level, tr("Menu Music"), prefs_.music && prefs_.music_volume > 0 ? trf("{percent}%", {{"percent", std::to_string(prefs_.music_volume)}}) : std::string(tr("Off")),
        tr("Soft music while the store is open. Left and Right set how loud it is, Cross turns it on or off.")).value = prefs_.music ? prefs_.music_volume / 10 : 0;
    add(SetBootSound, SetRow::Switch, tr("Startup Sound"), tr("The hum and chime as the store opens"), tr("Plays once, with the logo.")).value = prefs_.boot_sound;

    group = tr("Installs and Updates");
    add(SetPlace, SetRow::Button, tr("Install New Apps To"), install_label(), tr("Updates go where each app already is. ShadowMountPlus finds apps on every drive.")).button = trc("button", "Change");
    add(SetAuto, SetRow::Switch, tr("Update Automatically"), tr("Installs new releases as soon as the store finds them"),
        tr("Updates download on their own after each check. Apps kept at an older version are left alone.")).value = prefs_.auto_all;
    {
        const int st = engine().update_check();
        std::string line = tr("Reads the catalog again and looks for new releases");
        if (st == 1) line = tr("Checking for updates\xE2\x80\xA6");
        else if (st == 3) line = tr("Couldn't reach GitHub to look for updates. Check this PS5's internet connection.");
        else if (st == 2)
        {
            const int n = int(update_apps().size()) + (engine().store_update().empty() ? 0 : 1);
            line = n ? plural(n, N_("1 update is ready."), N_("{n} updates are ready.")) : std::string(tr("Everything on this PS5 is up to date."));
        }
        SetRow &r = add(SetRefresh, SetRow::Button, tr("Check for Updates"), line, tr("Reads the catalog again, asks GitHub about the store and your games, and finds apps installed while the store was open."));
        r.button = trc("button", "Check");
        r.warn = st == 3;
    }
    add(SetRestore, SetRow::Button, tr("Restore My Apps"), tr("Put back the apps you had"), tr("From a linked phone, a USB drive, or a list you saved on your phone. Handy after a new jailbreak or a reset.")).button = trc("button", "Open");
    {
        SetRow &r = add(SetCache, SetRow::Button, tr("Clear Downloads Cache"),
                        clearing_ ? std::string(tr("Clearing\xE2\x80\xA6"))
                        : cache_now_ ? trf("{size} in {n} files", {{"size", size_text(cache_now_)}, {"n", std::to_string(cache_files_)}}) : std::string(tr("Empty")),
                        tr("Downloads the store keeps while it installs. What an install or the queue is using stays."));
        r.button = trc("button", "Clear");
    }
    add(SetRepair, SetRow::Button, tr("Repair RecompStore"), tr("Downloads the store's list and pictures again"), tr("For missing pictures or a list that looks wrong. Your apps, saves and settings stay.")).button = trc("button", "Repair");

    group = tr("Phone and Sources");
    {
        const LinkInfo li = engine().link_info();
        add(SetLink, SetRow::Go, tr("Link a Phone"), li.devices.empty() ? std::string(tr("Send apps to this PS5 from anywhere")) : plural((long long)li.devices.size(), N_("1 phone or PC linked"), N_("{n} phones and PCs linked")),
            tr("Link your phone or PC, then send this PS5 apps to install, sources to add and bug reports from recompstore.com."));
    }
    add(SetUpload, SetRow::Button, tr("Send Files From Your Phone"), tr("Over the same Wi-Fi, into Uploads"), tr("Send a disc image or any other file to this PS5 from a phone's browser. Your save backups can go to the phone too.")).button = trc("button", "Open");
    {
        const std::size_t n = engine().sources().size();
        add(SetSources, SetRow::Go, tr("Sources"), n ? plural((long long)n, N_("1 source added"), N_("{n} sources added")) : std::string(tr("Apps from a GitHub repo, or a list of them")),
            tr("Add apps that aren't in the catalog. They show up with the others and update the same way. RecompStore doesn't check them."));
    }
    add(SetRedeem, SetRow::Go, tr("Redeem a Code"), tr("Test a game before it's out"), tr("Got a code from a developer? The game goes in your Library, and stays on this PS5 for as long as RecompStore is installed."));

    group = tr("About");
    if (engine().tester())
        add(SetTesters, SetRow::Switch, tr("Testers-Only Apps"), engine().test_view() ? tr("Shown, marked Testers") : tr("Hidden: you see what everyone sees"),
            tr("This PS5 is a tester's. Turn it off to see the store as everyone else does.")).value = engine().test_view();
    add(SetNews, SetRow::Button, tr("What's New"), trf("In version {version}", {{"version", kVersion}}), tr("What changed in this version of the store.")).button = trc("button", "Open");
    add(SetHow, SetRow::Go, tr("How It Works"), tr("From your own disc to playing"), tr("Every game here needs your own copy. Four steps, once a game."));
    add(SetAbout, SetRow::Go, tr("About RecompStore"), trf("Version {version} (build {build})", {{"version", kVersion}, {"build", std::to_string(kBuild)}}), tr("The version, this PS5's ID, who made it, and where to get help."));
    return out;
}

std::vector<Store::SetRow> Store::set_look() const
{
    std::vector<SetRow> out;
    auto choice = [&](int id, const std::string &group, const std::string &title, const std::string &sub, std::vector<std::string> choices, int value, const std::string &about) {
        SetRow r;
        r.id = id;
        r.kind = SetRow::Choice;
        r.group = group;
        r.title = title;
        r.sub = sub;
        r.choices = std::move(choices);
        r.value = value;
        r.about = about;
        out.push_back(std::move(r));
    };
    auto flip = [&](int id, const std::string &group, const std::string &title, const std::string &sub, bool on, const std::string &about) {
        SetRow r;
        r.id = id;
        r.kind = SetRow::Switch;
        r.group = group;
        r.title = title;
        r.sub = sub;
        r.value = on;
        r.about = about;
        out.push_back(std::move(r));
    };
    const char *const behind[4] = {tr("Slow light in the color of the game you're on."), tr("A quiet grid, fading out toward the edges."), tr("Small points of light, drifting."),
                                   tr("The art of the game you're on, on Home and in Cover Flow.")};
    const int b = place_in(kBackdrops, 4, prefs_.backdrop);
    choice(SetBackdrop, tr("Look"), tr("Backdrop"), tr("Behind Home and the Library"), {tr("Aurora"), tr("Grid"), tr("Drift"), tr("Game Art")}, b, behind[b]);
    choice(SetAccent, "", tr("Accent Color"), tr("The color of buttons and highlights"), {tr("Game Art"), tr("Teal"), tr("Purple"), tr("Orange"), tr("Pink")}, std::clamp(prefs_.accent, 0, 4),
           prefs_.accent == 0 ? tr("Taken from the cover of the game you're on.") : tr("The same color everywhere."));
    choice(SetTheme, "", tr("Theme"), tr("Dark, or black for OLED screens"), {tr("Dark"), "OLED"}, prefs_.oled, prefs_.oled ? tr("True black behind everything, so an OLED screen's pixels turn off.") : tr("A deep navy blue."));

    const char *const sized[3] = {tr("The most on the screen. For a monitor, or when you sit close."), tr("Right for most TVs."), tr("Everything bigger, to read from across the room.")};
    const int z = std::clamp(prefs_.ui_size, 0, 2);
    choice(SetSize, "", tr("Interface Size"), tr("How big everything is"), {tr("Small"), tr("Medium"), tr("Large")}, z, sized[z]);

    const int s = place_in(kStarts, 3, prefs_.start_tab), v = place_in(kLibViews, 4, prefs_.lib_view);
    choice(SetStart, tr("Home and Library"), tr("Opens On"), tr("The first section you see"), {tr("Home"), tr("Catalog"), tr("Library")}, s, tr("Where the store starts."));
    {
        SetRow r;
        r.id = SetHome;
        r.kind = SetRow::Go;
        r.title = tr("Home Rows");
        r.sub = tr("What Home shows, and in what order");
        r.about = tr("Turn rows on and off, and put them in the order you like: the latest games, what's trending, the most liked, your own games and more.");
        out.push_back(std::move(r));
    }
    const char *const laid[4] = {tr("Tall covers, seven across."), tr("Each game's own wide art."), tr("One game to a line, with its version."), tr("A row of game cases you flick through.")};
    choice(SetLibView, "", tr("Library View"), tr("How your games are laid out"), {tr("Covers"), tr("Wide"), tr("List"), tr("Cover Flow")}, v, laid[v]);
    choice(SetLibOrder, "", tr("Library Order"), tr("Pinned games always come first"), {tr("Name"), tr("Newest"), tr("Updates")}, std::clamp(prefs_.lib_order, 0, 2),
           prefs_.lib_order == 0 ? tr("From A to Z.") : prefs_.lib_order == 1 ? tr("What you installed last comes first.") : tr("Games with an update ready come first."));
    choice(SetCase, "", tr("Case Color"), tr("The game cases in Cover Flow"), {tr("Black"), tr("Blue")}, prefs_.case_color, tr("The edges of each case."));

    flip(SetMotion, tr("Extras"), tr("Reduce Motion"), tr("Less movement on every screen"), prefs_.reduced_motion, tr("Pages and lists change at once, and the backdrop holds still."));
    flip(SetAdvanced, "", tr("Advanced Details"), tr("Title IDs and folders on each game's page"), prefs_.advanced, tr("Shows where each app is on this PS5 and the ID the system knows it by."));
    return out;
}

/* Home Rows: a switch for each, in their order. */
std::vector<Store::SetRow> Store::set_home() const
{
    std::vector<SetRow> out;
    for (const HomeRow &h : home_rows())
    {
        bool picks = h.key != "picks"; /* (only when there are any) */
        for (const Section &sec : catalog_.sections)
            picks = picks || sec.type == "developer" || sec.type == "collection" || ((sec.type == "games" || sec.type == "spotlight") && !sec.all && sec.category.empty() && !sec.ids.empty());
        if (!picks) continue;
        SetRow r;
        r.id = SetHomeRow;
        r.arg = h.key;
        r.kind = SetRow::Switch;
        r.title = h.title;
        r.value = h.on;
        r.about = home_moving_ ? tr("Up and Down move it. Press X when it's where you want it.") : tr("Press X to show or hide this row on Home. Press Square to move it.");
        out.push_back(std::move(r));
    }
    SetRow r;
    r.id = SetHomeReset;
    r.kind = SetRow::Button;
    r.title = tr("Back to How It Was");
    r.button = trc("button", "Reset");
    r.about = tr("Puts Home's rows back the way they came.");
    out.push_back(std::move(r));
    return out;
}

std::vector<Store::SetRow> Store::set_smp() const
{
    std::vector<SetRow> out;
    const JobState job = engine().job();
    const bool going = job.phase == Phase::Working && job.kind == "smpget";
    auto add = [&](int id, const std::string &title, const std::string &sub, const std::string &button, const std::string &about) {
        SetRow r;
        r.id = id;
        r.kind = SetRow::Button;
        r.title = title;
        r.sub = sub;
        r.button = button;
        r.about = about;
        out.push_back(r);
    };
    if (!catalog_.smp_url.empty())
    {
        std::string ver;
        const int st = engine().smp_state(ver);
        const bool same = st == 1 && smp_version_cmp(ver, catalog_.smp_version) == 0;
        add(SmpGet, trf("Get ShadowMountPlus {version}", {{"version", catalog_.smp_version}}),
            going ? (job.total ? trf("{percent}%", {{"percent", std::to_string(int(100.0 * double(job.done) / double(job.total)))}}) : step_text(job.step) + "\xE2\x80\xA6")
            : same ? std::string(tr("You have this one")) : std::string(tr("From drakmor's releases on GitHub")),
            going ? tr("Working\xE2\x80\xA6") : trc("button", "Get"), tr("Downloaded, checked and chosen as your file, then loaded. The store closes for a moment while it starts."));
    }
    const std::string smp = smp_path();
    add(SmpFile, tr("Your ShadowMountPlus File"), smp.empty() ? std::string(tr("None chosen")) : smp, smp.empty() ? trc("button", "Choose") : trc("button", "Change"),
        tr("The file the store starts when ShadowMountPlus isn't running."));
    add(SmpReload, tr("Start It Again"), tr("Sends your file to the payload loader"), opening_ ? tr("Closing\xE2\x80\xA6") : trc("button", "Start"),
        tr("The store closes for a moment while ShadowMountPlus restarts, then opens again."));
    add(SmpHome, tr("Refresh the Home Screen"), tr("Adds games that aren't on it yet"), opening_ ? tr("Closing\xE2\x80\xA6") : trc("button", "Refresh"),
        tr("The store closes for a moment while ShadowMountPlus adds new games, then opens again. If your jailbreak loads its own copy when it starts, update that copy too."));
    return out;
}

std::vector<Store::SetRow> Store::set_sources() const
{
    std::vector<SetRow> out;
    SetRow add;
    add.id = SrcAdd;
    add.kind = SetRow::Button;
    add.title = tr("Add a Source");
    add.sub = tr("Type it here, or send it from your phone: recompstore.com, My PS5");
    add.button = trc("button", "Add");
    add.about = tr("A GitHub repo with a PS5 app in its releases, or a list of repos someone made. RecompStore doesn't check apps from sources you add: add only ones you trust.");
    out.push_back(add);
    bool first = true;
    for (const Source &s : engine().sources())
    {
        SetRow r;
        r.id = SrcOne;
        r.arg = s.value;
        r.group = first ? tr("Your Sources") : "";
        first = false;
        r.title = s.name.empty() ? s.value : s.name;
        std::string line = s.kind == "list" ? tr("A list") : tr("A repo");
        if (s.state <= 1) line += std::string(" \xC2\xB7 ") + tr("Reading it\xE2\x80\xA6");
        else if (s.state == 4) line = trf("Taken down. {why}", {{"why", s.error}});
        else if (s.state == 3) line = s.error;
        else line += " \xC2\xB7 " + (s.apps ? plural((long long)s.apps, N_("1 app"), N_("{n} apps")) : std::string(tr("No PS5 apps in it")));
        r.warn = s.state >= 3;
        r.sub = line;
        r.about = s.value + (s.author.empty() ? "" : "\n" + trf("By {author}", {{"author", s.author}}));
        if (!s.problems.empty()) r.about += "\n" + plural((long long)s.problems.size(), N_("1 repo in it couldn't be used."), N_("{n} repos in it couldn't be used."));
        out.push_back(r);
    }
    return out;
}

std::vector<Store::SetRow> Store::set_codes() const
{
    std::vector<SetRow> out;
    std::string m, app;
    const bool checking = engine().redeem_state(m, app) == 1;
    SetRow enter;
    enter.id = CodeEnter;
    enter.kind = SetRow::Button;
    enter.title = tr("Enter a Code");
    enter.sub = checking ? std::string(tr("Checking your code\xE2\x80\xA6")) : !redeem_note_.empty() ? redeem_note_ : std::string(tr("Eight numbers, from the game's developer"));
    enter.warn = !checking && !redeem_note_.empty() && redeem_note_bad_;
    enter.button = trc("button", "Enter");
    enter.about = tr("The game goes in your Library, and stays on this PS5 for as long as RecompStore is installed.");
    out.push_back(enter);
    bool first = true;
    for (const App &a : catalog_.apps)
    {
        if (!a.beta) continue;
        SetRow r;
        r.id = CodeApp;
        r.arg = a.id;
        r.group = first ? tr("Games You Unlocked") : "";
        first = false;
        r.title = a.name;
        r.sub = inst_v(a.id).empty() ? trf("Version {version}", {{"version", bare(version_of(a))}}) + " \xC2\xB7 " + tr("Not installed") : version_line(a);
        r.about = a.blurb.empty() ? std::string(tr("A test build. Tell its developer how it runs from its page.")) : written(a.blurb);
        out.push_back(r);
    }
    return out;
}

void Store::count_saves()
{
    save_counts_.clear();
    for (const App &a : catalog_.apps)
        if (!a.saves.empty() && !a.custom && !inst_v(a.id).empty())
        {
            const auto l = engine().backups(a.id);
            save_counts_[a.id] = {int(l.size()), l.empty() ? std::string() : l.front().made.substr(0, 10)};
        }
}

std::vector<Store::SetRow> Store::set_saves() const
{
    std::vector<SetRow> out;
    std::vector<const App *> list;
    for (const App &a : catalog_.apps)
        if (save_counts_.count(a.id)) list.push_back(&a);
    sort_by("name", list);
    for (const App *a : list)
    {
        const auto &c = save_counts_.at(a->id);
        SetRow r;
        r.id = SaveApp;
        r.arg = a->id;
        r.title = a->name;
        r.sub = c.first ? plural(c.first, N_("1 copy"), N_("{n} copies")) + (c.second.empty() ? "" : " \xC2\xB7 " + trf("newest {date}", {{"date", long_date(c.second)}})) : std::string(tr("No copies yet"));
        r.about = tr("Make a copy of its saves now, or put an older one back. Copies are kept on this PS5, and on a USB drive or your phone if you like.");
        out.push_back(r);
    }
    return out;
}

/* ---- What a row does -------------------------------------------------------------------------- */

void Store::open_sub(int id)
{
    sub_was_ = sub_;
    sub_ = id;
    sub_t_ = 0;
    home_moving_ = 0;
    settings_note_.clear();
    if (id != SetNone)
    {
        set_spot_[id] = SetSpot();
        if (id == SetSaves) count_saves();
        if (id == SetStorage || id == SetFiles)
        {
            engine().look_console();
            con_select_ = false;
            con_marked_.clear();
            sto_at_ = 0;
            sto_y_ = sto_to_ = 0;
            drv_sel_ = drv_col_ = drv_app_ = 0;
            lib_note_.clear();
        }
        if (id == SetLink) { link_row_ = 0; link_armed_.clear(); }
        if (id == SetSmp) engine().ask_smp();
    }
    play(int(id == SetNone ? Sfx::Back : Sfx::Open));
}

/* Left or Right on a row with values (step -1 or 1), or Cross (0: the next one, round again). */
void Store::set_change(const SetRow &r, int step)
{
    if (r.id == SetMusic)
    {
        if (step == 0)
        {
            prefs_.music = !prefs_.music;
            if (prefs_.music && prefs_.music_volume == 0) prefs_.music_volume = 100;
        }
        else
        {
            const int v = std::clamp((prefs_.music ? prefs_.music_volume : 0) + step * 10, 0, 100);
            if (v == prefs_.music_volume && prefs_.music) return;
            prefs_.music_volume = v;
            prefs_.music = v > 0;
        }
        porpoise::sound::set_music(prefs_.music, music_level());
        save_prefs();
        play(int(step ? Sfx::Move : Sfx::Select));
        return;
    }
    const int n = int(r.choices.size());
    if (n == 0) return;
    const int v = step == 0 ? (r.value + 1) % n : std::clamp(r.value + step, 0, n - 1);
    if (v == r.value) return;
    switch (r.id)
    {
    case SetClock: prefs_.clock = v; break;
    case SetBackdrop: prefs_.backdrop = kBackdrops[v]; break;
    case SetAccent: prefs_.accent = v; break;
    case SetTheme: prefs_.oled = v == 1; break;
    case SetStart: prefs_.start_tab = kStarts[v]; break;
    case SetSize: prefs_.ui_size = v; home_rev_ = ~0u; break;
    case SetLibView: prefs_.lib_view = kLibViews[v]; break;
    case SetLibOrder: prefs_.lib_order = v; break;
    case SetCase: prefs_.case_color = v; break;
    default: return;
    }
    save_prefs();
    play(int(step ? Sfx::Move : Sfx::Select));
}

void Store::set_press(const SetRow &r)
{
    settings_note_.clear();
    if (r.kind == SetRow::Choice || r.kind == SetRow::Level) { set_change(r, 0); return; }
    auto flip = [&](bool &v) {
        v = !v;
        save_prefs();
        play(int(Sfx::Select));
    };
    switch (r.id)
    {
    case SetCheck: open_panel(PanelSetup); return;
    case SetStorage: case SetFiles: case SetSaves: case SetSmp: case SetLook: case SetHome: case SetLink: case SetSources: case SetRedeem: case SetHow: case SetAbout:
        open_sub(r.id);
        return;
    case SetLanguage: open_language(); return;
    case SetSounds:
        sounds_on_ = !sounds_on_;
        save_prefs();
        if (sounds_on_) play(int(Sfx::Select));
        return;
    case SetBootSound: flip(prefs_.boot_sound); return;
    case SetHomeRow:
    {
        auto rows = home_rows();
        for (HomeRow &h : rows)
            if (h.key == r.arg) h.on = !h.on;
        keep_home_rows(rows);
        play(int(Sfx::Select));
        return;
    }
    case SetHomeReset:
        keep_home_rows({});
        play(int(Sfx::Select));
        return;
    case SetMotion: flip(prefs_.reduced_motion); return;
    case SetAdvanced: flip(prefs_.advanced); return;
    case SetAuto:
        flip(prefs_.auto_all);
        if (prefs_.auto_all) auto_checks_ = 0; /* looked at now */
        return;
    case SetPlace:
    {
        places_t_ = -1; /* looked for again now */
        const auto places = install_places_now();
        const std::string now = engine().install_root();
        int at = -1;
        for (int i = 0; i < int(places.size()); ++i)
            if (places[std::size_t(i)].path == now) at = i;
        if (places.size() < 2 && at == 0)
        {
            settings_note_ = tr("There's nowhere else to install right now. Connect a USB drive or an M.2 SSD first.");
            settings_note_bad_ = true;
            play(int(Sfx::Error));
            return;
        }
        if (places.empty()) { play(int(Sfx::Error)); return; }
        engine().set_install_root(places[std::size_t((at + 1) % int(places.size()))].path);
        play(int(Sfx::Select));
        return;
    }
    case SetRefresh:
        if (engine().update_check() == 1) { play(int(Sfx::Error)); return; }
        engine().refresh();
        play(int(Sfx::Select));
        return;
    case SetRestore: open_myapps(); return;
    case SetCache: clear_cache(settings_note_, settings_note_bad_); return;
    case SetRepair:
        engine().repair();
        toast(tr("Repairing: RecompStore is downloading its list and pictures again. Your apps and saves stay as they are."));
        play(int(Sfx::Select));
        return;
    case SetUpload: open_upload(1, "", -1); return;
    case SetTesters:
        engine().set_test_view(!engine().test_view()); /* the other catalog, read now */
        toast(engine().test_view() ? tr("Showing testers-only apps") : tr("Showing what everyone sees"));
        play(int(Sfx::Select));
        return;
    case SetNews: open_panel(PanelNews); return;

    case SmpGet:
        if (!freed_ || engine().job().phase == Phase::Working || !engine().get_smp())
        {
            settings_note_ = !freed_ ? tr("RecompStore can't write to /data. Start etaHEN, then open the store again.") : tr("Wait for the current job to finish first.");
            settings_note_bad_ = true;
            play(int(Sfx::Error));
            return;
        }
        settings_note_ = trf("Getting ShadowMountPlus {version} from GitHub\xE2\x80\xA6", {{"version", catalog_.smp_version}});
        settings_note_bad_ = false;
        play(int(Sfx::Install));
        return;
    case SmpFile: open_smp_picker(); return;
    case SmpReload: start_reload_smp(false); return;
    case SmpHome: start_refresh_home(false); return;

    case SrcAdd: open_kb(1); return;
    case SrcOne:
        sheet_ = true;
        sheet_t_ = 0;
        sheet_kind_ = 2;
        sheet_value_ = r.arg;
        sheet_sel_ = 2; /* Close first */
        play(int(Sfx::Open));
        return;
    case CodeEnter: open_keypad(); return;
    case CodeApp: open(r.arg); return;
    case SaveApp:
        sv_seen_ = true;
        open_saves(r.arg);
        return;
    default: play(int(Sfx::Error)); return;
    }
}

void Store::update_settings40(float dt, bool l, bool r, bool u, bool d)
{
    sub_t_ = std::min(1.f, sub_t_ + dt * 5.f);
    if (sub_ == SetNone || sub_ == SetStorage) cache_look(false);
    if (sub_ != SetNone && pressed(pad::BtnCircle))
    {
        if (sub_ == SetStorage && con_select_)
        {
            con_select_ = false;
            con_marked_.clear();
            play(int(Sfx::Back));
            return;
        }
        if (home_moving_) { home_moving_ = 0; play(int(Sfx::Back)); return; }
        const bool home = sub_ == SetHome && sub_home_;
        open_sub(sub_ == SetHome && !sub_home_ ? SetLook : SetNone);
        sub_home_ = false;
        if (home) go_tab(Discover, -1); /* it was opened there */
        return;
    }
    if (sub_ == SetStorage) { update_storage40(dt, u, d); return; }
    if (sub_ == SetFiles) { update_drives(dt, l, r, u, d); return; }
    if (sub_ == SetLink) { update_link(dt, u, d); return; }
    if (sub_ == SetHow || sub_ == SetAbout)
    {
        if (sub_ == SetAbout && pressed(pad::BtnCross)) open_panel(PanelNews);
        return;
    }
    if (sub_ == SetSaves && sv_seen_ && !panel_)
    {
        sv_seen_ = false; /* back from a game's saves: counted again */
        count_saves();
    }
    const auto rows = set_rows(sub_);
    SetSpot &s = set_spot_[sub_];
    const int n = int(rows.size());
    if (n == 0) return;
    const int at = std::clamp(s.at + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
    if (sub_ == SetHome)
    {
        /* Square picks a row up; Up and Down carry it; Square or Cross puts it down. */
        const bool row = rows[std::size_t(s.at)].id == SetHomeRow;
        if (pressed(pad::BtnSquare) && row)
        {
            home_moving_ = !home_moving_;
            play(int(home_moving_ ? Sfx::Open : Sfx::Select));
            return;
        }
        if (home_moving_)
        {
            if (pressed(pad::BtnCross)) { home_moving_ = 0; play(int(Sfx::Select)); return; }
            if (at != s.at && rows[std::size_t(at)].id == SetHomeRow)
            {
                auto order = home_rows();
                auto place = [&](const std::string &key) { return std::find_if(order.begin(), order.end(), [&](const HomeRow &h) { return h.key == key; }); };
                std::iter_swap(place(rows[std::size_t(s.at)].arg), place(rows[std::size_t(at)].arg));
                keep_home_rows(order);
                s.at = at;
                play(int(Sfx::Move));
            }
            return;
        }
    }
    if (at != s.at)
    {
        s.at = at;
        settings_note_.clear();
        play(int(Sfx::Move));
    }
    const SetRow &row = rows[std::size_t(s.at)];
    if ((l || r) && (row.kind == SetRow::Choice || row.kind == SetRow::Level)) set_change(row, r ? 1 : -1);
    else if (pressed(pad::BtnCross)) set_press(row);
}

/* ---- Drawing ---------------------------------------------------------------------------------- */

void Store::sub_title(std::string &title, std::string &line) const
{
    title = tr("Settings");
    line = tr("Changes save on their own.");
    switch (sub_)
    {
    case SetLook: title = tr("Customization"); line = tr("How the store looks"); break;
    case SetHome: title = tr("Home Rows"); line = tr("What Home shows, and in what order."); break;
    case SetSmp: title = "ShadowMountPlus"; line = tr("Puts installed games on your home screen."); break;
    case SetSources: title = tr("Sources"); line = tr("Apps from a GitHub repo, or from a list of repos someone made."); break;
    case SetRedeem: title = tr("Redeem a Code"); line = tr("Got a code to test a game before it's out? Enter it here."); break;
    case SetSaves: title = tr("Saves"); line = tr("Copies of each game's saves, in case something goes wrong."); break;
    case SetLink: title = tr("Link a Phone"); line = tr("Send this PS5 apps, sources and bug reports from recompstore.com, wherever you are."); break;
    case SetHow: title = tr("How It Works"); line = tr("Every game here needs your own copy. RecompStore never downloads games."); break;
    case SetAbout: title = tr("About RecompStore"); line = trf("Version {version} (build {build})", {{"version", std::string(kVersion) + (*kVersionLabel ? std::string(", ") + kVersionLabel : std::string())}, {"build", std::to_string(kBuild)}}); break;
    default: break;
    }
}

void Store::draw_settings40(Gfx &gfx)
{
    const float slide = prefs_.reduced_motion ? 0.f : 26 * (1 - ease_out(sub_t_));
    if (sub_ == SetStorage) { draw_storage40(gfx); return; }
    if (sub_ == SetFiles) { draw_drives(gfx, slide); return; }
    if (sub_ == SetLink) { draw_link40(gfx); return; }
    if (sub_ == SetHow) { draw_how(gfx); return; }
    if (sub_ == SetAbout) { draw_about_store(gfx); return; }
    draw_set_list(gfx, sub_, slide);
}

void Store::draw_group(Gfx &gfx, const std::string &s, float x, float cy) { body(gfx, 700, 17, x, cy, C(kDim), s, Align::Left, 2.4f); }

void Store::draw_switch40(Gfx &gfx, float right, float cy, bool on)
{
    const float x = right - 62;
    gfx.panel(x, cy - 17, 62, 34, on ? C(kCyan) : C(kFrost, 0.2f), 1.f, 17);
    gfx.panel(on ? x + 33 : x + 5, cy - 12, 24, 24, on ? C(kMidnight) : C(kFrost), 1.f, 12);
}

void Store::draw_set_row(Gfx &gfx, const SetRow &r, float y, float k)
{
    draw_line(gfx, kX, y, row_w(), kRowH, k);
    const float x = kX + 6 * k, right = x + row_w() - 27, mid = y + kRowH / 2;
    float room = row_w() - 54;
    /* What's at its right end. */
    if (r.kind == SetRow::Go)
    {
        ico(gfx, Ico::ChevronRight, right - 14, mid, 28, C(kFrost));
        room -= 28 + 22;
    }
    else if (r.kind == SetRow::Button) room -= draw_pill40(gfx, right, mid, r.button, k > 0.5f, false) + 22;
    else if (r.kind == SetRow::Switch)
    {
        draw_switch40(gfx, right, mid, r.value != 0);
        room -= 62 + 22;
    }
    else if (r.kind == SetRow::Level)
    {
        /* Ten steps, and how many are on. */
        const float w = 10 * 22 + 9 * 5.f, x0 = right - w;
        for (int i = 0; i < 10; ++i) gfx.panel(x0 + float(i) * 27, mid - 6, 22, 12, i < r.value ? C(kCyan) : C(kFrost, 0.16f), 1.f, 4);
        room -= w + 26;
    }
    else
    {
        /* Its values side by side, the one that's on in white. Too long for the row: only that one, between arrows. */
        float px = 17, w = 0;
        std::vector<float> ws;
        for (; px >= 14; px -= 1)
        {
            ws.clear();
            w = 10;
            for (const std::string &c : r.choices) { ws.push_back(body_w(gfx, 600, px, c) + 34); w += ws.back(); }
            if (w <= 620) break;
        }
        if (w <= 620)
        {
            const float x0 = right - w;
            gfx.panel(x0, mid - 24.9f, w, 49.8f, C(kMidnight, 0.6f), 1.f, 24.9f);
            float cx = x0 + 5;
            for (std::size_t i = 0; i < ws.size(); ++i)
            {
                const bool on = int(i) == r.value;
                if (on) gfx.panel(cx, mid - 19.9f, ws[i], 39.8f, C(kFrost), 1.f, 19.9f);
                body(gfx, on ? 600 : 500, px, cx + ws[i] / 2, mid, C(on ? kMidnight : kMuted), r.choices[i], Align::Center);
                cx += ws[i];
            }
        }
        else
        {
            const std::string &now = r.choices[std::size_t(std::clamp(r.value, 0, int(r.choices.size()) - 1))];
            w = std::min(400.f, body_w(gfx, 600, 17, now) + 100);
            gfx.panel(right - w, mid - 24.9f, w, 49.8f, C(kMidnight, 0.6f), 1.f, 24.9f);
            ico(gfx, Ico::ChevronLeft, right - w + 24, mid, 20, C(kFrost, r.value > 0 ? 1.f : 0.3f));
            ico(gfx, Ico::ChevronRight, right - 24, mid, 20, C(kFrost, r.value + 1 < int(r.choices.size()) ? 1.f : 0.3f));
            body(gfx, 600, 17, right - w / 2, mid, C(kFrost), fit(gfx, body_font(600), 17 * kBodyK, w - 90, now), Align::Center);
        }
        room -= w + 22;
    }
    float tx = x + 27;
    if (r.id == SetHomeRow && home_moving_ && k > 0.01f)
    {
        /* Picked up: arrows beside its name. */
        ico(gfx, Ico::ChevronUp, tx + 13, mid - 13, 24, tone(k));
        ico(gfx, Ico::ChevronDown, tx + 13, mid + 13, 24, tone(k));
        tx += 44 * k;
        room -= 44;
    }
    if (r.id == SaveApp || r.id == CodeApp)
        if (const App *a = find(r.arg))
        {
            const float w = tall(*a) ? 42.f : 52.f, h = tall(*a) ? 63.f : 52.f;
            draw_art(gfx, *a, tx + (52 - w) / 2, mid - h / 2, w, h, tall(*a) ? 7.f : 11.f);
            tx += 52 + 20;
            room -= 72;
        }
    body(gfx, 500, 22, tx, r.sub.empty() ? mid : y + 31.5f, C(kFrost), fit(gfx, body_font(500), 22 * kBodyK, room, r.title));
    if (!r.sub.empty()) body(gfx, 400, 18, tx, y + 58.9f, r.warn ? C(0xFFC2A8) : C(kMuted), fit(gfx, body_font(400), 18 * kBodyK, room, r.sub));
}

void Store::draw_set_list(Gfx &gfx, int page, float slide)
{
    const auto rows = set_rows(page);
    SetSpot &s = set_spot_[page];
    const int n = int(rows.size());
    std::string title, line;
    sub_title(title, line);
    s.at = std::clamp(s.at, 0, std::max(0, n - 1));
    /* Where each row is: a heading over the first of a group (the very first list row sits a little
     * higher when its group has none). */
    std::vector<float> ys;
    float y = kFirst;
    for (int i = 0; i < n; ++i)
    {
        const bool head = !rows[std::size_t(i)].group.empty();
        if (head) y += i ? kHeadH - 24 + 34 : kHeadH;
        else if (i == 0) y += 17;
        ys.push_back(y);
        y += kPitch;
    }
    const float end = y - (kPitch - kRowH) + 34;
    if (n) s.to = std::clamp(ys[std::size_t(s.at)] + kRowH / 2 - (kTopEnd + foot_y()) / 2, 0.f, std::max(0.f, end - foot_y()));
    ease_to(s.y, s.to, dt_, 17);
    gfx.push_clip(0, kTopEnd - 8, gfx.design_w(), foot_y() - kTopEnd + 8, kTopFade);
    draw_title(gfx, title, line, slide - s.y);
    if (n == 0)
    {
        gfx.pop_clip();
        draw_empty(gfx, Ico::Saves, tr("No Saves to Copy Yet"), tr("Install a game that keeps saves, play it, and its saves show up here."), "", 0);
        return;
    }
    const bool here = !page_open_;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i)
        {
            if ((i == s.at) != (pass == 1)) continue;
            const SetRow &r = rows[std::size_t(i)];
            float ry = ys[std::size_t(i)] - s.y + slide;
            if (r.id == SetHomeRow)
            {
                /* A row that changed places glides to its new one. */
                auto at = k_.find("hr/" + r.arg);
                if (at == k_.end()) at = k_.emplace("hr/" + r.arg, ys[std::size_t(i)]).first;
                ease_to(at->second, ys[std::size_t(i)], dt_, 20);
                ry += at->second - ys[std::size_t(i)];
            }
            if (!r.group.empty() && ry > kTopEnd - 40 && ry < foot_y() + 60) draw_group(gfx, r.group, kX + 8, ry - 27);
            if (ry > foot_y() + 30 || ry + kRowH < kTopEnd - 40) continue;
            draw_set_row(gfx, r, ry, focus_k("set" + std::to_string(page) + "/" + std::to_string(r.id) + r.arg, i == s.at && here));
        }
    draw_set_panel(gfx, rows[std::size_t(s.at)], page);
    gfx.pop_clip();
}

/* Beside the list: the focused row's name, its value large when it has several, and what it does. */
void Store::draw_set_panel(Gfx &gfx, const SetRow &r, int page)
{
    const float x = panel_x(), w = kPanelW, in = 49, iw = w - in * 2;
    const auto name = wrap(gfx, Font::ExtraBold, 42 * kHeadK, iw, r.title, 2);
    std::vector<std::string> text;
    {
        std::size_t from = 0;
        while (from <= r.about.size())
        {
            const std::size_t nl = std::min(r.about.find('\n', from), r.about.size());
            for (const std::string &l : wrap(gfx, body_font(400), 22 * kBodyK, iw, r.about.substr(from, nl - from), 8)) text.push_back(l);
            from = nl + 1;
        }
    }
    const std::string note = !settings_note_.empty() ? settings_note_ : page == SetSmp ? smp_warning() : r.warn && page != SetSources ? r.sub : std::string();
    const bool bad = settings_note_.empty() || settings_note_bad_;
    const auto more = note.empty() ? std::vector<std::string>{} : wrap(gfx, body_font(600), 20 * kBodyK, iw, note, 6);
    const bool values = r.kind == SetRow::Choice && !r.choices.empty();
    float y = kPanelY;
    const float th = 88 + 46.2f * float(name.size()) + 20 + (values ? 130 : 0) + 33 * float(text.size()) + (more.empty() ? 0 : 22 + 30 * float(more.size())) + 49;
    const float h = std::min(std::max(420.f, th), foot_y() - 24 - y);
    gfx.panel(x, y, w, h, prefs_.oled ? C(0x0B0F18, 0.94f) : C(0x14283C, 0.92f), 0.72f, 28, C(kFrost, 0.1f), 1.f);
    body(gfx, 700, 18, x + in, y + 59, C(kCyan), page == SetSaves ? tr("Saves") : page == SetRedeem && r.id == CodeApp ? tr("Game") : tr("Setting"), Align::Left, 2.5f);
    y += 88 + 23.1f;
    for (const std::string &l : name) { head(gfx, 42, x + in, y, C(kFrost), l); y += 46.2f; }
    y += 20 - 23.1f;
    if (values)
    {
        gfx.panel(x + in, y, iw, 76, C(kFrost, 0.08f), 1.f, 20);
        const int n = int(r.choices.size()), v = std::clamp(r.value, 0, n - 1);
        ico(gfx, Ico::ChevronLeft, x + in + 38, y + 38, 28, C(kFrost, v > 0 ? 1.f : 0.3f));
        ico(gfx, Ico::ChevronRight, x + in + iw - 38, y + 38, 28, C(kFrost, v + 1 < n ? 1.f : 0.3f));
        head(gfx, 34, x + in + iw / 2, y + 38, C(kFrost), r.choices[std::size_t(v)], Align::Center);
        float dx = x + in + iw / 2 - (float(n) * 21 - 7) / 2;
        for (int i = 0; i < n; ++i)
        {
            const bool on = i == v;
            gfx.panel(dx, y + (on ? 94.f : 95.f), on ? 14.f : 12.f, on ? 14.f : 12.f, on ? C(kCyan) : C(kFrost, 0.22f), 1.f, 7);
            dx += on ? 23 : 21;
        }
        y += 130;
    }
    for (const std::string &l : text) { body(gfx, 400, 22, x + in, y + 16.5f, C(kSoft), l); y += 33; }
    if (!more.empty())
    {
        y += 22;
        for (const std::string &l : more) { body(gfx, 600, 20, x + in, y + 15, bad ? C(0xFFC2A8) : C(0x9FF0C6), l); y += 30; }
    }
}

/* ---- Link a Phone ------------------------------------------------------------------------------ */

void Store::draw_link40(Gfx &gfx)
{
    const LinkInfo li = engine().link_info();
    std::string title, line;
    sub_title(title, line);
    /* The devices make the page longer than the screen: it moves up to show the focused one. */
    const float first = 712, to = std::clamp(first + float(std::max(0, link_row_)) * kPitch - 760, 0.f, std::max(0.f, first + 48 + float(li.devices.size()) * kPitch + 24 - foot_y()));
    ease_to(sto_y_, link_row_ > 0 ? to : 0.f, dt_, 17);
    const float dy = -sto_y_;
    gfx.push_clip(0, kTopEnd - 8, gfx.design_w(), foot_y() - kTopEnd + 8, kTopFade);
    draw_title(gfx, title, line, dy);
    const float x = kX, y = 288 + dy, qs = 336;
    const bool have = li.code_state == 2 && !li.url.empty();
    gfx.panel(x, y, page_w(), qs + 52, prefs_.oled ? C(0x0B0F18, 0.94f) : C(0x14283C, 0.92f), 0.72f, 28, C(kFrost, 0.1f), 1.f);
    if (have) draw_qr(gfx, li.url, x + 26, y + 26, qs);
    else
    {
        gfx.panel(x + 26, y + 26, qs, qs, C(kFrost, 0.06f), 1.f, 22, C(kFrost, 0.12f), 1.f);
        if (li.code_state == 3)
        {
            const auto why = wrap(gfx, body_font(600), 19 * kBodyK, qs - 56, li.error.empty() ? std::string(tr("The site couldn't make a code.")) : li.error, 6);
            for (std::size_t i = 0; i < why.size(); ++i)
                body(gfx, 600, 19, x + 26 + qs / 2, y + 26 + qs / 2 + 28 * (float(i) - float(why.size() - 1) / 2), C(0xFFC2A8), why[i], Align::Center);
        }
        else draw_spinner(gfx, x + 26 + qs / 2, y + 26 + qs / 2, 22);
    }
    const float tx = x + 26 + qs + 52, tw = page_w() - (26 + qs + 52) - 49;
    body(gfx, 700, 18, tx, y + 58, C(kCyan), tr("Your Code"), Align::Left, 2.5f);
    const std::string code = li.code.size() == 6 ? li.code.substr(0, 3) + " " + li.code.substr(3) : li.code;
    gfx.text_mid(Font::ExtraBold, 78, tx, y + 122, C(kFrost, have ? 1.f : 0.25f), Align::Left, have ? code : std::string("--- ---"), 4);
    const auto how = wrap(gfx, body_font(400), 22 * kBodyK, std::min(tw, 980.f), tr("Scan it with your phone's camera, or go to recompstore.com/link in any browser and type it."), 2);
    float ty = y + 192;
    for (const std::string &l : how) { body(gfx, 400, 22, tx, ty, C(kSoft), l); ty += 33; }
    if (have)
    {
        char t[16];
        std::snprintf(t, sizeof t, "%d:%02d", li.expires_in / 60, li.expires_in % 60);
        body(gfx, 400, 18, tx, ty + 4, C(kMuted), trf("Good for {time}. A new one comes when it runs out.", {{"time", t}}));
    }
    draw_button(gfx, tx, y + qs - 34, li.code_state == 1 ? tr("Getting a Code\xE2\x80\xA6") : tr("New Code"), Ico::Restore, false, focus_k("link0", link_row_ == 0 && !page_open_));

    draw_group(gfx, tr("Linked to This PS5"), kX + 8, first + 14 + dy);
    for (std::size_t i = 0; i < li.devices.size(); ++i)
    {
        const LinkDevice &d = li.devices[i];
        const float ry = first + 38 + float(i) * kPitch + dy;
        if (ry > foot_y() + 30) break;
        const bool on = link_row_ == int(i) + 1;
        SetRow r;
        r.kind = SetRow::Button;
        r.title = d.label;
        if (!d.since.empty()) r.sub = trf("Linked {date}", {{"date", long_date(d.since.substr(0, 10))}});
        const std::string seen = ago(d.seen);
        if (!seen.empty()) r.sub += (r.sub.empty() ? "" : " \xC2\xB7 ") + trf("seen {when}", {{"when", seen}});
        r.button = on && link_armed_ == d.id ? tr("Unlink It?") : trc("button", "Unlink");
        draw_set_row(gfx, r, ry, focus_k("link" + d.id, on));
    }
    if (li.devices.empty())
        body(gfx, 400, 21, kX + 8, first + 62 + dy, C(kMuted), li.known || engine().online() ? tr("Nothing yet.") : tr("Your PS5 isn't online, so this can't be checked."));
    gfx.pop_clip();
}

/* ---- How It Works, About ------------------------------------------------------------------------- */

void Store::draw_how(Gfx &gfx)
{
    std::string title, line;
    sub_title(title, line);
    draw_title(gfx, title, line);
    static const Ico icons[4] = {Ico::Downloads, Ico::GameFiles, Ico::Usb, Ico::Play};
    const char *const names[4] = {tr("Install the Game"), tr("Copy Your Own Disc"), tr("Put It on Your PS5"), tr("Run Easy Setup")};
    const char *const texts[4] = {tr("Pick a game and press Install. That's the port: the program that runs the game on a PS5. It goes in its own folder and on your home screen."),
                                  tr("Make an image of your own copy, usually an .iso file. Each game's page says exactly which one it needs."),
                                  tr("On a USB drive, over FTP, or straight from your phone in Settings. Anywhere on the PS5 is fine."),
                                  tr("On the game's page, choose the file. RecompStore takes out what the game needs. You do it once: updates keep your files and saves.")};
    const float gap = 24, w = (page_w() - 3 * gap) / 4, y = 290, h = 460;
    for (int i = 0; i < 4; ++i)
    {
        const float x = kX + float(i) * (w + gap);
        gfx.panel(x, y, w, h, prefs_.oled ? C(0x0B0F18, 0.94f) : C(0x14283C, 0.92f), 0.72f, 28, C(kFrost, 0.1f), 1.f);
        gfx.panel(x + 32, y + 32, 64, 64, C(kCyan), 1.f, 18);
        ico(gfx, icons[i], x + 64, y + 64, 34, C(kMidnight));
        body(gfx, 700, 18, x + w - 32, y + 64, C(kDim), std::to_string(i + 1) + " / 4", Align::Right);
        const auto n = wrap(gfx, Font::ExtraBold, 30 * kHeadK, w - 64, names[i], 2);
        float ty = y + 142;
        for (const std::string &l : n) { head(gfx, 30, x + 32, ty, C(kFrost), l); ty += 36; }
        ty += 12;
        for (const std::string &l : wrap(gfx, body_font(400), 20 * kBodyK, w - 64, texts[i], 9)) { body(gfx, 400, 20, x + 32, ty, C(kSoft), l); ty += 30; }
    }
    body(gfx, 400, 20, kX, y + h + 46, C(kMuted), tr("Some games set themselves up another way, or need no files at all. Their page says so."));
}

void Store::draw_about_store(Gfx &gfx)
{
    std::string title, line;
    sub_title(title, line);
    draw_title(gfx, title, line);
    /* What it is and isn't, at the left; this PS5 and where to get help, at the right. */
    const float x = kX, y = 288, w = row_w(), in = 40, iw = w - in * 2;
    const auto a = wrap(gfx, body_font(400), 21 * kBodyK, iw,
                        tr("RecompStore doesn't host any game files or copyrighted game content, and neither do the GitHub repositories it links to. They hold only the ports and their tools. Every game needs your own legally "
                           "obtained copy, which you set up yourself. Title Updates the store downloads for you come from XboxUnity's community archive; RecompStore doesn't host them either."), 7);
    const auto b = wrap(gfx, body_font(400), 18 * kBodyK, iw,
                        tr("RecompStore and the games listed in it aren't affiliated with or endorsed by Sony Interactive Entertainment, Microsoft, or any game's publisher or developer. All trademarks belong to their owners."), 4);
    const std::string by = tr("Made by elripalda. Each game's page credits the people whose work it builds on.");
    const float h = 84 + 32 * float(a.size()) + 18 + 27 * float(b.size()) + 62 + 34;
    gfx.panel(x, y, w, h, prefs_.oled ? C(0x0B0F18, 0.94f) : C(0x14283C, 0.92f), 0.72f, 28, C(kFrost, 0.1f), 1.f);
    body(gfx, 700, 18, x + in, y + 48, C(kCyan), tr("Bring Your Own Disc"), Align::Left, 2.5f);
    float ty = y + 96;
    for (const std::string &l : a) { body(gfx, 400, 21, x + in, ty, C(kFrost), l); ty += 32; }
    ty += 14;
    for (const std::string &l : b) { body(gfx, 400, 18, x + in, ty, C(kMuted), l); ty += 27; }
    ty += 24;
    body(gfx, 500, 20, x + in, ty, C(kSoft), fit(gfx, body_font(500), 20 * kBodyK, iw, by));

    std::vector<std::pair<std::string, std::string>> facts;
    const std::string id = engine().install_id();
    if (id.size() >= 8) facts.push_back({tr("This PS5's ID"), id.substr(0, 8) + (engine().tester() ? std::string(" \xC2\xB7 ") + tr("Tester") : std::string())});
    facts.push_back({tr("Apps install to"), engine().install_root()});
    if (disp_w_) facts.push_back({tr("Display"), std::to_string(disp_w_) + " \xC3\x97 " + std::to_string(disp_h_)});
    facts.push_back({tr("Report a Bug"), "recompstore.com/report"});
    if (!catalog_.discord.empty()) facts.push_back({tr("Get Help"), catalog_.discord.rfind("https://", 0) == 0 ? catalog_.discord.substr(8) : catalog_.discord});
    if (!catalog_.kofi.empty()) facts.push_back({tr("Support It"), catalog_.kofi.rfind("https://", 0) == 0 ? catalog_.kofi.substr(8) : catalog_.kofi});
    facts.push_back({tr("Source Code"), "github.com/elripalda/RecompStore"});
    const float px = panel_x(), pw = kPanelW, ph = 40 + 78 * float(facts.size()) + 16;
    gfx.panel(px, y, pw, ph, C(kFrost, 0.06f), 1.f, 28, C(kFrost, 0.12f), 1.f);
    for (std::size_t i = 0; i < facts.size(); ++i)
    {
        const float ry = y + 28 + 78 * float(i);
        if (i) gfx.panel(px + 36, ry, pw - 72, 1, C(kFrost, 0.1f), 1.f, 0);
        body(gfx, 400, 17, px + 36, ry + 25, C(kMuted), facts[i].first);
        body(gfx, 600, 20, px + 36, ry + 53, C(kFrost), fit(gfx, body_font(600), 20 * kBodyK, pw - 72, facts[i].second));
    }
    draw_button(gfx, x, y + h + 28, tr("What's New"), Ico::Star, false, focus_k("about0", !page_open_));
}
} // namespace recomp
