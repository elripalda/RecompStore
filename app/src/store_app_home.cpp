/* RecompStore 4.0 - Home: the player's games and emulators (or the popular ones, before there are
 * any) under the focused one's art, then Browse, what's trending, the admin's own rows, what's
 * coming, and the player's sources.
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
constexpr float kRow0 = 440, kRow1 = 752, kRow2 = 1014; /* the titles of the first screen's two rows, and of what's under it */
constexpr float kTitleGap = 51.7f, kUnder = 65, kBetween = 48; /* title to tiles; the words under a tile; row to row */

bool has(const std::vector<const App *> &v, const App *a) { return std::find(v.begin(), v.end(), a) != v.end(); }
} // namespace

std::vector<const App *> Store::popular(const std::string &category, std::size_t most) const
{
    std::vector<const App *> v;
    for (const App &a : catalog_.apps)
        if (!a.beta && !a.custom && a.category == category && !a.payload) v.push_back(&a);
    sort_by("installs", v);
    if (v.size() > most) v.resize(most);
    return v;
}

std::vector<const App *> Store::yours(bool games) const
{
    std::vector<const App *> v;
    if (games && prefs_.home_pins)
    {
        for (const std::string &id : prefs_.pins)
            if (const App *a = find(id); a && !a->soon) v.push_back(a);
        return v;
    }
    for (const App &a : catalog_.apps)
        if (tall(a) == games && !inst_v(a.id).empty()) v.push_back(&a);
    /* Pinned first, in the player's order, then the ones installed last. */
    auto rank = [&](const App *a) { return std::find(prefs_.pins.begin(), prefs_.pins.end(), a->id) - prefs_.pins.begin(); };
    std::map<const App *, std::pair<long, long long>> key;
    for (const App *a : v) key[a] = {long(rank(a)), -inst_time(a->id)};
    std::stable_sort(v.begin(), v.end(), [&](const App *x, const App *y) { return key[x] < key[y]; });
    return v;
}

void Store::build_home()
{
    /* Made again when the catalog changes, and every half second (an install, a pin). */
    if (home_rev_ == revision_ && time_ - home_at_ < 0.5f && time_ >= home_at_) return;
    home_rev_ = revision_;
    home_at_ = time_;
    std::vector<Shelf> out;
    auto add = [&](Shelf::Kind kind, const std::string &key, const std::string &title, std::vector<const App *> apps, bool tall_row = false) -> Shelf * {
        if (apps.empty()) return nullptr;
        if (apps.size() > kRowMost) apps.resize(kRowMost);
        Shelf s;
        s.kind = kind;
        s.key = key;
        s.title = title;
        s.apps = std::move(apps);
        s.tall = tall_row;
        out.push_back(std::move(s));
        return &out.back();
    };
    /* A row of the admin's: its games as covers, the rest as icons under them in a row of their own. */
    auto mixed = [&](const std::string &key, const std::string &title, const std::vector<const App *> &apps, const std::string &coll, const std::string &dev) {
        std::vector<const App *> games, others;
        for (const App *a : apps) (tall(*a) ? games : others).push_back(a);
        for (int i = 0; i < 2; ++i)
        {
            const auto &v = i == 0 ? games : others;
            const std::string t = i == 1 && !games.empty() ? trf("{title}: Emulators and Apps", {{"title", title}}) : title;
            if (Shelf *s = add(Shelf::Tiles, key + (i ? "/apps" : ""), t, v, i == 0))
            {
                s->coll = coll;
                s->dev = dev;
            }
        }
    };
    const auto mine_games = yours(true), mine_apps = yours(false);
    const auto pop_games = popular("games", kRowMost), pop_emus = popular("emulators", kRowMost);
    if (!mine_games.empty()) add(Shelf::Covers, "mine", prefs_.home_pins ? tr("Pinned") : tr("Your Games"), mine_games, true);
    else add(Shelf::Covers, "popular", tr("Popular Games"), pop_games, true);
    if (!mine_apps.empty()) add(Shelf::Icons, "mineapps", tr("Your Emulators and Apps"), mine_apps);
    else add(Shelf::Icons, "popemus", tr("Popular Emulators"), pop_emus);
    if (!catalog_.apps.empty())
    {
        Shelf b;
        b.kind = Shelf::Browse;
        b.key = "browse";
        b.title = tr("Browse");
        out.push_back(b);
    }
    {
        std::vector<const App *> t;
        for (const std::string &id : charts_.trending)
            if (const App *a = find(id); a && !a->beta && !a->soon && tall(*a) && !has(t, a)) t.push_back(a);
        if (t.size() >= 4) add(Shelf::Tiles, "trending", tr("Trending This Week"), t, true);
    }
    if (!mine_games.empty()) add(Shelf::Tiles, "popular2", tr("Popular Games"), pop_games, true);
    if (!mine_apps.empty()) add(Shelf::Tiles, "popemus2", tr("Popular Emulators"), pop_emus);
    /* The rows set up in the admin, but for the ones Home has already. */
    for (std::size_t si = 0; si < catalog_.sections.size(); ++si)
    {
        const Section &sec = catalog_.sections[si];
        const std::string key = "sec" + std::to_string(si);
        std::vector<const App *> v;
        auto take = [&](const std::string &id) {
            if (const App *a = find(id); a && !a->beta && !a->soon && !a->custom && !has(v, a) && (sec.category.empty() || a->category == sec.category)) v.push_back(a);
        };
        if (sec.type == "new" || sec.type == "updated" || (sec.type == "top" && !sec.category.empty()))
        {
            if (const auto *chart = charts_.list(sec.type))
                for (const std::string &id : *chart) take(id);
            mixed(key, sec.title, v, "", "");
        }
        else if (sec.type == "liked")
        {
            for (const auto &kv : charts_.likes) take(kv.first);
            mixed(key, sec.title, v, "", "");
        }
        else if (sec.type == "developer")
        {
            const Developer *dv = dev_by_slug(sec.dev);
            if (!dv) continue;
            for (const std::string &id : sec.ids) take(id);
            mixed(key, sec.title.empty() ? dv->name : sec.title, v, "", sec.dev);
        }
        else if (sec.type == "collection")
        {
            const Collection *c = collection(sec.collection);
            if (!c) continue;
            for (const std::string &id : c->ids) take(id);
            mixed(key, sec.title.empty() ? c->title : sec.title, v, sec.collection, "");
        }
        else if ((sec.type == "games" || sec.type == "spotlight") && !sec.all && !sec.ids.empty())
        {
            for (const std::string &id : sec.ids) take(id);
            mixed(key, sec.title, v, "", "");
        }
    }
    bool own_tools = false; /* the admin's rows have the apps or the tools already */
    for (const Section &sec : catalog_.sections) own_tools = own_tools || (sec.type == "games" && (sec.category == "apps" || sec.category == "tools"));
    if (!own_tools)
    {
        /* The most installed apps and tools, one after the other. */
        const auto a = popular("apps", kRowMost / 2), t = popular("tools", kRowMost / 2);
        std::vector<const App *> v;
        for (std::size_t i = 0; i < std::max(a.size(), t.size()); ++i)
        {
            if (i < a.size()) v.push_back(a[i]);
            if (i < t.size()) v.push_back(t[i]);
        }
        add(Shelf::Tiles, "tools", tr("Apps and Tools"), v);
    }
    {
        Shelf s;
        s.kind = Shelf::Soon;
        s.key = "soon";
        s.title = tr("Coming Soon");
        for (const App &a : catalog_.soon) s.apps.push_back(&a);
        s.tall = true;
        s.request = true;
        if (!catalog_.apps.empty()) out.push_back(std::move(s));
    }
    {
        std::vector<const App *> v;
        for (const App &a : catalog_.apps)
            if (a.custom) v.push_back(&a);
        mixed("sources", tr("From Your Sources"), v, "", "");
    }
    /* Where each one is, on the page. */
    float y = kRow2;
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        Shelf &s = out[i];
        if (s.kind == Shelf::Covers) { s.y = kRow0; s.h = 52 + s.tile_h(); }
        else if (s.kind == Shelf::Icons) { s.y = kRow1; s.h = 52 + s.tile_h(); }
        else
        {
            s.y = y;
            s.h = kTitleGap + s.tile_h() + (s.kind == Shelf::Browse ? 0 : kUnder);
            y += s.h + (s.kind == Shelf::Browse ? 50.6f : kBetween);
        }
    }
    shelves_ = std::move(out);
    /* The row focused stays the row focused, wherever it went. */
    int at = -1;
    for (int i = 0; i < int(shelves_.size()); ++i)
        if (shelves_[std::size_t(i)].key == home_key_) at = i;
    if (at < 0 && home_key_ == "popular")
        for (int i = 0; i < int(shelves_.size()); ++i)
            if (shelves_[std::size_t(i)].kind == Shelf::Covers) at = i;
    home_row_ = at >= 0 ? at : std::clamp(home_row_, 0, std::max(0, int(shelves_.size()) - 1));
}

const App *Store::home_app() const
{
    if (shelves_.empty()) return nullptr;
    const Shelf &s = shelves_[std::size_t(std::clamp(home_row_, 0, int(shelves_.size()) - 1))];
    if (s.kind == Shelf::Browse || s.apps.empty()) return nullptr;
    auto it = home_col_.find(s.key);
    const int c = it == home_col_.end() ? 0 : it->second;
    return c >= 0 && c < int(s.apps.size()) ? s.apps[std::size_t(c)] : nullptr;
}

/* How far a row's tiles are moved along, with col focused: it goes to the middle once there's more
 * on both sides. */
float Store::shelf_to(const Shelf &s, int col) const
{
    const float all = float(s.count()) * s.step() - (s.step() - s.tile_w());
    return std::clamp(float(col) * s.step() + s.tile_w() / 2 - kPageW / 2, 0.f, std::max(0.f, all - kPageW));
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
            const float fx = kX + float(col) * s.step() + s.tile_w() / 2 - k_["hx/" + s.key];
            const Shelf &t = shelves_[std::size_t(to)];
            const float off = k_["hx/" + t.key];
            int best = 0;
            float best_d = 1e9f;
            for (int i = 0; i < t.count(); ++i)
            {
                const float dx = std::fabs(kX + float(i) * t.step() + t.tile_w() / 2 - off - fx);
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
    /* The first two rows are the first screen; under them the focused row goes to the middle. */
    const Shelf &last = shelves_.back();
    const float most = std::max(0.f, last.y + last.h + 40 - kFootY);
    home_to_ = s.kind == Shelf::Covers || s.kind == Shelf::Icons ? 0.f : std::clamp(s.y + s.h / 2 - (kTopEnd + kFootY) / 2, 0.f, most);
    home_y_ = prefs_.reduced_motion ? home_to_ : approach(home_y_, home_to_, dt, 11.f);
    if (std::fabs(home_y_ - home_to_) < 0.4f) home_y_ = home_to_;
    for (const Shelf &r : shelves_)
    {
        float &x = k_["hx/" + r.key];
        auto it = home_col_.find(r.key);
        const float to = shelf_to(r, it == home_col_.end() ? 0 : it->second);
        x = prefs_.reduced_motion ? to : approach(x, to, dt, 12.f);
        if (std::fabs(x - to) < 0.4f) x = to;
    }
    const App *a = home_app();
    if (a) focus_id_ = a->id;
    const bool request = s.request && col == int(s.apps.size());
    if (pressed(pad::BtnCross))
    {
        if (s.kind == Shelf::Browse) show_part(col == 0 ? PartGames : col == 1 ? PartEmulators : col == 2 ? PartApps : PartTools);
        else if (request) open_side(SideRequest);
        else if (!s.coll.empty()) open_collection(s.coll);
        else if (a) press_app(a->id);
    }
    else if (pressed(pad::BtnTriangle))
    {
        if (a) open(a->id);
        else play(int(Sfx::Error));
    }
    else if (pressed(pad::BtnSquare))
    {
        if (a && !a->soon) open_options(a->id);
        else play(int(Sfx::Error));
    }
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

void Store::draw_home(Gfx &gfx)
{
    const float W = gfx.design_w();
    if (shelves_.empty()) { draw_no_catalog(gfx); return; }
    const float y = home_y_;
    gfx.push_clip(0, kTopEnd - 8, W, kFootY - kTopEnd + 8, kTopFade);
    /* The focused one, at the top of the page. */
    if (const App *a = y < 330 ? find(focus_id_) : nullptr)
    {
        if (hero_txt_id_ != a->id) { hero_txt_id_ = a->id; hero_txt_ = prefs_.reduced_motion ? 1.f : 0.f; }
        hero_txt_ = std::min(1.f, hero_txt_ + dt_ * 5.f);
        const float t = ease_out(hero_txt_), al = t * clamp01(1.f - y / 300), dx = (1 - t) * 14;
        gfx.set_layer(under_dx_ + dx, -y, al * under_a_);
        body(gfx, 700, 18, kX, 153, tone(), caps(hero_kicker(*a)), Align::Left, 2.5f);
        const float lh = draw_logo(gfx, *a, LogoPlace{}, kX, 178, 620, 112, 1.f);
        if (lh < 0)
        {
            /* No logo: an app's icon and its name, a game's name on its own. */
            float x = kX, room = 1100;
            if (!tall(*a))
            {
                draw_art(gfx, *a, x, 178, 112, 112, 22);
                x += 140;
                room -= 140;
            }
            float px = 64;
            while (px > 40 && head_w(gfx, px, a->name) > room) px -= 4;
            head(gfx, px, x, 234, C(kFrost), fit(gfx, Font::ExtraBold, px * kHeadK, room, a->name));
        }
        const std::string inst = inst_v(a->id);
        ico(gfx, tall(*a) ? Ico::Games : category_index(a->category) == 1 ? Ico::Emulators : category_index(a->category) == 3 ? Ico::Tools : Ico::Apps, kX + 12, 319, 24, C(kSoft));
        body(gfx, 500, 22, 130, 319, C(kSoft), fit(gfx, body_font(500), 22 * kBodyK, 1120, hero_meta(*a)));
        if (!a->soon)
        {
            const float w = draw_button(gfx, kX, 352, primary_word(*a), primary_icon(*a), true, 0);
            draw_button(gfx, kX + w + 16, 352, tall(*a) ? tr("Game Page") : tr("App Page"), Ico::BtnTriangle, false, 0);
        }
        else
            draw_button(gfx, kX, 352, tr("Game Page"), Ico::BtnTriangle, false, 0);
        gfx.set_layer(under_dx_, 0, under_a_);
    }
    /* The rows, the focused one last (its tile is over the ones beside it). */
    const float bottom = kFootY;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < int(shelves_.size()); ++i)
        {
            if ((i == home_row_) != (pass == 1)) continue;
            const Shelf &s = shelves_[std::size_t(i)];
            const float top = s.y - y, tw = s.tile_w(), th = s.tile_h();
            if (top > bottom || top + s.h < kTopEnd - 40) continue;
            const bool small = s.kind == Shelf::Covers || s.kind == Shelf::Icons;
            const float ty = top + (small ? 52 : kTitleGap);
            head(gfx, small ? 24.f : 27.f, kX, top + (small ? 14 : 14.9f), C(kFrost), s.title);
            if (!s.dev.empty())
                if (const Developer *dv = dev_by_slug(s.dev); dv && dv->verified)
                    draw_seal(gfx, kX + head_w(gfx, 27, s.title) + 20, top + 14.9f, 22, C(kCyan));
            const float off = k_["hx/" + s.key];
            const int col = home_col_.count(s.key) ? home_col_[s.key] : 0;
            const int n = s.count(), first = std::max(0, int((off - kX - 20) / s.step())), last = std::min(n - 1, int((off + W - kX) / s.step()));
            for (int step = 0; step < 2; ++step)
                for (int j = first; j <= last; ++j)
                {
                    const bool here = i == home_row_ && j == col;
                    if (here != (step == 1)) continue;
                    const float x = kX + float(j) * s.step() - off;
                    const float k = focus_k("h/" + s.key + "/" + std::to_string(j), here && !page_open_);
                    if (s.kind == Shelf::Browse) { draw_browse(gfx, j, x, ty, tw, th, k); continue; }
                    if (s.request && j == int(s.apps.size())) { draw_request(gfx, x, ty, tw, th, k); continue; }
                    const App &a = *s.apps[std::size_t(j)];
                    const std::string badge = small ? (badge_of(a) == tr("Installed") ? std::string() : badge_of(a)) : badge_of(a);
                    draw_card(gfx, a, x, ty, tw, th, k, badge);
                    if (!small) draw_card_text(gfx, a, x, ty + th, tw, k);
                }
        }
    gfx.pop_clip();
    /* There's more below: an arrow, on the first screen. */
    if (y < 20 && shelves_.size() > 2) ico(gfx, Ico::ChevronDown, W / 2 + 7, 967, 30, C(kFrost, 0.75f * (1 - y / 20)));
}

void Store::draw_browse(Gfx &gfx, int i, float x, float y, float w, float h, float k)
{
    static const Ico icons[4] = {Ico::Games, Ico::Emulators, Ico::Apps, Ico::Tools};
    static const char *const names[4] = {N_("Games"), N_("Emulators"), N_("Apps"), N_("Tools")};
    static const char *const cats[4] = {"games", "emulators", "apps", "tools"};
    int n = 0;
    for (const App &a : catalog_.apps) n += !a.beta && a.category == cats[i];
    const float z = 1 + 0.04f * k, cw = w * z, ch = h * z, cx = x - (cw - w) / 2, cy = y - (ch - h) / 2;
    focus_shape(gfx, cx, cy, cw, ch, 22, k);
    gfx.panel(cx, cy, cw, ch, k > 0.01f ? C(0x1B2740, 0.55f + 0.4f * k) : C(kFrost, 0.07f), 1.f, 22, C(kFrost, 0.16f), 1.f);
    ico(gfx, icons[i], x + 31 + 20, y + h / 2, 40, C(kFrost));
    head(gfx, 26, x + 93, y + h / 2 - 13, C(kFrost), fit(gfx, Font::ExtraBold, 26 * kHeadK, w - 110, tr(names[i])));
    body(gfx, 400, 19, x + 93, y + h / 2 + 17, C(kMuted), plural(n, N_("1 to browse"), N_("{n} to browse")));
}
} // namespace recomp
