/*
 * Nema Settings - standalone desktop settings center for Linux.
 *
 * One C file, no third-party libraries (libc + pthreads only).
 * Works on any desktop environment: GNOME, KDE Plasma, XFCE, Cinnamon, MATE,
 * LXQt, Budgie, Pantheon, i3/sway... It detects the desktop and session type
 * (X11 / Wayland) and uses the right native tool for each setting, with
 * fallbacks, so a missing tool only disables that one setting.
 *
 * A tiny HTTP server bound to 127.0.0.1 serves the built-in UI. The same
 * binary is also a scriptable command line tool.
 *
 * Build:  cc -O2 -std=gnu99 -o nema nema.c -lpthread
 *
 * Usage:  nema [serve] [--port N] [--browser app|default|none] [--keep]
 *         nema list | get <key> | set <key> <value> | info | doctor
 *         nema action <lock|sleep>
 *
 * Security: loopback only, random per-run token, Host/Origin checks, every
 * value strictly validated; shell commands are built only from constants and
 * validated integers / whitelisted choices.
 */

#define NEMA_VERSION "1.0.0"

#ifndef _GNU_SOURCE
# define _GNU_SOURCE
#endif
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <ifaddrs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <time.h>
#include <errno.h>

#ifndef MSG_NOSIGNAL
# define MSG_NOSIGNAL 0
#endif

/* ====================================================================== */
/*  Small utilities                                                        */
/* ====================================================================== */

typedef struct { char *p; size_t n, cap; } Buf;

static void die(const char *m) { fprintf(stderr, "nema: %s\n", m); exit(1); }

static void b_grow(Buf *b, size_t add) {
    if (b->n + add + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        while (c < b->n + add + 1) c *= 2;
        b->p = (char *)realloc(b->p, c);
        if (!b->p) die("out of memory");
        b->cap = c;
    }
}
static void b_addn(Buf *b, const char *s, size_t l) {
    b_grow(b, l); memcpy(b->p + b->n, s, l); b->n += l; b->p[b->n] = 0;
}
static void b_add(Buf *b, const char *s) { b_addn(b, s, strlen(s)); }
static void b_addf(Buf *b, const char *fmt, ...) {
    char tmp[512]; va_list ap; int n;
    va_start(ap, fmt); n = vsnprintf(tmp, sizeof tmp, fmt, ap); va_end(ap);
    if (n < 0) return;
    if ((size_t)n < sizeof tmp) { b_addn(b, tmp, (size_t)n); return; }
    {
        char *big = (char *)malloc((size_t)n + 1);
        if (!big) die("out of memory");
        va_start(ap, fmt); vsnprintf(big, (size_t)n + 1, fmt, ap); va_end(ap);
        b_addn(b, big, (size_t)n); free(big);
    }
}
static const char *b_str(const Buf *b) { return b->p ? b->p : ""; }
static void b_free(Buf *b) { free(b->p); b->p = NULL; b->n = b->cap = 0; }

static void b_json(Buf *b, const char *s) {
    b_add(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"') b_add(b, "\\\"");
        else if (c == '\\') b_add(b, "\\\\");
        else if (c == '\n') b_add(b, "\\n");
        else if (c == '\r') b_add(b, "\\r");
        else if (c == '\t') b_add(b, "\\t");
        else if (c < 0x20) b_addf(b, "\\u%04x", c);
        else b_addn(b, (const char *)&c, 1);
    }
    b_add(b, "\"");
}

static int ieq(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}
static int istarts(const char *s, const char *p) {
    for (; *p; s++, p++)
        if (tolower((unsigned char)*s) != tolower((unsigned char)*p)) return 0;
    return 1;
}
static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
}
/* case-insensitive substring; needle must be lowercase */
static int has_ci(const char *h, const char *needle) {
    char t[1024]; size_t i;
    for (i = 0; h[i] && i < sizeof t - 1; i++) t[i] = (char)tolower((unsigned char)h[i]);
    t[i] = 0;
    return strstr(t, needle) != NULL;
}
static void scpy(char *d, size_t n, const char *s) {
    size_t l;
    if (!n) return;
    l = strlen(s); if (l > n - 1) l = n - 1;
    memcpy(d, s, l); d[l] = 0;
}
/* number immediately before the first '%' ("[42%]" -> 42), else -1 */
static int pct_scan(const char *s) {
    const char *p = strchr(s, '%');
    while (p) {
        const char *q = p;
        while (q > s && isdigit((unsigned char)q[-1])) q--;
        if (q != p) return atoi(q);
        p = strchr(p + 1, '%');
    }
    return -1;
}
/* first integer found in s, or -1 */
static long first_int(const char *s) {
    for (; *s; s++) if (isdigit((unsigned char)*s)) return atol(s);
    return -1;
}
static int read_file(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "r"); size_t r;
    if (!f) return -1;
    r = fread(out, 1, n - 1, f); out[r] = 0; fclose(f); rtrim(out);
    return 0;
}

/* Run a command through sh, capture stdout (stderr dropped).
 * Returns exit status, or -1. */
static int run_cmd(const char *cmd, char *out, size_t outsz) {
    char full[2048]; FILE *p; size_t n = 0; int st; char tmp[512]; size_t r;
    if (out && outsz) out[0] = 0;
    snprintf(full, sizeof full, "{ %s; } 2>/dev/null </dev/null", cmd);
    p = popen(full, "r");
    if (!p) return -1;
    while ((r = fread(tmp, 1, sizeof tmp, p)) > 0) {
        if (out && n + 1 < outsz) {
            size_t c = r; if (c > outsz - 1 - n) c = outsz - 1 - n;
            memcpy(out + n, tmp, c); n += c;
        }
    }
    if (out && outsz) out[n] = 0;
    st = pclose(p);
    st = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    if (out) rtrim(out);
    return st;
}
static int ok_cmd(const char *cmd) { return run_cmd(cmd, NULL, 0) == 0; }
static void run_detached(const char *cmd) {
    char full[1536]; snprintf(full, sizeof full, "( %s ) >/dev/null 2>&1 &", cmd);
    if (system(full)) { /* ignore */ }
}

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
#define NLOCK(m) pthread_mutex_lock(m)
#define NUNLOCK(m) pthread_mutex_unlock(m)
typedef int sock_t;
#define INVALID_SOCKET (-1)

static volatile int g_quit = 0;
static volatile time_t g_last = 0, g_bye = 0, g_start = 0;
static volatile int g_seen = 0;
static int g_port = 8731;
static char g_token[40];

/* ====================================================================== */
/*  Desktop environment detection                                          */
/* ====================================================================== */

typedef enum { DE_OTHER, DE_GNOME, DE_KDE, DE_XFCE, DE_CINNAMON, DE_MATE, DE_LXQT } DE;
static DE g_de = DE_OTHER;
static char g_de_name[96] = "unknown", g_session[16] = "";

static void detect_de(void) {
    const char *x = getenv("XDG_CURRENT_DESKTOP"), *s = getenv("DESKTOP_SESSION"), *t = getenv("XDG_SESSION_TYPE");
    char all[200]; snprintf(all, sizeof all, "%s:%s", x ? x : "", s ? s : "");
    if (has_ci(all, "kde") || has_ci(all, "plasma")) g_de = DE_KDE;
    else if (has_ci(all, "xfce")) g_de = DE_XFCE;
    else if (has_ci(all, "cinnamon")) g_de = DE_CINNAMON;
    else if (has_ci(all, "mate")) g_de = DE_MATE;
    else if (has_ci(all, "lxqt")) g_de = DE_LXQT;
    else if (has_ci(all, "gnome") || has_ci(all, "ubuntu") || has_ci(all, "unity") || has_ci(all, "budgie") ||
             has_ci(all, "pantheon") || has_ci(all, "deepin") || has_ci(all, "zorin") || has_ci(all, "cosmic")) g_de = DE_GNOME;
    if (x && *x) scpy(g_de_name, sizeof g_de_name, x);
    else if (s && *s) scpy(g_de_name, sizeof g_de_name, s);
    if (t && *t) scpy(g_session, sizeof g_session, t);
    else if (getenv("WAYLAND_DISPLAY")) scpy(g_session, sizeof g_session, "wayland");
    else if (getenv("DISPLAY")) scpy(g_session, sizeof g_session, "x11");
}

/* ====================================================================== */
/*  Nema's own config (language, accent, UI mode)                          */
/* ====================================================================== */

static char g_lang[8] = "en", g_accent[16] = "blue", g_mode[8] = "auto";
static char g_cfgpath[600];

static int choice_ok(const char *choices, const char *v) {
    const char *p = choices; size_t vl = strlen(v);
    if (!vl) return 0;
    while (*p) {
        const char *e = strchr(p, '|'); size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == vl && strncmp(p, v, l) == 0) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}
static void mkdir_p(const char *path) {
    char t[600]; size_t i;
    scpy(t, sizeof t, path);
    for (i = 1; t[i]; i++)
        if (t[i] == '/') { t[i] = 0; mkdir(t, 0700); t[i] = '/'; }
}
static void cfg_init(void) {
    const char *h = getenv("HOME"), *x = getenv("XDG_CONFIG_HOME"), *l;
    if (x && *x) snprintf(g_cfgpath, sizeof g_cfgpath, "%s/nema/settings.conf", x);
    else if (h) snprintf(g_cfgpath, sizeof g_cfgpath, "%s/.config/nema/settings.conf", h);
    else scpy(g_cfgpath, sizeof g_cfgpath, "nema.conf");
    l = getenv("LC_ALL");
    if (!l || !*l) l = getenv("LANGUAGE");
    if (!l || !*l) l = getenv("LANG");
    if (l && istarts(l, "ar")) scpy(g_lang, sizeof g_lang, "ar");
}
static void cfg_load(void) {
    FILE *f = fopen(g_cfgpath, "r"); char line[160];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *eq; rtrim(line);
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq++ = 0;
        if (!strcmp(line, "lang") && choice_ok("ar|en", eq)) scpy(g_lang, sizeof g_lang, eq);
        else if (!strcmp(line, "accent") && choice_ok("blue|teal|green|violet|rose|orange", eq)) scpy(g_accent, sizeof g_accent, eq);
        else if (!strcmp(line, "mode") && choice_ok("auto|light|dark", eq)) scpy(g_mode, sizeof g_mode, eq);
    }
    fclose(f);
}
static int cfg_save(void) {
    FILE *f;
    mkdir_p(g_cfgpath);
    f = fopen(g_cfgpath, "w");
    if (!f) return -1;
    fprintf(f, "lang=%s\naccent=%s\nmode=%s\n", g_lang, g_accent, g_mode);
    fclose(f);
    return 0;
}
static int nema_lang_get(char *o, size_t n) { scpy(o, n, g_lang); return 0; }
static int nema_lang_set(const char *v) { scpy(g_lang, sizeof g_lang, v); return cfg_save(); }
static int nema_accent_get(char *o, size_t n) { scpy(o, n, g_accent); return 0; }
static int nema_accent_set(const char *v) { scpy(g_accent, sizeof g_accent, v); return cfg_save(); }
static int nema_mode_get(char *o, size_t n) { scpy(o, n, g_mode); return 0; }
static int nema_mode_set(const char *v) { scpy(g_mode, sizeof g_mode, v); return cfg_save(); }

/* ====================================================================== */
/*  Backends                                                               */
/*  get(): writes a normalized value, returns 0.  set(): value is already  */
/*  validated, returns 0 on success.                                       */
/* ====================================================================== */

/* gsettings helpers: schema/key/value are always compile-time constants */
static int gs_get(const char *schema, const char *key, char *o, size_t n) {
    char c[256]; snprintf(c, sizeof c, "gsettings get %s %s", schema, key);
    return (run_cmd(c, o, n) == 0 && o[0]) ? 0 : -1;
}
static int gs_set(const char *schema, const char *key, const char *val) {
    char c[300]; snprintf(c, sizeof c, "gsettings set %s %s '%s'", schema, key, val);
    return ok_cmd(c);
}

/* ---- audio: PipeWire (wpctl) -> PulseAudio (pactl) -> ALSA (amixer) ---- */
static int plat_vol_get(char *o, size_t n) {
    char b[512]; const char *p; int v;
    if (run_cmd("wpctl get-volume @DEFAULT_AUDIO_SINK@", b, sizeof b) == 0 && (p = strstr(b, "Volume:")) != NULL) {
        snprintf(o, n, "%d", (int)(atof(p + 7) * 100.0 + 0.5)); return 0;
    }
    if (run_cmd("pactl get-sink-volume @DEFAULT_SINK@", b, sizeof b) == 0 && (v = pct_scan(b)) >= 0) { snprintf(o, n, "%d", v); return 0; }
    if (run_cmd("amixer sget Master", b, sizeof b) == 0 && (v = pct_scan(b)) >= 0) { snprintf(o, n, "%d", v); return 0; }
    return -1;
}
static int plat_vol_set(const char *v) {
    char c[300]; int x = atoi(v);
    snprintf(c, sizeof c, "wpctl set-volume @DEFAULT_AUDIO_SINK@ %d%% || pactl set-sink-volume @DEFAULT_SINK@ %d%% || amixer -q sset Master %d%%", x, x, x);
    return ok_cmd(c) ? 0 : -1;
}
static int plat_mute_get(char *o, size_t n) {
    char b[512];
    if (run_cmd("wpctl get-volume @DEFAULT_AUDIO_SINK@", b, sizeof b) == 0 && strstr(b, "Volume:")) {
        scpy(o, n, strstr(b, "[MUTED]") ? "1" : "0"); return 0;
    }
    if (run_cmd("pactl get-sink-mute @DEFAULT_SINK@", b, sizeof b) == 0 && has_ci(b, "mute")) {
        scpy(o, n, has_ci(b, "yes") ? "1" : "0"); return 0;
    }
    if (run_cmd("amixer sget Master", b, sizeof b) == 0 && (strstr(b, "[on]") || strstr(b, "[off]"))) {
        scpy(o, n, strstr(b, "[off]") ? "1" : "0"); return 0;
    }
    return -1;
}
static int plat_mute_set(const char *v) {
    char c[300]; int m = atoi(v);
    snprintf(c, sizeof c, "wpctl set-mute @DEFAULT_AUDIO_SINK@ %d || pactl set-sink-mute @DEFAULT_SINK@ %d || amixer -q sset Master %s", m, m, m ? "mute" : "unmute");
    return ok_cmd(c) ? 0 : -1;
}

/* ---- brightness: brightnessctl -> desktop D-Bus -> sysfs -> xbacklight ---- */
static int sysfs_backlight(char *dir, size_t n) {
    DIR *d = opendir("/sys/class/backlight"); struct dirent *e;
    if (!d) return -1;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        snprintf(dir, n, "/sys/class/backlight/%s", e->d_name);
        closedir(d);
        return 0;
    }
    closedir(d);
    return -1;
}
#define KDE_BRI "gdbus call --session --dest org.kde.Solid.PowerManagement --object-path /org/kde/Solid/PowerManagement/Actions/BrightnessControl --method org.kde.Solid.PowerManagement.Actions.BrightnessControl."
#define GNOME_BRI "gdbus call --session --dest org.gnome.SettingsDaemon.Power --object-path /org/gnome/SettingsDaemon/Power --method org.freedesktop.DBus.Properties."
static int plat_bri_get(char *o, size_t n) {
    char b[256], dir[300], p[360], cur[32], mx[32]; int v; long c, m;
    if (run_cmd("brightnessctl -m -c backlight", b, sizeof b) == 0 && (v = pct_scan(b)) >= 0) { snprintf(o, n, "%d", v); return 0; }
    if (g_de == DE_GNOME || g_de == DE_CINNAMON) {
        if (run_cmd(GNOME_BRI "Get org.gnome.SettingsDaemon.Power.Screen Brightness", b, sizeof b) == 0 && strchr(b, '<')) {
            v = (int)first_int(strchr(b, '<')); if (v >= 0) { snprintf(o, n, "%d", v); return 0; }
        }
    }
    if (g_de == DE_KDE) {
        if (run_cmd(KDE_BRI "brightness", b, sizeof b) == 0 && (c = first_int(b)) >= 0 &&
            run_cmd(KDE_BRI "brightnessMax", b, sizeof b) == 0 && (m = first_int(b)) > 0) {
            snprintf(o, n, "%d", (int)(c * 100.0 / m + 0.5)); return 0;
        }
    }
    if (sysfs_backlight(dir, sizeof dir) == 0) {
        snprintf(p, sizeof p, "%s/brightness", dir);
        if (read_file(p, cur, sizeof cur)) return -1;
        snprintf(p, sizeof p, "%s/max_brightness", dir);
        if (read_file(p, mx, sizeof mx) || atoi(mx) <= 0) return -1;
        snprintf(o, n, "%d", (int)((atof(cur) * 100.0) / atof(mx) + 0.5));
        return 0;
    }
    return -1;
}
static int plat_bri_set(const char *v) {
    char c[512], dir[300], p[360], mx[32], b[64]; int x = atoi(v); long m;
    snprintf(c, sizeof c, "brightnessctl -q -c backlight set %d%%", x);
    if (ok_cmd(c)) return 0;
    if (g_de == DE_GNOME || g_de == DE_CINNAMON) {
        snprintf(c, sizeof c, GNOME_BRI "Set org.gnome.SettingsDaemon.Power.Screen Brightness '<int32 %d>'", x);
        if (ok_cmd(c)) return 0;
    }
    if (g_de == DE_KDE && run_cmd(KDE_BRI "brightnessMax", b, sizeof b) == 0 && (m = first_int(b)) > 0) {
        snprintf(c, sizeof c, KDE_BRI "setBrightness %ld", (long)(m * x / 100.0 + 0.5));
        if (ok_cmd(c)) return 0;
    }
    if (sysfs_backlight(dir, sizeof dir) == 0) {
        snprintf(p, sizeof p, "%s/max_brightness", dir);
        if (read_file(p, mx, sizeof mx) == 0 && atoi(mx) > 0) {
            FILE *f; snprintf(p, sizeof p, "%s/brightness", dir);
            f = fopen(p, "w");
            if (f) { fprintf(f, "%d\n", (int)(atof(mx) * x / 100.0 + 0.5)); if (fclose(f) == 0) return 0; }
        }
    }
    snprintf(c, sizeof c, "xbacklight -set %d || light -S %d", x, x);
    return ok_cmd(c) ? 0 : -1;
}

/* ---- light / dark theme, per desktop environment ---- */
static int plat_theme_get(char *o, size_t n) {
    char b[200];
    if (g_de == DE_KDE &&
        ((run_cmd("kreadconfig6 --file kdeglobals --group General --key ColorScheme", b, sizeof b) == 0 && b[0]) ||
         (run_cmd("kreadconfig5 --file kdeglobals --group General --key ColorScheme", b, sizeof b) == 0 && b[0]))) {
        scpy(o, n, has_ci(b, "dark") ? "dark" : "light"); return 0;
    }
    if (g_de == DE_XFCE && run_cmd("xfconf-query -c xsettings -p /Net/ThemeName", b, sizeof b) == 0 && b[0]) {
        scpy(o, n, has_ci(b, "dark") ? "dark" : "light"); return 0;
    }
    if (g_de == DE_CINNAMON && gs_get("org.cinnamon.desktop.interface", "gtk-theme", b, sizeof b) == 0) {
        scpy(o, n, has_ci(b, "dark") ? "dark" : "light"); return 0;
    }
    if (g_de == DE_MATE && gs_get("org.mate.interface", "gtk-theme", b, sizeof b) == 0) {
        scpy(o, n, has_ci(b, "dark") ? "dark" : "light"); return 0;
    }
    if (gs_get("org.gnome.desktop.interface", "color-scheme", b, sizeof b) == 0 && has_ci(b, "dark")) { scpy(o, n, "dark"); return 0; }
    if (gs_get("org.gnome.desktop.interface", "gtk-theme", b, sizeof b) == 0) { scpy(o, n, has_ci(b, "dark") ? "dark" : "light"); return 0; }
    if (gs_get("org.gnome.desktop.interface", "color-scheme", b, sizeof b) == 0) { scpy(o, n, "light"); return 0; }
    return -1;
}
static int plat_theme_set(const char *v) {
    int dark = strcmp(v, "dark") == 0, ok = 0;
    switch (g_de) {
    case DE_KDE:
        ok |= ok_cmd(dark ? "plasma-apply-colorscheme BreezeDark || lookandfeeltool -a org.kde.breezedark.desktop"
                          : "plasma-apply-colorscheme BreezeLight || lookandfeeltool -a org.kde.breeze.desktop");
        break;
    case DE_XFCE:
        ok |= ok_cmd(dark ? "xfconf-query -c xsettings -p /Net/ThemeName -s Adwaita-dark"
                          : "xfconf-query -c xsettings -p /Net/ThemeName -s Adwaita");
        break;
    case DE_CINNAMON:
        ok |= gs_set("org.cinnamon.desktop.interface", "gtk-theme", dark ? "Mint-Y-Dark" : "Mint-Y");
        break;
    case DE_MATE:
        ok |= gs_set("org.mate.interface", "gtk-theme", dark ? "Adwaita-dark" : "Adwaita");
        break;
    default: break;
    }
    /* GNOME-family + GTK4/libadwaita apps + xdg-desktop-portal consumers */
    ok |= gs_set("org.gnome.desktop.interface", "color-scheme", dark ? "prefer-dark" : "prefer-light");
    return ok ? 0 : -1;
}

/* ---- night light ---- */
static int plat_night_get(char *o, size_t n) {
    char b[64];
    if (g_de == DE_KDE) {
        if (run_cmd("kreadconfig6 --file kwinrc --group NightColor --key Active --default false || kreadconfig5 --file kwinrc --group NightColor --key Active --default false", b, sizeof b) == 0 && b[0]) {
            scpy(o, n, strcmp(b, "true") == 0 ? "1" : "0"); return 0;
        }
        return -1;
    }
    if (g_de == DE_CINNAMON) {
        if (gs_get("org.cinnamon.settings-daemon.plugins.color", "night-light-enabled", b, sizeof b) == 0) { scpy(o, n, strcmp(b, "true") == 0 ? "1" : "0"); return 0; }
        return -1;
    }
    if (gs_get("org.gnome.settings-daemon.plugins.color", "night-light-enabled", b, sizeof b) == 0) { scpy(o, n, strcmp(b, "true") == 0 ? "1" : "0"); return 0; }
    return -1;
}
static int plat_night_set(const char *v) {
    int on = atoi(v);
    if (g_de == DE_KDE) {
        char c[400];
        snprintf(c, sizeof c, "{ kwriteconfig6 --file kwinrc --group NightColor --key Active %s || kwriteconfig5 --file kwinrc --group NightColor --key Active %s; } && "
                 "{ gdbus call --session --dest org.kde.KWin --object-path /KWin --method org.kde.KWin.reconfigure || qdbus org.kde.KWin /KWin reconfigure; }",
                 on ? "true" : "false", on ? "true" : "false");
        return ok_cmd(c) ? 0 : -1;
    }
    if (g_de == DE_CINNAMON) return gs_set("org.cinnamon.settings-daemon.plugins.color", "night-light-enabled", on ? "true" : "false") ? 0 : -1;
    return gs_set("org.gnome.settings-daemon.plugins.color", "night-light-enabled", on ? "true" : "false") ? 0 : -1;
}

/* ---- Do not disturb (GNOME-family / Cinnamon / KDE) ---- */
static int plat_dnd_get(char *o, size_t n) {
    char b[64];
    if (g_de == DE_CINNAMON) {
        if (gs_get("org.cinnamon.desktop.notifications", "display-notifications", b, sizeof b) == 0) { scpy(o, n, strcmp(b, "true") == 0 ? "0" : "1"); return 0; }
        return -1;
    }
    if (g_de == DE_GNOME) {
        if (gs_get("org.gnome.desktop.notifications", "show-banners", b, sizeof b) == 0) { scpy(o, n, strcmp(b, "true") == 0 ? "0" : "1"); return 0; }
    }
    return -1;
}
static int plat_dnd_set(const char *v) {
    const char *val = atoi(v) ? "false" : "true"; /* DND on => banners off */
    if (g_de == DE_CINNAMON) return gs_set("org.cinnamon.desktop.notifications", "display-notifications", val) ? 0 : -1;
    return gs_set("org.gnome.desktop.notifications", "show-banners", val) ? 0 : -1;
}

/* ---- radios: NetworkManager / BlueZ, with rfkill fallback ---- */
static int rfkill_get(const char *cmd, char *o, size_t n) {
    char b[1024], line[64]; const char *p, *e; size_t l;
    if (run_cmd(cmd, b, sizeof b) != 0 || !(p = strstr(b, "Soft blocked:"))) return -1;
    e = strchr(p, '\n'); l = e ? (size_t)(e - p) : strlen(p);
    if (l >= sizeof line) l = sizeof line - 1;
    memcpy(line, p, l); line[l] = 0;
    scpy(o, n, has_ci(line, "yes") ? "0" : "1"); /* soft-blocked => radio off */
    return 0;
}
static int plat_wifi_get(char *o, size_t n) {
    char b[64];
    if (run_cmd("nmcli radio wifi", b, sizeof b) == 0 && b[0]) { scpy(o, n, has_ci(b, "enabled") ? "1" : "0"); return 0; }
    return rfkill_get("rfkill list wifi", o, n);
}
static int plat_wifi_set(const char *v) {
    return ok_cmd(atoi(v) ? "nmcli radio wifi on || rfkill unblock wifi" : "nmcli radio wifi off || rfkill block wifi") ? 0 : -1;
}
static int plat_bt_get(char *o, size_t n) {
    char b[1024];
    if (run_cmd("bluetoothctl show", b, sizeof b) == 0 && strstr(b, "Powered:")) { scpy(o, n, has_ci(b, "powered: yes") ? "1" : "0"); return 0; }
    return rfkill_get("rfkill list bluetooth", o, n);
}
static int plat_bt_set(const char *v) {
    return ok_cmd(atoi(v) ? "rfkill unblock bluetooth; bluetoothctl power on || rfkill unblock bluetooth" : "bluetoothctl power off || rfkill block bluetooth") ? 0 : -1;
}

/* ---- actions ---- */
static int plat_lock(void) {
    return ok_cmd("loginctl lock-session || xdg-screensaver lock || "
                  "gdbus call --session --dest org.freedesktop.ScreenSaver --object-path /ScreenSaver --method org.freedesktop.ScreenSaver.Lock || "
                  "cinnamon-screensaver-command -l || mate-screensaver-command -l || xflock4 || light-locker-command -l || dm-tool lock") ? 0 : -1;
}
static int plat_sleep(void) { return ok_cmd("systemctl suspend || loginctl suspend") ? 0 : -1; }

/* ====================================================================== */
/*  Settings registry                                                      */
/* ====================================================================== */

typedef int (*getf)(char *, size_t);
typedef int (*setf)(const char *);
typedef struct {
    const char *key, *type; int min, max; const char *choices, *hint; getf get; setf set;
} Setting;

static const Setting SET[] = {
    {"volume",      "range",  0, 100, NULL,         "wpctl / pactl / amixer",                 plat_vol_get,   plat_vol_set},
    {"mute",        "bool",   0, 1,   NULL,         "wpctl / pactl / amixer",                 plat_mute_get,  plat_mute_set},
    {"brightness",  "range",  1, 100, NULL,         "brightnessctl (recommended)",            plat_bri_get,   plat_bri_set},
    {"theme",       "choice", 0, 0,   "light|dark", "gsettings / kwriteconfig / xfconf-query", plat_theme_get, plat_theme_set},
    {"nightlight",  "bool",   0, 1,   NULL,         "GNOME, Cinnamon or KDE",                 plat_night_get, plat_night_set},
    {"dnd",         "bool",   0, 1,   NULL,         "GNOME or Cinnamon",                      plat_dnd_get,   plat_dnd_set},
    {"wifi",        "bool",   0, 1,   NULL,         "nmcli / rfkill",                         plat_wifi_get,  plat_wifi_set},
    {"bluetooth",   "bool",   0, 1,   NULL,         "bluetoothctl / rfkill",                  plat_bt_get,    plat_bt_set},
    {"nema.lang",   "choice", 0, 0,   "ar|en",      "",                                       nema_lang_get,  nema_lang_set},
    {"nema.accent", "choice", 0, 0,   "blue|teal|green|violet|rose|orange", "",               nema_accent_get, nema_accent_set},
    {"nema.mode",   "choice", 0, 0,   "auto|light|dark", "",                                  nema_mode_get,  nema_mode_set},
};
#define NSET ((int)(sizeof SET / sizeof SET[0]))

typedef struct { char val[64]; int ok; time_t t; int init; } Cache;
static Cache g_cache[NSET];

static int find_setting(const char *key) {
    int i;
    for (i = 0; i < NSET; i++) if (!strcmp(SET[i].key, key)) return i;
    return -1;
}

/* caller holds g_lock */
static int setting_get_locked(int i, char *out, size_t n, int use_cache) {
    Cache *c = &g_cache[i];
    if (!SET[i].get) return -1;
    if (use_cache && c->init && time(NULL) - c->t < 2) {
        if (!c->ok) return -1;
        scpy(out, n, c->val); return 0;
    }
    out[0] = 0;
    c->ok = (SET[i].get(out, n) == 0 && out[0]);
    c->init = 1; c->t = time(NULL);
    if (c->ok) scpy(c->val, sizeof c->val, out);
    return c->ok ? 0 : -1;
}

static int validate(const Setting *s, const char *in, char *out, size_t n) {
    size_t i, l = strlen(in);
    if (!strcmp(s->type, "range")) {
        int v;
        if (!l || l > 4) return -1;
        for (i = 0; i < l; i++) if (!isdigit((unsigned char)in[i])) return -1;
        v = atoi(in);
        if (v < s->min || v > s->max) return -1;
        snprintf(out, n, "%d", v); return 0;
    }
    if (!strcmp(s->type, "bool")) {
        if (!strcmp(in, "1") || ieq(in, "true") || ieq(in, "on") || ieq(in, "yes")) { scpy(out, n, "1"); return 0; }
        if (!strcmp(in, "0") || ieq(in, "false") || ieq(in, "off") || ieq(in, "no")) { scpy(out, n, "0"); return 0; }
        return -1;
    }
    if (!choice_ok(s->choices, in)) return -1;
    scpy(out, n, in); return 0;
}

/* 0 ok, 1 unknown key, 2 invalid value, 3 unsupported, 4 failed */
static int setting_set(const char *key, const char *val, char *newval, size_t n) {
    int i = find_setting(key), rc; char norm[64], cur[64];
    if (i < 0) return 1;
    if (validate(&SET[i], val, norm, sizeof norm)) return 2;
    if (!SET[i].set) return 3;
    NLOCK(&g_lock);
    rc = SET[i].set(norm);
    g_cache[i].init = 0;
    if (rc == 0) {
        if (setting_get_locked(i, cur, sizeof cur, 0) == 0) scpy(newval, n, cur);
        else scpy(newval, n, norm);
    }
    NUNLOCK(&g_lock);
    return rc == 0 ? 0 : 4;
}
static const char *set_err(int code) {
    switch (code) {
        case 1: return "unknown setting";
        case 2: return "invalid value";
        case 3: return "not supported on this system";
        default: return "operation failed (missing tool or permission)";
    }
}
static void json_value(Buf *b, const Setting *s, const char *v) {
    if (!strcmp(s->type, "choice")) b_json(b, v); else b_add(b, v);
}
static void state_json(Buf *b) {
    int i;
    b_add(b, "{");
    for (i = 0; i < NSET; i++) {
        const Setting *s = &SET[i]; char v[64]; int ok;
        NLOCK(&g_lock);
        ok = setting_get_locked(i, v, sizeof v, 1) == 0;
        NUNLOCK(&g_lock);
        if (i) b_add(b, ",");
        b_json(b, s->key);
        b_addf(b, ":{\"type\":\"%s\",\"min\":%d,\"max\":%d,", s->type, s->min, s->max);
        b_add(b, "\"hint\":"); b_json(b, s->hint); b_add(b, ",");
        if (s->choices) { b_add(b, "\"choices\":"); b_json(b, s->choices); b_add(b, ","); }
        b_addf(b, "\"supported\":%s,\"writable\":%s,\"value\":", ok ? "true" : "false", (ok && s->set) ? "true" : "false");
        if (ok) json_value(b, s, v); else b_add(b, "null");
        b_add(b, "}");
    }
    b_add(b, "}");
}

/* ====================================================================== */
/*  System information + tool detection                                    */
/* ====================================================================== */

static const char *TOOLS[] = {"wpctl", "pactl", "amixer", "brightnessctl", "gsettings", "kreadconfig6", "kreadconfig5",
                              "xfconf-query", "nmcli", "bluetoothctl", "rfkill", "loginctl", "gdbus", NULL};
static int g_tool_have[16], g_tools_done = 0;
static void tools_probe(void) {
    int i;
    NLOCK(&g_lock);
    if (!g_tools_done) {
        for (i = 0; TOOLS[i]; i++) {
            char c[96]; snprintf(c, sizeof c, "command -v %s", TOOLS[i]);
            g_tool_have[i] = ok_cmd(c);
        }
        g_tools_done = 1;
    }
    NUNLOCK(&g_lock);
}

static void info_json(Buf *b) {
    char os_name[160] = "", kernel[160] = "", arch[40] = "", host[128] = "", user[96] = "", tmp[512], line[512];
    long cpus; double ram_total = -1, ram_free = -1, disk_total = -1, disk_free = -1;
    long long uptime = -1; int bat = -1, charging = 0, i, first = 1;
    time_t now = time(NULL); struct tm *lt = localtime(&now); char tbuf[64] = "";
    struct utsname u; struct statvfs sv; long pages, psz; FILE *f; DIR *d; struct ifaddrs *ifa, *p;

    if (lt) strftime(tbuf, sizeof tbuf, "%Y-%m-%d %H:%M", lt);
    if (uname(&u) == 0) {
        scpy(arch, sizeof arch, u.machine);
        snprintf(kernel, sizeof kernel, "%s %s", u.sysname, u.release);
        scpy(os_name, sizeof os_name, u.sysname);
    }
    gethostname(host, sizeof host);
    scpy(user, sizeof user, getenv("USER") ? getenv("USER") : (getenv("LOGNAME") ? getenv("LOGNAME") : ""));
    cpus = sysconf(_SC_NPROCESSORS_ONLN);
    pages = sysconf(_SC_PHYS_PAGES); psz = sysconf(_SC_PAGESIZE);
    if (pages > 0 && psz > 0) ram_total = (double)pages * (double)psz;
    if (statvfs("/", &sv) == 0) { disk_total = (double)sv.f_blocks * (double)sv.f_frsize; disk_free = (double)sv.f_bavail * (double)sv.f_frsize; }
    f = fopen("/etc/os-release", "r");
    if (f) {
        while (fgets(line, sizeof line, f))
            if (!strncmp(line, "PRETTY_NAME=", 12)) {
                char *v = line + 12; rtrim(v);
                if (*v == '"') { v++; if (strlen(v) && v[strlen(v) - 1] == '"') v[strlen(v) - 1] = 0; }
                scpy(os_name, sizeof os_name, v);
            }
        fclose(f);
    }
    f = fopen("/proc/meminfo", "r");
    if (f) {
        while (fgets(line, sizeof line, f))
            if (!strncmp(line, "MemAvailable:", 13)) ram_free = atof(line + 13) * 1024.0;
        fclose(f);
    }
    if (read_file("/proc/uptime", tmp, sizeof tmp) == 0) uptime = (long long)atof(tmp);
    d = opendir("/sys/class/power_supply");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (strncmp(e->d_name, "BAT", 3)) continue;
            snprintf(line, sizeof line, "/sys/class/power_supply/%s/capacity", e->d_name);
            if (read_file(line, tmp, sizeof tmp) == 0) bat = atoi(tmp);
            snprintf(line, sizeof line, "/sys/class/power_supply/%s/status", e->d_name);
            if (read_file(line, tmp, sizeof tmp) == 0) charging = (!strcmp(tmp, "Charging") || !strcmp(tmp, "Full"));
            break;
        }
        closedir(d);
    }
    tools_probe();

    b_add(b, "{\"version\":\""); b_add(b, NEMA_VERSION); b_add(b, "\"");
    b_add(b, ",\"os\":"); b_json(b, os_name);
    b_add(b, ",\"kernel\":"); b_json(b, kernel);
    b_add(b, ",\"arch\":"); b_json(b, arch);
    b_add(b, ",\"host\":"); b_json(b, host);
    b_add(b, ",\"user\":"); b_json(b, user);
    b_add(b, ",\"desktop\":"); b_json(b, g_de_name);
    b_add(b, ",\"session\":"); b_json(b, g_session);
    b_add(b, ",\"time\":"); b_json(b, tbuf);
    b_addf(b, ",\"cpus\":%ld", cpus);
    b_addf(b, ",\"ram_total\":%.0f,\"ram_free\":%.0f", ram_total, ram_free);
    b_addf(b, ",\"disk_total\":%.0f,\"disk_free\":%.0f", disk_total, disk_free);
    b_addf(b, ",\"uptime\":%lld,\"battery\":%d,\"charging\":%s", uptime, bat, charging ? "true" : "false");
    b_add(b, ",\"tools\":{");
    for (i = 0; TOOLS[i]; i++) b_addf(b, "%s\"%s\":%s", i ? "," : "", TOOLS[i], g_tool_have[i] ? "true" : "false");
    b_add(b, "},\"ips\":[");
    if (getifaddrs(&ifa) == 0) {
        for (p = ifa; p; p = p->ifa_next) {
            char ip[64];
            if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET || (p->ifa_flags & IFF_LOOPBACK)) continue;
            if (!inet_ntop(AF_INET, &((struct sockaddr_in *)p->ifa_addr)->sin_addr, ip, sizeof ip)) continue;
            if (!first) b_add(b, ",");
            first = 0;
            b_add(b, "{\"if\":"); b_json(b, p->ifa_name); b_add(b, ",\"ip\":"); b_json(b, ip); b_add(b, "}");
        }
        freeifaddrs(ifa);
    }
    b_add(b, "]}");
}

/* ====================================================================== */
/*  Opening the UI                                                         */
/* ====================================================================== */

static void open_ui(const char *url, const char *mode) {
    char c[1200];
    if (!strcmp(mode, "none")) return;
    if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) {
        printf("No graphical session detected. Open the URL above in a browser.\n");
        return;
    }
    if (!strcmp(mode, "app"))
        snprintf(c, sizeof c, "for b in google-chrome google-chrome-stable chromium chromium-browser microsoft-edge microsoft-edge-stable brave-browser vivaldi; do "
                 "if command -v $b >/dev/null 2>&1; then $b --app=\"%s\" & exit 0; fi; done; xdg-open \"%s\" || sensible-browser \"%s\"", url, url, url);
    else snprintf(c, sizeof c, "xdg-open \"%s\" || sensible-browser \"%s\"", url, url);
    run_detached(c);
}

/* --- built-in UI (generated from ui.html by make_nema.py) --- */
static const char *const UI_LINES[] = {
    "<!doctype html>\n",
    "<html lang=\"en\" dir=\"ltr\">\n",
    "<head>\n",
    "<meta charset=\"utf-8\">\n",
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n",
    "<title>Nema Settings</title>\n",
    "<link rel=\"icon\" href=\"data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'%3E%3Crect width='32' height='32' rx='8' fill='%232f6fed'/%3E%3Cpath d='M9 23V9l14 14V9' fill='none' stroke='white' stroke-width='3' stroke-linecap='round' stroke-linejoin='round'/%3E%3C/svg%3E\">\n",
    "<style>\n",
    ":root{--bg:#f3f4f7;--card:#fff;--tx:#161a21;--mut:#697386;--line:#e3e6ec;--acc:#2f6fed;--r:14px;--sh:0 1px 2px rgba(20,30,50,.05),0 6px 20px rgba(20,30,50,.05)}\n",
    "[data-theme=dark]{--bg:#12151b;--card:#1b1f27;--tx:#eef1f6;--mut:#9aa4b5;--line:#2a303b;--sh:0 1px 2px rgba(0,0,0,.4)}\n",
    "[data-acc=teal]{--acc:#0e9f9d}[data-acc=green]{--acc:#1f9d55}[data-acc=violet]{--acc:#7c5cf0}[data-acc=rose]{--acc:#e1457a}[data-acc=orange]{--acc:#e8751a}\n",
    "*{box-sizing:border-box}\n",
    "body{margin:0;background:var(--bg);color:var(--tx);font:15px/1.5 system-ui,-apple-system,\"Segoe UI\",Roboto,\"Noto Sans\",\"Noto Sans Arabic\",sans-serif;display:flex;min-height:100vh}\n",
    "aside{width:250px;flex:none;padding:18px 14px;border-inline-end:1px solid var(--line);position:sticky;top:0;height:100vh;display:flex;flex-direction:column;gap:6px;overflow:auto}\n",
    ".brand{display:flex;align-items:center;gap:10px;font-weight:700;font-size:17px;padding:4px 8px 12px}\n",
    ".logo{width:30px;height:30px;border-radius:9px;background:var(--acc);display:grid;place-items:center;color:#fff}\n",
    "#q{width:100%;padding:9px 12px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--tx);font:inherit;margin-bottom:8px}\n",
    "#q:focus,button:focus-visible,input:focus-visible{outline:2px solid var(--acc);outline-offset:1px}\n",
    "nav button{display:flex;align-items:center;gap:12px;width:100%;padding:10px 12px;border:0;background:none;color:var(--tx);font:inherit;border-radius:10px;cursor:pointer;text-align:start}\n",
    "nav button:hover{background:color-mix(in srgb,var(--acc) 8%,transparent)}\n",
    "nav button.on{background:color-mix(in srgb,var(--acc) 14%,transparent);color:var(--acc);font-weight:600}\n",
    "svg.i{width:20px;height:20px;fill:none;stroke:currentColor;stroke-width:1.8;stroke-linecap:round;stroke-linejoin:round;flex:none}\n",
    "main{flex:1;padding:28px clamp(16px,4vw,48px);max-width:900px}\n",
    "h1{font-size:26px;margin:0 0 18px}\n",
    "h2{font-size:13px;color:var(--mut);text-transform:uppercase;letter-spacing:.06em;margin:26px 0 10px}\n",
    ".card{background:var(--card);border-radius:var(--r);box-shadow:var(--sh);border:1px solid var(--line)}\n",
    ".row{display:flex;align-items:center;justify-content:space-between;gap:18px;padding:16px 18px;border-bottom:1px solid var(--line)}\n",
    ".row:last-child{border-bottom:0}\n",
    ".row .l{min-width:0}.row .l b{font-weight:600;display:block}.row .l span{color:var(--mut);font-size:13px}\n",
    ".row.off{opacity:.55}.na{font-size:12px;color:var(--mut);display:block}\n",
    ".rng{display:flex;align-items:center;gap:12px;width:min(320px,50%)}.rng b{min-width:44px;text-align:end;font-variant-numeric:tabular-nums}\n",
    "input[type=range]{flex:1;accent-color:var(--acc);height:28px}\n",
    ".sw{position:relative;display:inline-block;width:46px;height:26px;flex:none}\n",
    ".sw input{opacity:0;position:absolute;inset:0;width:100%;height:100%;margin:0;cursor:pointer;z-index:1}\n",
    ".sw i{position:absolute;inset:0;background:#b8bfcc;border-radius:99px;transition:.2s}\n",
    ".sw i::after{content:\"\";position:absolute;top:3px;inset-inline-start:3px;width:20px;height:20px;border-radius:50%;background:#fff;transition:.2s;box-shadow:0 1px 3px rgba(0,0,0,.3)}\n",
    ".sw input:checked+i{background:var(--acc)}.sw input:checked+i::after{inset-inline-start:23px}\n",
    ".sw input:focus-visible+i{outline:2px solid var(--acc);outline-offset:2px}\n",
    ".seg{display:inline-flex;background:color-mix(in srgb,var(--mut) 14%,transparent);border-radius:10px;padding:3px;gap:2px;flex-wrap:wrap}\n",
    ".seg button{border:0;background:none;color:var(--tx);padding:6px 14px;border-radius:8px;font:inherit;cursor:pointer}\n",
    ".seg button.on{background:var(--card);box-shadow:var(--sh);font-weight:600}\n",
    ".sw-c{display:flex;gap:10px;flex-wrap:wrap}.sw-c button{width:28px;height:28px;border-radius:50%;border:3px solid var(--card);box-shadow:0 0 0 1px var(--line);cursor:pointer}\n",
    ".sw-c button.on{box-shadow:0 0 0 2px var(--tx)}\n",
    ".hero{padding:22px;display:flex;gap:18px;align-items:center;margin-bottom:18px;background:linear-gradient(135deg,var(--acc),color-mix(in srgb,var(--acc) 55%,#000));color:#fff;border:0}\n",
    ".hero h1{margin:0;font-size:24px}.hero p{margin:2px 0 0;opacity:.85}\n",
    ".tiles{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:12px}\n",
    ".tile{display:flex;flex-direction:column;gap:10px;align-items:flex-start;padding:14px;border-radius:var(--r);border:1px solid var(--line);background:var(--card);color:var(--tx);font:inherit;cursor:pointer;text-align:start;box-shadow:var(--sh)}\n",
    ".tile.on{background:var(--acc);color:#fff;border-color:transparent}.tile small{opacity:.75}.tile:disabled{opacity:.45;cursor:not-allowed}\n",
    ".stats{display:grid;grid-template-columns:repeat(auto-fit,minmax(190px,1fr));gap:12px}\n",
    ".stat{padding:16px}.stat small{color:var(--mut)}.stat b{display:block;font-size:20px;margin:2px 0 8px}\n",
    ".bar{height:6px;border-radius:9px;background:color-mix(in srgb,var(--mut) 20%,transparent);overflow:hidden}.bar i{display:block;height:100%;background:var(--acc);border-radius:9px}\n",
    "table{width:100%;border-collapse:collapse}td{padding:12px 18px;border-bottom:1px solid var(--line)}tr:last-child td{border-bottom:0}td:first-child{color:var(--mut);width:36%}\n",
    ".chips{display:flex;flex-wrap:wrap;gap:8px;padding:16px 18px}.chip{padding:3px 11px;border-radius:99px;font-size:13px;border:1px solid var(--line)}.chip.ok{color:#1f9d55;border-color:currentColor}.chip.no{color:var(--mut)}\n",
    ".btn{padding:10px 18px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--tx);font:inherit;cursor:pointer}.btn:hover{border-color:var(--acc)}.btn.pri{background:var(--acc);color:#fff;border-color:transparent}\n",
    ".btns{display:flex;gap:10px;flex-wrap:wrap;padding:16px 18px}\n",
    "#toast{position:fixed;bottom:22px;inset-inline-start:50%;transform:translateX(-50%) translateY(30px);background:#1c2230;color:#fff;padding:10px 18px;border-radius:99px;opacity:0;transition:.25s;pointer-events:none;z-index:9}\n",
    "#toast.s{opacity:1;transform:translateX(-50%) translateY(0)}#toast.e{background:#c0392b}\n",
    ".empty{color:var(--mut);padding:30px;text-align:center}\n",
    "@media(max-width:760px){body{flex-direction:column}aside{width:auto;height:auto;position:static;border-inline-end:0;border-bottom:1px solid var(--line)}nav{display:flex;overflow:auto;gap:4px}nav button{width:auto;white-space:nowrap}.rng{width:45%}}\n",
    "@media(prefers-reduced-motion:reduce){*{transition:none!important}}\n",
    "</style>\n",
    "</head>\n",
    "<body>\n",
    "<aside>\n",
    "  <div class=\"brand\"><div class=\"logo\"><svg class=\"i\" viewBox=\"0 0 24 24\" style=\"stroke-width:2.6\"><path d=\"M6 19V5l12 14V5\"/></svg></div>Nema Settings</div>\n",
    "  <input id=\"q\" type=\"search\" autocomplete=\"off\">\n",
    "  <nav id=\"nav\"></nav>\n",
    "</aside>\n",
    "<main id=\"main\"></main>\n",
    "<div id=\"toast\" role=\"status\"></div>\n",
    "<script>\n",
    "\"use strict\";\n",
    "const TOKEN=\"__NEMA_TOKEN__\";\n",
    "const T={\n",
    "en:{search:\"Search settings\",home:\"Overview\",display:\"Display\",sound:\"Sound & alerts\",network:\"Network\",power:\"Power\",system:\"System\",appearance:\"Appearance\",about:\"About\",\n",
    "volume:\"Volume\",volume_d:\"Master output volume\",mute:\"Mute\",mute_d:\"Silence all sound output\",brightness:\"Brightness\",brightness_d:\"Screen backlight level\",\n",
    "theme:\"Color theme\",theme_d:\"Light or dark system appearance\",nightlight:\"Night light\",nightlight_d:\"Warmer colors in the evening\",\n",
    "dnd:\"Do not disturb\",dnd_d:\"Hide notification banners\",wifi:\"Wi-Fi\",wifi_d:\"Wireless network radio\",bluetooth:\"Bluetooth\",bluetooth_d:\"Bluetooth radio\",\n",
    "\"nema.lang\":\"Language\",\n",
    "\"nema.lang_d\":\"Interface language of Nema Settings\",\"nema.accent\":\"Accent color\",\"nema.accent_d\":\"Highlight color used by Nema\",\"nema.mode\":\"Nema appearance\",\"nema.mode_d\":\"Light, dark, or follow the browser\",\n",
    "light:\"Light\",dark:\"Dark\",auto:\"Auto\",ar:\"\330\247\331\204\330\271\330\261\330\250\331\212\330\251\",en:\"English\",blue:\"Blue\",teal:\"Teal\",green:\"Green\",violet:\"Violet\",rose:\"Rose\",orange:\"Orange\",\n",
    "on:\"On\",off:\"Off\",na:\"Not available here\",needs:\"Needs\",saved:\"Saved\",err:\"Failed\",quick:\"Quick settings\",levels:\"Levels\",\n",
    "battery:\"Battery\",ram:\"Memory\",disk:\"Disk\",uptime:\"Uptime\",nobat:\"No battery\",charging:\"charging\",\n",
    "os:\"System\",kernel:\"Kernel\",arch:\"Architecture\",host:\"Device name\",user:\"User\",desktop:\"Desktop\",session:\"Session\",cpus:\"CPU cores\",time:\"Local time\",\n",
    "tools:\"Detected tools\",ips:\"Network addresses\",none:\"None\",actions:\"Actions\",lock:\"Lock screen\",sleep:\"Suspend\",confirm_lock:\"Lock the screen now\?\",confirm_sleep:\"Suspend the computer now\?\",\n",
    "quit:\"Quit Nema\",bye:\"Nema Settings has stopped. You can close this tab.\",ver:\"Version\",about_t:\"A standalone settings center written in C. It talks to your desktop through its native tools, runs locally only, and needs no libraries.\",\n",
    "results:\"Search results\",noresults:\"No matching settings\",free:\"free\"},\n",
    "ar:{search:\"\330\247\330\250\330\255\330\253 \331\201\331\212 \330\247\331\204\330\245\330\271\330\257\330\247\330\257\330\247\330\252\",home:\"\331\206\330\270\330\261\330\251 \330\271\330\247\331\205\330\251\",display:\"\330\247\331\204\330\264\330\247\330\264\330\251\",sound:\"\330\247\331\204\330\265\331\210\330\252 \331\210\330\247\331\204\330\252\331\206\330\250\331\212\331\207\330\247\330\252\",network:\"\330\247\331\204\330\264\330\250\331\203\330\251\",power:\"\330\247\331\204\330\267\330\247\331\202\330\251\",system:\"\330\247\331\204\331\206\330\270\330\247\331\205\",appearance:\"\330\247\331\204\331\205\330\270\331\207\330\261\",about:\"\330\255\331\210\331\204\",\n",
    "volume:\"\331\205\330\263\330\252\331\210\331\211 \330\247\331\204\330\265\331\210\330\252\",volume_d:\"\331\205\330\263\330\252\331\210\331\211 \330\265\331\210\330\252 \330\247\331\204\330\245\330\256\330\261\330\247\330\254 \330\247\331\204\330\261\330\246\331\212\330\263\331\212\",mute:\"\331\203\330\252\331\205 \330\247\331\204\330\265\331\210\330\252\",mute_d:\"\330\245\331\212\331\202\330\247\331\201 \331\203\331\204 \331\205\330\256\330\261\330\254\330\247\330\252 \330\247\331\204\330\265\331\210\330\252\",brightness:\"\330\247\331\204\330\263\330\267\331\210\330\271\",brightness_d:\"\331\205\330\263\330\252\331\210\331\211 \330\245\330\266\330\247\330\241\330\251 \330\247\331\204\330\264\330\247\330\264\330\251\",\n",
    "theme:\"\330\263\331\205\330\251 \330\247\331\204\330\243\331\204\331\210\330\247\331\206\",theme_d:\"\331\205\330\270\331\207\330\261 \330\247\331\204\331\206\330\270\330\247\331\205 \331\201\330\247\330\252\330\255 \330\243\331\210 \330\257\330\247\331\203\331\206\",nightlight:\"\330\247\331\204\330\245\330\266\330\247\330\241\330\251 \330\247\331\204\331\204\331\212\331\204\331\212\330\251\",nightlight_d:\"\330\243\331\204\331\210\330\247\331\206 \330\243\330\257\331\201\330\243 \331\201\331\212 \330\247\331\204\331\205\330\263\330\247\330\241\",\n",
    "dnd:\"\330\271\330\257\331\205 \330\247\331\204\330\245\330\262\330\271\330\247\330\254\",dnd_d:\"\330\245\330\256\331\201\330\247\330\241 \330\245\330\264\330\271\330\247\330\261\330\247\330\252 \330\247\331\204\330\264\330\247\330\264\330\251 \330\247\331\204\331\205\331\206\330\250\330\253\331\202\330\251\",wifi:\"\330\247\331\204\331\210\330\247\331\212 \331\201\330\247\331\212\",wifi_d:\"\330\261\330\247\330\257\331\212\331\210 \330\247\331\204\330\264\330\250\331\203\330\251 \330\247\331\204\331\204\330\247\330\263\331\204\331\203\331\212\330\251\",bluetooth:\"\330\247\331\204\330\250\331\204\331\210\330\252\331\210\330\253\",bluetooth_d:\"\330\261\330\247\330\257\331\212\331\210 \330\247\331\204\330\250\331\204\331\210\330\252\331\210\330\253\",\n",
    "\"nema.lang\":\"\330\247\331\204\331\204\330\272\330\251\",\"nema.lang_d\":\"\331\204\330\272\330\251 \331\210\330\247\330\254\331\207\330\251 Nema Settings\",\"nema.accent\":\"\331\204\331\210\331\206 \330\247\331\204\330\252\331\205\331\212\331\212\330\262\",\"nema.accent_d\":\"\330\247\331\204\331\204\331\210\331\206 \330\247\331\204\331\205\330\263\330\252\330\256\330\257\331\205 \331\201\331\212 \331\210\330\247\330\254\331\207\330\251 Nema\",\"nema.mode\":\"\331\205\330\270\331\207\330\261 Nema\",\"nema.mode_d\":\"\331\201\330\247\330\252\330\255 \330\243\331\210 \330\257\330\247\331\203\331\206 \330\243\331\210 \330\255\330\263\330\250 \330\247\331\204\331\205\330\252\330\265\331\201\330\255\",\n",
    "light:\"\331\201\330\247\330\252\330\255\",dark:\"\330\257\330\247\331\203\331\206\",auto:\"\330\252\331\204\331\202\330\247\330\246\331\212\",ar:\"\330\247\331\204\330\271\330\261\330\250\331\212\330\251\",en:\"English\",blue:\"\330\243\330\262\330\261\331\202\",teal:\"\331\201\331\212\330\261\331\210\330\262\331\212\",green:\"\330\243\330\256\330\266\330\261\",violet:\"\330\250\331\206\331\201\330\263\330\254\331\212\",rose:\"\331\210\330\261\330\257\331\212\",orange:\"\330\250\330\261\330\252\331\202\330\247\331\204\331\212\",\n",
    "on:\"\331\205\331\201\330\271\331\221\331\204\",off:\"\331\205\330\252\331\210\331\202\331\201\",na:\"\330\272\331\212\330\261 \331\205\330\252\330\247\330\255 \331\207\331\206\330\247\",needs:\"\331\212\330\255\330\252\330\247\330\254\",saved:\"\330\252\331\205 \330\247\331\204\330\255\331\201\330\270\",err:\"\331\201\330\264\331\204\",quick:\"\330\245\330\271\330\257\330\247\330\257\330\247\330\252 \330\263\330\261\331\212\330\271\330\251\",levels:\"\330\247\331\204\331\205\330\263\330\252\331\210\331\212\330\247\330\252\",\n",
    "battery:\"\330\247\331\204\330\250\330\267\330\247\330\261\331\212\330\251\",ram:\"\330\247\331\204\330\260\330\247\331\203\330\261\330\251\",disk:\"\330\247\331\204\331\202\330\261\330\265\",uptime:\"\331\205\330\257\330\251 \330\247\331\204\330\252\330\264\330\272\331\212\331\204\",nobat:\"\331\204\330\247 \330\252\331\210\330\254\330\257 \330\250\330\267\330\247\330\261\331\212\330\251\",charging:\"\331\202\331\212\330\257 \330\247\331\204\330\264\330\255\331\206\",\n",
    "os:\"\330\247\331\204\331\206\330\270\330\247\331\205\",kernel:\"\330\247\331\204\331\206\331\210\330\247\330\251\",arch:\"\330\247\331\204\331\205\330\271\331\205\330\247\330\261\331\212\330\251\",host:\"\330\247\330\263\331\205 \330\247\331\204\330\254\331\207\330\247\330\262\",user:\"\330\247\331\204\331\205\330\263\330\252\330\256\330\257\331\205\",desktop:\"\330\263\330\267\330\255 \330\247\331\204\331\205\331\203\330\252\330\250\",session:\"\330\247\331\204\330\254\331\204\330\263\330\251\",cpus:\"\330\243\331\206\331\210\331\212\330\251 \330\247\331\204\331\205\330\271\330\247\331\204\330\254\",time:\"\330\247\331\204\331\210\331\202\330\252 \330\247\331\204\331\205\330\255\331\204\331\212\",\n",
    "tools:\"\330\247\331\204\330\243\330\257\331\210\330\247\330\252 \330\247\331\204\331\205\331\203\330\252\330\264\331\201\330\251\",ips:\"\330\271\331\206\330\247\331\210\331\212\331\206 \330\247\331\204\330\264\330\250\331\203\330\251\",none:\"\331\204\330\247 \331\212\331\210\330\254\330\257\",actions:\"\330\245\330\254\330\261\330\247\330\241\330\247\330\252\",lock:\"\331\202\331\201\331\204 \330\247\331\204\330\264\330\247\330\264\330\251\",sleep:\"\330\245\330\263\330\250\330\247\330\252 \331\205\330\244\331\202\330\252\",confirm_lock:\"\331\202\331\201\331\204 \330\247\331\204\330\264\330\247\330\264\330\251 \330\247\331\204\330\242\331\206\330\237\",confirm_sleep:\"\330\252\330\271\331\204\331\212\331\202 \330\247\331\204\330\254\331\207\330\247\330\262 \330\247\331\204\330\242\331\206\330\237\",\n",
    "quit:\"\330\245\330\272\331\204\330\247\331\202 Nema\",bye:\"\330\252\331\210\331\202\331\201 Nema Settings. \331\212\331\205\331\203\331\206\331\203 \330\245\330\272\331\204\330\247\331\202 \331\207\330\260\331\207 \330\247\331\204\330\252\330\250\331\210\331\212\330\250\330\251.\",ver:\"\330\247\331\204\330\245\330\265\330\257\330\247\330\261\",about_t:\"\331\205\330\261\331\203\330\262 \330\245\330\271\330\257\330\247\330\257\330\247\330\252 \331\205\330\263\330\252\331\202\331\204 \331\205\331\203\330\252\331\210\330\250 \330\250\331\204\330\272\330\251 C. \331\212\330\252\330\271\330\247\331\205\331\204 \331\205\330\271 \330\263\330\267\330\255 \331\205\331\203\330\252\330\250\331\203 \330\271\330\250\330\261 \330\243\330\257\331\210\330\247\330\252\331\207 \330\247\331\204\330\243\330\265\331\204\331\212\330\251\330\214 \331\210\331\212\330\271\331\205\331\204 \331\205\330\255\331\204\331\212\331\213\330\247 \331\201\331\202\330\267\330\214 \331\210\331\204\330\247 \331\212\330\255\330\252\330\247\330\254 \330\243\331\212 \331\205\331\203\330\252\330\250\330\247\330\252.\",\n",
    "results:\"\331\206\330\252\330\247\330\246\330\254 \330\247\331\204\330\250\330\255\330\253\",noresults:\"\331\204\330\247 \330\252\331\210\330\254\330\257 \330\245\330\271\330\257\330\247\330\257\330\247\330\252 \331\205\330\267\330\247\330\250\331\202\330\251\",free:\"\331\205\330\252\330\247\330\255\"}};\n",
    "const IC={home:\"M3 11l9-8 9 8v10a1 1 0 0 1-1 1h-5v-7H9v7H4a1 1 0 0 1-1-1z\",display:\"M3 4h18v12H3z M8 20h8 M12 16v4\",\n",
    "sound:\"M11 5L6 9H3v6h3l5 4z M15.5 8.5a5 5 0 0 1 0 7 M18.5 5.5a9 9 0 0 1 0 13\",network:\"M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01\",\n",
    "power:\"M12 2v10 M18.4 6.6a9 9 0 1 1-12.8 0\",system:\"M6 6h12v12H6z M9 2v4 M15 2v4 M9 18v4 M15 18v4 M2 9h4 M2 15h4 M18 9h4 M18 15h4\",\n",
    "appearance:\"M4 21v-7 M4 10V3 M12 21v-9 M12 8V3 M20 21v-5 M20 12V3 M1 14h6 M9 8h6 M17 16h6\",about:\"M12 22a10 10 0 1 0 0-20 10 10 0 0 0 0 20z M12 16v-4 M12 8h.01\"};\n",
    "const PAGES=[\"home\",\"display\",\"sound\",\"network\",\"power\",\"system\",\"appearance\",\"about\"];\n",
    "const ROWS={display:[\"brightness\",\"theme\",\"nightlight\"],sound:[\"volume\",\"mute\",\"dnd\"],network:[\"wifi\",\"bluetooth\"],appearance:[\"nema.lang\",\"nema.mode\",\"nema.accent\"]};\n",
    "const ACC={blue:\"#2f6fed\",teal:\"#0e9f9d\",green:\"#1f9d55\",violet:\"#7c5cf0\",rose:\"#e1457a\",orange:\"#e8751a\"};\n",
    "let lang=\"en\",S={},I=null,page=\"home\",query=\"\",drag=false,timers={};\n",
    "const $=s=>document.querySelector(s);\n",
    "const t=k=>(T[lang]&&T[lang][k])||T.en[k]||k;\n",
    "const esc=s=>String(s==null\?\"\":s).replace(/[&<>\"']/g,c=>({\"&\":\"&amp;\",\"<\":\"&lt;\",\">\":\"&gt;\",'\"':\"&quot;\",\"'\":\"&#39;\"}[c]));\n",
    "const id=k=>k.replace(/\\W/g,\"_\");\n",
    "const icon=n=>`<svg class=\"i\" viewBox=\"0 0 24 24\"><path d=\"${IC[n]}\"/></svg>`;\n",
    "async function api(p,m){const r=await fetch(p,{method:m||\"GET\",headers:{\"X-Nema-Token\":TOKEN}});return r.json()}\n",
    "function toast(m,e){const x=$(\"#toast\");x.textContent=m;x.className=e\?\"e s\":\"s\";clearTimeout(toast.h);toast.h=setTimeout(()=>x.className=\"\",2200)}\n",
    "function gb(n){return n<0\?\"\342\200\223\":(n/1073741824).toFixed(1)+\" GB\"}\n",
    "function dur(s){if(s<0)return\"\342\200\223\";const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return(d\?d+\"d \":\"\")+h+\"h \"+m+\"m\"}\n",
    "\n",
    "function applyNema(){\n",
    "  const L=S[\"nema.lang\"],A=S[\"nema.accent\"],M=S[\"nema.mode\"];\n",
    "  if(L&&L.value){lang=L.value;document.documentElement.lang=lang;document.documentElement.dir=lang===\"ar\"\?\"rtl\":\"ltr\"}\n",
    "  if(A&&A.value)document.documentElement.dataset.acc=A.value;\n",
    "  const dark=M&&M.value===\"dark\"||(M&&M.value===\"auto\"&&matchMedia(\"(prefers-color-scheme:dark)\").matches);\n",
    "  document.documentElement.dataset.theme=dark\?\"dark\":\"light\";\n",
    "  $(\"#q\").placeholder=t(\"search\");\n",
    "}\n",
    "function ctl(k){\n",
    "  const s=S[k];if(!s||!s.supported)return\"\";\n",
    "  const dis=s.writable\?\"\":\"disabled\";\n",
    "  if(s.type===\"range\")return`<div class=\"rng\"><input type=\"range\" min=\"${s.min}\" max=\"${s.max}\" value=\"${s.value}\" data-k=\"${k}\" aria-label=\"${esc(t(k))}\" ${dis}><b id=\"v_${id(k)}\">${s.value}%</b></div>`;\n",
    "  if(s.type===\"bool\")return`<label class=\"sw\"><input type=\"checkbox\" data-k=\"${k}\" aria-label=\"${esc(t(k))}\" ${s.value\?\"checked\":\"\"} ${dis}><i></i></label>`;\n",
    "  const ch=s.choices.split(\"|\");\n",
    "  if(k===\"nema.accent\")return`<div class=\"sw-c\">${ch.map(c=>`<button data-k=\"${k}\" data-v=\"${c}\" class=\"${s.value===c\?\"on\":\"\"}\" style=\"background:${ACC[c]}\" title=\"${esc(t(c))}\" aria-label=\"${esc(t(c))}\"></button>`).join(\"\")}</div>`;\n",
    "  return`<div class=\"seg\">${ch.map(c=>`<button data-k=\"${k}\" data-v=\"${c}\" class=\"${s.value===c\?\"on\":\"\"}\">${esc(t(c))}</button>`).join(\"\")}</div>`;\n",
    "}\n",
    "function row(k){\n",
    "  const s=S[k]||{};const ok=s.supported;\n",
    "  return`<div class=\"row ${ok\?\"\":\"off\"}\" data-row=\"${k}\"><div class=\"l\"><b>${esc(t(k))}</b><span>${esc(t(k+\"_d\"))}</span>${ok\?\"\":`<span class=\"na\">${esc(t(\"na\"))}${s.hint\?\" \302\267 \"+esc(t(\"needs\"))+\": \"+esc(s.hint):\"\"}</span>`}</div>${ctl(k)}</div>`;\n",
    "}\n",
    "const card=h=>`<div class=\"card\">${h}</div>`;\n",
    "function stat(l,v,p){return`<div class=\"card stat\"><small>${esc(l)}</small><b><bdi dir=\"ltr\">${esc(v)}</bdi></b>${p>=0\?`<div class=\"bar\"><i style=\"width:${Math.min(100,p)}%\"></i></div>`:\"\"}</div>`}\n",
    "\n",
    "function tile(k,label,on,sub){const s=S[k];const dis=!s||!s.supported||!s.writable;return`<button class=\"tile ${on\?\"on\":\"\"}\" data-tog=\"${k}\" ${dis\?\"disabled\":\"\"}><b>${esc(label)}</b><small>${esc(dis\?t(\"na\"):sub)}</small></button>`}\n",
    "function homePage(){\n",
    "  const i=I||{};\n",
    "  const bat=i.battery>=0\?`${i.battery}%${i.charging\?\" \302\267 \"+t(\"charging\"):\"\"}`:t(\"nobat\");\n",
    "  const th=S.theme||{};\n",
    "  const ramU=i.ram_total>0&&i.ram_free>=0\?(1-i.ram_free/i.ram_total)*100:-1;\n",
    "  const dU=i.disk_total>0\?(1-i.disk_free/i.disk_total)*100:-1;\n",
    "  const onoff=k=>S[k]&&S[k].value\?t(\"on\"):t(\"off\");\n",
    "  return`<div class=\"card hero\"><div style=\"font-size:42px\">${icon(\"system\").replace('class=\"i\"','class=\"i\" style=\"width:48px;height:48px\"')}</div><div><h1>${esc(i.host||\"Nema\")}</h1><p>${esc(i.os||\"\")}${i.desktop\?\" \302\267 \"+esc(i.desktop):\"\"}${i.session\?\" \302\267 \"+esc(i.session):\"\"}</p></div></div>\n",
    "  <h2>${t(\"quick\")}</h2><div class=\"tiles\">\n",
    "  ${tile(\"wifi\",t(\"wifi\"),S.wifi&&S.wifi.value,onoff(\"wifi\"))}${tile(\"bluetooth\",t(\"bluetooth\"),S.bluetooth&&S.bluetooth.value,onoff(\"bluetooth\"))}\n",
    "  ${tile(\"mute\",t(\"mute\"),S.mute&&S.mute.value,onoff(\"mute\"))}${tile(\"nightlight\",t(\"nightlight\"),S.nightlight&&S.nightlight.value,onoff(\"nightlight\"))}\n",
    "  ${tile(\"dnd\",t(\"dnd\"),S.dnd&&S.dnd.value,onoff(\"dnd\"))}${tile(\"theme\",t(\"theme\"),th.value===\"dark\",th.value\?t(th.value):\"\")}</div>\n",
    "  <h2>${t(\"levels\")}</h2>${card(row(\"volume\")+row(\"brightness\"))}\n",
    "  <h2>${t(\"system\")}</h2><div class=\"stats\">${stat(t(\"battery\"),bat,i.battery)}${stat(t(\"ram\"),ramU>=0\?gb(i.ram_total-i.ram_free)+\" / \"+gb(i.ram_total):gb(i.ram_total),ramU)}${stat(t(\"disk\"),gb(i.disk_total-i.disk_free)+\" / \"+gb(i.disk_total),dU)}${stat(t(\"uptime\"),dur(i.uptime),-1)}</div>`;\n",
    "}\n",
    "function simplePage(p){return`<h1>${t(p)}</h1>`+card(ROWS[p].map(row).join(\"\"))}\n",
    "function networkPage(){\n",
    "  const ips=(I&&I.ips)||[];\n",
    "  return simplePage(\"network\")+`<h2>${t(\"ips\")}</h2>`+card(ips.length\?`<table>${ips.map(x=>`<tr><td>${esc(x.if)}</td><td dir=\"ltr\">${esc(x.ip)}</td></tr>`).join(\"\")}</table>`:`<div class=\"empty\">${t(\"none\")}</div>`);\n",
    "}\n",
    "function powerPage(){\n",
    "  const i=I||{};\n",
    "  return`<h1>${t(\"power\")}</h1><div class=\"stats\">${stat(t(\"battery\"),i.battery>=0\?i.battery+\"%\"+(i.charging\?\" \302\267 \"+t(\"charging\"):\"\"):t(\"nobat\"),i.battery)}</div><h2>${t(\"actions\")}</h2>`+\n",
    "  card(`<div class=\"btns\"><button class=\"btn\" data-act=\"lock\">${t(\"lock\")}</button><button class=\"btn\" data-act=\"sleep\">${t(\"sleep\")}</button></div>`);\n",
    "}\n",
    "function systemPage(){\n",
    "  const i=I||{};const r=[[\"os\",i.os],[\"kernel\",i.kernel],[\"arch\",i.arch],[\"host\",i.host],[\"user\",i.user],[\"desktop\",i.desktop],[\"session\",i.session],[\"cpus\",i.cpus],[\"ram\",gb(i.ram_total)],[\"time\",i.time]];\n",
    "  const tools=i.tools||{};\n",
    "  return`<h1>${t(\"system\")}</h1>`+card(`<table>${r.map(([k,v])=>`<tr><td>${t(k)}</td><td dir=\"auto\">${esc(v||\"\342\200\223\")}</td></tr>`).join(\"\")}</table>`)+\n",
    "  `<h2>${t(\"tools\")}</h2>`+card(`<div class=\"chips\" dir=\"ltr\">${Object.keys(tools).map(k=>`<span class=\"chip ${tools[k]\?\"ok\":\"no\"}\">${esc(k)}</span>`).join(\"\")}</div>`);\n",
    "}\n",
    "function aboutPage(){\n",
    "  return`<h1>${t(\"about\")}</h1>`+card(`<table><tr><td>Nema Settings</td><td>${t(\"ver\")} ${esc(I\?I.version:\"\")}</td></tr></table><div class=\"row\"><div class=\"l\"><span>${t(\"about_t\")}</span></div></div><div class=\"btns\"><button class=\"btn pri\" data-act=\"quit\">${t(\"quit\")}</button></div>`);\n",
    "}\n",
    "function searchPage(){\n",
    "  const q=query.toLowerCase();const keys=Object.keys(S).filter(k=>(t(k)+\" \"+t(k+\"_d\")).toLowerCase().includes(q));\n",
    "  return`<h1>${t(\"results\")}</h1>`+(keys.length\?card(keys.map(row).join(\"\")):card(`<div class=\"empty\">${t(\"noresults\")}</div>`));\n",
    "}\n",
    "function render(){\n",
    "  $(\"#nav\").innerHTML=PAGES.map(p=>`<button data-p=\"${p}\" class=\"${p===page&&!query\?\"on\":\"\"}\">${icon(p)}<span>${t(p)}</span></button>`).join(\"\");\n",
    "  let h;\n",
    "  if(query)h=searchPage();else if(page===\"home\")h=homePage();else if(page===\"network\")h=networkPage();else if(page===\"power\")h=powerPage();\n",
    "  else if(page===\"system\")h=systemPage();else if(page===\"about\")h=aboutPage();else h=simplePage(page);\n",
    "  $(\"#main\").innerHTML=h;\n",
    "}\n",
    "async function loadState(){try{S=await api(\"/api/state\");applyNema()}catch(e){}}\n",
    "async function loadInfo(){try{I=await api(\"/api/info\")}catch(e){}}\n",
    "async function setK(k,v){\n",
    "  const r=await api(`/api/set\?key=${encodeURIComponent(k)}&value=${encodeURIComponent(v)}`,\"POST\");\n",
    "  if(r.ok){S[k].value=r.value;toast(t(\"saved\"))}else{toast(t(\"err\")+\": \"+r.error,1);await loadState()}\n",
    "  applyNema();if(!drag)render();\n",
    "}\n",
    "document.addEventListener(\"input\",e=>{\n",
    "  const el=e.target;if(el.type!==\"range\")return;\n",
    "  drag=true;const k=el.dataset.k;$(\"#v_\"+id(k)).textContent=el.value+\"%\";\n",
    "  clearTimeout(timers[k]);timers[k]=setTimeout(async()=>{await setK(k,el.value);drag=false},220);\n",
    "});\n",
    "document.addEventListener(\"change\",e=>{const el=e.target;if(el.type===\"checkbox\")setK(el.dataset.k,el.checked\?1:0)});\n",
    "document.addEventListener(\"click\",async e=>{\n",
    "  const b=e.target.closest(\"button\");if(!b)return;\n",
    "  if(b.dataset.p){page=b.dataset.p;query=\"\";$(\"#q\").value=\"\";render()}\n",
    "  else if(b.dataset.tog){const k=b.dataset.tog,s=S[k];setK(k,k===\"theme\"\?(s.value===\"dark\"\?\"light\":\"dark\"):(s.value\?0:1))}\n",
    "  else if(b.dataset.v)setK(b.dataset.k,b.dataset.v);\n",
    "  else if(b.dataset.act===\"quit\"){await api(\"/api/quit\",\"POST\");document.body.innerHTML=`<p style=\"margin:40px auto;font:18px system-ui;text-align:center\">${esc(t(\"bye\"))}</p>`;try{window.close()}catch(x){}}\n",
    "  else if(b.dataset.act){const a=b.dataset.act;if(!confirm(t(\"confirm_\"+a)))return;const r=await api(\"/api/action\?name=\"+a,\"POST\");toast(r.ok\?t(\"saved\"):t(\"err\")+\": \"+r.error,!r.ok)}\n",
    "});\n",
    "$(\"#q\").addEventListener(\"input\",e=>{query=e.target.value.trim();render()});\n",
    "addEventListener(\"pagehide\",()=>{try{navigator.sendBeacon(\"/api/bye\?t=\"+TOKEN)}catch(e){}});\n",
    "matchMedia(\"(prefers-color-scheme:dark)\").addEventListener(\"change\",applyNema);\n",
    "(async()=>{await Promise.all([loadState(),loadInfo()]);render();\n",
    "  setInterval(async()=>{if(drag||document.activeElement===$(\"#q\"))return;await loadState();render()},8000);\n",
    "  setInterval(async()=>{await loadInfo()},30000)})();\n",
    "</script>\n",
    "</body>\n",
    "</html>\n",
    0
};


/* ====================================================================== */
/*  HTTP server                                                            */
/* ====================================================================== */

typedef struct { char method[8], path[128], query[512], host[96], origin[128], token[80]; } Req;

static int tok_eq(const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b), i; unsigned d = (unsigned)(la ^ lb);
    for (i = 0; i < lb; i++) d |= (unsigned)((unsigned char)(i < la ? a[i] : 0) ^ (unsigned char)b[i]);
    return d == 0 && lb > 0;
}
static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int qparam(const char *q, const char *name, char *out, size_t n) {
    size_t nl = strlen(name); const char *p = q;
    out[0] = 0;
    while (*p) {
        const char *e = strchr(p, '&'); size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l > nl && !strncmp(p, name, nl) && p[nl] == '=') {
            size_t i, o = 0, vl = l - nl - 1; const char *v = p + nl + 1;
            for (i = 0; i < vl && o + 1 < n; i++) {
                if (v[i] == '%' && i + 2 < vl && hexval(v[i + 1]) >= 0 && hexval(v[i + 2]) >= 0) {
                    out[o++] = (char)(hexval(v[i + 1]) * 16 + hexval(v[i + 2])); i += 2;
                } else out[o++] = v[i] == '+' ? ' ' : v[i];
            }
            out[o] = 0;
            return 1;
        }
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

static int parse_req(char *buf, Req *r) {
    char *sp1, *sp2, *q, *save;
    memset(r, 0, sizeof *r);
    save = strstr(buf, "\r\n");
    if (!save) return -1;
    *save = 0; save += 2;
    sp1 = strchr(buf, ' '); if (!sp1) return -1; *sp1++ = 0;
    sp2 = strchr(sp1, ' '); if (!sp2) return -1; *sp2 = 0;
    if (strlen(buf) >= sizeof r->method) return -1;
    scpy(r->method, sizeof r->method, buf);
    q = strchr(sp1, '?');
    if (q) { *q++ = 0; scpy(r->query, sizeof r->query, q); }
    scpy(r->path, sizeof r->path, sp1);
    while (*save) {
        char *e = strstr(save, "\r\n"), *v;
        if (e) *e = 0;
        v = strchr(save, ':');
        if (v) {
            *v++ = 0; while (*v == ' ') v++;
            if (ieq(save, "host")) scpy(r->host, sizeof r->host, v);
            else if (ieq(save, "origin")) scpy(r->origin, sizeof r->origin, v);
            else if (ieq(save, "x-nema-token")) scpy(r->token, sizeof r->token, v);
        }
        if (!e) break;
        save = e + 2;
    }
    return 0;
}

static void respond(sock_t s, int code, const char *ctype, const char *body, size_t len) {
    char head[900];
    const char *st = code == 200 ? "OK" : code == 204 ? "No Content" : code == 400 ? "Bad Request" :
                     code == 401 ? "Unauthorized" : code == 403 ? "Forbidden" : code == 404 ? "Not Found" :
                     code == 405 ? "Method Not Allowed" : "Error";
    int n = snprintf(head, sizeof head,
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\nConnection: close\r\n"
        "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n"
        "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; img-src data:; "
        "connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n\r\n",
        code, st, ctype, (unsigned long)len);
    send(s, head, (size_t)n, MSG_NOSIGNAL);
    while (len) {
        ssize_t w = send(s, body, len > 65536 ? 65536 : len, MSG_NOSIGNAL);
        if (w <= 0) break;
        body += w; len -= (size_t)w;
    }
}
static void respond_text(sock_t s, int code, const char *msg) { respond(s, code, "text/plain; charset=utf-8", msg, strlen(msg)); }
static void respond_json(sock_t s, int code, Buf *b) { respond(s, code, "application/json; charset=utf-8", b_str(b), b->n); }

static void serve_ui(sock_t s) {
    Buf b = {0, 0, 0}, out = {0, 0, 0}; const char *ph = "__NEMA_TOKEN__"; int i; char *at;
    for (i = 0; UI_LINES[i]; i++) b_add(&b, UI_LINES[i]);
    at = strstr(b_str(&b), ph);
    if (at) {
        b_addn(&out, b.p, (size_t)(at - b.p)); b_add(&out, g_token); b_add(&out, at + strlen(ph));
        respond(s, 200, "text/html; charset=utf-8", out.p, out.n);
    } else respond(s, 200, "text/html; charset=utf-8", b_str(&b), b.n);
    b_free(&b); b_free(&out);
}

static void handle_conn(sock_t s) {
    char buf[8192]; size_t n = 0; Req r; char h1[64], h2[64], qt[80], key[64], val[64], nv[64]; int authed;
    while (n < sizeof buf - 1) {
        ssize_t got = recv(s, buf + n, sizeof buf - 1 - n, 0);
        if (got <= 0) break;
        n += (size_t)got; buf[n] = 0;
        if (strstr(buf, "\r\n\r\n")) break;
    }
    if (!n || !strstr(buf, "\r\n\r\n")) return;
    if (parse_req(buf, &r)) { respond_text(s, 400, "bad request"); return; }

    snprintf(h1, sizeof h1, "127.0.0.1:%d", g_port);
    snprintf(h2, sizeof h2, "localhost:%d", g_port);
    if (!ieq(r.host, h1) && !ieq(r.host, h2)) { respond_text(s, 403, "bad host"); return; }
    if (r.origin[0]) {
        char o1[96], o2[96];
        snprintf(o1, sizeof o1, "http://127.0.0.1:%d", g_port);
        snprintf(o2, sizeof o2, "http://localhost:%d", g_port);
        if (!ieq(r.origin, o1) && !ieq(r.origin, o2)) { respond_text(s, 403, "bad origin"); return; }
    }
    qparam(r.query, "t", qt, sizeof qt);
    authed = tok_eq(r.token, g_token) || tok_eq(qt, g_token);

    if (!strcmp(r.path, "/favicon.ico")) { respond(s, 204, "text/plain", "", 0); return; }
    if (!strcmp(r.path, "/")) {
        if (strcmp(r.method, "GET")) { respond_text(s, 405, "method not allowed"); return; }
        if (!authed) { respond_text(s, 403, "Nema Settings: open the full URL printed in the terminal (it contains a private token)."); return; }
        g_seen = 1; g_last = time(NULL); g_bye = 0;
        serve_ui(s);
        return;
    }
    if (strncmp(r.path, "/api/", 5)) { respond_text(s, 404, "not found"); return; }
    if (!authed) { respond_text(s, 401, "unauthorized"); return; }
    g_seen = 1; g_last = time(NULL);
    if (strcmp(r.path, "/api/bye")) g_bye = 0;

    {
        Buf b = {0, 0, 0};
        if (!strcmp(r.path, "/api/state") && !strcmp(r.method, "GET")) {
            state_json(&b); respond_json(s, 200, &b);
        } else if (!strcmp(r.path, "/api/info") && !strcmp(r.method, "GET")) {
            info_json(&b); respond_json(s, 200, &b);
        } else if (!strcmp(r.path, "/api/ping") && !strcmp(r.method, "GET")) {
            b_add(&b, "{\"ok\":true}"); respond_json(s, 200, &b);
        } else if (!strcmp(r.path, "/api/set") && !strcmp(r.method, "POST")) {
            int rc;
            qparam(r.query, "key", key, sizeof key); qparam(r.query, "value", val, sizeof val);
            rc = setting_set(key, val, nv, sizeof nv);
            if (rc == 0) {
                int i = find_setting(key);
                b_add(&b, "{\"ok\":true,\"key\":"); b_json(&b, key); b_add(&b, ",\"value\":"); json_value(&b, &SET[i], nv); b_add(&b, "}");
            } else {
                b_add(&b, "{\"ok\":false,\"error\":"); b_json(&b, set_err(rc)); b_add(&b, "}");
            }
            respond_json(s, 200, &b);
        } else if (!strcmp(r.path, "/api/action") && !strcmp(r.method, "POST")) {
            int rc = -1; qparam(r.query, "name", key, sizeof key);
            if (!strcmp(key, "lock")) rc = plat_lock();
            else if (!strcmp(key, "sleep")) rc = plat_sleep();
            b_add(&b, rc == 0 ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"action failed or unsupported\"}");
            respond_json(s, 200, &b);
        } else if (!strcmp(r.path, "/api/bye") && !strcmp(r.method, "POST")) {
            g_bye = time(NULL); respond(s, 204, "text/plain", "", 0);
        } else if (!strcmp(r.path, "/api/quit") && !strcmp(r.method, "POST")) {
            b_add(&b, "{\"ok\":true}"); respond_json(s, 200, &b); g_quit = 1;
        } else respond_text(s, 404, "not found");
        b_free(&b);
    }
}

static void *conn_thread(void *a) { sock_t s = (sock_t)(intptr_t)a; handle_conn(s); close(s); return NULL; }

static void make_token(void) {
    unsigned char r[16]; size_t i; int ok = 0; FILE *f = fopen("/dev/urandom", "rb");
    if (f) { ok = fread(r, 1, sizeof r, f) == sizeof r; fclose(f); }
    if (!ok) {
        srand((unsigned)time(NULL) ^ (unsigned)clock() ^ (unsigned)getpid());
        for (i = 0; i < sizeof r; i++) r[i] = (unsigned char)(rand() >> 3);
    }
    for (i = 0; i < sizeof r; i++) snprintf(g_token + i * 2, 3, "%02x", r[i]);
}

static int run_server(int port, const char *browser, int keep) {
    sock_t ls; struct sockaddr_in a; int p, bound = 0, one = 1; char url[160];
    ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) die("cannot create socket");
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    for (p = port; p < port + 50; p++) {
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET; a.sin_port = htons((unsigned short)p);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(ls, (struct sockaddr *)&a, sizeof a) == 0) { bound = 1; break; }
    }
    if (!bound || listen(ls, 32) != 0) die("cannot bind a local port");
    g_port = p;
    make_token();
    snprintf(url, sizeof url, "http://127.0.0.1:%d/?t=%s", g_port, g_token);
    g_start = time(NULL);
    printf("Nema Settings %s  [%s, %s]\n%s\n", NEMA_VERSION, g_de_name, g_session[0] ? g_session : "no session", url);
    printf(keep ? "Running until Ctrl+C or Quit in the UI.\n" : "Closes automatically when the window is closed.\n");
    fflush(stdout);
    open_ui(url, browser);

    while (!g_quit) {
        fd_set fds; struct timeval tv; time_t now = time(NULL);
        tv.tv_sec = 0; tv.tv_usec = 500000;
        FD_ZERO(&fds); FD_SET(ls, &fds);
        if (select(ls + 1, &fds, NULL, NULL, &tv) > 0 && FD_ISSET(ls, &fds)) {
            sock_t c = accept(ls, NULL, NULL);
            if (c >= 0) {
                struct timeval to; pthread_t th; pthread_attr_t at;
                to.tv_sec = 5; to.tv_usec = 0;
                setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
                pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
                if (pthread_create(&th, &at, conn_thread, (void *)(intptr_t)c) != 0) close(c);
                pthread_attr_destroy(&at);
            }
        }
        if (!keep) {
            if (g_bye && now - g_bye >= 8) g_quit = 1;
            else if (g_seen && now - g_last > 180) g_quit = 1;
            else if (!g_seen && now - g_start > 120) g_quit = 1;
        }
    }
    close(ls);
    printf("Bye.\n");
    return 0;
}

/* ====================================================================== */
/*  CLI                                                                    */
/* ====================================================================== */

static void usage(void) {
    int i;
    printf("Nema Settings %s - desktop settings center for Linux\n\n"
           "  nema [serve] [--port N] [--browser app|default|none] [--keep]\n"
           "  nema list                 show all settings\n"
           "  nema get <key>            print one value\n"
           "  nema set <key> <value>    change a value\n"
           "  nema info                 system info (JSON)\n"
           "  nema doctor               show detected desktop and available tools\n"
           "  nema action <lock|sleep>\n\nKeys:", NEMA_VERSION);
    for (i = 0; i < NSET; i++) printf(" %s", SET[i].key);
    printf("\n");
}

static int doctor(void) {
    int i;
    tools_probe();
    printf("Desktop : %s\nSession : %s\nConfig  : %s\n\nTools:\n", g_de_name, g_session[0] ? g_session : "unknown", g_cfgpath);
    for (i = 0; TOOLS[i]; i++) printf("  %-14s %s\n", TOOLS[i], g_tool_have[i] ? "found" : "missing");
    printf("\nSettings:\n");
    for (i = 0; i < NSET; i++) {
        char v[64];
        NLOCK(&g_lock);
        if (setting_get_locked(i, v, sizeof v, 0) == 0) printf("  %-12s %s\n", SET[i].key, v);
        else printf("  %-12s unavailable (needs: %s)\n", SET[i].key, SET[i].hint);
        NUNLOCK(&g_lock);
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *cmd = "serve", *browser = "app"; int port = 8731, keep = 0, i = 1;
    signal(SIGPIPE, SIG_IGN);
    detect_de(); cfg_init(); cfg_load();

    if (argc > 1 && argv[1][0] != '-') { cmd = argv[1]; i = 2; }
    if (!strcmp(cmd, "help")) { usage(); return 0; }
    if (!strcmp(cmd, "doctor")) return doctor();

    if (!strcmp(cmd, "list")) {
        for (i = 0; i < NSET; i++) {
            char v[64];
            NLOCK(&g_lock);
            if (setting_get_locked(i, v, sizeof v, 0) == 0) printf("%s=%s\n", SET[i].key, v);
            else printf("%s=n/a\n", SET[i].key);
            NUNLOCK(&g_lock);
        }
        return 0;
    }
    if (!strcmp(cmd, "get") && argc >= 3) {
        int k = find_setting(argv[2]); char v[64]; int ok;
        if (k < 0) { fprintf(stderr, "nema: unknown setting\n"); return 2; }
        NLOCK(&g_lock); ok = setting_get_locked(k, v, sizeof v, 0) == 0; NUNLOCK(&g_lock);
        if (!ok) { fprintf(stderr, "nema: not available on this system\n"); return 1; }
        printf("%s\n", v);
        return 0;
    }
    if (!strcmp(cmd, "set") && argc >= 4) {
        char nv[64]; int rc = setting_set(argv[2], argv[3], nv, sizeof nv);
        if (rc) { fprintf(stderr, "nema: %s\n", set_err(rc)); return rc; }
        printf("%s=%s\n", argv[2], nv);
        return 0;
    }
    if (!strcmp(cmd, "info")) { Buf b = {0, 0, 0}; info_json(&b); printf("%s\n", b_str(&b)); b_free(&b); return 0; }
    if (!strcmp(cmd, "action") && argc >= 3) {
        int rc = !strcmp(argv[2], "lock") ? plat_lock() : !strcmp(argv[2], "sleep") ? plat_sleep() : -1;
        if (rc) { fprintf(stderr, "nema: action failed or unsupported\n"); return 1; }
        return 0;
    }
    if (strcmp(cmd, "serve")) { usage(); return 2; }

    for (; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) { port = atoi(argv[++i]); if (port < 1024 || port > 65000) die("port must be 1024-65000"); }
        else if (!strcmp(argv[i], "--browser") && i + 1 < argc) {
            browser = argv[++i];
            if (strcmp(browser, "app") && strcmp(browser, "default") && strcmp(browser, "none")) die("--browser must be app, default or none");
        }
        else if (!strcmp(argv[i], "--no-open")) browser = "none";
        else if (!strcmp(argv[i], "--keep")) keep = 1;
        else if (!strcmp(argv[i], "--version")) { printf("%s\n", NEMA_VERSION); return 0; }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(); return 0; }
        else { usage(); return 2; }
    }
    return run_server(port, browser, keep);
}
