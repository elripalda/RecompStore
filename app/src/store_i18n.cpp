/* RecompStore - the store in the player's language. (2.6)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The translations live in i18n/<code>.json; tools/make-store-i18n.py turns them into
 * store_i18n_table.inc. Corrections go in /data/recompstore/lang/<code>.txt as
 * "English = translation" lines and win over the table, so a fix needs no new build.
 *
 * The worker thread asks for text too (what it's doing, what went wrong), so a language's
 * table is made whole and then put in place in one step, and the tables before it are kept:
 * a pointer tr() gave out stays good. Derived from Porpoise's ui_i18n (GPL-3.0-or-later). */
#include "store_i18n.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string_view>
#include <unordered_map>

namespace recomp
{
namespace
{
/* The English, then the languages after English in Lang's order; nullptr where a language
 * doesn't have it (it shows its base language's, else the English). */
struct Entry
{
    const char *en;
    const char *text[kLangs - 1];
};

const Entry kTable[] = {
#include "store_i18n_table.inc"
};

const char *const kNames[kLangs] = {
    "English (US)",
    "English (UK)",
    "Espa\xC3\xB1ol (Espa\xC3\xB1" "a)",
    "Espa\xC3\xB1ol (Latinoam\xC3\xA9rica)",
    "Fran\xC3\xA7" "ais (France)",
    "Fran\xC3\xA7" "ais (Canada)",
    "Portugu\xC3\xAAs (Portugal)",
    "Portugu\xC3\xAAs (Brasil)",
    "Italiano",
    "Deutsch",
    "Nederlands",
    "Polski",
    "T\xC3\xBCrk\xC3\xA7" "e",
    "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9",                  /* Русский */
    "Ti\xE1\xBA\xBFng Vi\xE1\xBB\x87t",                                          /* Tiếng Việt */
    "\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9",                  /* العربية */
    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E",                                      /* 日本語 */
    "\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87",                          /* 简体中文 */
    "\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87",                          /* 繁體中文 */
    "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4",                                      /* 한국어 */
    "\xD0\xA3\xD0\xBA\xD1\x80\xD0\xB0\xD1\x97\xD0\xBD\xD1\x81\xD1\x8C\xD0\xBA\xD0\xB0", /* Українська */
    "Bahasa Indonesia",
    "\xE0\xB9\x84\xE0\xB8\x97\xE0\xB8\xA2", /* ไทย */
};

const char *const kCodes[kLangs] = {"en", "en-GB", "es", "es-419", "fr", "fr-CA", "pt", "pt-BR", "it", "de",
                                    "nl", "pl", "tr", "ru", "vi", "ar", "ja", "zh-Hans", "zh-Hant", "ko",
                                    "uk", "id", "th"};

struct Table
{
    std::unordered_map<std::string_view, const char *> map;
    std::deque<std::string> own; /* the correction files' lines (a deque: they never move) */
};

std::atomic<const Table *> g_table{nullptr}; /* nullptr: English */
std::vector<std::unique_ptr<Table>> g_tables; /* every table made, kept for the pointers given out */
std::mutex g_tables_m;
std::atomic<int> g_lang{0};
int g_system = 1; /* the PS5's language id */

const char *pick(const Entry &e, Lang l)
{
    const int i = int(l);
    return i > 0 && i < kLangs ? e.text[i - 1] : nullptr;
}

Lang from_ps5(int id)
{
    /* The PS5's language ids (as the PS4's). Finnish, Swedish, Danish, Norwegian, Czech,
     * Hungarian, Greek and Romanian aren't here yet: English. */
    switch (id)
    {
    case 0: return Lang::Japanese;
    case 2: return Lang::French;
    case 3: return Lang::Spanish;
    case 4: return Lang::German;
    case 5: return Lang::Italian;
    case 6: return Lang::Dutch;
    case 7: return Lang::Portuguese;
    case 8: return Lang::Russian;
    case 9: return Lang::Korean;
    case 10: return Lang::ChineseTraditional;
    case 11: return Lang::ChineseSimplified;
    case 16: return Lang::Polish;
    case 17: return Lang::PortugueseBrazil;
    case 18: return Lang::EnglishUK;
    case 19: return Lang::Turkish;
    case 20: return Lang::SpanishLatAm;
    case 21: return Lang::Arabic;
    case 22: return Lang::FrenchCanada;
    case 27: return Lang::Thai;
    case 28: return Lang::Vietnamese;
    case 29: return Lang::Indonesian;
    case 30: return Lang::Ukrainian;
    default: return Lang::English;
    }
}

/* The language a regional one stands on: what it hasn't got shows in that. */
Lang base_of(Lang l)
{
    switch (l)
    {
    case Lang::EnglishUK: return Lang::English;
    case Lang::SpanishLatAm: return Lang::Spanish;
    case Lang::FrenchCanada: return Lang::French;
    case Lang::PortugueseBrazil: return Lang::Portuguese;
    default: return l;
    }
}

/* Which of a count's forms n takes: Polish, Russian and Ukrainian one|few|many; Arabic two|few|many|other
 * (one is plural()'s own text). Else the one form. */
int plural_form(long long n, int forms)
{
    const long long a = n < 0 ? -n : n, d = a % 10, h = a % 100;
    const Lang l = language();
    if (l == Lang::Russian || l == Lang::Ukrainian)
        return d == 1 && h != 11 ? 0 : (d >= 2 && d <= 4 && (h < 12 || h > 14)) ? 1 : 2;
    if (l == Lang::Polish)
        return a == 1 ? 0 : (d >= 2 && d <= 4 && (h < 12 || h > 14)) ? 1 : 2;
    if (l == Lang::Arabic && forms == 4)
        return a == 2 ? 0 : (h >= 3 && h <= 10) ? 1 : (h >= 11 && h <= 99) ? 2 : 3;
    return 0;
}

std::string choose_form(const std::string &s, long long n)
{
    if (s.find('|') == std::string::npos)
        return s;
    std::vector<std::string> forms;
    std::size_t from = 0;
    for (std::size_t bar = s.find('|'); bar != std::string::npos; bar = s.find('|', from))
    {
        forms.push_back(s.substr(from, bar - from));
        from = bar + 1;
    }
    forms.push_back(s.substr(from));
    const std::size_t i = std::size_t(plural_form(n, int(forms.size())));
    return forms[std::min(i, forms.size() - 1)];
}
} // namespace

void set_system_language(int ps5_language)
{
    g_system = ps5_language;
}

void apply_language(int setting, const std::string &dir)
{
    const Lang l = setting >= 1 && setting <= kLangs ? Lang(setting - 1) : from_ps5(g_system);
    if (l == Lang::English)
    {
        g_lang.store(int(l));
        g_table.store(nullptr, std::memory_order_release);
        return;
    }
    auto t = std::make_unique<Table>();
    const Lang base = base_of(l);
    t->map.reserve(sizeof kTable / sizeof kTable[0]);
    for (const Entry &e : kTable)
    {
        const char *s = pick(e, l);
        if (!s && base != l)
            s = pick(e, base);
        if (s)
            t->map[e.en] = s;
    }
    /* Corrections: "English = translation" lines, the base language's first (fr.txt reaches
     * fr-CA too), then the language's own. */
    auto corrections = [&](Lang which) {
        if (dir.empty()) return;
        std::FILE *f = std::fopen((dir + "/" + kCodes[int(which)] + ".txt").c_str(), "r");
        if (!f) return;
        char line[2048];
        bool first = true;
        while (std::fgets(line, sizeof line, f))
        {
            std::string s = line;
            if (first && s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3); /* a byte-order mark */
            first = false;
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
                s.pop_back();
            const auto eq = s.find(" = ");
            if (s.empty() || s[0] == '#' || eq == std::string::npos)
                continue;
            t->own.push_back(s.substr(0, eq));
            const std::string &key = t->own.back();
            t->own.push_back(s.substr(eq + 3));
            t->map[key] = t->own.back().c_str();
        }
        std::fclose(f);
    };
    if (base != l && base != Lang::English)
        corrections(base);
    corrections(l);
    const Table *made = t.get();
    {
        std::lock_guard<std::mutex> lock(g_tables_m);
        g_tables.push_back(std::move(t));
    }
    g_lang.store(int(l));
    g_table.store(made, std::memory_order_release);
}

Lang language()
{
    return Lang(g_lang.load(std::memory_order_relaxed));
}

const char *language_code(Lang l)
{
    const int i = int(l);
    return i >= 0 && i < kLangs ? kCodes[i] : "en";
}

bool language_rtl()
{
    return language() == Lang::Arabic;
}

std::string language_choice(int setting)
{
    if (setting >= 1 && setting <= kLangs)
        return kNames[setting - 1];
    return tr("Same as your PS5");
}

const std::vector<int> &language_order()
{
    /* As the PS5 lists them: by their own names, Latin letters first. */
    static const std::vector<int> order = {0,
                                           1 + int(Lang::Indonesian),
                                           1 + int(Lang::German),
                                           1 + int(Lang::EnglishUK),
                                           1 + int(Lang::English),
                                           1 + int(Lang::Spanish),
                                           1 + int(Lang::SpanishLatAm),
                                           1 + int(Lang::FrenchCanada),
                                           1 + int(Lang::French),
                                           1 + int(Lang::Italian),
                                           1 + int(Lang::Dutch),
                                           1 + int(Lang::Polish),
                                           1 + int(Lang::PortugueseBrazil),
                                           1 + int(Lang::Portuguese),
                                           1 + int(Lang::Vietnamese),
                                           1 + int(Lang::Turkish),
                                           1 + int(Lang::Russian),
                                           1 + int(Lang::Ukrainian),
                                           1 + int(Lang::Arabic),
                                           1 + int(Lang::Thai),
                                           1 + int(Lang::Korean),
                                           1 + int(Lang::ChineseSimplified),
                                           1 + int(Lang::ChineseTraditional),
                                           1 + int(Lang::Japanese)};
    return order;
}

std::string language_names()
{
    std::string all;
    for (const char *n : kNames)
        all += n;
    return all;
}

const char *fallback_font()
{
    switch (language())
    {
    case Lang::ChineseSimplified: return "NotoSansSC-Store.ttf";
    case Lang::ChineseTraditional: return "NotoSansTC-Store.ttf";
    case Lang::Korean: return "NotoSansKR-Store.ttf";
    case Lang::Arabic: return "NotoSansArabic-Store.ttf";
    case Lang::Thai: return "NotoSansThai-Store.ttf";
    default: return "NotoSansJP-Store.ttf";
    }
}

const char *latin_fonts()
{
    const Lang l = language();
    return l == Lang::Russian || l == Lang::Ukrainian ? "onest-ru" : l == Lang::Vietnamese ? "onest-vi" : "";
}

const char *tr(const char *english)
{
    const Table *t = g_table.load(std::memory_order_acquire);
    if (!t || !english)
        return english;
    const auto it = t->map.find(std::string_view(english));
    return it == t->map.end() ? english : it->second;
}

std::string tr(const std::string &english)
{
    const Table *t = g_table.load(std::memory_order_acquire);
    if (!t)
        return english;
    const auto it = t->map.find(std::string_view(english));
    return it == t->map.end() ? english : std::string(it->second);
}

bool tr_has(const std::string &english)
{
    const Table *t = g_table.load(std::memory_order_acquire);
    return t && t->map.count(std::string_view(english)) != 0;
}

const char *trc(const char *context, const char *english)
{
    const Table *t = g_table.load(std::memory_order_acquire);
    if (!t)
        return english;
    const std::string key = std::string(context) + "|" + english;
    const auto it = t->map.find(std::string_view(key));
    return it == t->map.end() ? tr(english) : it->second;
}

std::string trf(const char *english, std::initializer_list<std::pair<const char *, std::string>> values)
{
    std::string s = tr(english);
    for (const auto &v : values)
        if (std::strcmp(v.first, "n") == 0 && s.find('|') != std::string::npos)
            s = choose_form(s, std::strtoll(v.second.c_str(), nullptr, 10) /* (strtoll: already among the store's imports) */);
    for (const auto &v : values)
    {
        const std::string key = std::string("{") + v.first + "}";
        for (std::size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + v.second.size()))
            s.replace(at, key.size(), v.second);
    }
    return s;
}

std::string plural(long long n, const char *one, const char *many)
{
    if (n == 1)
        return trf(one, {{"n", "1"}});
    return trf(many, {{"n", std::to_string(n)}});
}

std::string decimal(double v, int places)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", places, v);
    std::string s = buf;
    switch (language())
    {
    case Lang::English:
    case Lang::EnglishUK:
    case Lang::SpanishLatAm:
    case Lang::Arabic:
    case Lang::Japanese:
    case Lang::ChineseSimplified:
    case Lang::ChineseTraditional:
    case Lang::Korean:
    case Lang::Thai: break;
    default:
        for (char &c : s)
            if (c == '.')
                c = ',';
    }
    return s;
}
std::string grouped(long long n)
{
    std::string t = std::to_string(n < 0 ? -n : n);
    const char *mark = ",";
    switch (language())
    {
    case Lang::Spanish:
    case Lang::Italian:
    case Lang::German:
    case Lang::Dutch:
    case Lang::Portuguese:
    case Lang::PortugueseBrazil:
    case Lang::Turkish:
    case Lang::Vietnamese:
    case Lang::Indonesian: mark = "."; break;
    case Lang::French:
    case Lang::FrenchCanada:
    case Lang::Polish:
    case Lang::Russian:
    case Lang::Ukrainian: mark = "\xC2\xA0"; break; /* a space that never breaks a line */
    default: break;
    }
    for (int i = int(t.size()) - 3; i > 0; i -= 3)
        t.insert(std::size_t(i), mark);
    return n < 0 ? "-" + t : t;
}
} // namespace recomp
