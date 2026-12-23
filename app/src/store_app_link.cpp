/* RecompStore 2.0 - Settings > Link a phone (a QR code, the code, the linked devices),
 * Settings > Sources (custom GitHub repos and lists), the sheet over the store both use, what
 * linked phones send, and the short notes at the top right.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_app.hpp"
#include "store_look.hpp"
#include "store_ui.hpp"
#include "porpoise_pad.hpp"
#include "porpoise_sound.hpp"
#include "qr/qrcodegen.h"

#include <algorithm>
#include <cmath>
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
const Color kWarm = C(0xFFB4A8), kGood = C(0x9FF0C6);

/* "2026-10-19T19:02:00Z" as seconds since 1970 (UTC), 0 when it isn't one. Worked out here:
 * no timegm on the console. */
long long iso_seconds(const std::string &s)
{
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
    if (std::sscanf(s.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) < 3 || mo < 1 || mo > 12 || d < 1 || d > 31)
        return 0;
    /* Days from the civil date (Howard Hinnant's days_from_civil). */
    const int yy = y - (mo <= 2 ? 1 : 0);
    const int era = (yy >= 0 ? yy : yy - 399) / 400;
    const unsigned yoe = unsigned(yy - era * 400);
    const unsigned doy = unsigned((153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = (long long)era * 146097 + (long long)doe - 719468;
    return days * 86400 + h * 3600 + mi * 60 + se;
}

} // namespace

/* How long ago, in words: "just now", "5 minutes ago", "3 hours ago", "2 days ago". */
std::string ago(const std::string &iso)
{
    const long long t = iso_seconds(iso);
    if (!t) return std::string();
    const long long s = (long long)std::time(nullptr) - t;
    if (s < 90) return tr("just now");
    if (s < 3600) return plural(s / 60, "1 minute ago", "{n} minutes ago");
    if (s < 7200) return tr("an hour ago");
    if (s < 86400) return plural(s / 3600, "1 hour ago", "{n} hours ago");
    if (s < 2 * 86400) return tr("yesterday");
    return plural(s / 86400, "1 day ago", "{n} days ago");
}

namespace
{
/* A six-letter code as the site shows it: K7Q-4X2. */
std::string spaced_code(const std::string &c)
{
    return c.size() == 6 ? c.substr(0, 3) + "-" + c.substr(3) : c;
}

} // namespace

/* ---- A QR code ------------------------------------------------------------------------ */
void Store::draw_qr(Gfx &gfx, const std::string &text, float x, float y, float size)
{
    if (text != qr_text_)
    {
        if (qr_) gfx.free_texture(qr_);
        qr_ = nullptr;
        qr_text_ = text;
        static std::uint8_t code[qrcodegen_BUFFER_LEN_MAX], temp[qrcodegen_BUFFER_LEN_MAX];
        if (!text.empty() && qrcodegen_encodeText(text.c_str(), temp, code, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                                                  qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        {
            /* A few pixels a module, so it stays sharp drawn bigger; the card's white is its quiet zone. */
            const int n = qrcodegen_getSize(code), scale = 12, side = n * scale;
            std::vector<std::uint8_t> px(std::size_t(side) * std::size_t(side) * 4, 255);
            for (int my = 0; my < n; ++my)
                for (int mx = 0; mx < n; ++mx)
                    if (qrcodegen_getModule(code, mx, my))
                        for (int py = my * scale; py < (my + 1) * scale; ++py)
                            for (int pxx = mx * scale; pxx < (mx + 1) * scale; ++pxx)
                            {
                                std::uint8_t *p = &px[(std::size_t(py) * std::size_t(side) + std::size_t(pxx)) * 4];
                                p[0] = 0x0B;
                                p[1] = 0x11;
                                p[2] = 0x1E;
                            }
            qr_ = gfx.texture_rgba(px.data(), side, side);
        }
    }
    gfx.panel(x, y, size, size, {0, 0, 0, 0}, 1.f, 26, C(kCyan, 0.22f), 0, 24);
    gfx.panel(x, y, size, size, C(0xFFFFFF), 1.f, 26);
    const float pad = size * 0.085f;
    if (qr_) gfx.image(qr_, x + pad, y + pad, size - pad * 2, size - pad * 2);
}

/* ---- Settings > Link a phone ------------------------------------------------------------ */
bool Store::update_link(float dt, bool u, bool d)
{
    (void)dt;
    const LinkInfo li = engine().link_info();
    const int rows = 1 + int(li.devices.size());
    const int r = std::clamp(link_row_ + (d ? 1 : 0) - (u ? 1 : 0), 0, rows - 1);
    if (r != link_row_)
    {
        link_row_ = r;
        link_armed_.clear();
        play(int(Sfx::Move));
    }
    link_row_ = std::clamp(link_row_, 0, rows - 1);
    if (pressed(pad::BtnCross))
    {
        if (link_row_ == 0)
        {
            if (li.code_state == 1) play(int(Sfx::Error));
            else
            {
                engine().link_new_code();
                play(int(Sfx::Select));
            }
        }
        else
        {
            const LinkDevice &dv = li.devices[std::size_t(link_row_ - 1)];
            if (link_armed_ == dv.id)
            {
                engine().link_unlink(dv.id);
                toast(trf("Unlinked {name}", {{"name", dv.label}}));
                link_armed_.clear();
                link_row_ = std::max(0, link_row_ - 1);
                play(int(Sfx::Back));
            }
            else
            {
                link_armed_ = dv.id;
                play(int(Sfx::Select));
            }
        }
    }
    return true;
}

/* ---- Settings > Sources ------------------------------------------------------------------ */
void Store::report_source(const std::string &value, bool from_page)
{
    src_report_value_ = value;
    src_report_page_ = from_page;
    src_why_.clear();
    open_kb(2);
}

std::string Store::source_line(const App &a) const
{
    const std::string from = a.source_name.empty() ? a.source_value : a.source_name;
    if (from.empty())
        return tr("From a source you added. RecompStore doesn't check apps from sources you add: install only what you trust.");
    return trf("From {source}. RecompStore doesn't check apps from sources you add: install only what you trust.", {{"source", from}});
}

/* ---- The keyboard's modes ------------------------------------------------------------------ */
void Store::open_kb(int mode)
{
    kb_mode_ = mode;
    kb_ = true;
    kb_t_ = 0;
    kb_row_ = 1;
    kb_col_ = 0;
    kb_caps_ = mode != 1 && kb_text().empty();
    play(int(Sfx::Open));
}

void Store::kb_finished()
{
    kb_ = false;
    if (kb_mode_ == 0)
    {
        logs_sel_ = 3; /* on to Send */
        play(int(Sfx::Back));
        return;
    }
    if (kb_mode_ == 3)
    {
        play(int(Sfx::Back)); /* (2.3.0) Search: the grid already shows what matches */
        return;
    }
    if (kb_mode_ == 4)
    {
        files_name_done(); /* (2.6) Files: a new name, or a new folder */
        return;
    }
    if (kb_mode_ == 1)
    {
        if (src_text_.empty()) { play(int(Sfx::Back)); return; }
        std::string why;
        if (engine().add_source(src_text_, why))
        {
            src_note_ = tr("Added. Reading it now\xE2\x80\xA6");
            src_note_bad_ = false;
            src_text_.clear();
            set_spot_[SetSources].at = int(engine().sources().size()); /* the new one, last */
            play(int(Sfx::Complete));
        }
        else
        {
            src_note_ = why;
            src_note_bad_ = true;
            play(int(Sfx::Error));
        }
        return;
    }
    /* 2: a report on a source. */
    std::string why = src_why_;
    while (!why.empty() && why.back() == ' ') why.pop_back();
    if (why.empty()) { play(int(Sfx::Back)); return; }
    std::string *note = src_report_page_ ? &notice_ : &src_note_;
    bool *bad = src_report_page_ ? &notice_bad_ : &src_note_bad_;
    if (why.size() < 5)
    {
        *note = tr("Say a few words about what's wrong with it, then send it again.");
        *bad = true;
        play(int(Sfx::Error));
        return;
    }
    if (engine().report_source(src_report_value_, why))
    {
        *note = tr("Sending your report\xE2\x80\xA6");
        *bad = false;
        src_why_.clear();
        play(int(Sfx::Select));
    }
    else
        play(int(Sfx::Error));
}

/* ---- The sheet over the store --------------------------------------------------------------- */
bool Store::update_sheet(float dt)
{
    sheet_t_ = std::min(1.f, sheet_t_ + dt * 5.f);
    const int buttons = sheet_kind_ == 2 ? 3 : 2;
    const bool l = nav(pad::BtnLeft, nav_left_, dt), r = nav(pad::BtnRight, nav_right_, dt);
    const int s = std::clamp(sheet_sel_ + (r ? 1 : 0) - (l ? 1 : 0), 0, buttons - 1);
    if (s != sheet_sel_) { sheet_sel_ = s; play(int(Sfx::Move)); }
    if (pressed(pad::BtnCircle))
    {
        sheet_ = false;
        play(int(Sfx::Back));
        return true;
    }
    if (!pressed(pad::BtnCross)) return true;
    sheet_ = false;
    if (sheet_kind_ == 1)
    {
        if (sheet_sel_ == 1) { play(int(Sfx::Back)); return true; }
        std::string why;
        if (engine().add_source(sheet_value_, why))
        {
            toast(tr("Added the source your phone sent"));
            src_note_ = trf("Added {source}. Reading it now\xE2\x80\xA6", {{"source", sheet_value_}});
            src_note_bad_ = false;
            play(int(Sfx::Complete));
        }
        else
        {
            toast(why);
            play(int(Sfx::Error));
        }
    }
    else if (sheet_sel_ == 0)
        report_source(sheet_value_, false);
    else if (sheet_sel_ == 1)
    {
        engine().remove_source(sheet_value_);
        src_note_ = trf("Removed {source}. Apps you installed from it stay installed.", {{"source", sheet_value_}});
        src_note_bad_ = false;
        set_spot_[SetSources].at = std::max(0, set_spot_[SetSources].at - 1);
        play(int(Sfx::Back));
    }
    else
        play(int(Sfx::Back));
    return true;
}

void Store::draw_sheet(Gfx &gfx)
{
    if (!sheet_) return;
    const float k = ease_out(sheet_t_);
    const float W = gfx.design_w(), H = gfx.design_h();
    const float bw = 820, bx = (W - bw) / 2, pad = 48, iw = bw - pad * 2;
    Source src;
    for (const Source &x : engine().sources())
        if (x.value == sheet_value_) src = x;
    std::string title, value = sheet_value_, body;
    std::vector<std::string> extra;
    if (sheet_kind_ == 1)
    {
        title = tr("Add this source?");
        body = tr("Your phone sent it. RecompStore doesn't check apps from sources you add, so add it only if you trust it.");
    }
    else
    {
        title = src.name.empty() ? sheet_value_ : src.name;
        body = src.state == 2 ? (src.apps ? plural(src.apps, "1 app from it is in the store.", "{n} apps from it are in the store.")
                                          : std::string(tr("It has no PS5 apps right now.")))
               : src.state == 3 || src.state == 4 ? src.error
                                                   : std::string(tr("The store is reading it."));
        for (std::size_t i = 0; i < src.problems.size() && i < 3; ++i) extra.push_back(src.problems[i]);
        if (src.problems.size() > 3) extra.push_back(plural((long long)(src.problems.size() - 3), "and 1 more", "and {n} more"));
    }
    const auto lines = wrap(gfx, Font::Regular, 20, iw, body, 4);
    const float bh = pad + 40 + 16 + 30 + 18 + 30 * float(lines.size()) + (extra.empty() ? 0.f : 14 + 26 * float(extra.size())) + 34 + 64 + pad;
    const float by = (H - bh) / 2;
    pop_box(gfx, k, bx, by, bw, bh);
    float y = by + pad;
    gfx.text_mid(Font::ExtraBold, 32, bx + pad, y + 20, C(kFrost), Align::Left, fit(gfx, Font::ExtraBold, 32, iw, title));
    y += 40 + 16;
    gfx.text_mid(Font::SemiBold, 20, bx + pad, y + 15, C(kCyan), Align::Left, fit(gfx, Font::SemiBold, 20, iw, value));
    y += 30 + 18;
    y += draw_lines(gfx, Font::Regular, 20, bx + pad, y, 30, C(kSoft), lines);
    if (!extra.empty())
    {
        y += 14;
        for (const std::string &e : extra)
        {
            gfx.text_mid(Font::Regular, 17, bx + pad, y + 13, C(kDim), Align::Left, fit(gfx, Font::Regular, 17, iw, e));
            y += 26;
        }
    }
    y += 34;
    std::vector<std::string> labels = sheet_kind_ == 1 ? std::vector<std::string>{tr("Add it"), tr("Not Now")}
                                                       : std::vector<std::string>{tr("Report it"), tr("Remove"), tr("Close")};
    const float gap = 16, w = (iw - gap * float(labels.size() - 1)) / float(labels.size());
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const float x = bx + pad + float(i) * (w + gap);
        const bool on = sheet_sel_ == int(i);
        const bool main = sheet_kind_ == 1 && i == 0, danger = sheet_kind_ == 2 && i == 1;
        pop_button(gfx, x, y, w, 64, labels[i], on, main ? 1 : danger ? 2 : 0);
    }
    gfx.set_layer();
}

/* ---- What linked phones send ---------------------------------------------------------------- */
void Store::take_link_actions()
{
    LinkAction a;
    while (engine().take_link_action(a) && link_waiting_.size() < 20) link_waiting_.push_back(a);
    /* How a report on a source went. */
    {
        std::string msg;
        const int st = engine().source_report_state(msg);
        if (st == 2 || st == 3)
        {
            engine().source_report_ack();
            (src_report_page_ ? notice_ : src_note_) = msg;
            (src_report_page_ ? notice_bad_ : src_note_bad_) = st == 3;
            play(int(st == 2 ? Sfx::Complete : Sfx::Error));
        }
    }
    /* (2.3.0) Typing from the phone goes into the keyboard that's open, straight away. */
    for (std::size_t i = 0; i < link_waiting_.size(); ++i)
        if (link_waiting_[i].kind == "text" && kb_)
        {
            const LinkAction t = link_waiting_[i];
            link_waiting_.erase(link_waiting_.begin() + std::ptrdiff_t(i));
            phone_action(t);
            break;
        }
    if (link_waiting_.empty() || modal_open() || !booted_) return;
    a = link_waiting_.front();
    link_waiting_.erase(link_waiting_.begin());
    if (phone_action(a)) return; /* (2.3.0) cancel, favorite, autoupdate, text, delete, move */
    if (a.kind == "source")
    {
        sheet_ = true;
        sheet_t_ = 0;
        sheet_kind_ = 1;
        sheet_value_ = !a.repo.empty() ? a.repo : a.list;
        sheet_sel_ = 0;
        play(int(Sfx::Open));
    }
    else if (a.kind == "report")
    {
        toast(trf("Your report {code} is finished. Thanks.", {{"code", spaced_code(a.report)}}));
        play(int(Sfx::Complete));
    }
    else if (a.kind == "install")
    {
        /* By its ID, or a custom app's title ID. */
        const App *app = find(a.app);
        if (!app)
            for (const App &x : catalog_.apps)
                if (x.custom && (x.title_id == a.app || own_id(x.id) == a.app)) app = &x;
        if (!app || app->soon)
        {
            toast(tr("Your phone sent an app this store doesn't have"));
            engine().link_result(a.id, a.kind, a.app, "failed", "This store doesn't have that app.");
            play(int(Sfx::Error));
            return;
        }
        bool update = false;
        state_of(*app, &update);
        const std::string v = inst_v(app->id);
        if (!v.empty() && v != "?" && !update)
        {
            /* (2.1) Kept at an older version the player picked: updated only from its page. */
            const std::string kept = kept_at(*app);
            toast(!kept.empty() && newer_out(*app)
                      ? trf("{name} is kept at {version}. Update it from its page.", {{"name", app->name}, {"version", kept.substr(version_start(kept))}})
                      : trf("{name} is already installed", {{"name", app->name}}));
            engine().link_result(a.id, a.kind, a.app, "done", app->name + " is already installed.");
            return;
        }
        if (queue_place(app->id) || !engine().queue_add(app->id))
        {
            engine().link_result(a.id, a.kind, a.app, "done", "It's in the downloads already.");
            return; /* (2.2.2) the download queue */
        }
        engine().link_result(a.id, a.kind, a.app, "done", update ? "Updating on your PS5." : "Installing on your PS5.");
        ++queue_total_;
        queue_fresh_ = true;
        toast(update ? trf("Updating {name}, sent from your phone", {{"name", app->name}})
                     : trf("Installing {name}, sent from your phone", {{"name", app->name}}));
        play(int(Sfx::Install));
        tick_queue();
    }
}

/* ---- A note at the top right --------------------------------------------------------------- */

void Store::draw_toast(Gfx &gfx)
{
    if (toast_.empty()) return;
    /* Up long enough to read: longer for more words, and for something that went wrong. */
    const float stay = std::min(9.f, 2.6f + 0.035f * float(toast_.size())) * (toast_bad_ ? 1.3f : 1.f);
    if (toast_t_ > stay) return;
    const float a = std::min(clamp01(toast_t_ / 0.18f), clamp01((stay - toast_t_) / 0.35f));
    const auto lines = wrap(gfx, body_font(600), 20 * kBodyK, 560, toast_, 4);
    float w = 0;
    for (const std::string &l : lines) w = std::max(w, body_w(gfx, 600, 20, l));
    w += 24 + 26 + 16 + 28;
    const float h = 34 + 30 * float(lines.size()), x = kX + page_w() - w, y = kTopEnd + 6 - (prefs_.reduced_motion ? 0.f : 14 * (1 - ease_out(a)));
    const Color c = toast_bad_ ? C(0xFFB4A8, a) : C(kCyan, a);
    soft_shadow(gfx, x, y, w, h, 14, 10, 24, 0.5f * a);
    gfx.panel(x, y, w, h, C(prefs_.oled ? 0x0B0F18 : 0x18203A, 0.98f * a), 1.f, 14, toast_bad_ ? C(0xFFB4A8, 0.4f * a) : C(kFrost, 0.16f * a), 1.f);
    ico(gfx, toast_bad_ ? Ico::Alert : Ico::Ready, x + 24 + 13, y + h / 2, 26, c);
    for (std::size_t i = 0; i < lines.size(); ++i) body(gfx, 600, 20, x + 66, y + 17 + 15 + 30 * float(i), C(kFrost, a), lines[i]);
}
} // namespace recomp
