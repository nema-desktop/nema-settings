# nema-settings contract

nema-settings is a standalone project. It shares **no code** with Nema Desktop, the panel or any other
component: it only reads and writes the files and runs the optional tools listed here. Every entry is
best-effort: a missing tool or file is skipped silently, never an error. Nothing here touches Cinnamon,
GNOME, GSettings or dconf. `make check` fails if such a reference appears in the sources.

## Its own store
| File | Content |
|---|---|
| `$NEMA_CONFIG` or `~/.config/nema/settings.ini` | the source of truth for every setting (`[group] key=value`) |

## Files it writes (writer name in `src/core/nema-writers.c`)
| Writer | File | Read by |
|---|---|---|
| gtk | `~/.config/gtk-3.0/settings.ini`, `~/.config/gtk-4.0/settings.ini` | every GTK application at start |
| xsettings | `~/.config/nema/xsettings.conf` | `nema-xsettingsd` (ships here) → running GTK/Qt apps, live |
| xrdb | `~/.config/nema/Xresources` (merged with `xrdb -merge`) | X11 apps (Xft, Xcursor) |
| gtkcss | managed block in `~/.config/gtk-3.0/gtk.css`, `gtk-4.0/gtk.css` (accent colour) | GTK |
| fontconfig | `~/.config/fontconfig/conf.d/60-nema-fonts.conf` | all fontconfig clients |
| icewm | `$ICEWM_PRIVCFG/preferences` (default `~/.config/nema/icewm/preferences`) | IceWM (restarted with `icewm --restart` after a change, only if it is running; `NEMA_NO_RESTART=1` disables) |
| wallpaper | the same IceWM preferences + live `feh`/`hsetroot`/`xwallpaper`/`xsetroot` if installed | IceWM |
| panel | `~/.config/nema/panel.conf` (keys `position height … kbd_layouts kbd_switch kbd_caps kbd_shortcut kbd_repeat_delay kbd_repeat_rate`) | nema-panel (reloads on file change; `nema-panel ctl reload` is also called if installed) |
| idle | `~/.config/nema/idle.conf` (`lock_seconds`, `blank_seconds`; 0 = off) | the idle service of the desktop (`nema-idle`) |
| mimeapps | `~/.config/mimeapps.list` `[Default Applications]` | xdg-open and every file manager |
| autostart | `~/.config/autostart/*.desktop` (own entries; a system entry is switched off with a user copy that has `Hidden=true`) | the session's XDG autostart |

## Tools it may run (none is required)
`xrdb`, `xinput` (libinput properties), `feh` / `hsetroot` / `xwallpaper` / `xsetroot`, `redshift` / `gammastep`,
`wpctl` / `pactl` / `amixer`, `brightnessctl` (or `/sys/class/backlight`), `nmcli` / `rfkill`, `bluetoothctl`,
`icewm --restart`, `nema-panel ctl reload`, and `nema-theme light|dark` if the desktop provides it.

## Files it only reads
`/usr/share/X11/xkb/rules/evdev.lst` (layout catalogue, override `NEMA_XKB_LST`), installed themes and icons,
`applications/*.desktop` (default-application choices), `/etc/xdg/autostart` (startup applications; entries with
`X-Nema-Provides` or `NoDisplay=true` are hidden because the session owns them).

## Shipped autostart entries
`nema-xsettingsd` (the XSETTINGS manager) and `nemactl apply` (re-applies stored values at login, without restarting the window manager).

## Added in 0.3.0

| Service | Reads / writes | Tools run |
|---|---|---|
| Displays | nothing stored; the X server is the source of truth | `xrandr` (`--query`, `--output … --mode/--rate/--rotate/--scale/--primary/--off/--right-of…`), always with an argument vector, never a shell string; output names are validated; the last active display cannot be switched off |
| Sound | nothing stored | `pactl` (`list sinks/sources`, `get-default-*`, `set-default-*`, `set-*-volume`, `set-*-mute`); device names validated |
| Shortcuts | `$ICEWM_PRIVCFG/keys` (default `~/.config/nema/icewm/keys`): only `key "…" command` lines are touched, comments and other lines are kept; `keys.bak` on restore defaults | `icewm --restart` (Apply now) |
| Backup | `~/.config/nema/snapshots/*.ini` (copies of `settings.ini`; `auto-*` are made before each restore/import, the last 10 are kept) | none |
| About | read-only: `/etc/os-release`, `/proc/cpuinfo`, `/proc/meminfo`, `/proc/uptime`, disk of `$HOME` | `xrandr --query`, `pacman -Q` (when present) |
| Default terminal | `~/.config/nema/nema.conf`: only the line `NEMA_TERMINAL="program"` (other lines and comments kept); read by `nema-open` and `nema-admin` of the Nema desktop | none (the program name is checked against terminals found in `PATH`) |
