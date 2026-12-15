# Nema Settings
Standalone desktop settings center for Linux, in one C file (libc + pthreads only).
Works on GNOME, KDE Plasma, XFCE, Cinnamon, MATE, LXQt, Budgie... (X11 and Wayland).

    cc -O2 -std=gnu99 -o nema nema.c -lpthread
    ./nema                 # opens the UI (app window if Chrome/Chromium/Edge/Brave exists)
    ./nema doctor          # shows detected desktop + which tools are available
    ./nema list | get volume | set volume 40 | set theme dark | action lock

Edit the UI in ui.html, then run `python3 make_nema.py` to regenerate nema.c.
Optional helpers per setting: wpctl/pactl/amixer, brightnessctl, gsettings,
kwriteconfig/kreadconfig, xfconf-query, nmcli, bluetoothctl, rfkill.
