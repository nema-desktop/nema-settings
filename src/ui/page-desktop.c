/* Desktop: wallpaper, screen (brightness, night light), sound and radios.
 * Brightness, volume and the radios are live system state, not stored settings:
 * they are read from and written to the system through libnemacore. */
#include "page-common.h"

typedef struct { int (*get)(void); gboolean (*set)(int); guint timer; GtkWidget *scale; int pending; } LiveScale;

static gboolean live_apply(gpointer d) { LiveScale *s = d; s->timer = 0; if (!s->set(s->pending)) nema_ui_toast(_("This control is not available on this system"), TRUE); return G_SOURCE_REMOVE; }
static void live_changed(GtkRange *r, gpointer d) {
    LiveScale *s = d;
    s->pending = (int)gtk_range_get_value(r);
    if (s->timer) g_source_remove(s->timer);
    s->timer = g_timeout_add(150, live_apply, s);        /* one command after the slider settles */
}
static GtkWidget *live_scale(int (*get)(void), gboolean (*set)(int), double min, GtkWidget *row_holder, const char *tip) {
    LiveScale *s = g_new0(LiveScale, 1); int v = get();
    GtkWidget *w = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, min, 100, 1);
    s->get = get; s->set = set; s->scale = w;
    gtk_scale_set_value_pos(GTK_SCALE(w), GTK_POS_RIGHT);
    gtk_widget_set_size_request(w, 240, -1);
    if (v < 0) { gtk_widget_set_sensitive(w, FALSE); gtk_widget_set_tooltip_text(w, tip); }
    else gtk_range_set_value(GTK_RANGE(w), v);
    g_signal_connect(w, "value-changed", G_CALLBACK(live_changed), s);
    return w;
}

typedef struct { int (*get)(void); gboolean (*set)(gboolean); } LiveSwitch;
static void live_sw(GObject *o, GParamSpec *p, gpointer d) {
    LiveSwitch *s = d;
    if (s->get() == gtk_switch_get_active(GTK_SWITCH(o))) return;
    if (!s->set(gtk_switch_get_active(GTK_SWITCH(o)))) nema_ui_toast(_("This control is not available on this system"), TRUE);
}
static GtkWidget *live_switch(int (*get)(void), gboolean (*set)(gboolean), const char *tip) {
    LiveSwitch *s = g_new0(LiveSwitch, 1); int v = get(); GtkWidget *w = gtk_switch_new();
    s->get = get; s->set = set;
    if (v < 0) { gtk_widget_set_sensitive(w, FALSE); gtk_widget_set_tooltip_text(w, tip); }
    else gtk_switch_set_active(GTK_SWITCH(w), v);
    g_signal_connect(w, "notify::active", G_CALLBACK(live_sw), s);
    return w;
}

GtkWidget *nema_page_desktop(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l;
    nema_search_begin_page("desktop");
    nema_page_header(c, _("Desktop"), "desktop", core);
    nema_section(c, _("Background"), &l);
    nema_add(l, _("Wallpaper"), _("Image shown on the desktop"), nema_bind_image(core, "desktop.background.image"));
    nema_add(l, _("Picture mode"), NULL, CB("desktop.background.mode"));
    nema_add(l, _("Background color"), _("Shown behind the picture or when there is none"), nema_bind_color(core, "desktop.background.color"));
    nema_section(c, _("Screen"), &l);
    nema_add(l, _("Brightness"), NULL, live_scale(nema_sys_brightness_get, nema_sys_brightness_set, 1, NULL, _("No backlight found (brightnessctl or /sys/class/backlight)")));
    nema_add(l, _("Night light"), _("Warmer colors in the evening (redshift or gammastep)"), SW("desktop.nightlight.enabled"));
    nema_add(l, _("Night light temperature"), _("Kelvin, lower is warmer"), SP("desktop.nightlight.temperature", 100, 0));
    nema_section(c, _("Sound"), &l);
    nema_add(l, _("Volume"), NULL, live_scale(nema_sys_volume_get, nema_sys_volume_set, 0, NULL, _("No sound server found (wpctl, pactl or amixer)")));
    nema_add(l, _("Mute"), NULL, live_switch(nema_sys_mute_get, nema_sys_mute_set, _("No sound server found")));
    nema_section(c, _("Wireless"), &l);
    nema_add(l, _("Wi-Fi"), NULL, live_switch(nema_sys_wifi_get, nema_sys_wifi_set, _("No Wi-Fi radio found (nmcli or rfkill)")));
    nema_add(l, _("Bluetooth"), NULL, live_switch(nema_sys_bluetooth_get, nema_sys_bluetooth_set, _("No Bluetooth radio found (bluetoothctl or rfkill)")));
    return page;
}
