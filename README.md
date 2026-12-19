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

## Live updates for running GTK applications
`nema-xsettingsd` (autostarted from `/etc/xdg/autostart`) owns the `_XSETTINGS_S0` selection and serves
`~/.config/nema/xsettings.conf`; theme, icon, font, cursor and rendering changes reach open applications at once.
Without it, new applications still pick the values up from `settings.ini`.
