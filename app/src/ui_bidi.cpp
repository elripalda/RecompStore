/* Porpoise UI - Arabic on screen: letters joined, the line put right to left. (RecompStore 2.6)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The joining is Unicode's (ArabicShaping.txt) for the Arabic letters: each takes its isolated,
 * final, initial or medial form from FE70-FEFC by whether its neighbours join it, and lam with
 * alef becomes one letter. The order is a cut-down Unicode Bidirectional Algorithm for a line
 * whose direction is right to left: no embeddings or isolates, the weak types that matter for
 * numbers (1.5, 10:30, 50%), neutrals resolved by their neighbours, brackets mirrored. */
#include "ui_bidi.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace porpoise::ui
{
namespace
{
using Cps = std::vector<std::uint32_t>;

Cps decode(const std::string &s)
{
    Cps out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
        if (i + len > s.size())
            len = 1;
        std::uint32_t cp = len == 1 ? c : len == 2 ? (c & 0x1F) : len == 3 ? (c & 0x0F) : (c & 0x07);
        for (std::size_t k = 1; k < len; ++k)
            cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out.push_back(cp);
        i += len;
    }
    return out;
}

std::string encode(const Cps &cps)
{
    std::string s;
    s.reserve(cps.size() * 2);
    for (std::uint32_t cp : cps)
    {
        if (cp < 0x80)
            s += char(cp);
        else if (cp < 0x800)
        {
            s += char(0xC0 | (cp >> 6));
            s += char(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            s += char(0xE0 | (cp >> 12));
            s += char(0x80 | ((cp >> 6) & 0x3F));
            s += char(0x80 | (cp & 0x3F));
        }
        else
        {
            s += char(0xF0 | (cp >> 18));
            s += char(0x80 | ((cp >> 12) & 0x3F));
            s += char(0x80 | ((cp >> 6) & 0x3F));
            s += char(0x80 | (cp & 0x3F));
        }
    }
    return s;
}

/* U+0621..064A: isolated, final, initial, medial (0 where the letter has no such form). */
struct Forms
{
    std::uint16_t iso, fin, ini, med;
};
const Forms kForms[] = {
    {0xFE80, 0, 0, 0},                // 0621 hamza
    {0xFE81, 0xFE82, 0, 0},           // 0622 alef with madda
    {0xFE83, 0xFE84, 0, 0},           // 0623 alef with hamza above
    {0xFE85, 0xFE86, 0, 0},           // 0624 waw with hamza
    {0xFE87, 0xFE88, 0, 0},           // 0625 alef with hamza below
    {0xFE89, 0xFE8A, 0xFE8B, 0xFE8C}, // 0626 yeh with hamza
    {0xFE8D, 0xFE8E, 0, 0},           // 0627 alef
    {0xFE8F, 0xFE90, 0xFE91, 0xFE92}, // 0628 beh
    {0xFE93, 0xFE94, 0, 0},           // 0629 teh marbuta
    {0xFE95, 0xFE96, 0xFE97, 0xFE98}, // 062A teh
    {0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}, // 062B theh
    {0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0}, // 062C jeem
    {0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}, // 062D hah
    {0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}, // 062E khah
    {0xFEA9, 0xFEAA, 0, 0},           // 062F dal
    {0xFEAB, 0xFEAC, 0, 0},           // 0630 thal
    {0xFEAD, 0xFEAE, 0, 0},           // 0631 reh
    {0xFEAF, 0xFEB0, 0, 0},           // 0632 zain
    {0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, // 0633 seen
    {0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8}, // 0634 sheen
    {0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC}, // 0635 sad
    {0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}, // 0636 dad
    {0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}, // 0637 tah
    {0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8}, // 0638 zah
    {0xFEC9, 0xFECA, 0xFECB, 0xFECC}, // 0639 ain
    {0xFECD, 0xFECE, 0xFECF, 0xFED0}, // 063A ghain
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, // 063B..063F
    {0, 0, 0, 0},                     // 0640 tatweel (joins both ways; kept as it is)
    {0xFED1, 0xFED2, 0xFED3, 0xFED4}, // 0641 feh
    {0xFED5, 0xFED6, 0xFED7, 0xFED8}, // 0642 qaf
    {0xFED9, 0xFEDA, 0xFEDB, 0xFEDC}, // 0643 kaf
    {0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}, // 0644 lam
    {0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}, // 0645 meem
    {0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8}, // 0646 noon
    {0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}, // 0647 heh
    {0xFEED, 0xFEEE, 0, 0},           // 0648 waw
    {0xFEEF, 0xFEF0, 0, 0},           // 0649 alef maksura
    {0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4}, // 064A yeh
};

const Forms *forms_of(std::uint32_t cp)
{
    if (cp < 0x0621 || cp > 0x064A)
        return nullptr;
    const Forms *f = &kForms[cp - 0x0621];
    return f->iso ? f : nullptr;
}

/* Joins the letter after it (dual-joining) / the letter before it. */
bool joins_next(std::uint32_t cp)
{
    if (cp == 0x0640)
        return true;
    const Forms *f = forms_of(cp);
    return f && f->ini;
}
bool joins_prev(std::uint32_t cp)
{
    if (cp == 0x0640)
        return true;
    const Forms *f = forms_of(cp);
    return f && f->fin;
}

bool is_mark(std::uint32_t cp)
{
    return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 || (cp >= 0x06D6 && cp <= 0x06ED);
}

/* Lam and an alef after it as one letter: isolated, final. */
bool lam_alef(std::uint32_t alef, std::uint32_t &iso, std::uint32_t &fin)
{
    switch (alef)
    {
    case 0x0622: iso = 0xFEF5; fin = 0xFEF6; return true;
    case 0x0623: iso = 0xFEF7; fin = 0xFEF8; return true;
    case 0x0625: iso = 0xFEF9; fin = 0xFEFA; return true;
    case 0x0627: iso = 0xFEFB; fin = 0xFEFC; return true;
    default: return false;
    }
}

Cps join(const Cps &in)
{
    Cps cps;
    cps.reserve(in.size());
    for (std::uint32_t cp : in)
        if (!is_mark(cp))
            cps.push_back(cp);
    Cps out;
    out.reserve(cps.size());
    for (std::size_t i = 0; i < cps.size(); ++i)
    {
        const std::uint32_t cp = cps[i];
        const Forms *f = forms_of(cp);
        if (!f)
        {
            out.push_back(cp);
            continue;
        }
        const bool prev = i > 0 && joins_next(cps[i - 1]);
        std::uint32_t iso = 0, fin = 0;
        if (cp == 0x0644 && i + 1 < cps.size() && lam_alef(cps[i + 1], iso, fin))
        {
            out.push_back(prev ? fin : iso);
            ++i;
            continue;
        }
        const bool next = i + 1 < cps.size() && joins_prev(cps[i + 1]) && f->ini;
        if (prev && next && f->med)
            out.push_back(f->med);
        else if (prev && f->fin)
            out.push_back(f->fin);
        else if (next && f->ini)
            out.push_back(f->ini);
        else
            out.push_back(f->iso);
    }
    return out;
}

enum class T
{
    L,
    R,
    EN,
    ES,
    ET,
    CS,
    ON
};

bool rtl_letter(std::uint32_t cp)
{
    return (cp >= 0x0590 && cp <= 0x08FF && !(cp >= 0x0660 && cp <= 0x0669) && !(cp >= 0x06F0 && cp <= 0x06F9)) ||
           (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFE);
}

T type_of(std::uint32_t cp)
{
    if (rtl_letter(cp))
        return T::R;
    if ((cp >= '0' && cp <= '9') || (cp >= 0x0660 && cp <= 0x0669) || (cp >= 0x06F0 && cp <= 0x06F9))
        return T::EN;
    if (cp == '+' || cp == '-')
        return T::ES;
    if (cp == '#' || cp == '$' || cp == '%' || cp == 0xB0 || cp == 0xA3 || cp == 0xA5 || cp == 0x20AC || cp == 0x066A)
        return T::ET;
    if (cp == ',' || cp == '.' || cp == ':' || cp == '/' || cp == 0xA0 || cp == 0x060C)
        return T::CS;
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z'))
        return T::L;
    if (cp < 0x80)
        return T::ON;
    if (cp >= 0xA0 && cp <= 0xBF)
        return T::ON;
    if (cp == 0xD7 || cp == 0xF7)
        return T::ON;
    if ((cp >= 0x2000 && cp <= 0x2BFF) || (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFE10 && cp <= 0xFE6F) ||
        (cp >= 0xFF00 && cp <= 0xFF0F) || cp == 0x061B || cp == 0x061F || cp == 0x06D4)
        return T::ON;
    return T::L;
}

std::uint32_t mirror(std::uint32_t cp)
{
    switch (cp)
    {
    case '(': return ')';
    case ')': return '(';
    case '[': return ']';
    case ']': return '[';
    case '{': return '}';
    case '}': return '{';
    case '<': return '>';
    case '>': return '<';
    case 0xAB: return 0xBB;
    case 0xBB: return 0xAB;
    case 0x2039: return 0x203A;
    case 0x203A: return 0x2039;
    default: return cp;
    }
}
} // namespace

bool has_rtl(const std::string &s)
{
    /* Arabic (U+0600..06FF: lead bytes D8..DB) or its presentation forms (U+FB50..FDFF:
     * EF AD 90..EF B7 BF; U+FE70..FEFE: EF B9 B0..EF BB BE). Not the byte-order mark. */
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0xD8 && c <= 0xDB)
            return true;
        if (c == 0xEF && i + 2 < s.size())
        {
            const unsigned char d = static_cast<unsigned char>(s[i + 1]), e = static_cast<unsigned char>(s[i + 2]);
            if ((d == 0xAD && e >= 0x90) || (d >= 0xAE && d <= 0xB7) || (d == 0xB9 && e >= 0xB0) || d == 0xBA ||
                (d == 0xBB && e != 0xBF))
                return true;
        }
    }
    return false;
}

std::string arabic_joined(const std::string &s)
{
    if (!has_rtl(s))
        return s;
    return encode(join(decode(s)));
}

std::string visual_line(const std::string &s, bool rtl_ui)
{
    if (!has_rtl(s))
        return s;
    Cps cps = join(decode(s));
    const std::size_t n = cps.size();
    std::vector<T> t(n);
    for (std::size_t i = 0; i < n; ++i)
        t[i] = type_of(cps[i]);
    /* The line's own direction: right to left in the Arabic store; elsewhere its first letter's. */
    T base = T::R;
    if (!rtl_ui)
    {
        base = T::L;
        for (T x : t)
            if (x == T::L || x == T::R) { base = x; break; }
    }
    /* W4: one separator between two numbers joins them (1.5, 10:30). */
    for (std::size_t i = 1; i + 1 < n; ++i)
        if ((t[i] == T::CS || t[i] == T::ES) && t[i - 1] == T::EN && t[i + 1] == T::EN)
            t[i] = T::EN;
    /* W5: currency and percent signs next to a number go with it. */
    for (std::size_t i = 0; i < n; ++i)
        if (t[i] == T::ET)
        {
            std::size_t j = i;
            while (j < n && t[j] == T::ET)
                ++j;
            const bool by_number = (i > 0 && t[i - 1] == T::EN) || (j < n && t[j] == T::EN);
            for (std::size_t k = i; k < j; ++k)
                t[k] = by_number ? T::EN : T::ON;
            i = j - 1;
        }
    /* W6: what's left of the separators is neutral. */
    for (T &x : t)
        if (x == T::ES || x == T::CS || x == T::ET)
            x = T::ON;
    /* W7: a number after Latin letters (or at the start of a left-to-right line) is Latin. */
    {
        T last = base;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (t[i] == T::L || t[i] == T::R)
                last = t[i];
            else if (t[i] == T::EN && last == T::L)
                t[i] = T::L;
        }
    }
    auto dir = [](T x) { return x == T::L ? T::L : T::R; }; /* numbers count as right to left */
    /* N0: a pair of brackets takes the line's direction when what's inside has a letter of it,
     * else the direction of what's inside, if that matches what comes before the pair. */
    {
        auto opening = [](std::uint32_t c) { return c == '(' || c == '[' || c == '{'; };
        auto closing_of = [](std::uint32_t c) -> std::uint32_t { return c == '(' ? ')' : c == '[' ? ']' : '}'; };
        std::vector<std::size_t> stack;
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        for (std::size_t i = 0; i < n; ++i)
        {
            if (t[i] != T::ON) continue;
            if (opening(cps[i]))
            {
                if (stack.size() >= 63) break;
                stack.push_back(i);
            }
            else if (cps[i] == ')' || cps[i] == ']' || cps[i] == '}')
                for (std::size_t k = stack.size(); k-- > 0;)
                    if (closing_of(cps[stack[k]]) == cps[i])
                    {
                        pairs.push_back({stack[k], i});
                        stack.resize(k);
                        break;
                    }
        }
        std::sort(pairs.begin(), pairs.end());
        for (const auto &pr : pairs)
        {
            bool same = false, other = false;
            for (std::size_t k = pr.first + 1; k < pr.second; ++k)
            {
                if (t[k] != T::L && t[k] != T::R && t[k] != T::EN) continue;
                (dir(t[k]) == base ? same : other) = true;
            }
            T to = T::ON;
            if (same)
                to = base;
            else if (other)
            {
                T before = base;
                for (std::size_t k = pr.first; k-- > 0;)
                    if (t[k] == T::L || t[k] == T::R || t[k] == T::EN) { before = dir(t[k]); break; }
                to = before != base ? before : base;
            }
            if (to != T::ON)
                t[pr.first] = t[pr.second] = to;
        }
    }
    /* N1/N2: other neutrals between two of the same direction take it; else the line's. */
    for (std::size_t i = 0; i < n; ++i)
        if (t[i] == T::ON)
        {
            std::size_t j = i;
            while (j < n && t[j] == T::ON)
                ++j;
            const T before = i == 0 ? base : dir(t[i - 1]);
            const T after = j == n ? base : dir(t[j]);
            const T to = before == after ? before : base;
            for (std::size_t k = i; k < j; ++k)
                t[k] = to;
            i = j - 1;
        }
    /* Levels (I1, I2): a right-to-left line is 1, its Latin and numbers 2; a left-to-right one
     * is 0, its Arabic 1 and the numbers among Arabic 2. */
    std::vector<int> level(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        if (base == T::R)
            level[i] = t[i] == T::R ? 1 : 2;
        else
            level[i] = t[i] == T::L ? 0 : t[i] == T::R ? 1 : 2;
    }
    for (std::size_t i = 0; i < n; ++i)
        if (level[i] % 2 == 1)
            cps[i] = mirror(cps[i]);
    /* L2: from the highest level down to 1, turn each run at that level or above. */
    for (int lv = 2; lv >= 1; --lv)
        for (std::size_t i = 0; i < n; ++i)
            if (level[i] >= lv)
            {
                std::size_t j = i;
                while (j < n && level[j] >= lv)
                    ++j;
                std::reverse(cps.begin() + std::ptrdiff_t(i), cps.begin() + std::ptrdiff_t(j));
                std::reverse(level.begin() + std::ptrdiff_t(i), level.begin() + std::ptrdiff_t(j));
                i = j - 1;
            }
    return encode(cps);
}
} // namespace porpoise::ui
