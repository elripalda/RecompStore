<p align="center"><img src="docs/images/banner.jpg" alt="RecompStore v4.0: PS5 homebrew, all in one place. Games, emulators, apps and tools." width="100%"></p>

<p align="center">
  <a href="https://github.com/elripalda/RecompStore/releases/latest"><b>Download</b></a> ·
  <a href="https://recompstore.com">recompstore.com</a> ·
  <a href="https://recompstore.com/submit">Submit your recomp</a> ·
  <a href="https://recompstore.com/report">Report a bug</a>
</p>

<p align="center">
  <a href="https://github.com/elripalda/RecompStore/stargazers"><img src="https://img.shields.io/github/stars/elripalda/RecompStore?style=flat&color=34f2e8&label=Stars" alt="Stars"></a>
  <a href="https://github.com/elripalda/RecompStore/releases"><img src="https://img.shields.io/github/downloads/elripalda/RecompStore/total?style=flat&color=34f2e8&label=Downloads" alt="Downloads"></a>
  <a href="https://github.com/elripalda/RecompStore/releases/latest"><img src="https://img.shields.io/github/v/release/elripalda/RecompStore?style=flat&color=34f2e8&label=Latest" alt="Latest version"></a>
</p>

---

RecompStore is a homebrew app store for jailbroken PS5. It installs and updates native PS5 ports of
recompiled games, emulators, apps and tools, and sets each game up from your own copy.

It's the PS5 side of [RecompLauncher](https://github.com/elripalda/RecompLauncher), and since 4.0 the
two share one look. The store follows RecompLauncher's Big Picture mode, with the same top bar, tall
cover art and Cover Flow, and each game's own colors and art behind it.

## What's in it

- **Home:** popular games and emulators, this week's top 10, the latest games, what was updated
  recently and what's coming soon. Customize Home picks the rows and their order.
- **Catalog:** every game, emulator, app and tool, with filters, sorting, and search on R3.
- **Library:** what's on your PS5, as covers, wide art, a list or Cover Flow.
- **Easy Setup:** pick your disc image, ROM, Xbox Live Arcade file, Title Update or DLC, and the store
  puts everything where the game expects it.
- **Install and update** from each project's own GitHub release (.zip or .7z). Your game files,
  saves, DLC and mods stay when a port updates.
- **Downloads that carry on.** If the connection drops, they pick up where they left off, and every
  download is checked before it's installed.
- **Never writes over another app.** If something else already uses an app's title ID, the store asks
  first, and can install it under a new ID so both work.
- **Storage, Files and Saves:** see what takes up space, move apps between drives, manage files, and
  back up your saves.
- **Your phone:** link it on recompstore.com to send installs and see what's on your PS5, or send
  files over your own Wi-Fi.
- **Your own sources:** add a GitHub repo or a list of them. Their apps are marked as not checked by
  the store.
- **Patch notes** for every release, and **beta games** you unlock with a code.
- **Your style:** three interface sizes, an OLED theme, accent colors and four backdrops.
- **23 languages,** counting regional versions.

## A look around

<table>
  <tr>
    <td width="50%"><img src="docs/4.0/home.jpg" alt="Home"><p align="center"><b>Home</b></p></td>
    <td width="50%"><img src="docs/4.0/catalog.jpg" alt="Catalog"><p align="center"><b>Catalog</b></p></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/4.0/game-page.jpg" alt="Game Page"><p align="center"><b>Game Page</b></p></td>
    <td width="50%"><img src="docs/4.0/easy-setup.jpg" alt="Easy Setup"><p align="center"><b>Easy Setup</b></p></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/4.0/trending.jpg" alt="Trending This Week"><p align="center"><b>Trending This Week</b></p></td>
    <td width="50%"><img src="docs/4.0/library.jpg" alt="Library"><p align="center"><b>Library</b></p></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/4.0/downloads.jpg" alt="Downloads"><p align="center"><b>Downloads</b></p></td>
    <td width="50%"><img src="docs/4.0/customization.jpg" alt="Customization"><p align="center"><b>Customization</b></p></td>
  </tr>
</table>

<p align="center"><img src="docs/4.0/cover-flow.jpg" alt="Cover Flow" width="100%"></p>
<p align="center"><b>Cover Flow</b></p>

## Get it

You need:

- A jailbroken PS5 with **kstuff**. Firmware 14.00 to 14.42 needs RecompStore 4.0.1 or newer
- A payload loader on port 9021, such as **etaHEN** or **elfldr**
- **ShadowMountPlus 1.7 Beta 5** or newer, which puts homebrew on the home screen

Then:

1. Download `RecompStore-Installer.elf` from the [latest release](https://github.com/elripalda/RecompStore/releases/latest).
2. Send it to your PS5's payload loader on port 9021, using any payload sender or, from a computer on
   the same network:
   ```
   nc -N <your PS5's IP> 9021 < RecompStore-Installer.elf
   ```
3. A notification tells you when it's done. If ShadowMountPlus is running, RecompStore shows up on
   your home screen a few seconds later. If it isn't running, start it.

You only do this once: after that the store updates itself from **Downloads**.

The installer downloads the newest release's `PPSA92000.zip` from this repository and checks it
against GitHub's SHA-256 (offline, it uses the copy built into it). It unpacks it into
`/data/homebrew/PPSA92000`, or into the folder where the store already is, and checks every file as it
is written. To install by hand instead, unzip `PPSA92000.zip` into `/data/homebrew/` over FTP and let
ShadowMountPlus pick it up.

## No game files

No game files are hosted here or in any repository the store links to. Every game needs your own
legally obtained copy, which the store sets up for you.

## Found a bug? Have an idea?

Send your logs from the app's page in the store: they come with a message and go straight to us. You
can also use [recompstore.com/report](https://recompstore.com/report) or
[open an issue](https://github.com/elripalda/RecompStore/issues) here. Every log helps.

## Making a PS5 port?

Submit it at [recompstore.com/submit](https://recompstore.com/submit). Players get it from your own
GitHub releases, with your patch notes on its page.

## Repository layout

| Folder | What it is |
|---|---|
| `app/` | The PS5 app (title ID PPSA92000): `src/` has the store (`store_*`) on the Porpoise foundation (`porpoise_*`, `ui_*`) |
| `app/payload/` | The payloads the store hands to the loader: `copier` (game setup and installs at full drive speed), `launcher` (opens a game), `installer` (`RecompStore-Installer.elf`) |

## Building

The app builds on Linux or WSL with Mihawk's PS5 payload SDK fork and PS5_Vulkan (RADV):

```
cd app
PS5_VULKAN_DIR=../PS5_Vulkan bash tools/build-store.sh
```

That builds the three payloads into `app/assets/payloads/`, then the title into `app/dist/PPSA92000/`, zipped as `app/release/PPSA92000.zip` with the installer beside it.

Texts and their translations are in `app/i18n/`. After changing one, run `python3 tools/make-store-i18n.py`. Icons are in `app/tools/store-icons/` (`python3 tools/make-store-icons.py`).

### When a new PS5 firmware comes out

A payload has to know the console's firmware, or it stops before it starts and nothing shows on screen. The list is in the start-up code pinned as `crt_revision` in `app/tools/setup-native-dependencies.sh`, from [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk). When that project adds a firmware, move the pin to it and make a new release. The newest one there now is 14.42.

## Releasing a new version

1. Raise `kVersion`, the `kVersionMajor/Minor/Patch` numbers and `kBuild` in `app/src/ui_app_common.hpp`, then build.
2. The build leaves `PPSA92000.zip` and `RecompStore-Installer.elf` in `app/release/`. Once they are on the published release, the **Sign release** Action adds `PPSA92000.zip.sig`, which PS5s need before they offer the update.
3. Commit the source for that version to `main` first, so the tag points at the code that was built.
4. Make a GitHub release tagged `vX.Y.Z` (not marked as a pre-release) and attach `PPSA92000.zip` and `RecompStore-Installer.elf`.

Every copy of the store checks this repository's releases when it starts, and every six hours after that. It offers the update at the top of **Downloads**. It skips a release that has no `PPSA92000.zip.sig`.

## License and credits

RecompStore is free software under the [GNU General Public License v3.0 or later](LICENSE).

- Made by [elripalda](https://www.elripalda.com). Support it on [Ko-fi](https://ko-fi.com/ripalda).
- Built on [Porpoise](https://github.com/elripalda/Porpoise-Dolphin-Emulator-for-PS5), which builds on Mihawk's PS5 RetroArch port, PS5_Vulkan, and ps5-native-app-boilerplate by BlackBearReloaded.
- The PS5 payload SDK and the launch call follow John Törnblom's work (ps5-payload-dev).
- Home screen integration works with [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) by drakmor.
- Uses stb by Sean Barrett. Fonts are under the SIL Open Font License; their license files are in `app/assets/fonts`. Icons are from [Lucide](https://lucide.dev) (ISC).
- Each game's own credits are on its page in the store and in its repository.

RecompStore and the games listed in it aren't affiliated with or endorsed by Sony Interactive Entertainment, Microsoft, or any game's publisher or developer. All trademarks belong to their owners.
