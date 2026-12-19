/* Panel: every key is a panel.conf key (the panel reloads it live). */
#include "nema-core.h"
#define P(k) static const NemaTarget T_##k[] = {{"panel", #k, NULL}, {NULL, NULL, NULL}}
P(position); P(height); P(autohide); P(opacity); P(scale); P(theme); P(max_button_width); P(clock_format);
P(date_format); P(week_start); P(volume_step); P(toast_timeout_ms); P(notifications); P(sni); P(xembed);
P(power_button); P(confirm_power); P(lock_on_suspend); P(tray_hide);
#define B(id, def, k) {id, NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, def, 0, 0, NULL, T_##k}
#define C(id, def, ch, k) {id, NEMA_VALUE_STRING, NEMA_KIND_CHOICE, def, 0, 0, ch, T_##k}

const NemaKeyDef nema_keys_panel[] = {
    C("panel.position", "bottom", "top|bottom", position),
    {"panel.height", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "40", 24, 80, NULL, T_height},
    B("panel.autohide", "false", autohide),
    {"panel.opacity", NEMA_VALUE_DOUBLE, NEMA_KIND_PLAIN, "1.0", 0.2, 1.0, NULL, T_opacity},
    {"panel.scale", NEMA_VALUE_DOUBLE, NEMA_KIND_PLAIN, "0", 0, 4, NULL, T_scale},
    C("panel.theme", "nema", "nema|dark|light|nord", theme),
    {"panel.task_width", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "200", 80, 400, NULL, T_max_button_width},
    C("panel.clock_format", "%H:%M", "%H:%M|%I:%M %p|%H:%M:%S|%I:%M:%S %p", clock_format),
    C("panel.date_format", "%d/%m/%Y", "%d/%m/%Y|%Y-%m-%d|%A %d %B|%d %b %Y", date_format),
    C("panel.week_start", "6", "6|0|1", week_start),
    {"panel.volume_step", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "5", 1, 20, NULL, T_volume_step},
    {"panel.toast_ms", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "5000", 1000, 30000, NULL, T_toast_timeout_ms},
    B("panel.notifications", "true", notifications),
    B("panel.tray_sni", "true", sni),
    B("panel.tray_xembed", "true", xembed),
    {"panel.tray_hide", NEMA_VALUE_STRING, NEMA_KIND_PLAIN, "", 0, 0, NULL, T_tray_hide},
    B("panel.power_button", "true", power_button),
    B("panel.confirm_power", "true", confirm_power),
    B("panel.lock_on_suspend", "true", lock_on_suspend),
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
