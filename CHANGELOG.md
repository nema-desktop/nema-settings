# Changelog

## 0.3.1

- Fixed the build: a stale `src/ui/page-planned.c` defined five page functions a second time and the link failed.
  Removed it, together with the old single-file prototype (`nema.c`, `nema.core.c`, `make_nema.py`, `ui.html`) that
  still contained desktop-specific settings code. `make check` now builds everything first, so a link failure is
  caught before packaging.

## 0.3.0
New pages and services (each is one core module `nema-extras` plus UI, plus `nemactl` commands):
- **Displays**: resolution, refresh rate, orientation, scale, primary display, position relative to another
  display, mirroring, switch off (never the last one).
- **Sound**: output and input devices with volume, mute and default device.
- **Shortcuts**: record keys by pressing them, clashes are refused, a bare key without a modifier is refused,
  comments in the keys file are kept, restore defaults keeps `keys.bak`, apply restarts IceWM.
- **Backup**: named profiles, automatic snapshot before every restore or import, undo, export and import.
- **About**: system information.
- Tests: 13 core tests (stubbed `xrandr`/`pactl`); the independence check is unchanged (no Cinnamon/GNOME).
- **Default terminal** (System page, `nemactl set system.default.terminal kitty`): choose among the installed terminal
  emulators (every application whose desktop file has the TerminalEmulator category, plus well-known ones found in PATH) or Automatic; written as `NEMA_TERMINAL="..."` in `~/.config/nema/nema.conf`, which the Nema desktop reads.
- Tests no longer depend on the machine: stubs for every tool a writer can run (the real `nema-theme` made one
  test fail on a machine with Nema installed), and the terminal test hides the machine's own terminals.
- Fixed packaging of 0.2.0: the first zip still contained the old prototype and a stale `page-planned.c`
  and did not link.

## 0.2.0
Independent of Cinnamon/GNOME: own writers (GTK settings.ini, XSETTINGS, xrdb, fontconfig, IceWM, panel.conf, xinput,
mimeapps); all pages real.
