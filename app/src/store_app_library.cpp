/* RecompStore - the sections, what the player keeps (prefs.json), pins, the lists the Library and
 * the Catalog are made from, Update All, and what an update brings.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_json.hpp"
#include "store_ui.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"
#include "ui_app_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
std::string lower(std::string s)
{
    for (char &c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
} // namespace

/* ---- Tabs ------------------------------------------------------------------------- */

std::string Store::tab_name(int kind) const
{
    switch (kind)
    {
    case Discover: return tr("Home");
    case AllApps: return tr("Catalog"); /* the whole store */
    case Library: return tr("Library"); /* what's on this PS5 */
    case Updates: return tr("Downloads");
    default: return tr("Settings");
    }
}

std::vector<int> Store::tab_order() const { return {Discover, AllApps, Library, Updates, Settings}; }

void Store::go_tab(int kind, int dir)
{
    tab_dir_ = dir;
    tab_ = kind;
    tab_t_ = 0;
    /* Each section opens at its top, on what was focused last where that still means something. */
    sub_ = sub_was_ = SetNone;
    con_select_ = false;
    con_marked_.clear();
    home_moving_ = 0;
    sub_home_ = false;
    if (kind == Library) flow_new_ = true;
    if (kind == AllApps) { cat_at_ = 0; cat_y_ = cat_to_ = 0; cat_chips_ = false; }
    if (kind != Settings) { lib_note_.clear(); settings_note_.clear(); }
    focus_id_.clear();
    play(int(Sfx::Tab));
}

/* ---- What the player keeps -------------------------------------------------------- */

void Store::load_prefs()
{
    Prefs p;
    if (load_prefs_file(data_ + "/prefs.json", p))
    {
        prefs_ = p;
        sounds_on_ = p.sounds;
    }
}

void Store::save_prefs()
{
    prefs_.sounds = sounds_on_;
    prefs_.last_version = kVersion; /* (2.2.2) */
    save_prefs_file(data_ + "/prefs.json", prefs_);
}

bool Store::pinned(const std::string &id) const
{
    return std::find(prefs_.pins.begin(), prefs_.pins.end(), id) != prefs_.pins.end();
}

void Store::toggle_pin(const std::string &id)
{
    const App *a = find(id);
    if (!a) return;
    auto it = std::find(prefs_.pins.begin(), prefs_.pins.end(), id);
    if (it != prefs_.pins.end())
    {
        prefs_.pins.erase(it);
        toast(trf("Unpinned {name}", {{"name", a->name}}));
    }
    else
    {
        prefs_.pins.insert(prefs_.pins.begin(), id);
        if (prefs_.pins.size() > 64) prefs_.pins.pop_back();
        toast(trf("Pinned {name} to Home", {{"name", a->name}}));
    }
    save_prefs();
    play(int(Sfx::Select));
}

/* ---- The Library's lists ------------------------------------------------------------ */

std::vector<const App *> Store::library_apps() const
{
    std::vector<const App *> pins, rest;
    for (const App &a : catalog_.apps)
    {
        const std::string v = inst_v(a.id);
        if (v.empty()) continue;
        (pinned(a.id) ? pins : rest).push_back(&a);
    }
    std::sort(pins.begin(), pins.end(), [&](const App *x, const App *y) {
        return std::find(prefs_.pins.begin(), prefs_.pins.end(), x->id) < std::find(prefs_.pins.begin(), prefs_.pins.end(), y->id);
    });
    auto by_name = [](const App *x, const App *y) { return lower(x->name) < lower(y->name); };
    if (prefs_.lib_order == 1)
    {
        /* Each app's time once, not once per comparison (a file's date each). */
        std::map<const App *, long long> when;
        for (const App *x : rest) when[x] = inst_time(x->id);
        std::stable_sort(rest.begin(), rest.end(), [&](const App *x, const App *y) {
            const long long tx = when[x], ty = when[y];
            return tx != ty ? tx > ty : by_name(x, y);
        });
    }
    else if (prefs_.lib_order == 2)
    {
        std::stable_sort(rest.begin(), rest.end(), by_name);
        std::stable_partition(rest.begin(), rest.end(), [&](const App *x) {
            bool up = false;
            state_of(*x, &up);
            return up;
        });
    }
    else
        std::stable_sort(rest.begin(), rest.end(), by_name);
    pins.insert(pins.end(), rest.begin(), rest.end());
    return pins;
}

std::vector<const App *> Store::update_apps() const
{
    std::vector<const App *> out;
    for (const App &a : catalog_.apps)
    {
        bool up = false;
        state_of(a, &up);
        if (up) out.push_back(&a);
    }
    return out;
}

void Store::sort_apps(const std::string &category, std::vector<const App *> &v) const
{
    /* (2.1) "manual" leaves the admin's order (the catalog's, as the apps come). The others keep
     * it for what they can't tell apart. */
    sort_by(catalog_.cat_sort[std::clamp(category_index(category), 0, 3)], v);
}

/* (2.2.3) The same, by a sort's name: "manual", "az", "installs", "new", "updated". */
void Store::sort_by(const std::string &mode, std::vector<const App *> &v) const
{
    if (mode == "manual" || v.size() < 2)
        return;
    std::map<const App *, std::string> names;
    for (const App *a : v) names[a] = lower(a->name);
    if (mode == "az")
    {
        std::stable_sort(v.begin(), v.end(), [&](const App *x, const App *y) { return names[x] < names[y]; });
        return;
    }
    if (mode == "installs")
    {
        /* Most installed first (the charts' count of consoles), then by name. */
        std::map<const App *, long long> n;
        for (const App *a : v)
        {
            const ChartStat *st = charts_.stat(a->id);
            n[a] = st ? st->installs : 0;
        }
        std::stable_sort(v.begin(), v.end(), [&](const App *x, const App *y) { return n[x] != n[y] ? n[x] > n[y] : names[x] < names[y]; });
        return;
    }
    /* "new", "updated": the charts' list in its order first, the rest after in the admin's. */
    const std::vector<std::string> &list = mode == "new" ? charts_.fresh : charts_.updated;
    std::map<const App *, std::size_t> at;
    for (const App *a : v) at[a] = std::size_t(std::find(list.begin(), list.end(), a->id) - list.begin());
    std::stable_sort(v.begin(), v.end(), [&](const App *x, const App *y) { return at[x] < at[y]; });
}

/* ---- Update All --------------------------------------------------------------------- */

void Store::start_update_all()
{
    if (!engine().queue().empty() || !queue_now_.empty())
    {
        /* Pressed again while it runs: stop after the one that's going. */
        engine().queue_clear();
        lib_note_ = tr("Stopping after this one.");
        lib_note_bad_ = false;
        play(int(Sfx::Back));
        return;
    }
    if (!freed_)
    {
        lib_note_ = tr("RecompStore can't write to /data. Start etaHEN, then open the store again.");
        lib_note_bad_ = true;
        play(int(Sfx::Error));
        return;
    }
    /* (2.2.2) Into the download queue, after anything already in it. */
    if (queue_total_ == 0) queue_failed_.clear();
    int added = 0;
    for (const App *a : update_apps())
        if (!queue_place(a->id) && engine().queue_add(a->id))
            ++added;
    if (!added)
    {
        play(int(Sfx::Error));
        return;
    }
    queue_total_ += added;
    lib_note_.clear();
    play(int(Sfx::Install));
    tick_queue();
}

void Store::tick_queue()
{
    /* (2.2.2) The engine keeps the queue; this starts the next one whenever nothing is going, and
     * says how a run of them went. */
    const JobState j = engine().job();
    if (!queue_now_.empty() && j.phase == Phase::Idle)
    {
        /* The one going: its result was taken by the screens (Done or Failed, acknowledged). */
        ++queue_done_;
        queue_now_.clear();
    }
    if (clash_ || moved_ || confirm_ || mng_ || panel_ == PanelDelete || opening_ || store_updating_ || !booted_ || catalog_.apps.empty())
        return; /* a question on screen (or the store closing): the rest waits for it */
    if (j.phase != Phase::Idle) return;
    if (engine().queue().empty())
    {
        if (queue_total_ > 0 && queue_now_.empty())
        {
            if (queue_total_ < 2)
            {
                queue_total_ = queue_done_ = 0;
                queue_failed_.clear();
                queue_fresh_ = false;
                return; /* one on its own: its page or Downloads said how it went */
            }
            const int ok = queue_done_ - int(queue_failed_.size());
            if (queue_failed_.empty())
                lib_note_ = queue_fresh_ ? plural(ok, "Installed or updated 1 app.", "Installed or updated {n} apps.")
                                         : plural(ok, "Updated 1 app.", "Updated {n} apps.");
            else
            {
                std::string names;
                for (std::size_t i = 0; i < queue_failed_.size() && i < 3; ++i)
                {
                    const App *a = find(queue_failed_[i]);
                    names += (i ? ", " : "") + (a ? a->name : queue_failed_[i]);
                }
                lib_note_ = queue_fresh_ ? trf("Installed or updated {n} of {all}. Didn't finish: {names}. Open it to see why.",
                                               {{"n", std::to_string(ok)}, {"all", std::to_string(queue_done_)}, {"names", names}})
                                         : trf("Updated {n} of {all}. Didn't finish: {names}. Open it to see why.",
                                               {{"n", std::to_string(ok)}, {"all", std::to_string(queue_done_)}, {"names", names}});
            }
            lib_note_bad_ = !queue_failed_.empty();
            if (tab_ != Updates || page_open_) toast(lib_note_, lib_note_bad_);
            play(int(queue_failed_.empty() ? Sfx::Complete : Sfx::Error));
        }
        queue_total_ = queue_done_ = 0;
        queue_failed_.clear();
        queue_fresh_ = false;
        return;
    }
    const std::string id = engine().queue_pump();
    if (!id.empty())
    {
        queue_now_ = id;
        if (queue_total_ <= queue_done_) queue_total_ = queue_done_ + 1; /* from before the store was opened */
    }
}

/* ---- Drawing pieces ----------------------------------------------------------------- */

/* ---- The Library ---------------------------------------------------------------------- */

namespace
{
/* The rows of Updates: Update all (when there are two or more), the store itself, the games. */
struct UpdateRow
{
    int kind; /* 0 Update all, 1 the store, 2 a game */
    const App *app;
};
} // namespace

/* ---- A category tab ------------------------------------------------------------------ */

const std::vector<Place> &Store::install_places_now() const
{
    /* The drives, looked for at most every two seconds (not every frame). */
    if (places_t_ < 0 || time_ - places_t_ > 2.f)
    {
        places_now_ = engine().install_places();
        places_t_ = time_;
    }
    return places_now_;
}

std::string Store::install_label() const
{
    const std::string now = engine().install_root();
    for (const Place &p : install_places_now())
        if (p.path == now) return p.label;
    /* Chosen before, on a drive that isn't connected now. */
    return now.rfind("/mnt/", 0) == 0 ? trf("{drive} (not connected)", {{"drive", now.substr(5, now.find('/', 5) - 5)}}) : std::string(tr("Console storage"));
}
} // namespace recomp

namespace recomp
{
/* ---- What the buttons do, for the hints ------------------------------------------- */

/* ---- (2.6) Updates: a tab of its own while something waits ------------------------------------ */

namespace
{
constexpr const char *kStoreRepoUp = "elripalda/RecompStore";
/* "v1.3.3", "1.3.3-PS5_R3": from its first digit, lower case, for matching an installed version. */
std::string vkey(const std::string &v)
{
    std::size_t i = 0;
    while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
    return lower(v.substr(i));
}
} // namespace

/* What's new since the version installed: an app's GitHub releases down to the one it has (the
 * newest alone when its own isn't among them); the store's, the site's words for that version, else
 * its GitHub releases newer than this one. 1 there, 0 still coming, -1 none. */
int Store::update_notes(const App *a, std::vector<Release> &out) const
{
    out.clear();
    std::vector<Release> all;
    std::string have;
    int st = -1;
    if (a)
    {
        st = page_notes(*a, all);
        have = vkey(inst_v(a->id));
    }
    else
    {
        const std::string v = vkey(engine().store_update());
        if (!catalog_.whats_new_body.empty() && vkey(catalog_.whats_new_version) == v)
        {
            Release r;
            r.tag = r.name = engine().store_update();
            r.body = catalog_.whats_new_body;
            out.push_back(r);
            return 1;
        }
        st = engine().notes(kStoreRepoUp, all);
        have = vkey(kVersion);
        if (st > 0) st = fresh_notes_state(kStoreRepoUp, engine().store_update(), all); /* (2.7.2) */
    }
    if (a && st > 0 && a->source == "github" && !a->repo.empty() && !a->beta)
        st = fresh_notes_state(a->repo, version_of(*a), all); /* (2.7.2) */
    if (st <= 0 || all.empty()) return st;
    for (const Release &r : all)
    {
        if (!have.empty() && vkey(r.tag) == have) break;
        if (r.prerelease) continue;
        out.push_back(r);
        if (out.size() >= 3) break;
    }
    bool found = false;
    for (const Release &r : all) found = found || (!have.empty() && vkey(r.tag) == have);
    if (!found && out.size() > 1) out.resize(1); /* its own not among them: the newest alone */
    return out.empty() ? -1 : 1;
}

/* (2.7.2) 1 when the notes have the version wanted (or don't need to); else asked for again, and 0
 * (still coming) until they come in; -1 when they came in still without it (never older notes in
 * its place). */
int Store::fresh_notes_state(const std::string &repo, const std::string &want, const std::vector<Release> &all) const
{
    const std::string w = vkey(want);
    if (w.empty()) return 1;
    for (const Release &r : all)
        if (vkey(r.tag) == w || vkey(r.name) == w) { notes_force_.erase(repo); return 1; }
    auto it = notes_force_.find(repo);
    if (it == notes_force_.end())
    {
        notes_force_[repo] = {engine().notes_fetches(repo), time_};
        engine().want_notes(repo, true);
        return 0;
    }
    if (engine().notes_fetches(repo) == it->second.first && time_ - it->second.second < 15) return 0;
    return -1;
}

/* The notes as lines, wrapped to width, at most max_lines (then a line to say there's more). */
const std::vector<Store::NoteLine> &Store::update_note_lines(Gfx &gfx, const std::string &key_in, const std::vector<Release> &rel, float width)
{
    /* (2.6) Laid out again when translations arrive, or the language changes. */
    const std::string key = key_in + "#" + language_code(language()) + std::to_string(engine().translations_seen()) + (prefs_.tr_written ? "t" : "o");
    auto it = upd_notes_.find(key);
    if (it != upd_notes_.end()) return it->second;
    if (upd_notes_.size() > 48) upd_notes_.clear();
    std::vector<NoteLine> &out = upd_notes_[key];
    notes_lines_for(gfx, rel, width, out);
    const std::size_t kMax = 16;
    if (out.size() > kMax)
    {
        out.resize(kMax);
        while (!out.empty() && out.back().kind == 5) out.pop_back();
        out.push_back({7, tr("There's more in its patch notes, on its page.")});
    }
    return out;
}

float Store::note_lines_height(const std::vector<NoteLine> &lines)
{
    float h = 0;
    for (const NoteLine &l : lines)
        h += l.kind == 0 ? 34.f : l.kind == 1 ? 26.f : l.kind == 2 ? 30.f : l.kind == 5 ? 12.f : 29.f;
    return h;
}

void Store::draw_note_lines(Gfx &gfx, const std::vector<NoteLine> &lines, float x, float y, float alpha)
{
    for (const NoteLine &l : lines)
    {
        switch (l.kind)
        {
        case 0: gfx.text_mid(Font::ExtraBold, 22, x, y + 17, C(kFrost, alpha), Align::Left, l.text); y += 34; break;
        case 1: gfx.text_mid(Font::Regular, 16, x, y + 12, C(kMuted, alpha), Align::Left, l.text); y += 26; break;
        case 2: gfx.text_mid(Font::Bold, 18, x, y + 15, C(kFrost, alpha), Align::Left, l.text); y += 30; break;
        case 4:
            gfx.panel(x + 4, y + 14 - 3, 6, 6, accent(alpha), 1.f, 3);
            gfx.text_mid(Font::Regular, 18, x + 24, y + 14, C(kBody, alpha), Align::Left, l.text);
            y += 29;
            break;
        case 6: gfx.text_mid(Font::Regular, 18, x + 24, y + 14, C(kBody, alpha), Align::Left, l.text); y += 29; break;
        case 5: y += 12; break;
        case 7: gfx.text_mid(Font::Regular, 17, x, y + 14, C(kMuted, alpha), Align::Left, l.text); y += 29; break;
        default: gfx.text_mid(Font::Regular, 18, x, y + 14, C(kBody, alpha), Align::Left, l.text); y += 29; break;
        }
    }
}

} // namespace recomp
