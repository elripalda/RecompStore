/* RecompStore 4.0 - Home: what there is to get. The focused one's art and name, with the popular games
 * and emulators on the first screen; under them what's trending, new and updated, what's coming, and the
 * categories. Which rows, and in what order, is the player's (Customization > Home Rows).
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
constexpr std::size_t kRowMost = 24;   /* a row's tiles: past that, the Catalog */
constexpr std::size_t kRankMost = 10;  /* Trending's: a top ten */
constexpr float kTitleGap = 57, kFirstGap = 55, kUnder = 65, kBetween = 48, kFirstBetween = 28; /* title to tiles (and on the first screen); the words under a tile; row to row */
constexpr float kPartH = 84;           /* a category's tile */

/* The rows Home can have, in the order they come in. */
struct RowKind { const char *key, *title; bool on; };
constexpr RowKind kRows[] = {
    {"popgames", N_("Popular Games"), true},
    {"popemus", N_("Popular Emulators"), true},
    {"trending", N_("Trending This Week"), true},
    {"new", N_("Latest Games"), true},
    {"upgames", N_("Recently Updated Games"), true},
    {"upemus", N_("Recently Updated Emulators"), true},
    {"upapps", N_("Recently Updated Apps and Tools"), true},
    {"picks", N_("Picked by RecompStore"), true},
    {"pins", N_("Pinned"), true},
    {"sources", N_("From Your Sources"), true},
    {"newapps", N_("Latest Emulators and Apps"), false},
    {"popapps", N_("Popular Apps and Tools"), false},
    {"liked", N_("Most Liked"), false},
    {"mine", N_("Your Games"), false},
    {"mineapps", N_("Your Emulators and Apps"), false},
    {"soon", N_("Games Coming Soon"), true},
    {"soonapps", N_("Emulators and Apps Coming Soon"), true},
    {"parts", N_("Categories"), true},
};

bool has(const std::vector<const App *> &v, const App *a) { return std::find(v.begin(), v.end(), a) != v.end(); }

} // namespace

std::vector<Store::HomeRow> Store::home_rows() const
{
    std::vector<HomeRow> out;
    /* As the player left them ("-" before a hidden one), then the ones a newer store brought, each after
     * the one it comes after by default. */
    for (const std::string &p : prefs_.home_rows)
        for (const RowKind &k : kRows)
            if (p == k.key || p == std::string("-") + k.key)
                if (std::find_if(out.begin(), out.end(), [&](const HomeRow &r) { return r.key == k.key; }) == out.end())
                    out.push_back({k.key, tr(k.title), p[0] != '-'});
    std::string before;
    for (const RowKind &k : kRows)
    {
        const auto same = [&](const std::string &key) { return std::find_if(out.begin(), out.end(), [&](const HomeRow &r) { return r.key == key; }); };
        if (same(k.key) == out.end())
            out.insert(before.empty() ? out.begin() : same(before) + 1, {k.key, tr(k.title), k.on});
        before = k.key;
    }
    return out;
}

void Store::keep_home_rows(const std::vector<HomeRow> &rows)
{
    prefs_.home_rows.clear();
    for (const HomeRow &r : rows) prefs_.home_rows.push_back((r.on ? "" : "-") + r.key);
    save_prefs();
    home_rev_ = ~0u;
}

std::vector<const App *> Store::popular(const std::string &category, std::size_t most) const
{
    std::vector<const App *> v;
    for (const App &a : catalog_.apps)
        if (!a.beta && !a.custom && a.category == category) v.push_back(&a);
    sort_by("installs", v);
    if (v.size() > most) v.resize(most);
    return v;
}

/* The charts' newest ("new") or last updated ("updated") of some categories ("games", "apps tools"). Only
 * the ones in that chart: what comes after them in the catalog isn't new. (No charts yet: the catalog's.) */
std::vector<const App *> Store::latest(const std::string &chart, const std::string &cats) const
{
    const std::vector<std::string> &list = chart == "new" ? charts_.fresh : charts_.updated;
    std::vector<const App *> v;
    for (const App &a : catalog_.apps)
        if (!a.beta && !a.custom && !a.soon && cats.find(a.category) != std::string::npos &&
            (list.empty() || std::find(list.begin(), list.end(), a.id) != list.end()))
            v.push_back(&a);
    sort_by(chart, v);
    if (v.size() > kRowMost) v.resize(kRowMost);
    return v;
}

std::vector<const App *> Store::yours(bool games) const
{
    std::vector<const App *> v;
    for (const App &a : catalog_.apps)
        if (tall(a) == games && !inst_v(a.id).empty()) v.push_back(&a);
    /* The ones installed last come first. */
    std::map<const App *, long long> when;
    for (const App *a : v) when[a] = inst_time(a->id);
    std::stable_sort(v.begin(), v.end(), [&](const App *x, const App *y) { return when[x] > when[y]; });
    return v;
}

void Store::build_home()
{
    /* Made again when the catalog changes, and every half second (an install, a pin). */
    if (home_rev_ == revision_ && time_ - home_at_ < 0.5f && time_ >= home_at_) return;
    home_rev_ = revision_;
    home_at_ = time_;
    std::vector<Shelf> out;
    auto add = [&](const std::string &key, const std::string &title, std::vector<const App *> apps, bool tall_row = false) -> Shelf * {
        if (apps.empty()) return nullptr;
        if (apps.size() > kRowMost) apps.resize(kRowMost);
        Shelf s;
        s.key = key;
        s.title = title;
        s.apps = std::move(apps);
        s.tall = tall_row;
        out.push_back(std::move(s));
        return &out.back();
    };
    /* Games and the rest together: the games as covers, the others as icons under them, a row each. */
    auto mixed = [&](const std::string &key, const std::string &title, const std::vector<const App *> &apps, const std::string &coll = "", const std::string &dev = "") {
        std::vector<const App *> games, others;
        for (const App *a : apps) (tall(*a) ? games : others).push_back(a);
        for (int i = 0; i < 2; ++i)
        {
            const auto &v = i == 0 ? games : others;
            const std::string t = i == 1 && !games.empty() ? trf("{title}: Emulators and Apps", {{"title", title}}) : title;
            if (Shelf *s = add(key + (i ? "/apps" : ""), t, v, i == 0))
            {
                s->coll = coll;
                s->dev = dev;
            }
        }
    };
    /* The rows set up in the admin: collections, developers, games picked by hand. */
    auto picks = [&] {
        for (std::size_t si = 0; si < catalog_.sections.size(); ++si)
        {
            const Section &sec = catalog_.sections[si];
            const std::string key = "sec" + std::to_string(si);
            std::vector<const App *> v;
            auto take = [&](const std::vector<std::string> &ids) {
                for (const std::string &id : ids)
                    if (const App *a = find(id); a && !a->beta && !a->soon && !a->custom && !has(v, a)) v.push_back(a);
            };
            if (sec.type == "developer")
            {
                const Developer *dv = dev_by_slug(sec.dev);
                if (!dv) continue;
                take(sec.ids);
                mixed(key, sec.title.empty() ? dv->name : sec.title, v, "", sec.dev);
            }
            else if (sec.type == "collection")
            {
                const Collection *c = collection(sec.collection);
                if (!c) continue;
                take(c->ids);
                mixed(key, sec.title.empty() ? c->title : sec.title, v, sec.collection);
            }
            else if ((sec.type == "games" || sec.type == "spotlight") && !sec.all && sec.category.empty())
            {
                take(sec.ids);
                mixed(key, sec.title, v);
            }
        }
    };

    if (!catalog_.apps.empty())
    {
        const std::vector<HomeRow> rows = home_rows();
        std::vector<const App *> fresh; /* what Latest Games has isn't in Recently Updated too */
        for (const HomeRow &r : rows)
            if (r.on && r.key == "new") fresh = latest("new", "games");
        for (const HomeRow &r : rows)
        {
            if (!r.on) continue;
            if (r.key == "new") add(r.key, r.title, fresh, true);
            else if (r.key == "newapps") add(r.key, r.title, latest("new", "emulators apps tools"));
            else if (r.key == "upgames")
            {
                std::vector<const App *> v = latest("updated", "games");
                v.erase(std::remove_if(v.begin(), v.end(), [&](const App *a) { return has(fresh, a); }), v.end());
                add(r.key, r.title, v, true);
            }
            else if (r.key == "upemus") add(r.key, r.title, latest("updated", "emulators"));
            else if (r.key == "upapps") add(r.key, r.title, latest("updated", "apps tools"));
            else if (r.key == "parts")
            {
                Shelf s;
                s.kind = Shelf::Parts;
                s.key = r.key;
                s.title = r.title;
                out.push_back(std::move(s));
            }
            else if (r.key == "trending")
            {
                std::vector<const App *> t;
                for (const std::string &id : charts_.trending)
                    if (const App *a = find(id); a && !a->beta && !a->soon && tall(*a) && !has(t, a) && t.size() < kRankMost) t.push_back(a);
                if (t.size() >= 4)
                    if (Shelf *s = add(r.key, r.title, t, true)) s->ranked = true;
            }
            else if (r.key == "popemus") add(r.key, r.title, popular("emulators", kRowMost));
            else if (r.key == "picks") picks();
            else if (r.key == "pins")
            {
                std::vector<const App *> v;
                for (const std::string &id : prefs_.pins)
                    if (const App *a = find(id); a && !a->soon) v.push_back(a);
                mixed(r.key, r.title, v);
            }
            else if (r.key == "sources")
            {
                std::vector<const App *> v;
                for (const App &a : catalog_.apps)
                    if (a.custom) v.push_back(&a);
                mixed(r.key, r.title, v);
            }
            else if (r.key == "popgames") add(r.key, r.title, popular("games", kRowMost), true);
            else if (r.key == "popapps")
            {
                /* One of each after the other. */
                const auto a = popular("apps", kRowMost / 2), t = popular("tools", kRowMost / 2);
                std::vector<const App *> v;
                for (std::size_t i = 0; i < std::max(a.size(), t.size()); ++i)
                {
                    if (i < a.size()) v.push_back(a[i]);
                    if (i < t.size()) v.push_back(t[i]);
                }
                add(r.key, r.title, v);
            }
            else if (r.key == "liked")
            {
                std::vector<const App *> v;
                for (const auto &kv : charts_.likes) { if (const App *a = find(kv.first); a && !a->beta && !a->soon && !has(v, a) && v.size() < kRowMost * 2) v.push_back(a); }
                mixed(r.key, r.title, v);
            }
            else if (r.key == "mine" || r.key == "mineapps") add(r.key, r.title, yours(r.key == "mine"), r.key == "mine");
            else if (r.key == "soon" || r.key == "soonapps")
            {
                Shelf s;
                s.kind = Shelf::Soon;
                s.key = r.key;
                s.title = r.title;
                s.tall = s.request = r.key == "soon";
                for (const App &a : catalog_.soon)
                    if (tall(a) == s.tall) s.apps.push_back(&a);
                if (s.count()) out.push_back(std::move(s));
            }
        }
        Shelf c;
        c.kind = Shelf::Custom;
        c.key = "custom";
        out.push_back(std::move(c));
    }
    /* Where each one is, and how big. The first rows make the first screen: they end at its foot, with
     * tiles as large as leave the focused one's name its room (their own are up there, not under them);
     * the rest go below. */
    const int firsts = std::min(home_firsts_, int(out.size()));
    const float foot = foot_y() - 40; /* (the arrow is under them) */
    float units = 0, fixed = 0;
    for (int i = 0; i < firsts; ++i)
    {
        const Shelf &s = out[std::size_t(i)];
        fixed += kFirstGap + (i ? kFirstBetween : 0) + (home_firsts_ == 1 ? kUnder : 0);
        if (s.kind == Shelf::Parts || s.kind == Shelf::Custom) fixed += kPartH;
        else units += s.tall ? 1.5f : 0.86f;
    }
    const float most = home_firsts_ == 1 ? 236.f : 200.f, tile = units > 0 ? std::min(most, (foot - 356 - fixed) / units) : 0.f;
    float y = foot - fixed - tile * units;
    home_top_ = y;
    int row = 0;
    for (Shelf &s : out)
    {
        s.first = row++ < firsts;
        const float gap = s.first ? kFirstGap : kTitleGap, between = s.first ? kFirstBetween : kBetween;
        s.y = y;
        if (s.kind == Shelf::Parts)
        {
            s.tw = (page_w() - 3 * 20) / 4, s.th = kPartH, s.step = s.tw + 20;
            s.h = gap + s.th;
        }
        else if (s.kind == Shelf::Custom)
        {
            s.tw = 440, s.th = 84, s.step = s.tw;
            s.h = s.th;
        }
        else
        {
            s.names = !s.first || home_firsts_ == 1;
            s.tw = s.first ? s.tall ? tile : tile * 0.86f : 212.f;
            s.th = s.tall ? s.tw * 1.5f : s.tw;
            s.lead = s.ranked ? s.tw * 0.54f : 0.f;
            s.step = s.lead + s.tw + (s.first ? 22 : 26);
            s.h = gap + s.th + (s.names ? kUnder : 0);
        }
        y += s.h + between;
        /* The first row that isn't on the first screen starts under it: nothing's cut in half there. */
        if (row == firsts) y = std::max(y, foot_y() + 26);
    }
    shelves_ = std::move(out);
    /* The row focused stays the row focused, wherever it went. */
    int at = -1;
    for (int i = 0; i < int(shelves_.size()); ++i)
        if (shelves_[std::size_t(i)].key == home_key_) at = i;
    if (at < 0 && home_key_.empty()) at = 0;
    home_row_ = std::clamp(at >= 0 ? at : home_row_, 0, std::max(0, int(shelves_.size()) - 1));
}

const App *Store::home_app() const
{
    if (shelves_.empty()) return nullptr;
    const Shelf &s = shelves_[std::size_t(std::clamp(home_row_, 0, int(shelves_.size()) - 1))];
    if (s.apps.empty()) return nullptr;
    auto it = home_col_.find(s.key);
    const int c = it == home_col_.end() ? 0 : it->second;
    return c >= 0 && c < int(s.apps.size()) ? s.apps[std::size_t(c)] : nullptr;
}

/* How far a row's tiles are moved along, with col focused: it goes to the middle once there's more
 * on both sides. */
float Store::shelf_to(const Shelf &s, int col) const
{
    const float all = float(s.count()) * s.step - (s.step - s.lead - s.tw);
    return std::clamp(s.mid(col) - page_w() / 2, 0.f, std::max(0.f, all - page_w()));
}

void Store::update_home(float dt, int moves, bool u, bool d)
{
    if (no_catalog()) { retry_catalog(); return; }
    if (shelves_.empty()) return;
    const int n = int(shelves_.size());
    home_row_ = std::clamp(home_row_, 0, n - 1);
    {
        const Shelf &s = shelves_[std::size_t(home_row_)];
        int &col = home_col_[s.key];
        col = std::clamp(col, 0, std::max(0, s.count() - 1));
        if (moves)
        {
            const int c = std::clamp(col + moves, 0, std::max(0, s.count() - 1));
            if (c != col) { col = c; play(int(Sfx::Move)); }
        }
        const int to = std::clamp(home_row_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
        if (to != home_row_)
        {
            /* Onto the tile nearest the one focused, as the rows stand now. */
            const float fx = s.mid(col) - k_["hx/" + s.key];
            const Shelf &t = shelves_[std::size_t(to)];
            const float off = k_["hx/" + t.key];
            int best = 0;
            float best_d = 1e9f;
            for (int i = 0; i < t.count(); ++i)
            {
                const float dx = std::fabs(t.mid(i) - off - fx);
                if (dx < best_d) { best_d = dx; best = i; }
            }
            home_col_[t.key] = best;
            home_row_ = to;
            play(int(Sfx::Move));
        }
    }
    const Shelf &s = shelves_[std::size_t(home_row_)];
    home_key_ = s.key;
    const int col = home_col_[s.key];
    /* What fits on the first screen is focused there; under it the focused row goes to the middle. */
    const Shelf &last = shelves_.back();
    const float most = std::max(0.f, last.y + last.h + 40 - foot_y());
    home_to_ = s.y + s.h + 12 <= foot_y() ? 0.f : std::clamp(s.y + s.h / 2 - (kTopEnd + foot_y()) / 2, 0.f, most);
    ease_to(home_y_, home_to_, dt);
    for (const Shelf &r : shelves_)
    {
        auto it = home_col_.find(r.key);
        ease_to(k_["hx/" + r.key], shelf_to(r, it == home_col_.end() ? 0 : it->second), dt, 18);
    }
    const App *a = home_app();
    if (a) focus_id_ = a->id;
    if (a && !s.coll.empty() && pressed(pad::BtnTriangle)) open_collection(s.coll);
    else if (a) tile_buttons(*a);
    else if (pressed(pad::BtnCross))
    {
        if (s.kind == Shelf::Parts) show_part(col == 0 ? PartGames : col == 1 ? PartEmulators : col == 2 ? PartApps : PartTools);
        else if (s.kind == Shelf::Custom)
        {
            go_tab(Settings, 1);
            open_sub(SetHome);
            sub_home_ = true;
        }
        else open_side(SideRequest);
    }
    else if (pressed(pad::BtnTriangle) || pressed(pad::BtnSquare)) play(int(Sfx::Error));
}

/* ---- What it says about the focused one ------------------------------------------------- */

std::string Store::primary_word(const App &a) const
{
    if (a.soon) return "";
    const JobState job = engine().job();
    if (job.phase == Phase::Working && job.app_id == a.id)
    {
        if (job.kind == "delete") return tr("Deleting\xE2\x80\xA6");
        if (job.kind == "setup") return tr("Setting up\xE2\x80\xA6");
        if (job.total && job.step.rfind("Download", 0) == 0)
            return trf("Downloading {percent}%", {{"percent", std::to_string(int(100.0 * double(job.done) / double(job.total)))}});
        return inst_v(a.id).empty() ? tr("Installing\xE2\x80\xA6") : tr("Updating\xE2\x80\xA6");
    }
    if (queue_place(a.id) > 1) return tr("Waiting");
    const std::string inst = inst_v(a.id);
    if (store_too_old(a) && (inst.empty() || inst == "?")) return tr("Update RecompStore");
    if (inst.empty()) return tr("Install");
    if (inst == "?") return tr("Manage It Here");
    bool up = false;
    state_of(a, &up);
    if (up) return trc("button", "Update");
    if (!game_ready(a)) return tr("Easy Setup");
    if (a.payload) return tr("Send");
    return tall(a) ? tr("Play") : trc("button", "Open");
}

Store::Ico Store::primary_icon(const App &a) const
{
    const std::string inst = inst_v(a.id);
    if (inst.empty() || inst == "?") return Ico::Downloads;
    bool up = false;
    state_of(a, &up);
    if (up) return Ico::Update;
    if (!game_ready(a)) return Ico::GameFiles;
    if (a.payload) return Ico::Upload;
    return tall(a) ? Ico::Play : Ico::Apps;
}

std::string Store::hero_kicker(const App &a) const
{
    if (a.soon) return tr("Coming Soon");
    bool up = false;
    state_of(a, &up);
    if (up) return tr("Update Ready");
    if (!inst_v(a.id).empty()) return game_ready(a) ? tr("Installed") : tr("One More Step");
    if (a.beta) return tr("Beta");
    if (a.testing) return tr("Testers Only");
    const ChartStat *st = charts_.stat(a.id);
    if (st && st->installs > 0)
    {
        std::string t = plural(st->installs, N_("Installed on 1 console"), N_("Installed on {n} consoles"));
        const std::string raw = std::to_string(st->installs);
        if (const std::size_t p = t.find(raw); p != std::string::npos) t.replace(p, raw.size(), grouped(st->installs));
        return t;
    }
    return kind_word(a);
}

std::string Store::hero_meta(const App &a) const
{
    std::string out;
    if (const ConsoleName *c = tall(a) ? console_name(a.console) : nullptr) out = tr(c->name);
    else out = kind_word(a);
    std::string more;
    const std::string inst = inst_v(a.id);
    if (a.soon) more = a.date.empty() ? a.blurb : a.date;
    else if (!inst.empty())
    {
        bool up = false;
        const std::string st = state_of(a, &up);
        more = inst == "?" || up || !kept_at(a).empty() ? st : trf("Version {version}", {{"version", inst.substr(version_start(inst))}});
        if (!game_ready(a)) more = tr("Add your game files to play");
    }
    else if (!a.needs.empty()) more = trf("You bring: {thing}", {{"thing", a.needs}});
    else if (!a.blurb.empty()) more = written(a.blurb);
    else if (!a.size.empty()) more = a.size;
    if (!more.empty()) out += " \xC2\xB7 " + more;
    return out;
}

/* Nothing to show yet: the catalog couldn't be read, and none was kept from before. */
bool Store::no_catalog() const { return catalog_.apps.empty() && !engine().loading() && !engine().online(); }

void Store::retry_catalog()
{
    if (!pressed(pad::BtnCross)) return;
    engine().refresh();
    play(int(Sfx::Select));
}

void Store::draw_no_catalog(Gfx &gfx)
{
    if (no_catalog()) draw_empty(gfx, Ico::Internet, tr("Can't Reach RecompStore"), tr("Check this PS5's internet connection, then try again."), tr("Try Again"), 1);
    else draw_spinner(gfx, gfx.design_w() / 2, 520, 34);
}

/* A game's logo, or its name until there's one: the logo comes in on its own once it's loaded, and the
 * name isn't shown in the moment before it. */
bool Store::logo_or_name(Gfx &gfx, const App &a, float x, float y, float w, float h, float &in)
{
    const bool loading = !a.logo_file.empty() && !pic(a, PicLogo);
    if (loading && logo_wait_ < 0.8f) { logo_wait_ += dt_; in = 0; return true; }
    if (!loading) logo_wait_ = 0;
    in = prefs_.reduced_motion ? 1.f : std::min(1.f, in + dt_ * 6.f);
    return draw_logo(gfx, a, LogoPlace{}, x, y, w, h, in) >= 0;
}

void Store::draw_home(Gfx &gfx)
{
    const float W = gfx.design_w();
    if (shelves_.empty()) { draw_no_catalog(gfx); return; }
    const float y = home_y_;
    /* The words at the top end right over the first row; the logo has what's left, up to a size. */
    const float meta_y = home_top_ - 47, logo_h = std::clamp(meta_y - 29 - 178, 90.f, home_firsts_ == 1 ? 210.f : 160.f), logo_y = meta_y - 29 - logo_h;
    gfx.push_clip(0, kTopEnd - 8, W, foot_y() - kTopEnd + 8, kTopFade);
    /* The focused one, at the top of the page. */
    if (const App *a = y < 330 ? find(focus_id_) : nullptr)
    {
        if (hero_txt_id_ != a->id)
        {
            hero_txt_id_ = a->id;
            hero_txt_ = prefs_.reduced_motion ? 1.f : 0.f;
            hero_logo_ = pic(*a, PicLogo) ? 1.f : 0.f;
            logo_wait_ = 0;
        }
        hero_txt_ = std::min(1.f, hero_txt_ + dt_ * 5.f);
        const float t = ease_out(hero_txt_), al = (0.3f + 0.7f * t) * clamp01(1.f - y / 300), dx = (1 - t) * 14;
        gfx.set_layer(under_dx_ + dx, -y, al * under_a_);
        body(gfx, 700, 18, kX, logo_y - 25, tone(), caps(hero_kicker(*a)), Align::Left, 2.5f);
        if (!logo_or_name(gfx, *a, kX, logo_y, 620 + std::max(0.f, logo_h - 112) * 3, logo_h, hero_logo_))
        {
            /* No logo: an app's icon and its name, a game's name on its own. */
            float x = kX, room = page_w() - 600;
            if (!tall(*a))
            {
                const float side = std::min(logo_h, 136.f);
                draw_art(gfx, *a, x, logo_y + logo_h - side, side, side, 22);
                x += side + 28;
                room -= side + 28;
            }
            float px = 64 + (std::min(logo_h, 136.f) - 112) * 0.3f;
            while (px > 40 && head_w(gfx, px, a->name) > room) px -= 4;
            head(gfx, px, x, logo_y + logo_h - std::min(logo_h, 136.f) / 2, C(kFrost), fit(gfx, Font::ExtraBold, px * kHeadK, room, a->name));
        }
        ico(gfx, tall(*a) ? Ico::Games : category_index(a->category) == 1 ? Ico::Emulators : category_index(a->category) == 3 ? Ico::Tools : Ico::Apps, kX + 12, meta_y, 24, C(kSoft));
        body(gfx, 500, 22, kX + 34, meta_y, C(kSoft), fit(gfx, body_font(500), 22 * kBodyK, page_w() - 600, hero_meta(*a)));
        gfx.set_layer(under_dx_, 0, under_a_);
    }
    /* The rows, the focused one last (its tile is over the ones beside it). */
    const float bottom = foot_y();
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < int(shelves_.size()); ++i)
        {
            if ((i == home_row_) != (pass == 1)) continue;
            const Shelf &s = shelves_[std::size_t(i)];
            const float at = s.y - y, tw = s.tw, th = s.th;
            if (at > bottom || at + s.h < kTopEnd - 40) continue;
            const float ty = at + (s.kind == Shelf::Custom ? 0.f : s.first ? kFirstGap : kTitleGap);
            head(gfx, s.first ? 24.f : 27.f, kX, at + (s.first ? 14 : 14.9f), C(kFrost), s.title);
            if (!s.dev.empty())
                if (const Developer *dv = dev_by_slug(s.dev); dv && dv->verified)
                    draw_seal(gfx, kX + head_w(gfx, 27, s.title) + 20, at + 14.9f, 22, C(kCyan));
            const float off = k_["hx/" + s.key];
            const int col = home_col_.count(s.key) ? home_col_[s.key] : 0;
            const int n = s.count(), first = std::max(0, int((off - kX - 20) / s.step)), last = std::min(n - 1, int((off + W - kX) / s.step));
            for (int step = 0; step < 2; ++step)
                for (int j = first; j <= last; ++j)
                {
                    const bool here = i == home_row_ && j == col;
                    if (here != (step == 1)) continue;
                    const float x = kX + float(j) * s.step + s.lead - off;
                    const float k = focus_k("h/" + s.key + "/" + std::to_string(j), here && !page_open_);
                    if (s.kind == Shelf::Parts) { draw_part(gfx, j, x, ty, tw, th, k); continue; }
                    if (s.kind == Shelf::Custom) { draw_button(gfx, x, ty + 12, tr("Customize Home"), Ico::Palette, false, k); continue; }
                    if (s.request && j == int(s.apps.size())) { draw_request(gfx, x, ty, tw, th, k); continue; }
                    const App &a = *s.apps[std::size_t(j)];
                    if (s.ranked) draw_rank(gfx, j + 1, x, ty + th, tw, k);
                    draw_card(gfx, a, x, ty, tw, th, k, badge_of(a));
                    if (s.names) draw_card_text(gfx, a, x, ty + th, tw, k);
                }
        }
    gfx.pop_clip();
    /* There's more below: an arrow, on the first screen. */
    if (y < 20 && int(shelves_.size()) > home_firsts_) ico(gfx, Ico::ChevronDown, W / 2, foot_y() - 21, 30, C(kFrost, 0.75f * (1 - y / 20)));
}

/* A place in a top ten: a large number standing behind the cover's left edge, only its outline, in the
 * game's colour when it's focused. x: the cover's left, base: its bottom. */
void Store::draw_rank(Gfx &gfx, int n, float x, float base, float w, float k)
{
    const float px = w * (n < 10 ? 1.06f : 0.74f), cy = base - px * 0.36f - 8 * k, tight = n < 10 ? 0.f : -px * 0.07f;
    const std::string s = std::to_string(n);
    const float left = x - 0.80f * gfx.measure(Font::ExtraBold, px, s, tight) - 4 * k;
    const Color line = C(0x9FB0C6), lit = tone();
    const Color c{line.r + (lit.r - line.r) * k, line.g + (lit.g - line.g) * k, line.b + (lit.b - line.b) * k, 1.f};
    gfx.text_mid(Font::ExtraBold, px, left, cy, c, Align::Left, s, tight, 0.075f);
    gfx.text_mid(Font::ExtraBold, px, left, cy, C(prefs_.oled ? 0x05070C : 0x0D1626), Align::Left, s, tight, 0.f);
}

/* A category: its icon, its name, how many are in it. */
void Store::draw_part(Gfx &gfx, int i, float x, float y, float w, float h, float k)
{
    static const Ico icons[4] = {Ico::Games, Ico::Emulators, Ico::Apps, Ico::Tools};
    static const char *const names[4] = {N_("Games"), N_("Emulators"), N_("Apps"), N_("Tools")};
    static const char *const cats[4] = {"games", "emulators", "apps", "tools"};
    int n = 0;
    for (const App &a : catalog_.apps) n += !a.beta && a.category == cats[i];
    const float z = 1 + 0.03f * k, cw = w * z, ch = h * z, cx = x - (cw - w) / 2, cy = y - (ch - h) / 2, mid = y + h / 2;
    focus_shape(gfx, cx, cy, cw, ch, 16, k);
    gfx.panel(cx, cy, cw, ch, C(k > 0.01f ? 0x1B2740 : 0x141F33, 0.62f + 0.33f * k), 0.85f, 16, C(kFrost, 0.14f), 1.f);
    ico(gfx, icons[i], x + 40, mid, 32, k > 0.5f ? tone() : C(kFrost));
    const std::string count = grouped(n);
    const float nw = body_w(gfx, 600, 20, count);
    head(gfx, 24, x + 70, mid, C(kFrost), fit(gfx, Font::ExtraBold, 24 * kHeadK, w - 70 - 24 - nw - 16, tr(names[i])));
    body(gfx, 600, 20, x + w - 24, mid, C(kMuted), count, Align::Right);
}
} // namespace recomp
