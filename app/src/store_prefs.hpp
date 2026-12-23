/* RecompStore - what the player chose to keep (/data/recompstore/prefs.json): Settings >
 * Customize, favorites, the Library's views, the tabs, auto-update, What's new seen.
 * (2.2.2) Its own file, so the desktop tests can read and write it as the store does.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <string>
#include <vector>

namespace recomp
{
struct StorePrefs
{
    int start_tab = 0;    /* a Store::Tab kind: 0 Home, 1 Library, (4.0) 8 Catalog */
    int lib_view = 0;     /* (4.0) Library: 0 covers, 1 list, 2 wide, 3 Cover Flow ("libraryAs") */
    int lib_order = 0;    /* 0 name, 1 recently installed, 2 updates first */
    int backdrop = 0;     /* 0 the game's art, 1 aurora, (4.0) 2 grid, 3 drift */
    /* (4.0) */
    int accent = 0;       /* the colour of buttons and highlights: 0 the game's, 1 teal, 2 purple, 3 orange, 4 pink */
    bool oled = false;    /* the background black, for OLED screens */
    int ui_size = 1;      /* how large everything is: 0 small, 1 medium, 2 large */
    std::vector<std::string> home_rows; /* Home's rows, in order, "-" before a hidden one; empty: as they come */
    int case_color = 0;   /* Cover Flow's cases: 0 black, 1 blue */
    int clock = 0;        /* 0 as the PS5 shows it, 1 3:30 PM, 2 15:30 */
    bool reduced_motion = false;
    bool advanced = false;
    bool sounds = true;
    std::vector<std::string> pins; /* favorites, newest first */
    /* (2.2.2) */
    int con_sort = 1;               /* 0 name, 1 biggest, 2 newest, 3 where it is */
    std::string con_filter = "all"; /* "all", "store" (from RecompStore), "other", or a homebrew folder */
    bool auto_all = false;          /* Update everything automatically */
    std::vector<std::string> auto_ids; /* apps updated automatically on their own */
    std::vector<std::string> seen_news; /* What's new versions already shown */
    std::string last_root;          /* the last homebrew folder picked for an install */
    std::string last_version;       /* the store version that last saved these */
    /* (2.2.3) */
    int all_sort = 0;               /* the Catalog: 0 popular, 1 newest, 2 updated, 3 name ("catalogSort") */
    /* (2.5) The menu music: on by default, at 40%. */
    bool music = true;
    /* (2.6) The file browsers' Look in: folders pinned there, and the ones used last (newest first). */
    std::vector<std::string> pin_dirs, recent_dirs;
    int music_volume = 100;         /* 0..100, in steps of 10. (2.6) 100 plays as loud as 40 did before (kMusicMax) */
    int language = 0;               /* (2.6) 0 the PS5's, else recomp::Lang + 1 */
    bool tr_written = true;         /* (2.6) descriptions and patch notes translated (recompstore.com, DeepL) */
    bool boot_sound = true;         /* (2.7) the hum and chime as the store starts */
};

/* false when there's no file (or it isn't one the store wrote): out keeps its defaults. */
bool load_prefs_file(const std::string &path, StorePrefs &out);
/* Written whole to path.new, then put in place. */
bool save_prefs_file(const std::string &path, const StorePrefs &p);
/* What's new is shown on its own once: on the store version it's about, not seen yet, and not on a
 * store just installed for the first time (fresh: there were no prefs before it started). */
bool whats_new_due(const std::string &running, const std::string &notes_version, const std::vector<std::string> &seen, bool fresh);
/* The site's What's new text as paragraphs and bullets: each piece's kind (0 a paragraph's line,
 * 1 a bullet, 2 a gap between them) and its words. Lines next to each other make one paragraph;
 * "- " starts a bullet; a blank line ends either. Nothing else is markup. */
struct NewsPiece
{
    int kind = 0;
    std::string text;
};
std::vector<NewsPiece> news_pieces(const std::string &body);
} // namespace recomp
