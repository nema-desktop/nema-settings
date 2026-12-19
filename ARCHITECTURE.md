# Architecture

    nema-settings (GTK3)   nemactl (CLI)   Nema Core / scripts
              \                |                /
               ----------  libnemacore  ---------           no GTK, no desktop-environment settings system
                   keys (data) -> validation -> store (settings.ini) -> writers -> change notification

* **Keys** (`src/core/nema-keys-*.c`): one table per area, pure data: id, type, kind, default, range/choices and the
  list of *targets* (writer name + key + optional value map). Adding a setting never needs new logic.
* **Writers** (`src/core/nema-writers.c`): the only code that knows where a value really lives: gtk, xsettings, xrdb,
  gtkcss, fontconfig, icewm, wallpaper, panel, idle, xinput, mimeapps, nightlight, cli. A writer that does not apply
  (tool missing, no X display) is skipped. Slow side effects (xrdb merge, panel reload, `icewm --restart`) are queued and
  run once per change; `nemactl apply` at login never restarts the window manager.
* **Helpers** (`nema-system.c`, `nema-apps.c`, `nema-kbd.c`): live hardware state, installed applications and
  startup applications, the XKB layout catalogue.
* **nema-xsettingsd** (`src/xsettings`): minimal XSETTINGS manager so running applications follow changes.
* **UI** (`src/ui`): one module per page; controls are bound to keys and never write files themselves. A rejected value
  reverts the control and shows the error.

Failure model: validate, then store, then apply; a failing store leaves memory, file and session untouched.
Everything external is listed in `docs/CONTRACT.md`.
