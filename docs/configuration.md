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

# nexHEN files

Everything nexHEN keeps is in `/data/nexHEN/`. The toolbox writes these files for you, so you never have to touch them. Edit them by hand over FTP only if you want to; a missing file is created again with its defaults.

- [Folder layout](#folder-layout)
- [Where nexHEN looks for files](#where-nexhen-looks-for-files)
- [config.ini](#configini)
- [payloads.ini](#payloadsini)
- [plugins.ini](#pluginsini)
- [folders.json](#foldersjson-ps5)

## Folder layout

```text
nexHEN/
├── config.ini      every toolbox setting
├── payloads.ini    payload order and autoload
├── plugins.ini     plugin rules per title
├── folders.json    home folders (PS5)
├── payloads/       your payloads
├── plugins/        your plugins
├── pkgs/           packages for the installer
└── cheats/         downloaded cheats
```

## Where nexHEN looks for files

Payloads, plugins and packages are found in several places, so you can keep them on a USB drive.

| Kind | Folders searched, in order | Files |
| --- | --- | --- |
| Payloads | `/data/nexHEN/payloads`, `/data/nexHEN/plugins`, `/data/payloads`, `payloads` on each drive | PS4: `.elf`, `.self`, `.bin` · PS5: `.elf`, `.self` |
| Plugins | `/data/nexHEN/plugins`, `/data/plugins`, `plugins` on each drive | `.prx`, `.sprx`, `.elf`, `.self` |
| Packages | `/data/nexHEN/pkgs`, `/data/pkgs`, the root of each drive and `pkgs` on each drive | `.pkg` |

"Each drive" means `/mnt/usb0` to `/mnt/usb7` and `/mnt/ext0` to `/mnt/ext7`. Each drive gets its own page in the Package Installer, listing packages from its root and its `pkgs` folder. `eboot.bin` is never listed as a payload, and neither is nexHEN's own `payload.bin`; any other `payload.bin` is.

A `payloads` or `plugins` folder one level down in `/data` or on a drive is searched too, so `/data/GoldHEN/plugins`, `/data/etaHEN/payloads` or `/mnt/usb0/mystuff/plugins` are all found. These are found when a payload or plugin page opens, after the folders in the table. Only the files directly in each folder are listed, not its subfolders.

SELF payloads are handed to the ELF Loader as they are, so it must be on to start them. **PS4:** an ELF that needs no system libraries, such as one built with [PS4-Kernel-SDK](https://github.com/Prefixmodz/PS4-Kernel-SDK), is run like a BIN payload, with its pointers fixed up for wherever it is loaded. A plugin is loaded by what is inside the file, whatever its extension: a PRX, SPRX or SELF module is loaded by the game, and an unsigned module is signed as a fake SELF for firmware 3.50 first. A plain ELF, such as one built with the payload SDK or [PS4-CleanELF](https://github.com/iprintln/PS4-CleanELF), is started inside the game and stays loaded until it closes.

On PS5, payloads installed with [Payload Manager](https://github.com/itsPLK/ps5-payload-manager) are found too, in `/data/pldmgr/payloads/repo` and `/data/pldmgr/payloads/local`. They are searched after every folder above. A payload is known by its file name, so a file in an earlier folder wins over a Payload Manager copy with the same name. Loading one at startup in nexHEN is separate from Payload Manager's own autoload; turn on only one of them for each payload, or it starts twice.

## config.ini

Lines starting with `;` or `#` are comments. Values are `true`, `false` or whole numbers. When a setting changes, the toolbox rewrites the file and keeps only the comment lines that come with it.

### [services]

Each service starts with nexHEN when it is `true`.

| Key | Service | Default |
| --- | --- | --- |
| `elfldr` | ELF Loader | `true` |
| `binsrv` | BIN Loader (PS4) | `true` |
| `ftpsrv` | FTP Server | `true` |
| `klogsrv` | Kernel Log Server | `true` |
| `websrv` | Web Server | `false` |
| `shsrv` | Shell Server | `false` |
| `gdbsrv` | Debug Server | `false` |
| `rpcsrv` | Discord RPC Server | `false` |

### [overlay]

| Key | Toolbox option | Default |
| --- | --- | --- |
| `enable` | Show Overlay | `false` |
| `fps` | FPS | `false` |
| `frame_time` | Frame Time | `true` |
| `fps_min` | Lowest FPS | `true` |
| `fps_average` | Average FPS | `true` |
| `uptime` | Console Uptime | `true` |
| `runtime` | Play Time | `false` |
| `cpu_freq` | CPU Frequency | `false` |
| `cpu_average` | CPU Usage | `false` |
| `threads` | Thread Count | `false` |
| `ram`, `vram` | RAM Usage, VRAM Usage | `false` |
| `ram_size`, `vram_size` | Used / total in RAM Usage, VRAM Usage | `true` |
| `ram_percent`, `vram_percent` | Percentage in RAM Usage, VRAM Usage | `true` |
| `ip` | IP Address | `false` |
| `fan` | Fan Speed | `false` |
| `background` | Background | `false` |

The three RAM keys together pick what the toolbox calls RAM Usage (VRAM works the same way):

| `ram` | `ram_size` | `ram_percent` | RAM Usage |
| --- | --- | --- | --- |
| `false` | any | any | Off |
| `true` | `true` | `false` | Used / Total |
| `true` | `true` | `true` | Used / Total (%) |
| `true` | `false` | `true` | Percentage |
| `true` | `false` | `false` | Used |

### [overlay.colors]

Whole numbers from 0 to 255; `background.a` is the background opacity from 0 to 100.

| Keys | Toolbox option | Default |
| --- | --- | --- |
| `label.r`, `label.g`, `label.b` | Label Red / Green / Blue | 255, 0, 255 (magenta) |
| `value.r`, `value.g`, `value.b` | Value Red / Green / Blue | 255, 255, 255 (white) |
| `background.r`, `background.g`, `background.b`, `background.a` | Background Red / Green / Blue, Background Opacity | 0, 0, 0, 55 |

### [overlay.temperatures]

| Key | Toolbox option | Default |
| --- | --- | --- |
| `cpu` | CPU in Temperatures | `false` |
| `soc` | SoC in Temperatures | `false` |
| `fahrenheit` | Use Fahrenheit | `false` |

### [overlay.position]

| `bottom` | `center` | `right` | Position |
| --- | --- | --- | --- |
| `false` | `false` | `false` | Top Left (default) |
| `false` | `true` | `false` | Top Center |
| `false` | `false` | `true` | Top Right |
| `true` | `false` | `false` | Bottom Left |
| `true` | `true` | `false` | Bottom Center |
| `true` | `false` | `true` | Bottom Right |

### [overlay.layout]

| Key | Meaning | Default |
| --- | --- | --- |
| `order` | Display Order, stored as a number; set it from the toolbox | `0` |
| `text_size` | `0` Small, `1` Medium, `2` Large | `1` |

### [general]

| Key | Meaning | Default |
| --- | --- | --- |
| `fan.target` | Fan Target in °C; `0` keeps the console's own | `0` |
| `fan.stock` | The console's own target, saved by nexHEN for Reset Fan Target | `0` |
| `mounts.external` | Mount USB and External Drives | `false` |
| `disc.close_player` | Close Disc Player on Load | `false` |
| `disc.eject` | Eject Disc on Load | `false` |
| `pkg.delete_after` | Not in the toolbox: delete packages after they install | `false` |
| `cheats.source` | Cheat Source: `0` etaHEN, `1` GoldHEN, `2` OnionHEN | PS4 `1`, PS5 `0` |
| `datetime.source` | Update Source: `0` Network, `1` Fake Date | `0` |
| `datetime.auto` | Update at Startup: `0` Off, `1` On | `0` |

### [general.debug]

| Key | Meaning | Default |
| --- | --- | --- |
| `menu` | Debug Menu: `0` Off, `1` Mini Menu, `2` Full Menu | `2` |
| `warned` | `1` once the Debug Settings warning has been shown | `0` |
| `inject_shellui` | Load into ShellUI: `false` leaves ShellUI stock from the next load, without the toolbox | `true` |
| `load_latest` | Not in the toolbox: boot a newer downloaded update (`latest.elf`) instead of the build you send; `false` boots the build you send | `true` |
| `log_regmgr` | Log Registry Reads, PS5 only: log registry reads to the kernel log; turned off each time nexHEN loads | `false` |
| `dump_rnps` | Dump System UI Bundles, PS5 only: dump the system UI bundles to `/data/nexHEN/dumps/` for download over FTP; turned off each time nexHEN loads | `false` |

### [general.home_screen]

| Key | Meaning | Default |
| --- | --- | --- |
| `show_title_ids` | Show Title IDs on Home Screen | PS4 `true`, PS5 `false` |
| `dev_panel` | Console Info Overlay | PS4 `true`, PS5 `false` |
| `hide_psn_tiles` | PS4 only: Hide PSN Tiles on Home Screen | `false` |
| `quick_menu_slot` | Not in the toolbox, PS5 only: slot of the toolbox entry in the quick menu | `0` |

### [general.shortcuts]

| Key | Toolbox option | Default |
| --- | --- | --- |
| `toolbox` | Open Toolbox | `0` |
| `cheats` | Open Cheats | `0` |

Both take `0` Off, `1` Hold Share / Create, `2` Tap Share / Create, and on PS4 also `3` Double-tap Share and `4` Double-press PS.

## payloads.ini

One payload file name per line, in the order they load at startup. Add `?autoload` to start that payload every time the console boots. Payloads that are not listed load last, in alphabetical order.

```ini
; Load at Startup order
ftpsrv-custom.elf?autoload
my-tool.elf?autoload
manual-only.elf
```

[Load at Startup](toolbox.md#pages) in the toolbox edits this file.

## plugins.ini

Plugins are listed under a section that names the titles they belong to. [Plugin Autoload](toolbox.md#pages) in the toolbox edits this file.

| Line | Meaning |
| --- | --- |
| `[DEFAULT]` | The plugins below apply to every title, including ones installed later |
| `[CUSA00001]` | The plugins below apply to that title only; repeat the header for more titles |
| `/path/plugin.prx` | Can be loaded by hand into those titles |
| `/path/plugin.prx?autoload` | Loads by itself when one of those titles starts |

```ini
[DEFAULT]
/data/nexHEN/plugins/everywhere.prx?autoload

[CUSA00001]
/data/nexHEN/plugins/game-fix.prx?autoload
/data/nexHEN/plugins/manual.prx
```

## folders.json (PS5)

Home folders, written by the toolbox when you add, edit, rename or delete a folder.

```json
{
  "folders": [
    {
      "name": "Racing",
      "titles": ["PPSA01234", "CUSA05678"],
      "icon": ""
    }
  ]
}
```

| Field | Meaning |
| --- | --- |
| `name` | The folder's name |
| `titles` | Title IDs inside the folder, in order |
| `icon` | Always saved empty; nexHEN picks the folder icon itself |

Up to 16 folders with up to 64 titles each. A folder with no name or no valid title is skipped.
