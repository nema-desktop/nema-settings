/* Desktop: wallpaper (IceWM + live setter) and night light. */
#include "nema-core.h"
#define E {NULL, NULL, NULL}
static const NemaTarget T_BG[] = {{"wallpaper", "bg", NULL}, E};
static const NemaTarget T_NIGHT[] = {{"nightlight", "apply", NULL}, E};

const NemaKeyDef nema_keys_desktop[] = {
    {"desktop.background.image", NEMA_VALUE_STRING, NEMA_KIND_IMAGE, "", 0, 0, NULL, T_BG},
    {"desktop.background.mode", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "zoom", 0, 0, "zoom|scaled|stretched|centered|none", T_BG},
    {"desktop.background.color", NEMA_VALUE_STRING, NEMA_KIND_COLOR, "#233448", 0, 0, NULL, T_BG},
    {"desktop.nightlight.enabled", NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, "false", 0, 0, NULL, T_NIGHT},
    {"desktop.nightlight.temperature", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "4500", 2500, 6500, NULL, T_NIGHT},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
