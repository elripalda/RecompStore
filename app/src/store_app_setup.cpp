/* RecompStore - Check your setup (3.0.1): what installs and opening games need, looked at on this
 * PS5, with what to do about each one that isn't there. Shown once by itself on a store installed
 * just now, and from Settings > Check Your Setup at any time. (4.0) A screen of its own, and it
 * starts ShadowMountPlus, or gets it, for you.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "store_app.hpp"
#include "store_look.hpp"
#include "store_ui.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"
#include "ui_app_common.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>

namespace recomp
{
using namespace porpoise::ui;
using namespace sui;
namespace pad = porpoise::pad;
using Sfx = porpoise::sound::Effect;

namespace
{
/* The store was built after this, so a PS5 whose clock is before it has the wrong date, and secure
 * connections are refused. 17 December 2026, and three years on for a clock far ahead. */
constexpr std::int64_t kBuiltAfter = 1797465600;
constexpr std::int64_t kFarAhead = kBuiltAfter + 3ll * 366 * 86400;
} // namespace

std::vector<Store::Need> Store::setup_items() const
{
    std::vector<Need> out;
    std::string v;
    const int smp = engine().smp_state(v);
    const std::string min = catalog_.smp_min;
    const bool old = smp == 1 && !min.empty() && smp_version_cmp(v, min) == -1;
    const JobState j = engine().job();
    const bool getting = j.phase == Phase::Working && j.kind == "smpget";
    out.push_back({"ShadowMountPlus",
                   getting          ? trf("Getting it\xE2\x80\xA6 {percent}%", {{"percent", std::to_string(j.total ? int(100.0 * double(j.done) / double(j.total)) : 0)}})
                   : smp == 1 && !old ? (v.empty() ? std::string(tr("Running")) : trf("Running, version {version}", {{"version", v}}))
                   : old            ? trf("Yours is {version}, and RecompStore needs {min} or newer.", {{"version", v}, {"min", min}})
                   : smp == 0       ? std::string(tr("Puts installed games on your home screen. It isn't running yet."))
                                    : std::string(tr("Looking\xE2\x80\xA6")),
                   getting ? 2 : smp == 1 && !old ? 1 : smp == -1 ? 2 : 0, int(Ico::Shadowmount)});
    const int loader = engine().loader_seen();
    out.push_back({tr("Payload Loader"), loader == 1 ? tr("Running") : loader == 0 ? tr("Nothing answers on port 9021. Load etaHEN or elfldr.") : tr("Looking\xE2\x80\xA6"),
                   loader == 1 ? 1 : loader == 0 ? 0 : 2, int(Ico::PayloadLoader)});
    out.push_back({tr("Permission to Save Apps"), freed_ ? tr("Ready") : tr("RecompStore doesn't have full access right now. Close it, check that your jailbreak (kstuff) is running, and open it again."),
                   freed_ ? 1 : 0, int(Ico::Permission)});
    /* The date before the internet: a wrong one is why recompstore.com can't be reached. */
    const std::int64_t now = std::int64_t(std::time(nullptr));
    const bool date_ok = now > kBuiltAfter && now < kFarAhead;
    int code = 0;
    const std::string why = engine().net_problem(code);
    const bool on = engine().online() && why.empty();
    char hex[16];
    std::snprintf(hex, sizeof hex, "%#x", unsigned(code));
    out.push_back({tr("Internet"),
                   on                 ? std::string(tr("Connected"))
                   : why == "offline" ? std::string(tr("Your PS5 isn't connected to the internet. Connect it in Settings > Network, then press Triangle to try again."))
                   : why == "setup"   ? std::string(tr("RecompStore couldn't start your PS5's network. Restart your PS5, run your jailbreak, and open RecompStore before any other payloads."))
                   : why == "reach"   ? trf("recompstore.com didn't answer (error {code}). Check that your DNS or blocklist lets recompstore.com through and that your PS5's date and time are right, then press Triangle to try again.", {{"code", hex}})
                   : why == "http"    ? trf("recompstore.com answered with an error ({code}). Press Triangle to try again in a few minutes.", {{"code", std::to_string(code)}})
                   : engine().loading() ? std::string(tr("Looking\xE2\x80\xA6"))
                                        : std::string(tr("Your PS5 isn't online.")),
                   on ? 1 : why.empty() && engine().loading() ? 2 : 0, int(Ico::Internet)});
    out.push_back({tr("Console Clock"), date_ok ? tr("Correct") : tr("The date is wrong, so nothing can download. Set it in your PS5's Settings > System > Date and Time."), date_ok ? 1 : 0, int(Ico::Clock)});
    /* What's missing comes first. */
    std::stable_sort(out.begin(), out.end(), [](const Need &a, const Need &b) { return (a.state == 0) > (b.state == 0); });
    return out;
}

void Store::check_setup(float dt)
{
    if (setup_checked_) return;
    if (!fresh_) { setup_checked_ = true; return; }
    if (!booted_ || enter_t_ < 1 || modal_open() || opening_ || store_updating_ || page_open_) return;
    /* A moment for the first answers, so it opens with them rather than five times "Looking". */
    if (setup_wait_ == 0) engine().ask_smp();
    setup_wait_ += dt;
    bool looking = false;
    for (const Need &n : setup_items()) looking = looking || n.state == 2;
    if (setup_wait_ < 1.f || (looking && setup_wait_ < 8.f)) return;
    setup_checked_ = true;
    open_panel(PanelSetup);
}

/* What its button does for ShadowMountPlus: 1 starts the file there is, 2 gets it, 0 there's nothing to press. */
int Store::setup_smp_act() const
{
    const JobState j = engine().job();
    if (!freed_ || opening_ || engine().loader_seen() != 1 || j.phase == Phase::Working) return 0;
    std::string v;
    const int st = engine().smp_state(v);
    const bool old = st == 1 && !catalog_.smp_min.empty() && smp_version_cmp(v, catalog_.smp_min) == -1;
    if (st == 0 && !smp_path().empty()) return 1;
    return (st == 0 || old) && !catalog_.smp_url.empty() ? 2 : 0;
}

bool Store::update_setup_panel(float dt)
{
    /* Asked again every few seconds while it's open, so a payload started now shows. */
    if ((setup_ask_ -= dt) <= 0) { setup_ask_ = 5; engine().ask_smp(); }
    const int act = setup_smp_act();
    /* panel_sel_: 1 its button, 0 the one at the bottom. On the button by itself when there is one. */
    if (!act) panel_sel_ = 0;
    else if (!setup_acted_) { setup_acted_ = true; panel_sel_ = 1; }
    const bool u = nav(pad::BtnUp, nav_up_, dt), d = nav(pad::BtnDown, nav_down_, dt);
    if (act && ((u && !panel_sel_) || (d && panel_sel_)))
    {
        panel_sel_ = u ? 1 : 0;
        play(int(Sfx::Move));
    }
    if (pressed(pad::BtnCross) && act && panel_sel_)
    {
        if (act == 1) start_reload_smp(false);
        else if (engine().get_smp()) play(int(Sfx::Install));
        else play(int(Sfx::Error));
    }
    else if (pressed(pad::BtnCircle) || pressed(pad::BtnCross))
    {
        panel_ = 0;
        setup_acted_ = false;
        play(int(Sfx::Back));
    }
    else if (pressed(pad::BtnTriangle))
    {
        setup_ask_ = 5;
        engine().ask_smp();
        if (engine().update_check() != 1) engine().refresh();
        play(int(Sfx::Select));
    }
    return true;
}

void Store::draw_setup_panel(Gfx &gfx, float k)
{
    const float W = gfx.design_w(), H = gfx.design_h(), oy = (H - 1080) / 2;
    draw_backdrop(gfx, k, false);
    gfx.set_layer(0, (1 - k) * (prefs_.reduced_motion ? 0.f : 24.f), k);
    for (int i = 0; i < 3; ++i)
        if (mark_[i]) gfx.image(mark_[i], 52, 40, 44, 44);
    draw_wordmark(gfx, 110, 62, 26 * kHeadK, 1.f, false);
    if (mark_glow_) gfx.image(mark_glow_, W / 2 - 110, oy + 62, 220, 220, {1, 1, 1, 0.3f});
    for (int i = 0; i < 3; ++i)
        if (mark_[i]) gfx.image(mark_[i], W / 2 - 54, oy + 118, 108, 108);

    const auto items = setup_items();
    int bad = 0, looking = 0;
    for (const Need &n : items) { bad += n.state == 0; looking += n.state == 2; }
    head(gfx, 52, W / 2, oy + 270.8f, C(kFrost), tr("Getting This PS5 Ready"), Align::Center);
    body(gfx, 400, 22, W / 2, oy + 328.6f, C(kMuted),
         bad ? plural(bad, N_("One thing left before you can install games."), N_("{n} things left before you can install games."))
         : looking ? std::string(tr("Having a look\xE2\x80\xA6")) : std::string(tr("Everything's ready. Pick a game and install it.")), Align::Center);

    /* The list: each one's icon, its name, how it is, and a check when it's there. */
    const int act = setup_smp_act();
    const float w = 1000, x = (W - w) / 2, top = oy + 378;
    std::vector<std::vector<std::string>> lines;
    float h = 0;
    const std::string label = act == 1 ? tr("Start It for Me") : tr("Get It for Me");
    const float btn_w = body_w(gfx, 700, 20, label) + 52;
    for (const Need &n : items)
    {
        const bool has = act && n.icon == int(Ico::Shadowmount);
        lines.push_back(wrap(gfx, body_font(400), 18 * kBodyK, w - 77 - (has ? btn_w + 56 : 90), n.why, 3));
        h += 85 + 25 * float(std::max<std::size_t>(1, lines.back().size()) - 1);
    }
    gfx.panel(x, top, w, h, C(0x0F1829, 0.8f), 1.f, 20, C(kFrost, 0.12f), 1.f);
    float y = top;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const Need &n = items[i];
        const float rh = 85 + 25 * float(std::max<std::size_t>(1, lines[i].size()) - 1), mid = y + rh / 2;
        if (i) gfx.panel(x + 1, y, w - 2, 1, C(kFrost, 0.1f), 1.f, 0);
        ico(gfx, Ico(n.icon), x + 41, mid, 28, n.state == 1 ? C(kCyan) : n.state == 0 ? C(kAmber) : C(kMuted));
        body(gfx, 700, 21, x + 77, y + 30, C(kFrost), n.label);
        for (std::size_t l = 0; l < lines[i].size(); ++l) body(gfx, 400, 18, x + 77, y + 57.5f + 25 * float(l), C(kMuted), lines[i][l]);
        if (act && n.icon == int(Ico::Shadowmount))
        {
            const float bx = x + w - 27 - btn_w, by = mid - 28;
            const float f = focus_k("setup:act", panel_sel_ == 1);
            focus_shape(gfx, bx, by, btn_w, 56, 12, f, false);
            gfx.panel(bx, by, btn_w, 56, tone(), 1.f, 12);
            body(gfx, 700, 20, bx + btn_w / 2, mid, C(0x08101C), label, Align::Center);
        }
        else if (n.state == 1) ico(gfx, Ico::Ready, x + w - 40, mid, 26, C(kCyan));
        else if (n.state == 2) draw_spinner(gfx, x + w - 40, mid, 10);
        y += rh;
    }
    /* On to the store: Skip while something's missing, Continue once it's all there. */
    const std::string go = bad ? tr("Skip") : tr("Continue");
    const float gw = body_w(gfx, 700, 21, go) + 62, gx = W - 52 - gw, gy = H - 102;
    focus_shape(gfx, gx, gy, gw, 62, 12, focus_k("setup:go", panel_sel_ == 0), false);
    if (bad) gfx.panel(gx, gy, gw, 62, C(kMidnight, 0.82f), 1.f, 12, C(kFrost, 0.16f), 1.f);
    else gfx.panel(gx, gy, gw, 62, tone(), 1.f, 12);
    body(gfx, 700, 21, gx + gw / 2, gy + 31, bad ? C(kFrost) : C(0x08101C), go, Align::Center);
    ico(gfx, Ico::BtnTriangle, 52 + 17, gy + 31, 34, C(kFrost));
    body(gfx, 500, 20, 52 + 46, gy + 31, C(kSoft), tr("Check Again"));
    gfx.set_layer();
}
} // namespace recomp
