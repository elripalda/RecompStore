/* Porpoise UI - Arabic on screen: letters joined, the line put right to left. (RecompStore 2.6)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The renderer draws a line's characters left to right, one glyph each. Arabic needs two things
 * done to its text first: each letter swapped for the form it takes beside its neighbours (the
 * fonts' Arabic Presentation Forms), and the line's order turned so it reads from the right -
 * with Latin words and numbers inside it still reading left to right. */
#pragma once

#include <string>

namespace porpoise::ui
{
/* Whether the text holds any Arabic (U+0600..06FF, or the presentation forms). */
bool has_rtl(const std::string &utf8);
/* One line as it's drawn left to right: Arabic joined and the line turned. rtl_ui: the line
 * reads right to left (the Arabic store); else it reads the way its first letter does. A line
 * with no Arabic comes back as it is. Marks over letters (harakat) are left out. */
std::string visual_line(const std::string &utf8, bool rtl_ui = true);
/* Only the joining, in reading order (for measuring and for the fonts' letters). */
std::string arabic_joined(const std::string &utf8);
} // namespace porpoise::ui
