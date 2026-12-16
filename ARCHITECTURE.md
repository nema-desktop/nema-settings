# Nema Settings — architecture

Decisions: C / GTK3, standalone app, own config files, integration through Nema Core,
pluggable modules, no dependency on Cinnamon Settings.

    nema-settings (GTK3 UI) ─┐
    nemactl (CLI)            ├─►  libnemacore  ─►  Nema store  ~/.config/nema/settings.ini  (source of truth)
    Nema Core (session)      ─┘     registry · validation        └─► appliers (live session, via GSettings)
                                    store · apply · notify       └─► "changed" signal (+ file watch)

Rule: nothing outside libnemacore reads/writes config files or system schemas.

## What the core does for every change
1. look up the key definition (type, kind, range/choices, default, targets)
2. validate strictly (type, range, enum, font, installed theme, readable image); invalid => nothing happens
3. save atomically (temp file + rename); if saving fails, memory is rolled back
4. apply to each target that exists on this system (missing schema/key => skipped)
5. notify listeners; GUI widgets refresh, so external edits (nemactl, Nema Core, a text editor) show up live

## Adding settings (a module = one data file)
Create `src/core/nema-keys-<area>.c` with a `NemaKeyDef` array (id, type, kind, default, range/choices, targets),
declare it in `BUILTIN_MODULES` in `nema-core.c`, add it to `CORE_SRC` in the Makefile.
Third parties can call `nema_core_register_keys()` at runtime.

## Adding a page
Replace the placeholder in `src/ui/page-planned.c` with a real `nema_page_<area>()` (see `page-appearance.c`):
only layout + `nema_bind_*` helpers; the helpers handle commit/revert/refresh.

## Integration with Nema Core
`nemactl apply` (or `nema_core_apply_all()`) pushes stored values at login; `nemactl set|get|reset|list|choices`
are the scripting interface. Target mapping lives in the key tables, so retargeting to Nema's own schemas
(e.g. `org.nema.*`) is a data change, not a code change.

## Build phases
1 skeleton + UI + core  ✔   2 Appearance ✔   3 Desktop   4 Windows   5 Panel   6 Keyboard + Mouse   7 Workspaces   8 System

## Dev
`make` · `make check` · screenshots without a display:
`NEMA_CONFIG=/tmp/x.ini NEMA_SHOT=out.png NEMA_PAGE=appearance xvfb-run build/nema-settings`
