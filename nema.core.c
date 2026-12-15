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

/*@@UI@@*/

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
