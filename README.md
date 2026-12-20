# Nema Settings

The settings program of the Nema desktop. **Standalone**: it builds and runs without any other Nema component and
has no dependency on Cinnamon, GNOME or any settings daemon of another desktop. It writes plain files and runs
small standard tools (see `docs/CONTRACT.md` for the complete list).

| Page | What it controls | Where it goes |
|---|---|---|
| Appearance | light/dark, GTK theme, icons, cursor, accent colour, fonts, scaling, antialiasing | GTK settings.ini + XSETTINGS (live), xrdb, fontconfig, IceWM |
| Desktop | wallpaper, brightness, night light, volume, Wi-Fi, Bluetooth | IceWM, redshift, wpctl/pactl, nmcli, bluetoothctl |
| Windows | focus, placement, snapping, dragging | IceWM preferences |
| Panel | position, size, clock, tray, notifications, power | `panel.conf` |
| Keyboard | layouts (all XKB layouts), switch shortcut, Caps Lock, repeat | `panel.conf` (the panel applies it) |
| Mouse | speed, tap, natural scroll, double-click | xinput, XSETTINGS |
| Workspaces | count, edge switching, shortcuts | IceWM, `panel.conf` |
| System | idle lock, default applications, startup applications | `idle.conf`, `mimeapps.list`, XDG autostart |
| Displays | resolution, refresh rate, orientation, scale, primary display, multi-monitor position, mirroring | `xrandr` |
| Sound | output and input devices, volume, mute, default device | `pactl` (PipeWire or PulseAudio) |
| Shortcuts | add, remove and restore keyboard shortcuts (press the keys to record them; clashes are refused) | IceWM `keys` file |
| Terminal (System page) | the default terminal emulator | `nema.conf` (`NEMA_TERMINAL`) |
| Backup | named profiles, automatic snapshots before every restore, one-click undo, export and import | `~/.config/nema/snapshots/` |
| About | system, kernel, processor, memory, storage, Nema packages | /proc, `xrandr`, `pacman` |

## Build
    make            # nema-settings (GTK3), nemactl (CLI), nema-xsettingsd (XSETTINGS manager)
    make check      # core tests + "no Cinnamon/GNOME reference" check
    sudo make install

Needs `gtk3`, `glib2`, `libx11`, `pango`, `gdk-pixbuf2`, `pkgconf`.

## Command line
    nemactl list [group]        nemactl set windows.snap.distance 12
    nemactl get <key>           nemactl reset <key>
    nemactl choices <key>       nemactl apply [--all]
    nemactl sys volume 40       nemactl sys wifi off        nemactl sys brightness
    nemactl startup list|add <name> <cmd>|on <id>|off <id>|remove <id>
    nemactl display list|set <out> 1920x1080@60 [left]|off <out>|primary <out>|arrange <out> right-of <other>|scale <out> 1.25
    nemactl audio list [sources]|default <dev>|volume <dev> 40|mute <dev> on
    nemactl shortcuts list|set Super+E nema-files [--replace]|remove <combo>|reset|apply
    nemactl snapshot save <name>|list|restore <name|file>|undo|export <file>|delete <name>
    nemactl about

## Live updates for running GTK applications
`nema-xsettingsd` (autostarted from `/etc/xdg/autostart`) owns the `_XSETTINGS_S0` selection and serves
`~/.config/nema/xsettings.conf`; theme, icon, font, cursor and rendering changes reach open applications at once.
Without it, new applications still pick the values up from `settings.ini`.
