<!--
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.
-->

# nexHEN toolbox

The ★ nexHEN Toolbox lives in the system Settings and the quick menu. On PS4 the quick menu also has shortcuts straight to Toolbox, Payloads, Plugins, Cheats, Package Installer and Configuration. Defaults and the `config.ini` keys behind each option are in [configuration.md](configuration.md#configini).

- [Pages](#pages)
- [Configuration](#configuration)
  - [Services](#services)
  - [Game Overlay](#game-overlay)
  - [System](#system)
  - [Date and Time](#date-and-time)
  - [Controller Shortcuts](#controller-shortcuts)
  - [Debug](#debug)

## Pages

- **Package Installer**: every package found, grouped by where it is ([where nexHEN looks](configuration.md#where-nexhen-looks-for-files))
  - **Install All**: installs every package in that group
  - Each package: press to install or queue it; its row shows Queued, Installing with progress, Paused, Installed or Install failed; press a finished one to install it again
  - The address to upload a package or add a link from a browser
  - **Installation Queue**: waiting, installing and finished packages
    - **Clear Queue**: removes every entry and cancels the one installing
    - Each entry: press a failed one to retry it; remove it with Square
- **Payloads**
  - **Installed Payloads**: every payload found outside Payload Manager's folders; press one to start or stop it
  - **Payload Manager** (PS5): payloads installed with Payload Manager, from `/data/pldmgr/payloads`; shown only when there are any
  - **Load at Startup**: press a payload to load it whenever nexHEN loads; reorder with L1 and R1
- **Plugins**: every plugin found; press one to load or unload it in the running game. ELF plugins stay loaded until the game closes
  - **Plugin Autoload**: pick **Every title** or an installed game, then press a plugin to load it by itself when that title starts
- **Cheats**: the cheats for the running game; press one to turn it on or off, switch cheat files with L1 and R1
  - **Cheat Source**: etaHEN, GoldHEN or OnionHEN (the HEN Cheats Collection). The PS4 skips PS5 titles; the PS5 gets cheats for both consoles
  - **Download Cheats**: the latest cheats for the running game. On PS4, cheats already in `/data/GoldHEN/cheats` are read too
  - **Download All Cheats**: every cheat there is, no game needed
- **Configuration**: [Services](#services), [Game Overlay](#game-overlay), [System](#system), [Date and Time](#date-and-time), [Controller Shortcuts](#controller-shortcuts), [Debug](#debug)
- **Debug Settings**: the console's own debug settings, behind a one-time warning
- **Update nexHEN**: downloads `nexHEN-PS4.elf` or `nexHEN-PS5.elf` from the latest GitHub release and loads it only when its version and build are newer than the running one (needs the ELF Loader on)
  - Once per boot nexHEN checks the latest release in the background and shows a notification when it is newer than the running one
  - The download is kept as `/data/nexHEN/latest.elf`. Each time nexHEN loads, it starts that file instead if it is newer, and deletes it if it is older, so a build you send yourself is never replaced by a stale one
  - To boot the build you send even when `latest.elf` is newer, set [`load_latest`](configuration.md#generaldebug) to `false`
- **About**: version and build
  - **Credits**, **Testers**, **References**
  - **Support**: QR codes to donate, report issues and join the Discord

## Configuration

### Services

A switch for each service in the [README](../README.md#services); each one starts with nexHEN while it is on.

### Game Overlay

| Option | What it does |
| --- | --- |
| Show Overlay | Turns the whole overlay on or off |
| Position | Top Left, Top Center, Top Right, Bottom Left, Bottom Center or Bottom Right |
| Text Size | Small, Medium or Large |
| Display Order | Which stats come first; reorder with L1 and R1 |
| Colors | Label Red / Green / Blue, Value Red / Green / Blue, Background Red / Green / Blue and Background Opacity |
| FPS | Frame rate of the running game |
| Frame Time | How long each frame takes, in milliseconds |
| Lowest FPS, Average FPS | Lowest and average frame rate since the game opened |
| Play Time | How long the running game has been open |
| Console Uptime | How long the console has been on |
| CPU Frequency | Current CPU clock speed |
| CPU Usage | How busy the CPU is, averaged across all cores |
| Thread Count | Threads running on the console |
| RAM Usage, VRAM Usage | Off, Used / Total, Used / Total (%), Percentage or Used |
| Temperatures | None, CPU, SoC or Both |
| Use Fahrenheit | Temperatures in °F |
| IP Address | Network address of the console |
| Fan Speed | Cooling fan duty cycle |
| Background | Translucent panel behind the overlay |

### System

| Option | What it does |
| --- | --- |
| Fan Target | Temperature the fan works to hold, 50 to 95 °C |
| Reset Fan Target | Restores the stock temperature target |
| Console Info Overlay | Console information on the home screen |
| Mount USB and External Drives | Makes connected drives available to apps |
| Show Title IDs on Home Screen | Title ID on each game tile |
| Hide PSN Tiles on Home Screen | PS4 only: removes What's New, PlayStation Store and Live from PlayStation from the home row, Friends, Events, Messages and Party from the top bar, the "Sign in to PlayStation Network" message, Friends, Online Status, Broadcast, Party and Share Play from the quick menu, the account section and Purchased from the Library, and System Software Update, Notifications When Friends Go Online, Saved Data in Online Storage, Auto-Upload and Transfer Data from Another PS4 from Settings |
| Close Disc Player on Load | Closes the disc player once nexHEN has loaded from it |
| Eject Disc on Load | Ejects the disc nexHEN was loaded from |
| Remote Play | Pair a phone, PC or handheld with the console |
| Debug Menu | Off, Mini Menu or Full Menu of the console's own debug menu |

### Date and Time

| Option | What it does |
| --- | --- |
| Update Date and Time | Sets the clock now from the chosen source |
| Update Source | Network (time1.google.com) or Fake Date (2025/01/01) |
| Update at Startup | Sets the clock every time nexHEN loads |

### Controller Shortcuts

| Option | What it does |
| --- | --- |
| Open Toolbox | Opens the toolbox, even in a game |
| Open Cheats | Opens cheats for the running game |

Both take Off, Hold Share / Create or Tap Share / Create; PS4 also has Double-tap Share and Double-press PS.

### Debug

| Option | What it does |
| --- | --- |
| Close Running App | Closes the app in the foreground |
| Reload ShellUI | Reloads ShellUI with nexHEN in it |
| Restart Daemon | Restarts nexHEN while keeping service payloads running |
| Load into ShellUI | Off leaves ShellUI stock from the next load, without the toolbox; turn it back on in `config.ini` |
| Dump System UI Bundles | **PS5:** saves each system UI bundle to `/data/nexHEN/dumps/` as it loads; off again the next time nexHEN loads |
| Log Registry Reads | **PS5:** logs every registry key ShellUI reads; off again the next time nexHEN loads |
