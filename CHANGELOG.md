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

# Changelog

Every release of nexHEN, newest first. Changes apply to both consoles unless marked **PS4** or **PS5**.

<details>
<summary><strong>v1.10</strong></summary>

### Package installer

- **PS4:** Packages selected under `/data`, including web uploads, are now registered with the installer using its `/user/data` path. Local updates use the installed game's primary slot.
- **PS4:** When a local install hits duplicate-task error `0x80990015` or `0x80990086`, nexHEN checks whether the matching task failed before removing it and retrying once. Active downloads are preserved.
- **PS4:** If a task disappears from system Downloads, the queue keeps its error message. Failed tasks now log the transfer and copy progress for troubleshooting.
- **PS5:** A failed status poll near the end of an install no longer marks it complete. A stalled install reports the last known progress without assuming the base game is missing.
- **PS5:** An update no longer shows as installed the moment it starts. The game it updates is already playable, so nexHEN now waits for the update itself to finish.
- Stop now cancels an install that is paused, instead of only removing it from the queue while the console kept installing.
- Resuming a paused install no longer risks the queue starting a second copy of it.
- Retry only appears on installs that failed. In the toolbox queue, pressing a finished install no longer installs it again.
- Links sent to the package installer are followed through any redirects first, and the installer gets the final address. If that address doesn't end in `.pkg`, `?.pkg` is added to it (`&.pkg` when it already has a query), so the system accepts it as a package.

### Folders and home screen (PS5)

- Folder actions recognize more title URLs and can be selected even when Check for Update is disabled. Opening a second title's menu quickly no longer suppresses its entries.
- After a folder refresh, focus follows the selected tile if it moved. Incomplete rows are left intact while the home screen loads, and Game Library and Media Library tiles stay outside custom folders.
- The folder UI checks that the required Recoil functions are available before using them. On firmware where the home screen has no Recoil, such as 5.10, 9.00 and 9.20, it threw `TypeError: undefined is not a function` on the first render, the system UI crashed while nexHEN loaded, and the toolbox never appeared.
- Folders now work on firmware 6.xx and 7.xx, where Add to Folder never appeared in a game's Options menu.
- The nexHEN entry in the Control Center now appears on firmware 6.xx and 7.xx, where it was left out.
- Folders now load on firmware 8.xx, where the home screen is built differently and nexHEN never reached it, so Add to New Folder was missing.
- Web app tiles, such as a payload manager or an exploit host, now open from inside a folder. Before, folders gave every title the game launch link, so these tiles failed with CE-105573-3 there while working from the home screen.
- The home row no longer grows past the number of tiles the system can show. Extra folders used to push the Game Library tile off the row and leave its name drawn over the folders; now the oldest games that aren't in a folder make room instead, and stay in the Game Library.
- Games put in a folder no longer leave the home row short. On firmware 6.xx and later, games that had moved to the Game Library because the row was full come back to fill the free spots.

### Loading (PS5)

- Loading into the system UI no longer logs "Could not inject into SceShellUI" when it actually worked.
- When nexHEN can't confirm it loaded into the system UI, it checks whether it actually started before doing anything else. If it did, it is kept rather than loaded a second time. If it didn't, nexHEN tries again up to three times, 5 seconds apart.
- nexHEN now loads into the system UI on firmware 3.xx, where it used to give up and leave no toolbox. That firmware has an older version of the function nexHEN uses to open the toolbox and folder pages, and nexHEN now uses it there.
- Notifications stay queued for up to 5 minutes instead of 30 seconds, so a busy notification queue on 13.60 no longer drops them or shows them late.

### Payloads and services (PS4)

- BIN payloads go straight to the BIN loader instead of being copied to `/system_tmp` first, so large BINs no longer fail for lack of space.
- Starting a payload while the ELF Loader is off now tells you to turn it on in the toolbox, instead of saying the loader did not start the payload.
- Turning the ELF Loader back on, or starting a service that needs it, no longer leaves nexHEN's daemon dead. Payloads and services work again afterwards without re-running the exploit.

### Home screen (PS4)

- Title ID labels under home tiles use a smaller font on 6.xx and earlier, where they were drawn larger than on newer firmware and ran into each other.
- Title ID labels that are wider than their tile now show just the title ID, so they no longer run into the next tile. The version still shows when the tile is selected and has room for it.
- In the Console Info Overlay, the nexHEN version is always the last line. On 6.xx it used to appear above Model Name.
- Hide PSN Tiles on Home Screen now removes What's New, PlayStation Store and Live from PlayStation from the home row on 9.00 and other firmware whose home row query takes no arguments. Before, the setting left those tiles in place there.
- Hide PSN Tiles on Home Screen also hides the PlayStation Video and PS Plus apps on firmware that has them on the home row.

### Overlay

- The game overlay now stays inside the display area set in the system's screen settings. Before, it always drew at the edge of a full 1920×1080 screen, so on a TV with a smaller display area it could be cut off.
- **PS4:** The FPS counter no longer pauses the game once a second to read its frame count, which caused regular frame drops while it was on.

### Payloads

- **PS5:** Payloads found in Payload Manager's folders (`/data/pldmgr/payloads`) now have their own Payload Manager page under Payloads, instead of filling the Installed Payloads list. The page only appears when there are any.
- A payload that finishes right after you start it, like a one-shot BIN, now shows a notice that it ran and finished. Before, its switch just turned itself off again, which looked like the payload had failed.
- Any `payloads` or `plugins` folder one level down in `/data` or on a drive is now searched, such as `/data/GoldHEN/plugins` or `/data/etaHEN/payloads`, so payloads and plugins from another HEN show up where they are.
- **PS4:** A payload named `payload.bin` is now listed and can be started, as long as it isn't nexHEN itself. Payloads built with [PS4-Kernel-SDK](https://github.com/Prefixmodz/PS4-Kernel-SDK) keep that name.
- **PS4:** Legacy ELF payloads that need relocating, such as position-independent builds, now start correctly instead of crashing. BIN and legacy ELF payloads no longer have a 32 MiB size limit.
- SELF payloads can now be started on both consoles. They are handed to the ELF Loader as they are, which must be on. **PS4:** `.self` payloads are now listed alongside `.elf` and `.bin`.

### Plugins

- Switching a plugin off while its game is running still unloads it, but if the game crashes during or right after the unload, nexHEN now makes sure the game isn't left paused. A paused game kept the crash message from showing and froze the console. A game can still crash if its plugin doesn't handle being unloaded.
- Plugins are now recognized by what is inside the file, not only by its extension. A plain ELF plugin is started inside the game, whether it was built with the payload SDK or without a runtime like [PS4-CleanELF](https://github.com/iprintln/PS4-CleanELF). A SELF plugin is always loaded as a module.
- Unsigned `.prx` and `.sprx` modules are signed as fake SELFs for firmware 3.50 on the console before they load, so a plain module build no longer fails with `0x80020008`.

### FTP

- Plugins and other signed files now upload and download unchanged. The FTP server used to report them at their decrypted size, so FTP apps flagged a size mismatch after uploading a plugin, and a downloaded plugin came back as a plain ELF the console wouldn't load. Send `SELF` to the server to switch the old decrypted downloads back on.

### Plugin Autoload (PS5)

- Game names in the plugin Autoload list use the game's default language, instead of whichever language its metadata lists first (some showed in Arabic).

### Toolbox

- Configuration > Debug has a Load into ShellUI switch for the `inject_shellui` setting. Turn it off to leave ShellUI stock from the next load; the toolbox is gone until it is turned back on in `config.ini`.
- **PS5:** The titles on the Support page are centered over their QR codes at any text size. They used to sit slightly to the left.
- **PS5:** Configuration > Debug has Dump System UI Bundles and Log Registry Reads switches for the `dump_rnps` and `log_regmgr` settings. Both take effect right away and turn themselves off the next time nexHEN loads.

### Updates

- New `load_latest` setting under `[general.debug]` in `config.ini`. Set it to `false` to boot the build you send instead of a newer downloaded update (`latest.elf`). On by default.

</details>

<br>

<details>
<summary><strong>v1.05</strong></summary>

Itemzflow now works on PS5, folders on PS5 are far more reliable, and packages no longer need a `pkgs` folder on your drive.

### Apps

- **PS5:** Itemzflow now works with nexHEN, including its game dumper.

### Folders (PS5)

- Opening a running game again from a folder no longer closes it.
- A running game's Play button inside a folder now reads "Close Game" (or "Close Media") on newer firmware.
- Pressing the PS button to go home now selects the folder that holds the running game.
- In the Game Library, a folder's button now reads "Open" and opens the folder, instead of failing with "Can't start the game or app."
- Folders whose games aren't on the home row can be renamed, edited and deleted again.
- If the keyboard doesn't open when you name a new folder, nexHEN asks again.
- A new folder now appears on the home screen only after you name it, with its name already set, instead of showing as "Folder 1" first.
- Folder icons now show for games on an external drive.
- The hidden Installed tab inside a folder can no longer be selected by accident.

### Home screen

- **PS5:** The home screen no longer stays blank after nexHEN loads on newer firmware.
- **PS5:** Creating or deleting a folder no longer leaves the home screen grey until you press Circle.
- **PS5:** Circle on the home screen selects the leftmost tile again, not the second one.
- **PS4:** With Title IDs on, each tile's title ID and version sit below the tile on a dark backing, as on PS5, and stay below the selected tile's Start bar while scrolling.
- **PS4:** New toolbox setting, Hide PSN Tiles on Home Screen, removes What's New, PlayStation Store and Live from PlayStation from the home row, Friends, Events, Messages and Party from the top bar, the "Sign in to PlayStation Network" message, Friends, Online Status, Broadcast, Party and Share Play from the quick menu, the account section and Purchased from the Library, and System Software Update, Notifications When Friends Go Online, Saved Data in Online Storage, Auto-Upload and Transfer Data from Another PS4 from Settings. Off by default.
- **PS4:** Delete Update is now the last entry in a game's Options menu.

### Packages

- Packages in the root of a USB or external drive now show up, not just those in its `pkgs` folder. Each drive's page in the Package Installer lists both.
- **PS4:** A failed install now clears its entry from the system Downloads list, so retrying the same package no longer fails with error 0x80990086.
- **PS4:** If a package is still stuck in the system Downloads list from an earlier attempt, the installer removes that entry and tries again instead of failing with 0x80990086.

### Payloads

- **PS5:** Payloads installed with Payload Manager now show up under Installed Payloads, and can be started, stopped and loaded at startup like any other payload.

### Plugins

- Fixed plugins copied with another FTP client or file manager being refused with 0x8002000d. The system only loads a module that has execute permission, so nexHEN now adds it before loading.

### Cheats

- Cheat Source is now on both consoles, with OnionHEN's cheats (the HEN Cheats Collection) as a third choice beside etaHEN and GoldHEN.
- **PS4:** Cheat downloads skip PS5 titles. The PS5 downloads cheats for both consoles.
- **PS4:** Cheats already in GoldHEN's `/data/GoldHEN/cheats` folder are used too, so they don't need downloading again.
- **PS4:** Fixed cheat and update downloads failing from every source when the system's network libraries were not set up for nexHEN.

### Overlay

- **PS4:** The FPS counter now works on every supported firmware, not just 11.00.
- When the FPS counter shows no reading, the logs now say why: the game and overlay settings seen, the step that failed, and the first reading.

### Updates

- Update nexHEN now downloads from the official nexHEN releases instead of the testing repository.
- nexHEN checks for a new release once per boot and shows a notification when one is out, so you can update from the toolbox.

</details>

## v1.00

- First public release.
