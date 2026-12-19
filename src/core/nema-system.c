/* Live hardware state. Each function tries the modern tool first and falls
 * back (PipeWire -> PulseAudio -> ALSA, brightnessctl -> sysfs, nmcli/bluetoothctl -> rfkill). */
#include "nema-system.h"
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>

static char *sh(const char *cmd) {
    gint st = 0; char *out = NULL; char *argv[] = {"/bin/sh", "-c", (char *)cmd, NULL};
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, &st, NULL) || !g_spawn_check_wait_status(st, NULL)) { g_free(out); return NULL; }
    return out ? out : g_strdup("");
}
static gboolean sh_ok(const char *cmd) { char *o = sh(cmd); gboolean ok = o != NULL; g_free(o); return ok; }

static int first_percent(const char *s) {
    const char *p = strchr(s, '%');
    if (!p) return -1;
    while (p > s && g_ascii_isdigit(p[-1])) p--;
    return g_ascii_isdigit(*p) ? atoi(p) : -1;
}

int nema_sys_volume_get(void) {
    char *o = sh("wpctl get-volume @DEFAULT_AUDIO_SINK@"); int v = -1;
    if (o && strstr(o, "Volume:")) v = (int)(g_ascii_strtod(strstr(o, "Volume:") + 7, NULL) * 100 + 0.5);
    g_free(o);
    if (v >= 0) return v;
    o = sh("pactl get-sink-volume @DEFAULT_SINK@"); if (o) v = first_percent(o); g_free(o);
    if (v >= 0) return v;
    o = sh("amixer sget Master"); if (o) { char *b = strchr(o, '['); if (b) v = atoi(b + 1); } g_free(o);
    return v;
}
gboolean nema_sys_volume_set(int p) {
    char *c; gboolean ok; p = CLAMP(p, 0, 100);
    c = g_strdup_printf("wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%% || pactl set-sink-volume @DEFAULT_SINK@ %d%% || amixer -q sset Master %d%%", p, p, p);
    ok = sh_ok(c); g_free(c); return ok;
}
int nema_sys_mute_get(void) {
    char *o = sh("wpctl get-volume @DEFAULT_AUDIO_SINK@"); int r = -1;
    if (o && strstr(o, "Volume:")) r = strstr(o, "MUTED") ? 1 : 0;
    g_free(o);
    if (r >= 0) return r;
    o = sh("pactl get-sink-mute @DEFAULT_SINK@");
    if (o) r = g_strrstr(o, "yes") ? 1 : g_strrstr(o, "no") ? 0 : -1;
    g_free(o); return r;
}
gboolean nema_sys_mute_set(gboolean m) {
    char *c = g_strdup_printf("wpctl set-mute @DEFAULT_AUDIO_SINK@ %d || pactl set-sink-mute @DEFAULT_SINK@ %d || amixer -q sset Master %s", m ? 1 : 0, m ? 1 : 0, m ? "mute" : "unmute");
    gboolean ok = sh_ok(c); g_free(c); return ok;
}

static int sysfs_backlight(gboolean set, int pct) {
    GDir *d = g_dir_open("/sys/class/backlight", 0, NULL); const char *n; int res = -1;
    if (!d) return -1;
    while ((n = g_dir_read_name(d)) && res < 0) {
        char *mp = g_build_filename("/sys/class/backlight", n, "max_brightness", NULL), *bp = g_build_filename("/sys/class/backlight", n, "brightness", NULL), *a = NULL, *b = NULL;
        if (g_file_get_contents(mp, &a, NULL, NULL) && g_file_get_contents(bp, &b, NULL, NULL) && atoi(a) > 0) {
            int max = atoi(a);
            if (!set) res = CLAMP((int)(atoi(b) * 100.0 / max + 0.5), 1, 100);
            else { char *v = g_strdup_printf("%d", MAX(1, pct * max / 100)); if (g_file_set_contents(bp, v, -1, NULL)) res = pct; g_free(v); }
        }
        g_free(mp); g_free(bp); g_free(a); g_free(b);
    }
    g_dir_close(d); return res;
}
int nema_sys_brightness_get(void) {
    char *o = sh("brightnessctl -m -c backlight"); int v = -1;
    if (o) v = first_percent(o);
    g_free(o);
    return v >= 0 ? v : sysfs_backlight(FALSE, 0);
}
gboolean nema_sys_brightness_set(int p) {
    char *c; gboolean ok; p = CLAMP(p, 1, 100);
    c = g_strdup_printf("brightnessctl -q -c backlight set %d%%", p);
    ok = sh_ok(c); g_free(c);
    return ok || sysfs_backlight(TRUE, p) >= 0;
}

static int rfkill_state(const char *kind) {
    char *c = g_strdup_printf("rfkill list %s", kind), *o = sh(c); int r = -1;
    g_free(c);
    if (o) { if (strstr(o, "Soft blocked: yes") || strstr(o, "Hard blocked: yes")) r = 0; else if (strstr(o, "Soft blocked: no")) r = 1; }
    g_free(o); return r;
}
int nema_sys_wifi_get(void) {
    char *o = sh("nmcli radio wifi"); int r = -1;
    if (o && *o) r = g_strrstr(o, "enabled") ? 1 : 0;
    g_free(o);
    return r >= 0 ? r : rfkill_state("wifi");
}
gboolean nema_sys_wifi_set(gboolean on) {
    return sh_ok(on ? "nmcli radio wifi on || rfkill unblock wifi" : "nmcli radio wifi off || rfkill block wifi");
}
int nema_sys_bluetooth_get(void) {
    char *o = sh("bluetoothctl show"); int r = -1;
    if (o && strstr(o, "Powered:")) r = strstr(o, "Powered: yes") ? 1 : 0;
    g_free(o);
    return r >= 0 ? r : rfkill_state("bluetooth");
}
gboolean nema_sys_bluetooth_set(gboolean on) {
    return sh_ok(on ? "rfkill unblock bluetooth; bluetoothctl power on || rfkill unblock bluetooth" : "bluetoothctl power off || rfkill block bluetooth");
}
