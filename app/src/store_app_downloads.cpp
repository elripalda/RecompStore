/* RecompStore 4.0 - Downloads: what's going, what waits, the updates that are out (the store's own
 * among them), and what went in lately.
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
constexpr const char *kStoreRepoDl = "elripalda/RecompStore";
constexpr float kNotesW = 388, kRowH = 116, kPitch = 128, kFirst = 311;
float row_w() { return page_w() - kNotesW - 40; } /* what's new in an update goes beside the rows */
std::string plain_version(const std::string &v) { return v.substr(std::min(v.size(), std::size_t(version_start(v)))); }
} // namespace

const std::vector<Store::DlRow> &Store::dl_rows() const
{
    if (dl_frame_ == frame_no_ && !dl_cache_.empty()) return dl_cache_;
    dl_frame_ = frame_no_;
    std::vector<DlRow> &out = dl_cache_;
    out.clear();
    const JobState j = engine().job();
    auto has = [&](const std::string &id) {
        for (const DlRow &r : out)
            if (r.id == id) return true;
        return false;
    };
    const std::string store = engine().store_update();
    if (j.phase == Phase::Working && !j.app_id.empty() && (j.kind == "install" || j.kind == "setup" || j.kind == "delete" || j.kind == "mod" || j.kind == "backup" || j.kind == "restore"))
        out.push_back({DlRow::Going, j.app_id, "", "", 0});
    for (const QueueItem &q : engine().queue())
        if (!has(q.id)) out.push_back({DlRow::Waiting, q.id, "", "", 0});
    for (const Finished &f : finished_)
        if (f.state == 2 && !has(f.id)) out.push_back({DlRow::Ready, f.id, "", f.text, 2}); /* it needs an answer */
    if (!store.empty() || store_dl_asked_ || store_updating_) out.push_back({DlRow::Store, "#store", "", "", 0});
    const auto ups = update_apps();
    int waiting = 0;
    for (const App *a : ups) waiting += !has(a->id);
    if (waiting >= 2) out.push_back({DlRow::All, "#all", "", "", waiting});
    for (const App *a : ups)
        if (!has(a->id)) out.push_back({DlRow::Update, a->id, "", "", 0});
    /* What went in, or didn't, since the store opened; then what's newest on this PS5. */
    for (const Finished &f : finished_)
        if (!has(f.id)) out.push_back({DlRow::Ready, f.id, "", f.text, f.state});
    std::vector<std::pair<long long, const App *>> late;
    for (const App &a : catalog_.apps)
        if (!inst_v(a.id).empty() && !has(a.id)) late.push_back({inst_time(a.id), &a});
    std::sort(late.begin(), late.end(), [](const auto &x, const auto &y) { return x.first > y.first; });
    for (std::size_t i = 0; i < late.size() && i < 8; ++i) out.push_back({DlRow::Ready, late[i].second->id, "", "", 0});
    return out;
}

void Store::show_download(const std::string &id)
{
    page_open_ = easy_ = false;
    page_back_.clear();
    page_t_ = 0;
    close_t_ = 9;
    side_ = SideNone;
    dl_key_ = id;
    if (id.empty()) dl_at_ = 0;
    if (tab_ != Updates) go_tab(Updates, 1);
    else play(int(Sfx::Move));
}

void Store::update_downloads40(float dt, bool u, bool d)
{
    const auto rows = dl_rows();
    const int n = int(rows.size());
    if ((dl_ask_t_ -= dt) <= 0) dl_ask_.clear();
    if (pressed(pad::BtnTriangle))
    {
        if (engine().update_check() == 1) play(int(Sfx::Error));
        else
        {
            engine().refresh();
            lib_note_.clear();
            play(int(Sfx::Select));
        }
        return;
    }
    if (n == 0)
    {
        if (pressed(pad::BtnCross)) show_part(PartGames);
        return;
    }
    /* The same one stays focused as others come and go. */
    if (!dl_key_.empty())
        for (int i = 0; i < n; ++i)
            if (rows[std::size_t(i)].id == dl_key_) { dl_at_ = i; break; }
    const int s = std::clamp(dl_at_ + (d ? 1 : 0) - (u ? 1 : 0), 0, n - 1);
    if (s != dl_at_ && (u || d)) { play(int(Sfx::Move)); dl_ask_.clear(); }
    dl_at_ = s;
    const DlRow r = rows[std::size_t(s)];
    dl_key_ = r.id;
    const App *a = find(r.id);
    if (r.kind == DlRow::Update && a && a->source == "github" && !a->repo.empty()) engine().want_notes(a->repo);
    if (r.kind == DlRow::Store) engine().want_notes(kStoreRepoDl);
    const float total = kFirst + float(n) * kPitch;
    dl_to_ = std::clamp(kFirst + float(s) * kPitch + kRowH / 2 - (kTopEnd + foot_y()) / 2, 0.f, std::max(0.f, total + 12 - foot_y()));
    ease_to(dl_y_, dl_to_, dt);

    if (pressed(pad::BtnSquare))
    {
        if (a) open_options(a->id);
        else play(int(Sfx::Error));
        return;
    }
    if (!pressed(pad::BtnCross)) return;
    const std::string name = a ? a->name : r.id;
    if (r.kind == DlRow::All) { start_update_all(); return; }
    if (r.kind == DlRow::Store) { start_store_update(); return; }
    if (r.kind == DlRow::Update)
    {
        if (a && queue_place(a->id) == 0) press_app(a->id);
        else play(int(Sfx::Error));
        return;
    }
    if (r.kind == DlRow::Going && engine().job().kind == "setup" && a) { open_easy(a->id); return; }
    if (r.kind == DlRow::Going || r.kind == DlRow::Waiting)
    {
        /* Cancelling asks once: a second press does it. */
        if (dl_ask_ != r.id)
        {
            dl_ask_ = r.id;
            dl_ask_t_ = 4;
            play(int(Sfx::Select));
            return;
        }
        dl_ask_.clear();
        if (r.kind == DlRow::Waiting)
        {
            if (engine().queue_remove(r.id))
            {
                queue_total_ = std::max(0, queue_total_ - 1);
                toast(trf("Took {name} out of Downloads", {{"name", name}}));
                play(int(Sfx::Back));
            }
        }
        else if (engine().cancel_job()) { toast(trf("Cancelling {name}\xE2\x80\xA6", {{"name", name}})); play(int(Sfx::Back)); }
        else { toast(trf("{name} is past its download: it finishes now", {{"name", name}})); play(int(Sfx::Error)); }
        return;
    }
    if (!a) { play(int(Sfx::Error)); return; }
    if (r.state == 2)
        for (std::size_t i = 0; i < finished_.size(); ++i)
            if (finished_[i].id == r.id && finished_[i].state == 2)
            {
                /* The question it stopped on, asked now (its download was kept). */
                const Finished f = finished_[i];
                finished_.erase(finished_.begin() + long(i));
                open(f.id);
                if (f.job.clash) { clash_ = true; clash_t_ = 0; clash_job_ = f.job; clash_sel_ = 0; }
                else { moved_ = true; moved_t_ = 0; moved_job_ = f.job; moved_sel_ = 1; }
                return;
            }
    open(a->id);
    if (r.state == 1) { notice_ = r.sub; notice_bad_ = true; }
}

void Store::draw_downloads40(Gfx &gfx)
{
    const auto &rows = dl_rows();
    const int n = int(rows.size());
    const float y0 = dl_y_;
    const JobState j = engine().job();
    if (n == 0)
    {
        const int st = engine().update_check();
        draw_empty(gfx, Ico::Downloads, tr("Nothing Downloading"), st == 1 ? tr("Checking for updates\xE2\x80\xA6") : tr("What you install, and updates for it, show up here."), tr("Open the Catalog"), 1);
        return;
    }
    int going = 0, ups = 0;
    for (const DlRow &r : rows)
    {
        going += r.kind == DlRow::Going || r.kind == DlRow::Waiting;
        ups += r.kind == DlRow::Update || r.kind == DlRow::Store;
    }
    std::string sub = tr("Each download is checked before it's installed. If the connection drops, it picks up where it left off.");
    const int st = engine().update_check();
    if (!lib_note_.empty()) sub = lib_note_;
    else if (st == 1) sub = tr("Checking for updates\xE2\x80\xA6");
    else if (!going && ups) sub = plural(ups, N_("1 update is ready."), N_("{n} updates are ready."));
    else if (!going && st == 3) sub = tr("Couldn't reach GitHub to look for updates. Check this PS5's internet connection.");
    else if (!going) sub = tr("Everything on this PS5 is up to date.");
    gfx.push_clip(0, kTopEnd - 8, gfx.design_w(), foot_y() - kTopEnd + 8, kTopFade);
    draw_title(gfx, tr("Downloads"), sub, -y0);
    const int sel = page_open_ ? -1 : dl_at_;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i)
        {
            if ((i == sel) != (pass == 1)) continue;
            const float y = kFirst + float(i) * kPitch - y0;
            if (y > foot_y() || y + kRowH < kTopEnd - 40) continue;
            draw_dl_row(gfx, rows[std::size_t(i)], y, focus_k("dl/" + rows[std::size_t(i)].id, i == sel), j);
        }
    if (sel >= 0 && sel < n) draw_dl_notes(gfx, rows[std::size_t(sel)], kX + row_w() + 40, std::max(kTopEnd + 24, kFirst - y0), kNotesW);
    gfx.pop_clip();
}

/* A row's button, at its right end. Its width. */
float Store::draw_pill40(Gfx &gfx, float right, float cy, const std::string &s, bool lit, bool warn)
{
    const float w = body_w(gfx, 700, 17, s) + 40;
    gfx.panel(right - w, cy - 20.9f, w, 41.8f, warn ? C(0xE5484D, 0.85f) : lit ? C(kFrost) : C(kFrost, 0.14f), 1.f, 20.9f);
    body(gfx, 700, 17, right - w / 2, cy, C(lit && !warn ? kMidnight : kFrost), s, Align::Center);
    return w;
}

void Store::draw_dl_row(Gfx &gfx, const DlRow &r, float y, float k, const JobState &j)
{
    draw_line(gfx, kX, y, row_w(), kRowH, k);
    const float x = kX + 6 * k, tx = x + 107, right = x + row_w() - 27, mid = y + kRowH / 2;
    const App *a = find(r.id);
    if (a)
    {
        if (tall(*a)) draw_art(gfx, *a, x + 27, y + 15, 58, 86, 8);
        else draw_art(gfx, *a, x + 27, y + 29, 58, 58, 12);
    }
    else if (r.kind == DlRow::Store && logo_) gfx.image(logo_, x + 27, y + 29, 58, 58, {}, 12);
    else if (r.kind == DlRow::All) ico(gfx, Ico::Downloads, x + 56, mid, 40, C(kFrost));
    const std::string name = a ? a->name : r.kind == DlRow::Store ? "RecompStore " + plain_version(engine().store_update()) : r.kind == DlRow::All ? std::string(tr("Update All")) : r.id;
    auto words = [&](float room, const std::string &sub, Color c) {
        body(gfx, 500, 22, tx, y + 45, C(kFrost), fit(gfx, body_font(500), 22 * kBodyK, room, name));
        body(gfx, 400, 18, tx, y + 72.8f, c, fit(gfx, body_font(400), 18 * kBodyK, room, sub));
    };
    /* A bar, with a line under each end of it. */
    auto progress = [&](std::uint64_t done, std::uint64_t total, const std::string &l, const std::string &rt, bool moving) {
        const float bx = right - 420;
        draw_bar40(gfx, bx, y + 40, 420, 8, total ? float(double(done) / double(total)) : 0.f, moving);
        body(gfx, 400, 15, bx, y + 67, C(kMuted), fit(gfx, body_font(400), 15 * kBodyK, 300, l));
        if (!rt.empty()) body(gfx, 400, 15, right, y + 67, C(kMuted), rt, Align::Right);
    };
    auto speed = [&]() -> std::string {
        if (speed_ <= 0.05f) return "";
        char sp[32];
        std::snprintf(sp, sizeof sp, speed_ < 10 ? "%.1f MB/s" : "%.0f MB/s", double(speed_));
        return sp;
    };
    const bool ask = dl_ask_ == r.id && !dl_ask_.empty();
    const bool lit = k > 0.5f;
    switch (r.kind)
    {
    case DlRow::Going:
    {
        const bool amount = j.total && (j.step.rfind("Download", 0) == 0 || j.step.rfind("Copying", 0) == 0 || j.step == "Installing");
        words(row_w() - 107 - 27 - 420 - 40, j.kind == "setup" ? tr("Setting up its game files") : j.kind == "delete" ? tr("Uninstalling") : inst_v(r.id).empty() ? tr("Installing") : tr("Updating"), C(kMuted));
        if (ask) draw_pill40(gfx, right, mid, tr("Cancel It?"), true, true);
        else progress(j.done, j.total, amount ? trf("{done} of {total}", {{"done", size_text(j.done)}, {"total", size_text(j.total)}}) : step_text(j.step), speed(), j.total == 0);
        break;
    }
    case DlRow::Waiting:
        words(row_w() - 107 - 27 - 420 - 40, inst_v(r.id).empty() ? kind_line(*(a ? a : &catalog_.apps.front())) : std::string(tr("An update")), C(kMuted));
        if (ask) draw_pill40(gfx, right, mid, tr("Take It Out?"), true, true);
        else progress(0, 0, tr("Waiting for the download before it"), ordinal(queue_place(r.id)), false);
        break;
    case DlRow::Update:
    {
        const std::string have = plain_version(inst_v(r.id)), next = a ? plain_version(version_of(*a)) : std::string();
        const float w = draw_pill40(gfx, right, mid, trc("button", "Update"), lit, false);
        words(row_w() - 107 - 27 - w - 30, trf("Update ready: {version} to {newest}", {{"version", have}, {"newest", next}}), C(kMuted));
        break;
    }
    case DlRow::All:
    {
        const bool running = !engine().queue().empty() || !queue_now_.empty();
        const float w = draw_pill40(gfx, right, mid, running ? tr("Stop After This") : tr("Update All"), lit, false);
        words(row_w() - 107 - 27 - w - 30, plural(r.state, N_("1 update, one after another. Your saves and game files stay as they are."), N_("{n} updates, one after another. Your saves and game files stay as they are.")), C(kMuted));
        break;
    }
    case DlRow::Store:
    {
        const bool fetching = j.phase == Phase::Working && j.kind == "storeupdate", asked = store_dl_asked_ && !fetching;
        if (fetching)
        {
            words(row_w() - 107 - 27 - 420 - 40, tr("The store closes, updates itself and opens again"), C(kMuted));
            progress(j.done, j.total, j.total ? trf("{done} of {total}", {{"done", size_text(j.done)}, {"total", size_text(j.total)}}) : step_text(j.step), speed(), j.total == 0);
            break;
        }
        const float w = draw_pill40(gfx, right, mid, store_updating_ || asked ? tr("Starting\xE2\x80\xA6") : trc("button", "Update"), lit, false);
        words(row_w() - 107 - 27 - w - 30, !store_note_.empty() ? store_note_ : asked ? std::string(tr("Getting the download ready\xE2\x80\xA6"))
                                        : std::string(tr("A new version of the store. It downloads, closes, updates itself and opens again.")),
              store_note_bad_ && !store_note_.empty() ? C(0xFFB4A8) : C(kMuted));
        break;
    }
    case DlRow::Ready:
    {
        std::string sub = r.sub;
        Color c = r.state == 1 ? C(0xFFB4A8) : r.state == 2 ? C(kAmber) : C(kMuted);
        float w = 0;
        if (r.state == 2) w = draw_pill40(gfx, right, mid, tr("Answer"), lit, false);
        else if (a && r.state == 0)
        {
            const bool ready = game_ready(*a);
            sub = !ready ? tr("Installed. Add your game files to play") : tall(*a) ? tr("Installed and ready to play") : tr("Installed and ready to use");
            const std::string v = version_line(*a);
            w = body_w(gfx, 400, 18, v);
            body(gfx, 400, 18, right, mid, C(kMuted), v, Align::Right);
        }
        words(row_w() - 107 - 27 - w - 30, sub, c);
        break;
    }
    }
}

/* Beside an update: what's new in it. */
void Store::draw_dl_notes(Gfx &gfx, const DlRow &r, float x, float y, float w)
{
    if (r.kind != DlRow::Update && r.kind != DlRow::Store) return;
    const App *a = r.kind == DlRow::Update ? find(r.id) : nullptr;
    if (r.kind == DlRow::Update && !a) return;
    std::vector<Release> rel;
    const int st = update_notes(a, rel);
    const float in = 28, iw = w - 56, bottom = foot_y() - 28;
    const std::vector<NoteLine> *lines = nullptr;
    float h = 96 + 60;
    if (st > 0)
    {
        const std::string key = r.id + "#" + rel.front().tag + "#" + std::to_string(rel.size()) + "#" + std::to_string(rel.front().body.size());
        lines = &update_note_lines(gfx, key, rel, iw);
        h = 86 + note_lines_height(*lines) + 24;
    }
    h = std::min(h, bottom - y);
    gfx.panel(x, y, w, h, C(prefs_.oled ? 0x0B0F18 : 0x141F33, 0.72f), 0.8f, 28, C(kFrost, 0.12f), 1.f);
    body(gfx, 700, 16, x + in, y + 43, C(kCyan), tr("What's New"), Align::Left, 1.2f);
    if (!lines)
    {
        const auto t = wrap(gfx, body_font(400), 18 * kBodyK, iw, st == 0 ? tr("Getting its patch notes from GitHub\xE2\x80\xA6") : tr("No patch notes for this update."), 2);
        for (std::size_t i = 0; i < t.size(); ++i) body(gfx, 400, 18, x + in, y + 86 + 26 * float(i), C(kMuted), t[i]);
        return;
    }
    gfx.push_clip(x, y + 66, w, h - 66 - 18);
    draw_note_lines(gfx, *lines, x + in, y + 70, 1.f);
    gfx.pop_clip();
}
} // namespace recomp
