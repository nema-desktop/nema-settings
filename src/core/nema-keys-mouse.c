/* Mouse: libinput properties through xinput; click timing through XSETTINGS and GTK settings.ini. */
#include "nema-core.h"
#define E {NULL, NULL, NULL}
#define X(n, k) static const NemaTarget T_##n[] = {{"xinput", k, NULL}, E}
X(accel, "accel"); X(nat, "natural-scroll"); X(tap, "tap"); X(lh, "left-handed"); X(mid, "middle-emulation"); X(dwt, "dwt");
static const NemaTarget T_dbl[] = {{"gtk", "gtk-double-click-time", NULL}, {"xsettings", "i:Net/DoubleClickTime", NULL}, E};
static const NemaTarget T_dnd[] = {{"gtk", "gtk-dnd-drag-threshold", NULL}, {"xsettings", "i:Net/DndDragThreshold", NULL}, E};
#define B(id, def, k) {id, NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, def, 0, 0, NULL, T_##k}

const NemaKeyDef nema_keys_mouse[] = {
    {"mouse.pointer.speed", NEMA_VALUE_DOUBLE, NEMA_KIND_PLAIN, "0", -1, 1, NULL, T_accel},
    B("mouse.natural_scroll", "false", nat),
    B("mouse.tap_to_click", "true", tap),
    B("mouse.left_handed", "false", lh),
    B("mouse.middle_emulation", "false", mid),
    B("mouse.disable_while_typing", "true", dwt),
    {"mouse.double_click_ms", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "400", 100, 2000, NULL, T_dbl},
    {"mouse.drag_threshold", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "8", 1, 100, NULL, T_dnd},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
