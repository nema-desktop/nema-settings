/* Keyboard: the panel owns layouts and key repeat (it re-applies them after every change), so settings
 * only edit its keys in panel.conf. */
#include "nema-core.h"
#define P(n, k) static const NemaTarget T_##n[] = {{"panel", k, NULL}, {NULL, NULL, NULL}}
P(layouts, "kbd_layouts"); P(sw, "kbd_switch"); P(caps, "kbd_caps"); P(sc, "kbd_shortcut"); P(delay, "kbd_repeat_delay"); P(rate, "kbd_repeat_rate");

const NemaKeyDef nema_keys_keyboard[] = {
    {"keyboard.layouts", NEMA_VALUE_STRING, NEMA_KIND_KBD_LAYOUTS, "us", 0, 0, NULL, T_layouts},
    {"keyboard.switch", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "grp:alt_shift_toggle", 0, 0,
     "grp:alt_shift_toggle|grp:ctrl_shift_toggle|grp:alt_space_toggle|grp:win_space_toggle|grp:ctrl_space_toggle|grp:caps_toggle|grp:shifts_toggle|grp:alts_toggle|grp:ctrls_toggle|grp:ctrl_alt_toggle|none", T_sw},
    {"keyboard.caps", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "default", 0, 0,
     "default|caps:escape|caps:swapescape|ctrl:nocaps|caps:backspace|caps:super|caps:none", T_caps},
    {"keyboard.panel_shortcut", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "super+space", 0, 0,
     "super+space|ctrl+space|alt+space|ctrl+alt+space|none", T_sc},
    {"keyboard.repeat.delay", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "500", 100, 2000, NULL, T_delay},
    {"keyboard.repeat.rate", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "30", 1, 100, NULL, T_rate},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
