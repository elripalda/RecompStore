/* RecompStore 2.7 - Discover's grid, shared by the files that draw it.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

namespace recomp::layout
{
/* (2.7) One grid for all of Discover: 1632 wide from x 144, seven tiles a row with 22 between
 * everything side by side (the bar's logo and the hints line up with its edges). */
inline constexpr float kL = 144, kW = 1632;
inline constexpr float kTile = 186, kTileGap = (kW - kTile * 8) / 7, kTileLine = 186 + 68; /* (3.0) eight a row, a little smaller */ /* a tile, the room between, a line of them with the words under */
inline constexpr int kRowShown = 8, kGridPer = 8, kWideShown = 3;
inline constexpr float kWideW = (kW - kTileGap * 2) / 3, kWideH = 270, kWideLine = 270 + 70;
inline constexpr float kHead = 46, kSectionGap = 28, kGridGap = 16, kBannerH = 330;
inline constexpr float kCatH = 66; /* (2.0) the category buttons */
/* (2.1) Discover's header: the spotlight's height; split and mosaic's main card, the room beside
 * it, the cards there and the gap between them (the admin's preview draws the same). */
/* (3.0) The slider (the carousel style): full width, this tall. */
inline constexpr float kHeroH = 392;
inline constexpr float kSpotH = 480, kMainW = 1086, kSideGap = 22, kSideW = kW - kMainW - kSideGap, kCardGap = 14;
inline constexpr float kDiscTop = 132, kViewTop = 0, kViewBottom = 1080; /* Discover's top on screen; what's shown of the lists */
/* (2.7) The frosted edges: the bottom one from here down (the next row peeks up under it), the top
 * one under the bar once Discover has scrolled; a focused row scrolls up to kRowTop. */
inline constexpr float kPeekTop = 968, kTopSoft = 128, kRowTop = 160;
/* The other tabs, drawn a little smaller about the middle so their edges meet the same grid. */
inline constexpr float kTabScale = kW / 1728.f;
} // namespace recomp::layout
