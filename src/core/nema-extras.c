#include "nema-extras.h"
#include <glib/gstdio.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ERR(...) g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_INVALID, __VA_ARGS__)

static char *run(const char *cmd) {
    gint st = 0; char *out = NULL; char *argv[] = {"/bin/sh", "-c", (char *)cmd, NULL};
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, &st, NULL) || !g_spawn_check_wait_status(st, NULL)) { g_free(out); return NULL; }
    return out ? out : g_strdup("");
}
/* argv-style runner: never builds a shell string from user input. */
static gboolean runv(char **argv, GError **err) {
    gint st = 0; char *se = NULL; GError *e = NULL;
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL, NULL, NULL, NULL, &se, &st, &e)) {
        ERR("%s: %s", argv[0], e->message); g_error_free(e); g_free(se); return FALSE; }
    if (!g_spawn_check_wait_status(st, NULL)) {
        if (se) g_strstrip(se);
        ERR("%s failed%s%s", argv[0], se && *se ? ": " : "", se ? se : ""); g_free(se); return FALSE; }
    g_free(se); return TRUE;
}
static gboolean valid_ident(const char *s) {   /* output / device names: no spaces, no shell or option characters */
    if (!s || !*s || *s == '-') return FALSE;
    for (const char *p = s; *p; p++) if (!g_ascii_isalnum(*p) && !strchr("._-:+@", *p)) return FALSE;
    return TRUE;
}

/* =============================== displays =============================== */
static void output_free(gpointer p) {
    NemaOutput *o = p; g_free(o->name); g_free(o->rotation); g_free(o->current);
    if (o->modes) g_ptr_array_unref(o->modes);
    g_free(o);
}
GPtrArray *nema_display_list(void) {
    GPtrArray *res = g_ptr_array_new_with_free_func(output_free);
    char *out = run("xrandr --query"); if (!out) return res;
    char **lines = g_strsplit(out, "\n", -1); NemaOutput *cur = NULL;
    for (int i = 0; lines[i]; i++) {
        char *l = lines[i];
        if (!*l || g_str_has_prefix(l, "Screen ")) continue;
        if (!g_ascii_isspace(*l)) {
            char **t = g_strsplit(l, " ", -1);
            cur = NULL;
            if (t[0] && t[1] && (!strcmp(t[1], "connected") || !strcmp(t[1], "disconnected"))) {
                cur = g_new0(NemaOutput, 1); cur->name = g_strdup(t[0]); cur->connected = !strcmp(t[1], "connected");
                cur->rotation = g_strdup("normal"); cur->modes = g_ptr_array_new_with_free_func(g_free);
                for (int k = 2; t[k]; k++) {
                    int w, h, x, y;
                    if (!strcmp(t[k], "primary")) cur->primary = TRUE;
                    else if (sscanf(t[k], "%dx%d+%d+%d", &w, &h, &x, &y) == 4) { cur->active = TRUE; cur->w = w; cur->h = h; cur->x = x; cur->y = y; }
                    else if (!strcmp(t[k], "left") || !strcmp(t[k], "right") || !strcmp(t[k], "inverted")) { g_free(cur->rotation); cur->rotation = g_strdup(t[k]); }
                    else if (t[k][0] == '(') break;
                }
                g_ptr_array_add(res, cur);
            }
            g_strfreev(t);
        } else if (cur) {
            char **t = g_strsplit_set(g_strstrip(l), " \t", -1); int w, h;
            if (t[0] && sscanf(t[0], "%dx%d", &w, &h) == 2) {
                char *res_s = g_strdup_printf("%dx%d", w, h);
                for (int k = 1; t[k]; k++) {
                    if (!*t[k]) continue;
                    double r = g_ascii_strtod(t[k], NULL); if (r <= 0 && !strchr(t[k], '*') && !g_ascii_isdigit(*t[k])) continue;
                    g_ptr_array_add(cur->modes, g_strdup_printf("%s@%.2f", res_s, r));
                    if (strchr(t[k], '*')) { g_free(cur->current); cur->current = g_strdup(res_s); cur->rate = r; }
                }
                g_free(res_s);
            }
            g_strfreev(t);
        }
    }
    g_strfreev(lines); g_free(out); return res;
}
/* remember the layout for the next login (nema-display belongs to the desktop; fine when absent) */
static gboolean saved(gboolean ok) {
    if (ok) g_spawn_command_line_sync("nema-display save", NULL, NULL, NULL, NULL);
    return ok;
}
static gboolean xr(GError **err, ...) {
    GPtrArray *a = g_ptr_array_new(); const char *s; va_list ap; va_start(ap, err);
    g_ptr_array_add(a, (gpointer)"xrandr");
    while ((s = va_arg(ap, const char *))) g_ptr_array_add(a, (gpointer)s);
    va_end(ap); g_ptr_array_add(a, NULL);
    gboolean ok = runv((char **)a->pdata, err); g_ptr_array_free(a, TRUE); return saved(ok);
}
gboolean nema_display_set(const char *name, const char *mode, double rate, const char *rotation, GError **err) {
    if (!valid_ident(name)) { ERR("invalid output name"); return FALSE; }
    char rbuf[32]; GPtrArray *a = g_ptr_array_new();
    g_ptr_array_add(a, (gpointer)"xrandr"); g_ptr_array_add(a, (gpointer)"--output"); g_ptr_array_add(a, (gpointer)name);
    if (mode && *mode) {
        int w, h; char c;
        if (sscanf(mode, "%dx%d%c", &w, &h, &c) != 2 || w < 320 || h < 200) { ERR("invalid mode '%s' (use 1920x1080)", mode); g_ptr_array_free(a, TRUE); return FALSE; }
        g_ptr_array_add(a, (gpointer)"--mode"); g_ptr_array_add(a, (gpointer)mode);
        if (rate > 0) { g_snprintf(rbuf, sizeof rbuf, "%.2f", rate); g_ptr_array_add(a, (gpointer)"--rate"); g_ptr_array_add(a, rbuf); }
    } else g_ptr_array_add(a, (gpointer)"--auto");
    if (rotation && *rotation) {
        if (!g_strv_contains((const char *[]){"normal", "left", "right", "inverted", NULL}, rotation)) { ERR("rotation must be normal, left, right or inverted"); g_ptr_array_free(a, TRUE); return FALSE; }
        g_ptr_array_add(a, (gpointer)"--rotate"); g_ptr_array_add(a, (gpointer)rotation);
    }
    g_ptr_array_add(a, NULL);
    gboolean ok = runv((char **)a->pdata, err); g_ptr_array_free(a, TRUE); return saved(ok);
}
gboolean nema_display_off(const char *name, GError **err) {
    if (!valid_ident(name)) { ERR("invalid output name"); return FALSE; }
    GPtrArray *l = nema_display_list(); guint active = 0;
    for (guint i = 0; i < l->len; i++) if (((NemaOutput *)l->pdata[i])->active) active++;
    g_ptr_array_unref(l);
    if (active <= 1) { ERR("refusing to switch off the only active display"); return FALSE; }
    return xr(err, "--output", name, "--off", NULL);
}
gboolean nema_display_primary(const char *name, GError **err) {
    if (!valid_ident(name)) { ERR("invalid output name"); return FALSE; }
    return xr(err, "--output", name, "--primary", NULL);
}
gboolean nema_display_arrange(const char *name, const char *rel, const char *other, GError **err) {
    if (!valid_ident(name) || !valid_ident(other) || !strcmp(name, other)) { ERR("invalid output names"); return FALSE; }
    if (!g_strv_contains((const char *[]){"right-of", "left-of", "above", "below", "same-as", NULL}, rel)) { ERR("relation must be right-of, left-of, above, below or same-as"); return FALSE; }
    char *flag = g_strconcat("--", rel, NULL); gboolean ok = xr(err, "--output", name, "--auto", flag, other, NULL); g_free(flag); return ok;
}
gboolean nema_display_scale(const char *name, double s, GError **err) {
    if (!valid_ident(name)) { ERR("invalid output name"); return FALSE; }
    if (s < 0.5 || s > 2.0) { ERR("scale must be between 0.5 and 2.0"); return FALSE; }
    char b[32]; g_snprintf(b, sizeof b, "%.3fx%.3f", s, s);
    return xr(err, "--output", name, "--scale", b, NULL);
}

/* =============================== audio =============================== */
static void audio_free(gpointer p) { NemaAudioDev *d = p; g_free(d->name); g_free(d->desc); g_free(d); }
GPtrArray *nema_audio_list(gboolean sources) {
    GPtrArray *res = g_ptr_array_new_with_free_func(audio_free);
    char *def = run(sources ? "pactl get-default-source" : "pactl get-default-sink"); if (def) g_strstrip(def);
    char *out = run(sources ? "pactl list sources" : "pactl list sinks");
    if (out) {
        char **lines = g_strsplit(out, "\n", -1); NemaAudioDev *d = NULL;
        for (int i = 0; lines[i]; i++) {
            char *l = g_strstrip(lines[i]);
            if (g_str_has_prefix(l, "Sink #") || g_str_has_prefix(l, "Source #")) { d = g_new0(NemaAudioDev, 1); d->volume = -1; g_ptr_array_add(res, d); }
            else if (!d) continue;
            else if (g_str_has_prefix(l, "Name: ")) d->name = g_strdup(l + 6);
            else if (g_str_has_prefix(l, "Description: ")) d->desc = g_strdup(l + 13);
            else if (g_str_has_prefix(l, "Mute: ")) d->mute = !strcmp(l + 6, "yes");
            else if (g_str_has_prefix(l, "Volume: ") && d->volume < 0) { const char *p = strchr(l, '%'); if (p) { while (p > l && g_ascii_isdigit(p[-1])) p--; d->volume = atoi(p); } }
        }
        g_strfreev(lines); g_free(out);
    }
    for (guint i = 0; i < res->len;) {   /* drop incomplete rows and the "monitor of ..." pseudo inputs */
        NemaAudioDev *d = res->pdata[i];
        if (!d->name || (sources && g_str_has_suffix(d->name, ".monitor"))) { g_ptr_array_remove_index(res, i); continue; }
        if (!d->desc) d->desc = g_strdup(d->name);
        d->is_default = def && !strcmp(def, d->name); i++;
    }
    g_free(def); return res;
}
static gboolean audio_cmd(const char *verb_sink, const char *verb_source, gboolean source, const char *name, const char *arg, GError **err) {
    if (!valid_ident(name)) { ERR("invalid device name"); return FALSE; }
    char *argv[] = {"pactl", (char *)(source ? verb_source : verb_sink), (char *)name, (char *)arg, NULL};
    if (!arg) argv[3] = NULL;
    return runv(argv, err);
}
gboolean nema_audio_set_default(const char *name, gboolean source, GError **err) { return audio_cmd("set-default-sink", "set-default-source", source, name, NULL, err); }
gboolean nema_audio_set_volume(const char *name, int pct, gboolean source, GError **err) {
    char b[16]; g_snprintf(b, sizeof b, "%d%%", CLAMP(pct, 0, 150)); return audio_cmd("set-sink-volume", "set-source-volume", source, name, b, err);
}
gboolean nema_audio_set_mute(const char *name, gboolean mute, gboolean source, GError **err) { return audio_cmd("set-sink-mute", "set-source-mute", source, name, mute ? "1" : "0", err); }

/* =============================== shortcuts =============================== */
char *nema_shortcuts_path(void) {
    const char *p = g_getenv("ICEWM_PRIVCFG");
    if (p && *p) return g_build_filename(p, "keys", NULL);
    return g_build_filename(g_get_user_config_dir(), "nema", "icewm", "keys", NULL);
}
static void sc_free(gpointer p) { NemaShortcut *s = p; g_free(s->combo); g_free(s->command); g_free(s); }
static GPtrArray *read_keys(char **raw_out) {
    GPtrArray *res = g_ptr_array_new_with_free_func(sc_free); char *path = nema_shortcuts_path(), *data = NULL;
    if (g_file_get_contents(path, &data, NULL, NULL)) {
        char **ls = g_strsplit(data, "\n", -1);
        for (int i = 0; ls[i]; i++) {
            const char *l = ls[i]; while (g_ascii_isspace(*l)) l++;
            if (strncmp(l, "key", 3) || !g_ascii_isspace(l[3])) continue;
            l += 3; while (g_ascii_isspace(*l)) l++;
            if (*l != '"') continue;
            const char *e = strchr(l + 1, '"'); if (!e) continue;
            NemaShortcut *s = g_new0(NemaShortcut, 1); s->combo = g_strndup(l + 1, e - l - 1);
            e++; while (g_ascii_isspace(*e)) e++;
            s->command = g_strstrip(g_strdup(e)); g_ptr_array_add(res, s);
        }
        g_strfreev(ls);
    }
    if (raw_out) *raw_out = data; else g_free(data);
    g_free(path); return res;
}
char *nema_shortcut_normalize(const char *combo, GError **err) {
    if (!combo || !*combo) { ERR("empty shortcut"); return NULL; }
    char **parts = g_strsplit(combo, "+", -1); GString *out = g_string_new(NULL); guint n = g_strv_length(parts);
    static const char *mods[] = {"Ctrl", "Alt", "Shift", "Super", "Meta", "Hyper", NULL};
    for (guint i = 0; i < n; i++) {
        char *t = g_strstrip(parts[i]);
        if (!*t) { ERR("invalid shortcut '%s'", combo); g_string_free(out, TRUE); g_strfreev(parts); return NULL; }
        if (i + 1 < n) {
            const char *m = NULL;
            for (int k = 0; mods[k]; k++) if (!g_ascii_strcasecmp(mods[k], t)) m = mods[k];
            if (!g_ascii_strcasecmp(t, "control")) m = "Ctrl";
            if (!m) { ERR("unknown modifier '%s' (Ctrl, Alt, Shift, Super)", t); g_string_free(out, TRUE); g_strfreev(parts); return NULL; }
            g_string_append(out, m); g_string_append_c(out, '+');
        } else {
            for (const char *p = t; *p; p++) if (!g_ascii_isalnum(*p) && *p != '_') { ERR("invalid key name '%s'", t); g_string_free(out, TRUE); g_strfreev(parts); return NULL; }
            if (strlen(t) == 1) g_string_append_c(out, g_ascii_tolower(*t)); else g_string_append(out, t);
        }
    }
    g_strfreev(parts);
    char *r = g_string_free(out, FALSE);
    return r;
}
static gboolean bare_key(const char *norm) {
    if (strchr(norm, '+')) return FALSE;
    return strlen(norm) == 1 || g_ascii_isdigit(norm[0]);
}
GPtrArray *nema_shortcuts_list(void) { return read_keys(NULL); }
const char *nema_shortcut_owner(const char *combo) {
    static char *last; GError *e = NULL; char *n = nema_shortcut_normalize(combo, &e); g_clear_error(&e);
    if (!n) return NULL;
    GPtrArray *l = read_keys(NULL); g_free(last); last = NULL;
    for (guint i = 0; i < l->len; i++) { NemaShortcut *s = l->pdata[i]; char *m = nema_shortcut_normalize(s->combo, NULL);
        if (m && !g_ascii_strcasecmp(m, n)) last = g_strdup(s->command);
        g_free(m); }
    g_ptr_array_unref(l); g_free(n); return last;
}
static gboolean write_keys(GPtrArray *items, const char *raw, GError **err) {
    /* keep comments and unrelated lines of the original; rewrite only "key" lines in place */
    char *path = nema_shortcuts_path(), *dir = g_path_get_dirname(path); GString *o = g_string_new(NULL); guint next = 0;
    g_mkdir_with_parents(dir, 0755);
    char **ls = g_strsplit(raw ? raw : "", "\n", -1); int n = g_strv_length(ls);
    for (int i = 0; i < n; i++) {
        const char *l = ls[i]; while (g_ascii_isspace(*l)) l++;
        if (!strncmp(l, "key", 3) && g_ascii_isspace(l[3]) && strchr(l, '"')) {
            if (next < items->len) { NemaShortcut *s = items->pdata[next++]; g_string_append_printf(o, "key \"%s\" %s\n", s->combo, s->command); }
        } else if (i + 1 < n || *ls[i]) g_string_append_printf(o, "%s\n", ls[i]);
    }
    for (; next < items->len; next++) { NemaShortcut *s = items->pdata[next]; g_string_append_printf(o, "key \"%s\" %s\n", s->combo, s->command); }
    g_strfreev(ls);
    gboolean ok = g_file_set_contents(path, o->str, -1, err);
    g_string_free(o, TRUE); g_free(dir); g_free(path); return ok;
}
gboolean nema_shortcut_set(const char *combo, const char *command, gboolean replace, GError **err) {
    char *n = nema_shortcut_normalize(combo, err); if (!n) return FALSE;
    if (!command || !*command || strpbrk(command, "\n\r")) { ERR("the command must be one non-empty line"); g_free(n); return FALSE; }
    if (bare_key(n)) { ERR("a shortcut needs a modifier (Ctrl, Alt, Super…), otherwise it would block typing"); g_free(n); return FALSE; }
    char *raw = NULL; GPtrArray *l = read_keys(&raw); gboolean found = FALSE, ok = TRUE;
    for (guint i = 0; i < l->len; i++) {
        NemaShortcut *s = l->pdata[i]; char *m = nema_shortcut_normalize(s->combo, NULL);
        if (m && !g_ascii_strcasecmp(m, n)) {
            if (!replace && strcmp(s->command, command)) { ERR("%s is already used by: %s", n, s->command); ok = FALSE; }
            else { g_free(s->command); s->command = g_strdup(command); found = TRUE; }
        }
        g_free(m);
    }
    if (ok && !found) { NemaShortcut *s = g_new0(NemaShortcut, 1); s->combo = g_strdup(n); s->command = g_strdup(command); g_ptr_array_add(l, s); }
    if (ok) ok = write_keys(l, raw, err);
    g_ptr_array_unref(l); g_free(raw); g_free(n); return ok;
}
gboolean nema_shortcut_remove(const char *combo, GError **err) {
    char *n = nema_shortcut_normalize(combo, err); if (!n) return FALSE;
    char *raw = NULL; GPtrArray *l = read_keys(&raw); gboolean removed = FALSE;
    for (guint i = 0; i < l->len;) {
        NemaShortcut *s = l->pdata[i]; char *m = nema_shortcut_normalize(s->combo, NULL);
        if (m && !g_ascii_strcasecmp(m, n)) { g_ptr_array_remove_index(l, i); removed = TRUE; } else i++;
        g_free(m);
    }
    gboolean ok = TRUE;
    if (!removed) { ERR("no shortcut %s", n); ok = FALSE; }
    else {   /* drop the line itself: rebuild from the raw text without that combo */
        char *path = nema_shortcuts_path(); GString *o = g_string_new(NULL); char **ls = g_strsplit(raw ? raw : "", "\n", -1); int cnt = g_strv_length(ls);
        for (int i = 0; i < cnt; i++) {
            const char *p = ls[i]; while (g_ascii_isspace(*p)) p++;
            gboolean skip = FALSE;
            if (!strncmp(p, "key", 3) && g_ascii_isspace(p[3])) { const char *q = strchr(p, '"'), *e = q ? strchr(q + 1, '"') : NULL;
                if (e) { char *c = g_strndup(q + 1, e - q - 1), *m = nema_shortcut_normalize(c, NULL); skip = m && !g_ascii_strcasecmp(m, n); g_free(c); g_free(m); } }
            if (!skip && (i + 1 < cnt || *ls[i])) g_string_append_printf(o, "%s\n", ls[i]);
        }
        ok = g_file_set_contents(path, o->str, -1, err); g_string_free(o, TRUE); g_strfreev(ls); g_free(path);
    }
    g_ptr_array_unref(l); g_free(raw); g_free(n); return ok;
}
gboolean nema_shortcuts_reset(GError **err) {
    const char *cands[] = {g_getenv("NEMA_SHARE"), "/usr/share/nema-desktop", NULL}; char *src = NULL;
    for (int i = 0; cands[i] && !src; i++) { if (!*cands[i]) continue; char *p = g_build_filename(cands[i], "defaults", "icewm", "keys", NULL);
        if (g_file_test(p, G_FILE_TEST_IS_REGULAR)) src = p; else g_free(p); }
    if (!src) { ERR("the shipped default shortcuts were not found (is nema-desktop installed?)"); return FALSE; }
    char *path = nema_shortcuts_path(), *bak = g_strconcat(path, ".bak", NULL), *data = NULL; gboolean ok;
    if (g_file_test(path, G_FILE_TEST_EXISTS)) { char *old = NULL; if (g_file_get_contents(path, &old, NULL, NULL)) { g_file_set_contents(bak, old, -1, NULL); g_free(old); } }
    ok = g_file_get_contents(src, &data, NULL, err) && g_file_set_contents(path, data, -1, err);
    g_free(data); g_free(src); g_free(path); g_free(bak); return ok;
}
gboolean nema_shortcuts_apply(void) {
    if (!g_getenv("DISPLAY")) return FALSE;
    char *argv[] = {"icewm", "--restart", NULL}; return runv(argv, NULL);
}

/* =============================== snapshots =============================== */
char *nema_snapshot_dir(void) { return g_build_filename(g_get_user_config_dir(), "nema", "snapshots", NULL); }
static gboolean valid_name(const char *n) {
    if (!n || !*n || strlen(n) > 48 || *n == '.') return FALSE;
    for (const char *p = n; *p; p++) if (!g_ascii_isalnum(*p) && !strchr("._-", *p)) return FALSE;
    return TRUE;
}
static char *snap_path(const char *name) { char *d = nema_snapshot_dir(), *f = g_strconcat(name, ".ini", NULL), *p = g_build_filename(d, f, NULL); g_free(d); g_free(f); return p; }
static gint newest_first(gconstpointer a, gconstpointer b) {
    char *pa = snap_path(*(char *const *)a), *pb = snap_path(*(char *const *)b); GStatBuf sa = {0}, sb = {0};
    g_stat(pa, &sa); g_stat(pb, &sb); g_free(pa); g_free(pb);
    return sb.st_mtime != sa.st_mtime ? (sb.st_mtime > sa.st_mtime ? 1 : -1) : strcmp(*(char *const *)b, *(char *const *)a);
}
GPtrArray *nema_snapshot_list(void) {
    GPtrArray *res = g_ptr_array_new_with_free_func(g_free); char *d = nema_snapshot_dir(); GDir *dir = g_dir_open(d, 0, NULL);
    if (dir) { const char *f; while ((f = g_dir_read_name(dir))) if (g_str_has_suffix(f, ".ini")) g_ptr_array_add(res, g_strndup(f, strlen(f) - 4)); g_dir_close(dir); }
    g_ptr_array_sort(res, newest_first); g_free(d); return res;
}
static gboolean copy_file(const char *from, const char *to, GError **err) {
    char *data = NULL, *dir = g_path_get_dirname(to); g_mkdir_with_parents(dir, 0700); g_free(dir);
    if (!g_file_get_contents(from, &data, NULL, NULL)) data = g_strdup("");   /* nothing stored yet = all defaults */
    gboolean ok = g_file_set_contents(to, data, -1, err); g_free(data); return ok;
}
gboolean nema_snapshot_save(NemaCore *core, const char *name, GError **err) {
    if (!valid_name(name)) { ERR("invalid name (letters, digits, . _ - ; at most 48 characters)"); return FALSE; }
    char *p = snap_path(name); gboolean ok = copy_file(nema_core_get_path(core), p, err); g_free(p); return ok;
}
gboolean nema_snapshot_export(NemaCore *core, const char *path, GError **err) { return copy_file(nema_core_get_path(core), path, err); }
gboolean nema_snapshot_delete(const char *name, GError **err) {
    if (!valid_name(name)) { ERR("invalid name"); return FALSE; }
    char *p = snap_path(name); gboolean ok = g_remove(p) == 0; if (!ok) ERR("no snapshot '%s'", name); g_free(p); return ok;
}
static void prune_auto(void) {
    GPtrArray *l = nema_snapshot_list(); guint seen = 0;
    for (guint i = 0; i < l->len; i++) { const char *n = l->pdata[i]; if (!g_str_has_prefix(n, "auto-")) continue; if (++seen > 10) { char *p = snap_path(n); g_remove(p); g_free(p); } }
    g_ptr_array_unref(l);
}
gboolean nema_snapshot_restore(NemaCore *core, const char *src, guint *n_set, guint *n_skipped, GError **err) {
    char *path = NULL; guint ns = 0, nk = 0;
    if (strchr(src, '/')) path = g_strdup(src);
    else { if (!valid_name(src)) { ERR("invalid snapshot name"); return FALSE; } path = snap_path(src); }
    GKeyFile *kf = g_key_file_new();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, err)) { g_key_file_free(kf); g_free(path); return FALSE; }
    char *autoname = g_strdup_printf("auto-%ld", (long)time(NULL));
    if (!nema_snapshot_save(core, autoname, err)) { g_free(autoname); g_key_file_free(kf); g_free(path); return FALSE; }
    g_free(autoname); prune_auto();
    guint n; const NemaKeyDef *const *keys = nema_core_list_keys(core, &n);
    for (guint i = 0; i < n; i++) {
        char *grp = nema_key_group(keys[i]); const char *k = strchr(keys[i]->id, '.'); k = k ? k + 1 : keys[i]->id;
        char *val = g_key_file_has_key(kf, grp, k, NULL) ? g_key_file_get_string(kf, grp, k, NULL) : NULL;
        GError *e = NULL; gboolean ok = val ? nema_core_set_text(core, keys[i]->id, val, &e) : nema_core_reset(core, keys[i]->id, &e);
        if (ok) ns++; else nk++;
        g_clear_error(&e); g_free(val); g_free(grp);
    }
    if (n_set) *n_set = ns;
    if (n_skipped) *n_skipped = nk;
    g_key_file_free(kf); g_free(path); return TRUE;
}
gboolean nema_snapshot_undo(NemaCore *core, GError **err) {
    GPtrArray *l = nema_snapshot_list(); char *which = NULL;
    for (guint i = 0; i < l->len && !which; i++) if (g_str_has_prefix(l->pdata[i], "auto-")) which = g_strdup(l->pdata[i]);
    g_ptr_array_unref(l);
    if (!which) { ERR("nothing to undo"); return FALSE; }
    char *p = snap_path(which); gboolean ok = nema_snapshot_restore(core, p, NULL, NULL, err);
    if (ok) g_remove(p);   /* consumed (a new auto snapshot of the state we left was just created) */
    g_free(p); g_free(which); return ok;
}

/* =============================== about =============================== */
static void row_free(gpointer p) { NemaInfoRow *r = p; g_free(r->label); g_free(r->value); g_free(r); }
static void add_row(GPtrArray *a, const char *l, char *v) { if (!v || !*v) { g_free(v); return; } NemaInfoRow *r = g_new0(NemaInfoRow, 1); r->label = g_strdup(l); r->value = v; g_ptr_array_add(a, r); }
static char *file_field(const char *file, const char *key, gboolean strip_quotes) {
    char *d = NULL, *res = NULL; if (!g_file_get_contents(file, &d, NULL, NULL)) return NULL;
    char **ls = g_strsplit(d, "\n", -1); size_t kl = strlen(key);
    for (int i = 0; ls[i] && !res; i++) if (!strncmp(ls[i], key, kl)) { const char *v = ls[i] + kl; while (*v == ' ' || *v == '\t' || *v == ':' || *v == '=') v++;
        res = g_strstrip(g_strdup(v)); if (strip_quotes) g_strdelimit(res, "\"", ' '); g_strstrip(res); }
    g_strfreev(ls); g_free(d); return res;
}
GPtrArray *nema_about(void) {
    GPtrArray *a = g_ptr_array_new_with_free_func(row_free); struct utsname u; struct statvfs sv;
    add_row(a, "os", file_field("/etc/os-release", "PRETTY_NAME", TRUE));
    add_row(a, "host", g_strdup(g_get_host_name()));
    if (!uname(&u)) add_row(a, "kernel", g_strdup_printf("%s %s", u.sysname, u.release));
    add_row(a, "cpu", file_field("/proc/cpuinfo", "model name", FALSE));
    char *mt = file_field("/proc/meminfo", "MemTotal", FALSE), *ma = file_field("/proc/meminfo", "MemAvailable", FALSE);
    if (mt) add_row(a, "memory", g_strdup_printf("%.1f GiB total, %.1f GiB available", atof(mt) / 1048576.0, ma ? atof(ma) / 1048576.0 : 0.0));
    g_free(mt); g_free(ma);
    if (!statvfs(g_get_home_dir(), &sv)) add_row(a, "disk", g_strdup_printf("%.1f GiB free of %.1f GiB (home)", (double)sv.f_bavail * sv.f_frsize / 1073741824.0, (double)sv.f_blocks * sv.f_frsize / 1073741824.0));
    char *up = NULL; if (g_file_get_contents("/proc/uptime", &up, NULL, NULL)) { long s = (long)atof(up); add_row(a, "uptime", g_strdup_printf("%ldd %ldh %ldm", s / 86400, s % 86400 / 3600, s % 3600 / 60)); g_free(up); }
    char *st = run("xrandr --query 2>/dev/null | sed -n '1s/.*current \\([0-9]* x [0-9]*\\).*/\\1/p'"); if (st) g_strstrip(st); add_row(a, "screen", st);
    char *pv = run("pacman -Q nema-desktop nema-panel nema-settings 2>/dev/null | tr '\\n' ' '"); if (pv) g_strstrip(pv); add_row(a, "nema", pv);
    return a;
}
