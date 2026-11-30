/* RecompStore - the store in the player's language. (2.6)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Every piece of text the store shows is written in English in the code and passed through
 * tr(), which finds it in the table for the chosen language (i18n/<code>.json, made into
 * store_i18n_table.inc by tools/make-store-i18n.py), or in /data/recompstore/lang/<code>.txt,
 * where anyone who speaks the language can correct a line ("English = translation") without
 * a new build. Text with a number or a name in it goes through trf() with {placeholders}.
 * App names, developers' descriptions and patch notes are never translated here.
 *
 * Derived from Porpoise's ui_i18n (GPL-3.0-or-later). */
#pragma once

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

/* Marks English text that tr() is given later (a table of labels): the text tool finds it. */
#define N_(text) text

namespace recomp
{
/* The Language setting's numbering, less one (its 0 follows the PS5). New languages go at the
 * end, so a saved setting keeps its language. */
enum class Lang
{
    English,
    EnglishUK,
    Spanish,      /* Spain */
    SpanishLatAm, /* Latin America, Mexico's */
    French,
    FrenchCanada,
    Portuguese, /* Portugal */
    PortugueseBrazil,
    Italian,
    German,
    Dutch,
    Polish,
    Turkish,
    Russian,
    Vietnamese,
    Arabic,
    Japanese,
    ChineseSimplified,
    ChineseTraditional,
    Korean,
    Ukrainian,  /* (2.7.3) */
    Indonesian, /* (2.7.3) */
    Thai,       /* (2.7.3) */
};
constexpr int kLangs = 23;

/* The PS5's language (sceSystemServiceParamGetInt 1), told once at start. */
void set_system_language(int ps5_language);
/* setting: 0 follows the PS5, else Lang + 1. dir holds the correction files (lang/<code>.txt). */
void apply_language(int setting, const std::string &dir = "");
Lang language();
/* The code a language's files go by: "en", "en-GB", "es", "es-419", "fr", "fr-CA", ... */
const char *language_code(Lang l);
/* Right to left (Arabic): the text runs that way; the screens keep their layout. */
bool language_rtl();
/* The Language setting's choices: 0 "Same as your PS5" (in the current language), else each
 * language by its own name. */
std::string language_choice(int setting);
/* The settings in the order the Language setting lists them. */
const std::vector<int> &language_order();
/* Every language's own name: the letters every fallback font must hold. */
std::string language_names();
/* The font (in assets/fonts) for letters beyond the Latin fonts': Japanese, Chinese, Korean,
 * Arabic or Thai, the current language's; else Japanese's. */
const char *fallback_font();
/* A set of the Latin fonts with the letters this language needs ("" Figtree, the store's own):
 * Russian's, Ukrainian's and Vietnamese's take Onest. */
const char *latin_fonts();

/* The text in the current language (the English itself when there is none). The pointer
 * stays good for the whole run. Give it text written in the code, not text made at run time. */
const char *tr(const char *english);
/* tr for text made at run time (a kind's name read from the catalog). */
std::string tr(const std::string &english);
/* Whether the current language has its own text for this English. */
bool tr_has(const std::string &english);
/* A word that means different things in different places: "context|English" first. */
const char *trc(const char *context, const char *english);
/* tr, then each {name} replaced: trf("{n} apps", {{"n", "9"}}). */
std::string trf(const char *english, std::initializer_list<std::pair<const char *, std::string>> values);
/* "1 app" / "{n} apps" by n, translated. A Polish or Russian translation of the second may hold
 * "one|few|many" forms (21 apps takes "one"); Arabic's "two|few|many|other". */
std::string plural(long long n, const char *one, const char *many);
/* A number with places decimals, with the language's decimal mark: 1.5 / 1,5. */
std::string decimal(double v, int places);
/* A whole number with the language's thousands mark: 2,140 / 2.140 / 2 140. */
std::string grouped(long long n);
} // namespace recomp
