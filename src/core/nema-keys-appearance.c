/*
 * Appearance keys. Pure data: adding a setting never needs new logic.
 * Targets are best-effort mirrors into the live session (GTK apps, window
 * manager, file manager); a target that does not exist on the system is
 * skipped. Nema's own store stays the source of truth.
 */
#include "nema-core.h"

#define GI "org.gnome.desktop.interface"
#define CI "org.cinnamon.desktop.interface"

static const NemaTarget T_BG_IMAGE[] = {
    {"org.gnome.desktop.background", "picture-uri", "@uri"},
    {"org.gnome.desktop.background", "picture-uri-dark", "@uri"},
    {"org.cinnamon.desktop.background", "picture-uri", "@uri"},
    {NULL, NULL, NULL}};
static const NemaTarget T_BG_MODE[] = {
    {"org.gnome.desktop.background", "picture-options", NULL},
    {"org.cinnamon.desktop.background", "picture-options", NULL},
    {NULL, NULL, NULL}};
static const NemaTarget T_MODE[] = {
    {GI, "color-scheme", "light=prefer-light,dark=prefer-dark,auto=default"},
    {NULL, NULL, NULL}};
static const NemaTarget T_GTK[] = {{GI, "gtk-theme", NULL}, {CI, "gtk-theme", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_ICONS[] = {{GI, "icon-theme", NULL}, {CI, "icon-theme", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_CURSOR[] = {{GI, "cursor-theme", NULL}, {CI, "cursor-theme", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_CURSOR_SIZE[] = {{GI, "cursor-size", NULL}, {CI, "cursor-size", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_ACCENT[] = {{GI, "accent-color", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_F_UI[] = {{GI, "font-name", NULL}, {CI, "font-name", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_F_DOC[] = {{GI, "document-font-name", NULL}, {CI, "document-font-name", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_F_MONO[] = {{GI, "monospace-font-name", NULL}, {CI, "monospace-font-name", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_F_TITLE[] = {
    {"org.gnome.desktop.wm.preferences", "titlebar-font", NULL},
    {"org.cinnamon.desktop.wm.preferences", "titlebar-font", NULL},
    {NULL, NULL, NULL}};
static const NemaTarget T_F_SCALE[] = {{GI, "text-scaling-factor", NULL}, {CI, "text-scaling-factor", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_F_AA[] = {{GI, "font-antialiasing", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_F_HINT[] = {{GI, "font-hinting", NULL}, {NULL, NULL, NULL}};
static const NemaTarget T_ICON_SIZE[] = {{"org.nemo.icon-view", "default-zoom-level", NULL}, {NULL, NULL, NULL}};

const NemaKeyDef nema_keys_appearance[] = {
    /* id, type, kind, default, min, max, choices, targets */
    {"appearance.background.image", NEMA_VALUE_STRING, NEMA_KIND_IMAGE, "", 0, 0, NULL, T_BG_IMAGE},
    {"appearance.background.mode", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "zoom", 0, 0, "zoom|centered|scaled|stretched|spanned|wallpaper|none", T_BG_MODE},
    {"appearance.theme.mode", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "auto", 0, 0, "light|dark|auto", T_MODE},
    {"appearance.theme.gtk", NEMA_VALUE_STRING, NEMA_KIND_THEME_GTK, "Adwaita", 0, 0, NULL, T_GTK},
    {"appearance.theme.icons", NEMA_VALUE_STRING, NEMA_KIND_THEME_ICON, "Adwaita", 0, 0, NULL, T_ICONS},
    {"appearance.theme.cursor", NEMA_VALUE_STRING, NEMA_KIND_THEME_CURSOR, "Adwaita", 0, 0, NULL, T_CURSOR},
    {"appearance.cursor.size", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "24", 16, 128, NULL, T_CURSOR_SIZE},
    {"appearance.color.accent", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "blue", 0, 0, "blue|teal|green|yellow|orange|red|pink|purple|slate", T_ACCENT},
    {"appearance.font.interface", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Sans 10", 0, 0, NULL, T_F_UI},
    {"appearance.font.document", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Sans 11", 0, 0, NULL, T_F_DOC},
    {"appearance.font.monospace", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Monospace 10", 0, 0, NULL, T_F_MONO},
    {"appearance.font.titlebar", NEMA_VALUE_STRING, NEMA_KIND_FONT, "Sans Bold 10", 0, 0, NULL, T_F_TITLE},
    {"appearance.font.scale", NEMA_VALUE_DOUBLE, NEMA_KIND_PLAIN, "1.0", 0.5, 3.0, NULL, T_F_SCALE},
    {"appearance.font.antialiasing", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "grayscale", 0, 0, "none|grayscale|rgba", T_F_AA},
    {"appearance.font.hinting", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "slight", 0, 0, "none|slight|medium|full", T_F_HINT},
    {"appearance.desktop-icons.size", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "standard", 0, 0, "smallest|smaller|small|standard|large|larger|largest", T_ICON_SIZE},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
