#!/usr/bin/env python3
# RecompStore - the store's text in every language. (2.6)
#
# Finds every English text the store passes through tr(), trf(), trc(), plural() and N_() in
# src/, writes i18n/strings.json (each text once, with where it's used first), checks each
# i18n/<code>.json (English -> translation) against it, and writes src/store_i18n_table.inc.
# A text a language doesn't have shows in its base language (es-419 -> es, fr-CA -> fr,
# pt-BR -> pt), else in English.
#
# Checks: each translation has the same {placeholders} as the English; "|" only in Polish and
# Russian (one|few|many) and Arabic (two|few|many|other) counts, texts with {n}.
#
#   python3 tools/make-store-i18n.py           writes strings.json and the table
#   python3 tools/make-store-i18n.py --check   reports what's missing or wrong
#
# SPDX-License-Identifier: GPL-3.0-or-later
import glob
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# In the order of recomp::Lang after English.
LANGS = ["en-GB", "es", "es-419", "fr", "fr-CA", "pt", "pt-BR", "it", "de", "nl", "pl", "tr", "ru", "vi", "ar",
         "ja", "zh-Hans", "zh-Hant", "ko", "uk", "id", "th"]
FORMS = {"pl": 3, "ru": 3, "uk": 3, "ar": 4}
# Regional languages that only hold what differs from their base.
PARTIAL = {"en-GB", "fr-CA"}
SOURCES = ["src/store_*.cpp", "src/store_*.hpp", "src/store_engine_23.inc", "src/ui_app_common.hpp"]
SKIP = {"src/store_i18n.hpp"}


def c_unescape(body):
    """A C string literal's body as the bytes the compiler makes of it, read as UTF-8."""
    out = bytearray()
    i = 0
    while i < len(body):
        ch = body[i]
        if ch != "\\":
            out += ch.encode("utf-8")
            i += 1
            continue
        i += 1
        e = body[i]
        if e == "x":
            j = i + 1
            while j < len(body) and body[j] in "0123456789abcdefABCDEF":
                j += 1
            out.append(int(body[i + 1:j], 16) & 0xFF)
            i = j
            continue
        if e in "01234567":
            j = i
            while j < len(body) and j < i + 3 and body[j] in "01234567":
                j += 1
            out.append(int(body[i:j], 8) & 0xFF)
            i = j
            continue
        out += {"n": b"\n", "t": b"\t", "r": b"\r", "\\": b"\\", '"': b'"', "'": b"'", "0": b"\0"}.get(e, e.encode())
        i += 1
    return out.decode("utf-8")


def strip_comments(src):
    """Comments blanked out (kept as spaces and newlines, so lines still count), strings kept."""
    out = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < n and src[j] != c:
                j += 2 if src[j] == "\\" else 1
            out.append(src[i:j + 1])
            i = j + 1
        elif src.startswith("//", i):
            j = src.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif src.startswith("/*", i):
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join("\n" if ch == "\n" else " " for ch in src[i:j]))
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


LIT = re.compile(r'\s*"((?:[^"\\\n]|\\.)*)"')


def literals_at(src, i):
    """One or more adjacent string literals from i: (text, end) or (None, i)."""
    parts = []
    m = LIT.match(src, i)
    while m:
        parts.append(c_unescape(m.group(1)))
        i = m.end()
        m = LIT.match(src, i)
    return ("".join(parts), i) if parts else (None, i)


def skip_arg(src, i):
    """Past one argument (to the comma or closing parenthesis at its depth)."""
    depth = 0
    while i < len(src):
        c = src[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < len(src) and src[j] != c:
                j += 2 if src[j] == "\\" else 1
            i = j + 1
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                return i
            depth -= 1
        elif c == "," and depth == 0:
            return i
        i += 1
    return i


CALL = re.compile(r"\b(tr|trf|trc|plural|N_)\s*\(")


def scan():
    found = []  # (text, where)
    dynamic = []
    files = []
    for pat in SOURCES:
        files += sorted(glob.glob(os.path.join(ROOT, pat)))
    for path in files:
        rel = os.path.relpath(path, ROOT)
        if rel in SKIP:
            continue
        src = strip_comments(open(path, encoding="utf-8").read())
        for m in CALL.finditer(src):
            fn = m.group(1)
            i = m.end()
            line = src.count("\n", 0, m.start()) + 1
            where = f"{rel}:{line}"
            if fn == "plural":
                i = skip_arg(src, i)
                if i >= len(src) or src[i] != ",":
                    continue
                one, i = literals_at(src, i + 1)
                if one is None or not src[i:].lstrip().startswith(","):
                    dynamic.append(where)
                    continue
                i = src.index(",", i) + 1
                many, i = literals_at(src, i)
                if many is None:
                    dynamic.append(where)
                    continue
                found.append((one, where))
                found.append((many, where))
            elif fn == "trc":
                ctx, i = literals_at(src, i)
                if ctx is None or not src[i:].lstrip().startswith(","):
                    dynamic.append(where)
                    continue
                i = src.index(",", i) + 1
                text, i = literals_at(src, i)
                if text is None:
                    dynamic.append(where)
                    continue
                found.append((ctx + "|" + text, where))
                found.append((text, where))
            else:
                text, i = literals_at(src, i)
                if text is None:
                    if fn != "tr":
                        dynamic.append(where)
                    continue
                found.append((text, where))
    seen = {}
    for text, where in found:
        if text and text not in seen:
            seen[text] = where
    return [{"en": t, "where": w} for t, w in seen.items()], dynamic


def main():
    check_only = "--check" in sys.argv
    strings, dynamic = scan()
    for d in dynamic:
        print(f"note: not a literal (left out): {d}")
    english = [s["en"] for s in strings]
    if not check_only:
        os.makedirs(os.path.join(ROOT, "i18n"), exist_ok=True)
        with open(os.path.join(ROOT, "i18n", "strings.json"), "w", encoding="utf-8") as f:
            json.dump(strings, f, ensure_ascii=False, indent=1)
            f.write("\n")
    tables = {}
    problems = 0
    for lang in LANGS:
        path = os.path.join(ROOT, "i18n", lang + ".json")
        tables[lang] = json.load(open(path, encoding="utf-8")) if os.path.exists(path) else {}
        have = sum(1 for e in english if tables[lang].get(e))
        unknown = [k for k in tables[lang] if k not in english]
        if unknown:
            print(f"{lang}: {len(unknown)} not in the store any more (left out)")
        for e in english:
            t = tables[lang].get(e)
            if not t:
                continue
            want = sorted(re.findall(r"\{[a-z_0-9]+\}", e.split("|", 1)[1] if "|" in e and not e.startswith("{") else e))
            forms = t.split("|")
            if len(forms) > 1 and not (lang in FORMS and len(forms) == FORMS[lang] and "{n}" in e):
                print(f"{lang}: '|' only for counts in pl/ru (3 forms) and ar (4): {e!r} -> {t!r}")
                problems += 1
                continue
            for form in forms:
                got = sorted(re.findall(r"\{[a-z_0-9]+\}", form))
                # A count's form may leave {n} out ("one" in Russian is "1 app" written as a word).
                if got != want and not (len(forms) > 1 and sorted(set(want) - {"{n}"}) == sorted(set(got) - {"{n}"})):
                    print(f"{lang}: placeholders differ: {e!r} -> {form!r}")
                    problems += 1
        missing = len(english) - have
        print(f"{lang}: {have} of {len(english)}" + ("" if lang in PARTIAL else f" ({missing} missing)"))
    if check_only:
        return 1 if problems else 0
    if problems:
        print("table not written: fix the problems above first")
        return 1

    def c_string(s):
        out = []
        for ch in s:
            if ch == "\\":
                out.append("\\\\")
            elif ch == '"':
                out.append('\\"')
            elif ch == "\n":
                out.append("\\n")
            elif ord(ch) < 0x20:
                out.append("\\x%02X" % ord(ch))
            else:
                out.append(ch)
        return '"' + "".join(out) + '"'

    lines = ["/* Generated by tools/make-store-i18n.py from i18n/ - edit those, not this. */", "/* clang-format off */"]
    for s in strings:
        cols = [c_string(tables[l][s["en"]]) if tables[l].get(s["en"]) else "nullptr" for l in LANGS]
        lines.append("{" + c_string(s["en"]) + ", {" + ", ".join(cols) + "}},")
    lines.append("/* clang-format on */")
    out = os.path.join(ROOT, "src", "store_i18n_table.inc")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"wrote {os.path.relpath(out, ROOT)}: {len(strings)} texts, {len(LANGS)} languages")
    return 0


if __name__ == "__main__":
    sys.exit(main())
