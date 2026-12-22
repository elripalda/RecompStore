/* RecompStore - Check your setup (3.0.1): what installs and opening games need, looked at on this
 * PS5, with what to do about each one that isn't there. Shown once by itself on a store installed
 * just now, and from Settings > General at any time.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "store_app.hpp"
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
    out.push_back({tr("Full access"), freed_ ? "" : tr("RecompStore doesn't have full access right now. Close it, check that your jailbreak (kstuff) is running, and open it again."),
                   freed_ ? 1 : 0});
    const int loader = engine().loader_seen();
    out.push_back({tr("Payload loader"), loader == 1 ? "" : loader == 0 ? tr("Nothing answers on port 9021. Load etaHEN or elfldr.") : tr("Looking\xE2\x80\xA6"),
                   loader == 1 ? 1 : loader == 0 ? 0 : 2});
    std::string v;
    const int smp = engine().smp_state(v);
    const std::string min = catalog_.smp_min;
    const bool old = smp == 1 && !min.empty() && smp_version_cmp(v, min) == -1;
    out.push_back({min.empty() ? std::string("ShadowMountPlus") : trf("ShadowMountPlus {version} or newer", {{"version", min}}),
                   smp == 1 && !old ? std::string()
                   : old            ? trf("Yours is {version}. Get a newer one in Settings.", {{"version", v}})
                   : smp == 0       ? std::string(tr("Not running. Start it, or set its file in Settings."))
                                    : std::string(tr("Looking\xE2\x80\xA6")),
                   smp == 1 && !old ? 1 : smp == -1 ? 2 : 0});
    /* The date before the internet: a wrong one is why recompstore.com can't be reached. */
    const std::int64_t now = std::int64_t(std::time(nullptr));
    const bool date_ok = now > kBuiltAfter && now < kFarAhead;
    out.push_back({tr("Date and time"), date_ok ? "" : tr("They're wrong, so nothing can download. Set them in your PS5's Settings > System > Date and Time."), date_ok ? 1 : 0});
    int code = 0;
    const std::string why = engine().net_problem(code);
    const bool on = engine().online() && why.empty();
    char hex[16];
    std::snprintf(hex, sizeof hex, "%#x", unsigned(code));
    out.push_back({tr("Internet"),
                   on                 ? std::string()
                   : why == "offline" ? std::string(tr("Your PS5 isn't connected to the internet. Connect it in Settings > Network, then press Triangle to try again."))
                   : why == "setup"   ? std::string(tr("RecompStore couldn't start your PS5's network. Restart your PS5, run your jailbreak, and open RecompStore before any other payloads."))
                   : why == "reach"   ? trf("recompstore.com didn't answer (error {code}). Check that your DNS or blocklist lets recompstore.com through and that your PS5's date and time are right, then press Triangle to try again.", {{"code", hex}})
                   : why == "http"    ? trf("recompstore.com answered with an error ({code}). Press Triangle to try again in a few minutes.", {{"code", std::to_string(code)}})
                   : engine().loading() ? std::string(tr("Looking\xE2\x80\xA6"))
                                        : std::string(tr("Your PS5 isn't online.")),
                   on ? 1 : why.empty() && engine().loading() ? 2 : 0});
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

bool Store::update_setup_panel(float dt)
{
    /* Asked again every few seconds while it's open, so a payload started now shows. */
    if ((setup_ask_ -= dt) <= 0) { setup_ask_ = 5; engine().ask_smp(); }
    if (pressed(pad::BtnCircle) || pressed(pad::BtnCross))
    {
        panel_ = 0;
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
    const auto items = setup_items();
    const float bw = 1000, pad = 56, iw = bw - 56 * 2, tw = iw - 56;
    std::vector<std::vector<std::string>> why;
    float body = 0;
    int bad = 0, looking = 0;
    for (const Need &n : items)
    {
        why.push_back(n.state == 1 || n.why.empty() ? std::vector<std::string>{} : wrap(gfx, Font::Regular, 19, tw, n.why, 4));
        body += 52 + float(why.back().size()) * 28 + (why.back().empty() ? 0.f : 10.f);
        bad += n.state == 0;
        looking += n.state == 2;
    }
    const std::string sub = bad ? tr("Fix what's marked in red, and RecompStore is ready.") : looking ? tr("Looking\xE2\x80\xA6") : tr("Everything's ready. Pick a game and press Install.");
    const auto sublines = wrap(gfx, Font::Regular, 21, iw, sub, 2);
    const float bh = pad + 46 + 12 + float(sublines.size()) * 32 + 22 + body + 26 + 64 + pad;
    const float W = gfx.design_w(), H = gfx.design_h(), bx = (W - bw) / 2, by = std::max(60.f, (H - bh) / 2);
    gfx.panel(0, 0, W, H, C(kMidnight, 0.72f * k), 1.f, 0);
    gfx.set_layer(0, (1 - k) * 20, k);
    glass(gfx, bx, by, bw, bh, 32, C(0x0E1729, 0.97f), true);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 36, bx + pad, y + 22, C(kFrost), Align::Left, fit(gfx, Font::ExtraBold, 36, iw, tr("Check your setup")));
    y += 46 + 12;
    for (const std::string &l : sublines) { gfx.text_mid(Font::Regular, 21, bx + pad, y + 15, C(kMuted), Align::Left, l); y += 32; }
    y += 22;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const Need &n = items[i];
        gfx.panel(bx + pad, y, iw, 1.25f, C(kFrost, 0.10f), 1.f, 0);
        const Color dot = n.state == 1 ? C(kGreen) : n.state == 0 ? C(0xFF8A80) : C(kDim, 0.6f);
        gfx.panel(bx + pad + 6, y + 26 - 9, 18, 18, n.state == 2 ? Color{0, 0, 0, 0} : dot, 1.f, 9, dot, n.state == 2 ? 1.5f : 0.f);
        gfx.text_mid(Font::SemiBold, 22, bx + pad + 44, y + 26, C(kFrost), Align::Left, fit(gfx, Font::SemiBold, 22, tw, n.label));
        y += 52;
        for (const std::string &l : why[i]) { gfx.text_mid(Font::Regular, 19, bx + pad + 44, y + 10, n.state == 0 ? C(kBody) : C(kMuted), Align::Left, l); y += 28; }
        if (!why[i].empty()) y += 10;
    }
    y += 26;
    gfx.panel(bx + pad, y, 200, 64, C(kFrost), 1.f, 20);
    ring(gfx, bx + pad, y, 200, 64, 20, 1.f, true);
    gfx.text_mid(Font::Bold, 22, bx + pad + 100, y + 32, C(kMidnight), Align::Center, tr("Got it"));
}
} // namespace recomp
