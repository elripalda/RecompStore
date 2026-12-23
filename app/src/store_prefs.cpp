/* RecompStore - prefs.json, What's new's rules and its text.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_prefs.hpp"
#include "store_json.hpp"

#include <algorithm>
#include <cstdio>

namespace recomp
{
namespace
{
std::string json_text(const std::string &s)
{
    std::string out = "\"";
    for (const unsigned char c : s)
    {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += char(c);
    }
    return out + "\"";
}

std::string json_list(const std::vector<std::string> &v)
{
    std::string out = "[";
    for (std::size_t i = 0; i < v.size(); ++i) out += (i ? "," : "") + json_text(v[i]);
    return out + "]";
}

/* A list of short plain strings, each once, at most most of them. */
void read_list(const Json &a, std::vector<std::string> &out, std::size_t most, std::size_t longest)
{
    out.clear();
    for (std::size_t i = 0; i < a.size() && out.size() < most; ++i)
    {
        const std::string s = a[i].str();
        bool plain = !s.empty() && s.size() <= longest;
        for (const unsigned char c : s) plain = plain && c >= 0x20 && c != 0x7F;
        if (plain && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    }
}

int version_part(const std::string &v, std::size_t &at)
{
    int n = 0;
    while (at < v.size() && v[at] >= '0' && v[at] <= '9' && n < 100000) n = n * 10 + (v[at++] - '0');
    if (at < v.size() && v[at] == '.') ++at;
    return n;
}

/* "2.2.2" and "v2.2.2.0" are the same version. */
bool same_version(const std::string &a, const std::string &b)
{
    std::size_t i = (!a.empty() && (a[0] == 'v' || a[0] == 'V')) ? 1 : 0, j = (!b.empty() && (b[0] == 'v' || b[0] == 'V')) ? 1 : 0;
    if (i >= a.size() || j >= b.size()) return false;
    for (int k = 0; k < 4; ++k)
        if (version_part(a, i) != version_part(b, j)) return false;
    return i >= a.size() && j >= b.size();
}
} // namespace

bool load_prefs_file(const std::string &path, StorePrefs &out)
{
    std::string text;
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char b[4096];
    std::size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0 && text.size() < (256u << 10)) text.append(b, n);
    std::fclose(f);
    Json j;
    if (!Json::parse(text, j) || !j.is_object()) return false;
    StorePrefs p;
    const int st = int(j["startTab"].integer(0));
    p.start_tab = st == 1 || st == 8 ? st : st >= 4 && st <= 7 ? 8 : 0; /* Library, Catalog (4.0: it has the old parts' tabs in it); else Home */
    p.lib_view = std::clamp(int(j["libraryAs"].integer(0)), 0, 3);
    p.lib_order = std::clamp(int(j["libraryOrder"].integer(0)), 0, 2);
    p.backdrop = std::clamp(int(j["backdrop"].integer(0)), 0, 3);
    p.accent = std::clamp(int(j["accent"].integer(0)), 0, 4); /* (4.0) */
    p.oled = j["oled"].boolean(false);
    p.ui_size = std::clamp(int(j["interfaceSize"].integer(1)), 0, 2);
    read_list(j["homeShows"], p.home_rows, 40, 40);
    p.case_color = std::clamp(int(j["caseColor"].integer(0)), 0, 1);
    p.clock = std::clamp(int(j["clock"].integer(0)), 0, 2);
    p.reduced_motion = j["reducedMotion"].boolean(false);
    p.advanced = j["advanced"].boolean(false);
    p.sounds = j["sounds"].boolean(true);
    p.music = j["music"].boolean(true);
    p.boot_sound = j["bootSound"].boolean(true); /* (2.7) */
    /* (2.6) The scale changed: 100 now is as loud as 40 was ("musicLevel"). A volume saved the old
     * way ("musicVolume") is carried over at the same loudness (40 becomes 100). */
    if (j["musicLevel"].integer(-1) >= 0)
        p.music_volume = std::clamp(int(j["musicLevel"].integer(100)), 0, 100) / 10 * 10;
    else
        p.music_volume = std::min(100, (std::clamp(int(j["musicVolume"].integer(40)), 0, 100) * 25 + 50) / 100 * 10);
    read_list(j["pins"], p.pins, 64, 64);
    p.all_sort = std::clamp(int(j["catalogSort"].integer(0)), 0, 3);
    p.language = std::clamp(int(j["language"].integer(0)), 0, 23); /* (2.6) 0 the PS5's; (3.0.1) up to recomp::kLangs: Ukrainian, Indonesian and Thai came back as Korean */
    p.tr_written = j["translateWritten"].boolean(true);
    p.con_sort = std::clamp(int(j["storageSort"].integer(1)), 0, 3);
    p.con_filter = j["consoleFilter"].str("all");
    if (p.con_filter.empty() || p.con_filter.size() > 64) p.con_filter = "all";
    p.auto_all = j["autoAll"].boolean(false);
    read_list(j["autoUpdate"], p.auto_ids, 256, 64);
    read_list(j["seenNews"], p.seen_news, 32, 24);
    read_list(j["pinDirs"], p.pin_dirs, 12, 600);       /* (2.6) */
    read_list(j["recentDirs"], p.recent_dirs, 4, 600);
    p.last_root = j["lastRoot"].str();
    if (p.last_root.size() > 64) p.last_root.clear();
    p.last_version = j["lastVersion"].str();
    if (p.last_version.size() > 24) p.last_version.clear();
    out = p;
    return true;
}

bool save_prefs_file(const std::string &path, const StorePrefs &p)
{
    auto yes = [](bool b) { return b ? "true" : "false"; };
    std::string t = "{";
    t += "\"startTab\":" + std::to_string(p.start_tab);
    t += ",\"libraryAs\":" + std::to_string(p.lib_view);
    t += ",\"libraryOrder\":" + std::to_string(p.lib_order);
    t += ",\"backdrop\":" + std::to_string(p.backdrop);
    t += ",\"accent\":" + std::to_string(p.accent); /* (4.0) */
    t += std::string(",\"oled\":") + yes(p.oled);
    t += ",\"interfaceSize\":" + std::to_string(p.ui_size) + ",\"homeShows\":" + json_list(p.home_rows);
    t += ",\"caseColor\":" + std::to_string(p.case_color);
    t += ",\"clock\":" + std::to_string(p.clock);
    t += std::string(",\"reducedMotion\":") + yes(p.reduced_motion);
    t += std::string(",\"advanced\":") + yes(p.advanced);
    t += std::string(",\"sounds\":") + yes(p.sounds);
    t += std::string(",\"music\":") + yes(p.music) + ",\"musicLevel\":" + std::to_string(p.music_volume);
    t += std::string(",\"bootSound\":") + yes(p.boot_sound); /* (2.7) */
    t += ",\"pins\":" + json_list(p.pins);
    t += ",\"catalogSort\":" + std::to_string(p.all_sort);
    t += ",\"language\":" + std::to_string(p.language);
    t += std::string(",\"translateWritten\":") + yes(p.tr_written);
    t += ",\"storageSort\":" + std::to_string(p.con_sort);
    t += ",\"consoleFilter\":" + json_text(p.con_filter);
    t += std::string(",\"autoAll\":") + yes(p.auto_all);
    t += ",\"autoUpdate\":" + json_list(p.auto_ids);
    t += ",\"seenNews\":" + json_list(p.seen_news);
    t += ",\"pinDirs\":" + json_list(p.pin_dirs) + ",\"recentDirs\":" + json_list(p.recent_dirs); /* (2.6) */
    t += ",\"lastRoot\":" + json_text(p.last_root);
    t += ",\"lastVersion\":" + json_text(p.last_version);
    t += "}\n";
    const std::string tmp = path + ".new";
    std::FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(t.data(), 1, t.size(), f) == t.size();
    if (std::fclose(f) == 0 && ok && std::rename(tmp.c_str(), path.c_str()) == 0) return true;
    std::remove(tmp.c_str());
    return false;
}

bool whats_new_due(const std::string &running, const std::string &notes_version, const std::vector<std::string> &seen, bool fresh)
{
    if (fresh || notes_version.empty() || !same_version(running, notes_version)) return false;
    for (const std::string &s : seen)
        if (same_version(s, notes_version)) return false;
    return true;
}

std::vector<NewsPiece> news_pieces(const std::string &body)
{
    std::vector<NewsPiece> out;
    int last = -1;
    bool ended = true;
    std::size_t at = 0;
    while (at <= body.size() && out.size() < 400)
    {
        std::size_t end = body.find('\n', at);
        if (end == std::string::npos) end = body.size();
        std::string line = body.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        std::size_t lead = 0;
        while (lead < line.size() && line[lead] == ' ') ++lead;
        if (lead == line.size())
        {
            ended = true;
            if (end == body.size()) break;
            continue;
        }
        const bool bullet = line.compare(0, 2, "- ") == 0;
        const int kind = bullet ? 1 : 0;
        if (!out.empty() && (ended || kind != last)) out.push_back({2, ""});
        out.push_back({kind, bullet ? line.substr(2) : line});
        last = kind;
        ended = false;
        if (end == body.size()) break;
    }
    return out;
}
} // namespace recomp
