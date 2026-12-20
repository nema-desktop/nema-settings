/*
 * Writers: the only place that knows where a Nema setting really lives.
 * Nema is a plain X11 desktop (IceWM + nema-panel), so every writer targets a
 * file or tool of that stack. No desktop-environment settings daemon: GTK apps get their look from settings.ini + XSETTINGS
 * (nema-xsettingsd), the window manager from its preferences file, the panel
 * from panel.conf, the input devices from xinput, and so on.
 */
#include "nema-internal.h"
#include <glib/gstdio.h>
#include <pango/pango.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

char *nema_config_file(const char *name) { return g_build_filename(g_get_user_config_dir(), "nema", name, NULL); }

char *nema_icewm_dir(void) {
    const char *e = g_getenv("ICEWM_PRIVCFG");
    return (e && *e) ? g_strdup(e) : g_build_filename(g_get_user_config_dir(), "nema", "icewm", NULL);
}

static gboolean write_file(const char *path, const char *data) {
    char *dir = g_path_get_dirname(path);
    gboolean ok;
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);
    ok = g_file_set_contents(path, data, -1, NULL);
    return ok;
}

/* index of the "=" of an assignment line for `key`, or NULL. Skips comments. */
static const char *assign_eq(const char *line, const char *key) {
    const char *p = line;
    size_t n = strlen(key);
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, key, n) != 0) return NULL;
    p += n;
    while (*p == ' ' || *p == '\t') p++;
    return *p == '=' ? p : NULL;
}

/* where an inline "  # comment" starts in `v` (outside double quotes), or NULL */
static const char *inline_comment(const char *v) {
    gboolean q = FALSE;
    for (const char *p = v; *p; p++) {
        if (*p == '"') q = !q;
        else if (*p == '#' && !q && p > v && (p[-1] == ' ' || p[-1] == '\t')) return p;
    }
    return NULL;
}

/* Replace (or append) `key = value` in a simple config file, keeping every
 * other line and the trailing comment of the replaced line. */
gboolean nema_conf_set(const char *path, const char *key, const char *value, gboolean spaced) {
    char *data = NULL; gboolean found = FALSE, ok;
    GString *out = g_string_new(NULL);
    if (g_file_get_contents(path, &data, NULL, NULL)) {
        char **lines = g_strsplit(data, "\n", -1);
        guint n = g_strv_length(lines);
        for (guint i = 0; i < n; i++) {
            const char *eq = !found ? assign_eq(lines[i], key) : NULL;
            if (i == n - 1 && !*lines[i]) break;       /* trailing newline */
            if (eq) {
                const char *cm = inline_comment(eq + 1);
                g_string_append_printf(out, spaced ? "%s = %s" : "%s=%s", key, value);
                if (cm) g_string_append_printf(out, "  %s", cm);
                found = TRUE;
            } else g_string_append(out, lines[i]);
            g_string_append_c(out, '\n');
        }
        g_strfreev(lines);
    }
    if (!found) g_string_append_printf(out, spaced ? "%s = %s\n" : "%s=%s\n", key, value);
    ok = write_file(path, out->str);
    g_string_free(out, TRUE); g_free(data);
    return ok;
}

char *nema_conf_get(const char *path, const char *key) {
    char *data = NULL, *res = NULL;
    if (!g_file_get_contents(path, &data, NULL, NULL)) return NULL;
    char **lines = g_strsplit(data, "\n", -1);
    for (int i = 0; lines[i] && !res; i++) {
        const char *eq = assign_eq(lines[i], key);
        if (!eq) continue;
        const char *cm = inline_comment(eq + 1);
        char *v = cm ? g_strndup(eq + 1, cm - (eq + 1)) : g_strdup(eq + 1);
        size_t n;
        g_strstrip(v);
        n = strlen(v);
        res = (n >= 2 && v[0] == '"' && v[n - 1] == '"') ? g_strndup(v + 1, n - 2) : g_strdup(v);
        g_free(v);
    }
    g_strfreev(lines); g_free(data);
    return res;
}

char *nema_pango_family(const char *pango) {
    PangoFontDescription *fd = pango_font_description_from_string(pango);
    const char *f = pango_font_description_get_family(fd);
    char *r = g_strdup(f ? f : "Sans");
    pango_font_description_free(fd);
    return r;
}

char *nema_pango_to_xft(const char *pango) {
    PangoFontDescription *fd = pango_font_description_from_string(pango);
    const char *f = pango_font_description_get_family(fd);
    GString *s = g_string_new(f ? f : "Sans");
    g_string_append_printf(s, ":size=%g", pango_font_description_get_size(fd) / (double)PANGO_SCALE);
    if (pango_font_description_get_weight(fd) >= PANGO_WEIGHT_BOLD) g_string_append(s, ":bold");
    if (pango_font_description_get_style(fd) != PANGO_STYLE_NORMAL) g_string_append(s, ":italic");
    pango_font_description_free(fd);
    return g_string_free(s, FALSE);
}

/* run a command without a shell; TRUE when it exited 0. `out` optional. */
static gboolean run(char **argv, char **out) {
    gint st = 0; char *o = NULL; GError *e = NULL;
    char *exe = g_find_program_in_path(argv[0]);
    gboolean ok;
    if (!exe) return FALSE;
    g_free(exe);
    ok = g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, out ? &o : NULL, NULL, &st, &e);
    if (e) g_error_free(e);
    if (out) *out = o; else g_free(o);
    return ok && g_spawn_check_wait_status(st, NULL);
}
static gboolean have_x(void) { const char *d = g_getenv("DISPLAY"); return d && *d; }
static gboolean have_tool(const char *t) { char *p = g_find_program_in_path(t); gboolean r = p != NULL; g_free(p); return r; }

/* "true"/"false" -> "1"/"0", everything else unchanged */
static char *as_num(const char *t) {
    if (!strcmp(t, "true")) return g_strdup("1");
    if (!strcmp(t, "false")) return g_strdup("0");
    return g_strdup(t);
}

/* "KEY*N" -> multiply the numeric text by N; returns the new text, sets *base */
static char *scaled(const char *key, const char *text, char **base) {
    const char *star = strchr(key, '*');
    if (!star) { *base = g_strdup(key); return g_strdup(text); }
    *base = g_strndup(key, star - key);
    return g_strdup_printf("%d", (int)(g_ascii_strtod(text, NULL) * g_ascii_strtod(star + 1, NULL) + 0.5));
}

/* ------------------------------------------------------------------ */
/* gtk: ~/.config/gtk-3.0/settings.ini and gtk-4.0/settings.ini        */
/* ------------------------------------------------------------------ */

static gboolean w_gtk(NemaCore *core, const char *key, const char *text) {
    static const char *const dirs[] = {"gtk-3.0", "gtk-4.0"};
    gboolean any = FALSE;
    for (int i = 0; i < 2; i++) {
        char *path = g_build_filename(g_get_user_config_dir(), dirs[i], "settings.ini", NULL);
        GKeyFile *kf = g_key_file_new();
        char *data, *dir = g_path_get_dirname(path);
        g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
        g_key_file_set_value(kf, "Settings", key, text);
        data = g_key_file_to_data(kf, NULL, NULL);
        g_mkdir_with_parents(dir, 0755);
        if (g_file_set_contents(path, data, -1, NULL)) any = TRUE;
        g_free(data); g_free(dir); g_free(path); g_key_file_free(kf);
    }
    return any;
}

/* ------------------------------------------------------------------ */
/* xsettings: ~/.config/nema/xsettings.conf, served by nema-xsettingsd */
/* ------------------------------------------------------------------ */

static gboolean w_xsettings(NemaCore *core, const char *key, const char *text) {
    /* key: "<type>:<Name>[*mult]" with type i (integer) or s (string) */
    char *path = nema_config_file("xsettings.conf"), *base, *val, *k;
    GKeyFile *kf = g_key_file_new(); char *data; gboolean ok;
    val = scaled(key, text, &base);
    k = base;
    { char *num = (k[0] == 'i') ? as_num(val) : g_strdup(val); g_free(val); val = num; }
    g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL);
    g_key_file_set_string(kf, "XSettings", k, val);
    data = g_key_file_to_data(kf, NULL, NULL);
    ok = write_file(path, data);
    g_free(data); g_free(val); g_free(k); g_free(path); g_key_file_free(kf);
    return ok;
}

/* ------------------------------------------------------------------ */
/* xrdb: ~/.config/nema/Xresources merged into the X resource database */
/* ------------------------------------------------------------------ */

static gboolean w_xrdb(NemaCore *core, const char *key, const char *text) {
    char *path = nema_config_file("Xresources"), *base, *val, *k, *line;
    gboolean ok;
    val = scaled(key, text, &base);
    k = g_strdup_printf("%s:", base);
    { char *num = as_num(val); g_free(val); val = num; }
    line = g_strdup_printf("%s\t%s", k, val);
    /* nema_conf_set matches "key =": resources use "key:", so edit by hand */
    {
        char *data = NULL, **lines; GString *out = g_string_new(NULL); gboolean found = FALSE;
        if (g_file_get_contents(path, &data, NULL, NULL)) {
            lines = g_strsplit(data, "\n", -1);
            for (int i = 0; lines[i]; i++) {
                if (!*lines[i]) continue;
                if (g_str_has_prefix(lines[i], k)) { g_string_append(out, line); found = TRUE; } else g_string_append(out, lines[i]);
                g_string_append_c(out, '\n');
            }
            g_strfreev(lines);
        }
        if (!found) { g_string_append(out, line); g_string_append_c(out, '\n'); }
        ok = write_file(path, out->str);
        g_string_free(out, TRUE); g_free(data);
    }
    nema_core_mark_dirty(core, "xrdb");
    g_free(line); g_free(k); g_free(base); g_free(val); g_free(path);
    return ok;
}

/* ------------------------------------------------------------------ */
/* icewm: <ICEWM_PRIVCFG>/preferences                                  */
/* ------------------------------------------------------------------ */

static gboolean icewm_set(const char *key, const char *value) {
    char *dir = nema_icewm_dir(), *path = g_build_filename(dir, "preferences", NULL);
    gboolean ok = nema_conf_set(path, key, value, FALSE);
    g_free(path); g_free(dir);
    return ok;
}

static gboolean w_icewm(NemaCore *core, const char *key, const char *text) {
    char *val; gboolean ok;
    if (g_str_has_prefix(key, "@count:")) {          /* WorkspaceNames from a count */
        int n = CLAMP(atoi(text), 1, 12); GString *s = g_string_new(NULL);
        for (int i = 1; i <= n; i++) g_string_append_printf(s, "%s\"%d\"", i > 1 ? "," : "", i);
        ok = icewm_set(key + 7, s->str);
        g_string_free(s, TRUE);
    } else {
        if (g_str_has_suffix(key, "FontNameXft")) { char *x = nema_pango_to_xft(text); val = g_strdup_printf("\"%s\"", x); g_free(x); }
        else if (!strcmp(text, "true")) val = g_strdup("1");
        else if (!strcmp(text, "false")) val = g_strdup("0");
        else if (g_ascii_isdigit(*text) || (*text == '-' && g_ascii_isdigit(text[1]))) { char *e; g_ascii_strtod(text, &e); val = *e ? g_strdup_printf("\"%s\"", text) : g_strdup(text); }
        else val = g_strdup_printf("\"%s\"", text);
        ok = icewm_set(key, val);
        g_free(val);
    }
    if (ok) nema_core_mark_dirty(core, "icewm");
    return ok;
}

/* wallpaper: IceWM prefs (persistent) + a live setter if one is installed */
static gboolean w_wallpaper(NemaCore *core, const char *key, const char *text) {
    char *img = nema_core_get_text(core, "desktop.background.image");
    char *mode = nema_core_get_text(core, "desktop.background.mode");
    char *col = nema_core_get_text(core, "desktop.background.color");
    gboolean scaled_m = !strcmp(mode, "zoom") || !strcmp(mode, "scaled") || !strcmp(mode, "stretched") || !strcmp(mode, "spanned") || !strcmp(mode, "wallpaper");
    gboolean center = !strcmp(mode, "centered"), ok, live = FALSE;
    char *q;
    q = g_strdup_printf("\"%s\"", (*img && strcmp(mode, "none")) ? img : ""); ok = icewm_set("DesktopBackgroundImage", q); g_free(q);
    ok &= icewm_set("DesktopBackgroundScaled", scaled_m ? "1" : "0");
    ok &= icewm_set("DesktopBackgroundCenter", center ? "1" : "0");
    q = g_strdup_printf("\"%s\"", *col ? col : "#233448"); ok &= icewm_set("DesktopBackgroundColor", q); g_free(q);
    if (ok && have_x()) {
        if (*img && strcmp(mode, "none")) {
            const char *fm = center ? "--bg-center" : !strcmp(mode, "stretched") ? "--bg-scale" : "--bg-fill";
            char *a1[] = {"feh", (char *)fm, img, NULL};
            char *a2[] = {"hsetroot", center ? "-center" : "-fill", img, NULL};
            char *a3[] = {"xwallpaper", center ? "--center" : "--zoom", img, NULL};
            live = run(a1, NULL) || run(a2, NULL) || run(a3, NULL);
        } else {
            char *a[] = {"xsetroot", "-solid", *col ? col : "#233448", NULL};
            live = run(a, NULL);
        }
    }
    if (!live) nema_core_mark_dirty(core, "icewm");      /* IceWM redraws the root on restart */
    g_free(img); g_free(mode); g_free(col);
    return ok;
}

/* ------------------------------------------------------------------ */
/* panel.conf and idle.conf                                            */
/* ------------------------------------------------------------------ */

static gboolean w_panel(NemaCore *core, const char *key, const char *text) {
    char *path = nema_config_file("panel.conf");
    gboolean ok = nema_conf_set(path, key, text, TRUE);
    g_free(path);
    if (ok) nema_core_mark_dirty(core, "panel");
    return ok;
}

/* nema.conf is a shell fragment read by the Nema desktop tools: KEY="value" */
static gboolean w_nemaconf(NemaCore *core, const char *key, const char *text) {
    for (const char *p = text; *p; p++) if (!g_ascii_isalnum(*p) && !strchr("._-+", *p)) return FALSE;
    char *path = nema_config_file("nema.conf"), *q = g_strdup_printf("\"%s\"", text);
    gboolean ok = nema_conf_set(path, key, q, FALSE);
    g_free(q); g_free(path);
    return ok;
}

static gboolean w_idle(NemaCore *core, const char *key, const char *text) {
    char *path = nema_config_file("idle.conf");
    gboolean ok = nema_conf_set(path, key, text, FALSE);
    g_free(path);
    return ok;
}

/* ------------------------------------------------------------------ */
/* gtkcss: accent colour as a managed block in gtk-3.0/gtk.css, 4.0    */
/* ------------------------------------------------------------------ */

static const char *accent_hex(const char *name) {
    static const char *const t[][2] = {{"blue", "#3584e4"}, {"teal", "#2190a4"}, {"green", "#3a944a"}, {"yellow", "#c88800"},
                                       {"orange", "#ed5b00"}, {"red", "#e62d42"}, {"pink", "#d56199"}, {"purple", "#9141ac"}, {"slate", "#6f8396"}};
    for (guint i = 0; i < G_N_ELEMENTS(t); i++) if (!strcmp(t[i][0], name)) return t[i][1];
    return "#3584e4";
}

#define CSS_BEGIN "/* nema-settings: begin */"
#define CSS_END "/* nema-settings: end */"

static gboolean w_gtkcss(NemaCore *core, const char *key, const char *text) {
    static const char *const dirs[] = {"gtk-3.0", "gtk-4.0"};
    const char *hex = accent_hex(text); gboolean any = FALSE;
    for (int i = 0; i < 2; i++) {
        char *path = g_build_filename(g_get_user_config_dir(), dirs[i], "gtk.css", NULL), *old = NULL, *keep, *out;
        char *b, *e;
        if (!g_file_get_contents(path, &old, NULL, NULL)) old = g_strdup("");
        b = strstr(old, CSS_BEGIN); e = b ? strstr(b, CSS_END) : NULL;
        if (b && e) { *b = 0; keep = g_strconcat(old, e + strlen(CSS_END) + (e[strlen(CSS_END)] == '\n'), NULL); }
        else keep = g_strdup(old);
        out = g_strdup_printf("%s%s\n@define-color accent_color %s;\n@define-color accent_bg_color %s;\n@define-color theme_selected_bg_color %s;\n%s\n",
                              keep, CSS_BEGIN, hex, hex, hex, CSS_END);
        if (write_file(path, out)) any = TRUE;
        g_free(out); g_free(keep); g_free(old); g_free(path);
    }
    return any;
}

/* fontconfig: default sans / monospace families */
static gboolean w_fontconfig(NemaCore *core, const char *key, const char *text) {
    char *ui = nema_core_get_text(core, "appearance.font.interface"), *mono = nema_core_get_text(core, "appearance.font.monospace");
    char *fu = nema_pango_family(ui), *fm = nema_pango_family(mono), *path, *xml, *eu, *em;
    gboolean ok;
    eu = g_markup_escape_text(fu, -1); em = g_markup_escape_text(fm, -1);
    path = g_build_filename(g_get_user_config_dir(), "fontconfig", "conf.d", "60-nema-fonts.conf", NULL);
    xml = g_strdup_printf("<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"fonts.dtd\">\n<!-- written by nema-settings -->\n<fontconfig>\n"
                          "  <alias binding=\"same\"><family>sans-serif</family><prefer><family>%s</family></prefer></alias>\n"
                          "  <alias binding=\"same\"><family>monospace</family><prefer><family>%s</family></prefer></alias>\n</fontconfig>\n", eu, em);
    ok = write_file(path, xml);
    g_free(xml); g_free(path); g_free(eu); g_free(em); g_free(fu); g_free(fm); g_free(ui); g_free(mono);
    return ok;
}

/* ------------------------------------------------------------------ */
/* xinput: pointer devices (libinput properties)                       */
/* ------------------------------------------------------------------ */

static gboolean w_xinput(NemaCore *core, const char *key, const char *text) {
    static const char *const map[][2] = {
        {"natural-scroll", "libinput Natural Scrolling Enabled"}, {"tap", "libinput Tapping Enabled"},
        {"left-handed", "libinput Left Handed Enabled"}, {"middle-emulation", "libinput Middle Emulation Enabled"},
        {"dwt", "libinput Disable While Typing Enabled"}, {"accel", "libinput Accel Speed"}};
    const char *prop = NULL; char *ids = NULL, *val; gboolean any = FALSE;
    for (guint i = 0; i < G_N_ELEMENTS(map); i++) if (!strcmp(map[i][0], key)) prop = map[i][1];
    if (!prop || !have_x()) return FALSE;
    { char *a[] = {"xinput", "list", "--id-only", NULL}; if (!run(a, &ids) || !ids) return FALSE; }
    val = as_num(text);
    char **id = g_strsplit(ids, "\n", -1);
    for (int i = 0; id[i]; i++) {
        char *props = NULL;
        if (!*id[i]) continue;
        char *a[] = {"xinput", "list-props", id[i], NULL};
        if (run(a, &props) && props && strstr(props, prop)) {
            char *b[] = {"xinput", "set-prop", id[i], (char *)prop, val, NULL};
            if (run(b, NULL)) any = TRUE;
        }
        g_free(props);
    }
    g_strfreev(id); g_free(ids); g_free(val);
    return any;
}

/* ------------------------------------------------------------------ */
/* mimeapps: default applications                                      */
/* ------------------------------------------------------------------ */

static gboolean w_mimeapps(NemaCore *core, const char *key, const char *text) {
    char *path = g_build_filename(g_get_user_config_dir(), "mimeapps.list", NULL), *data;
    GKeyFile *kf = g_key_file_new(); gboolean ok;
    char **mimes = g_strsplit(key, ";", -1);
    g_key_file_load_from_file(kf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
    for (int i = 0; mimes[i]; i++) {
        if (!*mimes[i]) continue;
        if (*text) g_key_file_set_string(kf, "Default Applications", mimes[i], text);
        else g_key_file_remove_key(kf, "Default Applications", mimes[i], NULL);
    }
    data = g_key_file_to_data(kf, NULL, NULL);
    ok = write_file(path, data);
    g_free(data); g_strfreev(mimes); g_key_file_free(kf); g_free(path);
    return ok;
}

/* night light via redshift / gammastep (one-shot colour temperature) */
static gboolean w_nightlight(NemaCore *core, const char *key, const char *text) {
    char *en = nema_core_get_text(core, "desktop.nightlight.enabled"), *tmp = nema_core_get_text(core, "desktop.nightlight.temperature");
    gboolean on = !strcmp(en, "true"), ok = FALSE;
    if (have_x()) {
        const char *tools[] = {"redshift", "gammastep"};
        for (int i = 0; i < 2 && !ok; i++) {
            if (!have_tool(tools[i])) continue;
            if (on) { char *a[] = {(char *)tools[i], "-P", "-O", tmp, NULL}; ok = run(a, NULL); }
            else { char *a[] = {(char *)tools[i], "-x", NULL}; ok = run(a, NULL); }
        }
    }
    g_free(en); g_free(tmp);
    return ok;
}

/* optional hook into the Nema desktop, if installed: nema-theme light|dark */
static gboolean w_cli(NemaCore *core, const char *key, const char *text) {
    char *a[] = {(char *)key, (char *)text, NULL};
    return run(a, NULL);
}

/* ------------------------------------------------------------------ */

static const struct { const char *name; gboolean (*fn)(NemaCore *, const char *, const char *); } WRITERS[] = {
    {"gtk", w_gtk}, {"xsettings", w_xsettings}, {"xrdb", w_xrdb}, {"icewm", w_icewm}, {"wallpaper", w_wallpaper},
    {"panel", w_panel}, {"idle", w_idle}, {"gtkcss", w_gtkcss}, {"fontconfig", w_fontconfig}, {"xinput", w_xinput},
    {"mimeapps", w_mimeapps}, {"nightlight", w_nightlight}, {"nemaconf", w_nemaconf}, {"cli", w_cli}};

gboolean nema_writer_apply(NemaCore *core, const char *writer, const char *key, const char *text) {
    for (guint i = 0; i < G_N_ELEMENTS(WRITERS); i++) if (!strcmp(WRITERS[i].name, writer)) return WRITERS[i].fn(core, key, text);
    g_warning("nema: unknown writer '%s'", writer);
    return FALSE;
}

void nema_writers_flush(NemaCore *core, GHashTable *dirty, gboolean allow_restart) {
    if (g_hash_table_contains(dirty, "xrdb") && have_x()) {
        char *f = nema_config_file("Xresources"); char *a[] = {"xrdb", "-merge", f, NULL};
        run(a, NULL); g_free(f);
    }
    if (g_hash_table_contains(dirty, "panel") && have_tool("nema-panel")) { char *a[] = {"nema-panel", "ctl", "reload", NULL}; run(a, NULL); }
    if (allow_restart && g_hash_table_contains(dirty, "icewm") && have_x() && !g_getenv("NEMA_NO_RESTART")) {
        char *a[] = {"pgrep", "-x", "icewm", NULL};
        if (run(a, NULL)) { char *b[] = {"icewm", "--restart", NULL}; run(b, NULL); }
    }
}
