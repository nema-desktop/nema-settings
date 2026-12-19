/*
 * Appearance keys. Pure data: adding a setting never needs new logic.
 * Every target names a writer (nema-writers.c); Nema's own store stays the
 * source of truth. GTK apps get theme, fonts, cursor and rendering from
 * settings.ini (new apps) and XSETTINGS (running apps, via nema-xsettingsd).
 */
#include "nema-core.h"

#define E {NULL, NULL, NULL}
static const NemaTarget T_MODE[] = {{"gtk", "gtk-application-prefer-dark-theme", "light=false,dark=true"}, {"cli", "nema-theme", NULL}, E};
static const NemaTarget T_GTK[] = {{"gtk", "gtk-theme-name", NULL}, {"xsettings", "s:Net/ThemeName", NULL}, E};
static const NemaTarget T_ICONS[] = {{"gtk", "gtk-icon-theme-name", NULL}, {"xsettings", "s:Net/IconThemeName", NULL}, E};
static const NemaTarget T_CURSOR[] = {{"gtk", "gtk-cursor-theme-name", NULL}, {"xsettings", "s:Gtk/CursorThemeName", NULL}, {"xrdb", "Xcursor.theme", NULL}, E};
static const NemaTarget T_CURSOR_SIZE[] = {{"gtk", "gtk-cursor-theme-size", NULL}, {"xsettings", "i:Gtk/CursorThemeSize", NULL}, {"xrdb", "Xcursor.size", NULL}, E};
static const NemaTarget T_ACCENT[] = {{"gtkcss", "accent", NULL}, E};
static const NemaTarget T_F_UI[] = {{"gtk", "gtk-font-name", NULL}, {"xsettings", "s:Gtk/FontName", NULL}, {"fontconfig", "interface", NULL}, E};
static const NemaTarget T_F_MONO[] = {{"fontconfig", "monospace", NULL}, E};
static const NemaTarget T_F_TITLE[] = {{"icewm", "TitleFontNameXft", NULL}, E};
static const NemaTarget T_F_SCALE[] = {{"xrdb", "Xft.dpi*96", NULL}, {"xsettings", "i:Xft/DPI*98304", NULL}, E};
#define AA "none=0,grayscale=1,rgba=1"
#define RGBA "none=none,grayscale=none,rgba=rgb"
static const NemaTarget T_F_AA[] = {{"gtk", "gtk-xft-antialias", AA}, {"xsettings", "i:Xft/Antialias", AA}, {"xrdb", "Xft.antialias", AA},
                                    {"gtk", "gtk-xft-rgba", RGBA}, {"xsettings", "s:Xft/RGBA", RGBA}, {"xrdb", "Xft.rgba", RGBA}, E};
#define HINT "none=0,slight=1,medium=1,full=1"
#define HSTYLE "none=hintnone,slight=hintslight,medium=hintmedium,full=hintfull"
static const NemaTarget T_F_HINT[] = {{"gtk", "gtk-xft-hinting", HINT}, {"xsettings", "i:Xft/Hinting", HINT}, {"xrdb", "Xft.hinting", HINT},
                                      {"gtk", "gtk-xft-hintstyle", HSTYLE}, {"xsettings", "s:Xft/HintStyle", HSTYLE}, {"xrdb", "Xft.hintstyle", HSTYLE}, E};
static const NemaTarget T_ANIM[] = {{"gtk", "gtk-enable-animations", NULL}, {"xsettings", "i:Gtk/EnableAnimations", NULL}, E};

const NemaKeyDef nema_keys_appearance[] = {
    /* id, type, kind, default, min, max, choices, targets */
    {"appearance.theme.mode", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "light", 0, 0, "light|dark", T_MODE},
    {"appearance.theme.gtk", NEMA_VALUE_STRING, NEMA_KIND_THEME_GTK, "Adwaita", 0, 0, NULL, T_GTK},
    {"appearance.theme.icons", NEMA_VALUE_STRING, NEMA_KIND_THEME_ICON, "Adwaita", 0, 0, NULL, T_ICONS},
    {"appearance.theme.cursor", NEMA_VALUE_STRING, NEMA_KIND_THEME_CURSOR, "Adwaita", 0, 0, NULL, T_CURSOR},
    {"appearance.cursor.size", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "24", 16, 128, NULL, T_CURSOR_SIZE},
    {"appearance.color.accent", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "blue", 0, 0, "blue|teal|green|yellow|orange|red|pink|purple|slate", T_ACCENT},
    {"appearance.animations", NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, "true", 0, 0, NULL, T_ANIM},
    {"appearance.font.interface", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Sans 10", 0, 0, NULL, T_F_UI},
    {"appearance.font.document", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Sans 11", 0, 0, NULL, NULL},
    {"appearance.font.monospace", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Monospace 10", 0, 0, NULL, T_F_MONO},
    {"appearance.font.titlebar", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Sans Bold 10", 0, 0, NULL, T_F_TITLE},
    {"appearance.font.scale", NEMA_VALUE_DOUBLE, NEMA_KIND_PLAIN, "1.0", 0.5, 3.0, NULL, T_F_SCALE},
    {"appearance.font.antialiasing", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "grayscale", 0, 0, "none|grayscale|rgba", T_F_AA},
    {"appearance.font.hinting", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "slight", 0, 0, "none|slight|medium|full", T_F_HINT},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
