/* Installed applications (by mime type) and XDG autostart entries. */
#include "nema-system.h"
#include "nema-core.h"
#include <glib/gstdio.h>
#include <string.h>

static void app_free(gpointer p) { NemaApp *a = p; g_free(a->id); g_free(a->name); g_free(a); }
static void startup_free(gpointer p) { NemaStartup *a = p; g_free(a->id); g_free(a->name); g_free(a->exec); g_free(a); }
static int app_cmp(gconstpointer a, gconstpointer b) { return g_utf8_collate((*(NemaApp *const *)a)->name, (*(NemaApp *const *)b)->name); }
static int st_cmp(gconstpointer a, gconstpointer b) { return g_utf8_collate((*(NemaStartup *const *)a)->name, (*(NemaStartup *const *)b)->name); }

static void scan_apps(GPtrArray *out, GHashTable *seen, const char *dir, char **mimes) {
    GDir *d = g_dir_open(dir, 0, NULL); const char *n;
    if (!d) return;
    while ((n = g_dir_read_name(d))) {
        if (!g_str_has_suffix(n, ".desktop") || g_hash_table_contains(seen, n)) continue;
        char *p = g_build_filename(dir, n, NULL); GKeyFile *kf = g_key_file_new();
        g_hash_table_add(seen, g_strdup(n));
        if (g_key_file_load_from_file(kf, p, G_KEY_FILE_NONE, NULL) &&
            !g_key_file_get_boolean(kf, "Desktop Entry", "NoDisplay", NULL) && !g_key_file_get_boolean(kf, "Desktop Entry", "Hidden", NULL)) {
            char **have = g_key_file_get_string_list(kf, "Desktop Entry", "MimeType", NULL, NULL);
            gboolean hit = FALSE;
            for (int i = 0; have && have[i] && !hit; i++) for (int j = 0; mimes[j]; j++) if (*mimes[j] && !strcmp(have[i], mimes[j])) hit = TRUE;
            if (hit) {
                NemaApp *a = g_new0(NemaApp, 1);
                char *nm = g_key_file_get_locale_string(kf, "Desktop Entry", "Name", NULL, NULL);
                a->id = g_strdup(n); a->name = nm ? nm : g_strdup(n);
                g_ptr_array_add(out, a);
            }
            g_strfreev(have);
        }
        g_key_file_free(kf); g_free(p);
    }
    g_dir_close(d);
}

GPtrArray *nema_apps_for_mime(const char *mimes) {
    GPtrArray *out = g_ptr_array_new_with_free_func(app_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char **m = g_strsplit(mimes ? mimes : "", ";", -1), *p;
    p = g_build_filename(g_get_user_data_dir(), "applications", NULL); scan_apps(out, seen, p, m); g_free(p);
    for (const char *const *d = g_get_system_data_dirs(); *d; d++) { p = g_build_filename(*d, "applications", NULL); scan_apps(out, seen, p, m); g_free(p); }
    g_ptr_array_sort(out, app_cmp);
    g_strfreev(m); g_hash_table_destroy(seen);
    return out;
}

char *nema_app_name(const char *id) {
    char *name = NULL;
    if (!id || !*id) return g_strdup("");
    const char *const *sys = g_get_system_data_dirs();
    char *user = g_build_filename(g_get_user_data_dir(), "applications", id, NULL);
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, user, G_KEY_FILE_NONE, NULL)) name = g_key_file_get_locale_string(kf, "Desktop Entry", "Name", NULL, NULL);
    for (; !name && *sys; sys++) {
        char *p = g_build_filename(*sys, "applications", id, NULL);
        if (g_key_file_load_from_file(kf, p, G_KEY_FILE_NONE, NULL)) name = g_key_file_get_locale_string(kf, "Desktop Entry", "Name", NULL, NULL);
        g_free(p);
    }
    g_free(user); g_key_file_free(kf);
    return name ? name : g_strdup(id);
}

char *nema_app_system_default(const char *mime) {
    char *p = g_build_filename(g_get_user_config_dir(), "mimeapps.list", NULL), *r = NULL;
    GKeyFile *kf = g_key_file_new();
    if (g_key_file_load_from_file(kf, p, G_KEY_FILE_NONE, NULL)) r = g_key_file_get_string(kf, "Default Applications", mime, NULL);
    g_key_file_free(kf); g_free(p);
    return r;
}

/* ---- autostart ---- */

static char *user_dir(void) { return g_build_filename(g_get_user_config_dir(), "autostart", NULL); }

static NemaStartup *load_entry(const char *path, const char *id, gboolean user) {
    GKeyFile *kf = g_key_file_new(); NemaStartup *s = NULL;
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL) && g_key_file_has_group(kf, "Desktop Entry")) {
        s = g_new0(NemaStartup, 1);
        s->id = g_strdup(id);
        s->name = g_key_file_get_locale_string(kf, "Desktop Entry", "Name", NULL, NULL);
        if (!s->name) s->name = g_strdup(id);
        s->exec = g_key_file_get_string(kf, "Desktop Entry", "Exec", NULL);
        s->enabled = !g_key_file_get_boolean(kf, "Desktop Entry", "Hidden", NULL) &&
                     (!g_key_file_has_key(kf, "Desktop Entry", "X-GNOME-Autostart-enabled", NULL) || g_key_file_get_boolean(kf, "Desktop Entry", "X-GNOME-Autostart-enabled", NULL));
        s->user_created = user;
        /* entries owned by the desktop session itself are not for the user to switch off here */
        if (g_key_file_has_key(kf, "Desktop Entry", "X-Nema-Provides", NULL) || g_key_file_get_boolean(kf, "Desktop Entry", "NoDisplay", NULL)) { startup_free(s); s = NULL; }
    }
    g_key_file_free(kf);
    return s;
}

GPtrArray *nema_autostart_list(void) {
    GPtrArray *out = g_ptr_array_new_with_free_func(startup_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(dirs, user_dir());
    for (const char *const *d = g_get_system_config_dirs(); *d; d++) g_ptr_array_add(dirs, g_build_filename(*d, "autostart", NULL));
    for (guint i = 0; i < dirs->len; i++) {
        GDir *d = g_dir_open(dirs->pdata[i], 0, NULL); const char *n;
        if (!d) continue;
        while ((n = g_dir_read_name(d))) {
            if (!g_str_has_suffix(n, ".desktop") || g_hash_table_contains(seen, n)) continue;
            g_hash_table_add(seen, g_strdup(n));
            char *p = g_build_filename(dirs->pdata[i], n, NULL);
            char *sys = NULL; gboolean user_only = TRUE;
            for (guint j = 1; j < dirs->len && user_only; j++) { sys = g_build_filename(dirs->pdata[j], n, NULL); if (g_file_test(sys, G_FILE_TEST_EXISTS)) user_only = FALSE; g_free(sys); }
            NemaStartup *s = load_entry(p, n, i == 0 && user_only);
            if (s) g_ptr_array_add(out, s);
            g_free(p);
        }
        g_dir_close(d);
    }
    g_ptr_array_sort(out, st_cmp);
    g_ptr_array_unref(dirs); g_hash_table_destroy(seen);
    return out;
}

static char *find_entry(const char *id, gboolean *is_user) {
    char *p = g_build_filename(g_get_user_config_dir(), "autostart", id, NULL);
    if (g_file_test(p, G_FILE_TEST_EXISTS)) { *is_user = TRUE; return p; }
    g_free(p);
    for (const char *const *d = g_get_system_config_dirs(); *d; d++) {
        p = g_build_filename(*d, "autostart", id, NULL);
        if (g_file_test(p, G_FILE_TEST_EXISTS)) { *is_user = FALSE; return p; }
        g_free(p);
    }
    return NULL;
}

static gboolean bad_id(const char *id) { return !id || !*id || strchr(id, '/') || !g_str_has_suffix(id, ".desktop"); }

gboolean nema_autostart_set_enabled(const char *id, gboolean enabled, GError **err) {
    gboolean is_user, ok; char *src, *dst, *data; GKeyFile *kf = g_key_file_new(); char *dir = user_dir();
    if (bad_id(id)) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_INVALID, "invalid startup entry '%s'", id ? id : ""); g_free(dir); g_key_file_free(kf); return FALSE; }
    src = find_entry(id, &is_user);
    if (!src) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_UNKNOWN_KEY, "no startup entry '%s'", id); g_free(dir); g_key_file_free(kf); return FALSE; }
    dst = g_build_filename(dir, id, NULL);
    if (!g_key_file_load_from_file(kf, src, G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS, err)) { ok = FALSE; goto out; }
    if (enabled) { g_key_file_remove_key(kf, "Desktop Entry", "Hidden", NULL); g_key_file_remove_key(kf, "Desktop Entry", "X-GNOME-Autostart-enabled", NULL); }
    else g_key_file_set_boolean(kf, "Desktop Entry", "Hidden", TRUE);
    g_mkdir_with_parents(dir, 0755);
    data = g_key_file_to_data(kf, NULL, NULL);
    ok = g_file_set_contents(dst, data, -1, err);
    g_free(data);
out:
    g_free(src); g_free(dst); g_free(dir); g_key_file_free(kf);
    return ok;
}

gboolean nema_autostart_add(const char *name, const char *exec, GError **err) {
    char *slug, *id, *path, *data, *dir = user_dir(); GKeyFile *kf; gboolean ok; GString *s = g_string_new(NULL);
    if (!name || !*name || !exec || !*exec) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_INVALID, "a name and a command are required"); g_free(dir); g_string_free(s, TRUE); return FALSE; }
    for (const char *p = name; *p; p++) g_string_append_c(s, g_ascii_isalnum(*p) ? g_ascii_tolower(*p) : '-');
    slug = g_string_free(s, FALSE);
    id = g_strdup_printf("nema-user-%s.desktop", slug);
    path = g_build_filename(dir, id, NULL);
    kf = g_key_file_new();
    g_key_file_set_string(kf, "Desktop Entry", "Type", "Application");
    g_key_file_set_string(kf, "Desktop Entry", "Name", name);
    g_key_file_set_string(kf, "Desktop Entry", "Exec", exec);
    g_key_file_set_boolean(kf, "Desktop Entry", "Terminal", FALSE);
    g_mkdir_with_parents(dir, 0755);
    data = g_key_file_to_data(kf, NULL, NULL);
    ok = g_file_set_contents(path, data, -1, err);
    g_free(data); g_key_file_free(kf); g_free(path); g_free(id); g_free(slug); g_free(dir);
    return ok;
}

gboolean nema_autostart_remove(const char *id, GError **err) {
    gboolean is_user; char *p;
    if (bad_id(id)) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_INVALID, "invalid startup entry '%s'", id ? id : ""); return FALSE; }
    p = find_entry(id, &is_user);
    if (!p) return TRUE;
    if (is_user) { g_unlink(p); g_free(p); return TRUE; }
    g_free(p);
    return nema_autostart_set_enabled(id, FALSE, err);        /* system entry: switch off instead of deleting */
}

/* ---- terminal emulators ---- */
static const struct { const char *prog, *name; } TERMS[] = {
    {"hel-terminal", "Helwan Terminal"}, {"xfce4-terminal", "Xfce Terminal"}, {"gnome-terminal", "GNOME Terminal"}, {"kgx", "Console"},
    {"konsole", "Konsole"}, {"kitty", "kitty"}, {"alacritty", "Alacritty"}, {"wezterm", "WezTerm"}, {"foot", "foot"}, {"tilix", "Tilix"},
    {"terminator", "Terminator"}, {"lxterminal", "LXTerminal"}, {"qterminal", "QTerminal"}, {"mate-terminal", "MATE Terminal"},
    {"sakura", "Sakura"}, {"terminology", "Terminology"}, {"cool-retro-term", "Cool Retro Term"}, {"st", "st"}, {"urxvt", "rxvt-unicode"}, {"xterm", "XTerm"}};
static void term_add(GPtrArray *r, const char *prog, const char *name) {
    for (guint i = 0; i < r->len; i++) if (!strcmp(((NemaApp *)r->pdata[i])->id, prog)) return;
    NemaApp *a = g_new0(NemaApp, 1); a->id = g_strdup(prog); a->name = g_strdup(name); g_ptr_array_add(r, a);
}
static void term_scan_dir(GPtrArray *r, const char *dir) {
    char *apps = g_build_filename(dir, "applications", NULL); GDir *d = g_dir_open(apps, 0, NULL); const char *f;
    while (d && (f = g_dir_read_name(d))) {
        if (!g_str_has_suffix(f, ".desktop")) continue;
        char *path = g_build_filename(apps, f, NULL); GKeyFile *kf = g_key_file_new();
        if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL) && !g_key_file_get_boolean(kf, "Desktop Entry", "Hidden", NULL)
            && !g_key_file_get_boolean(kf, "Desktop Entry", "NoDisplay", NULL)) {
            char *cats = g_key_file_get_string(kf, "Desktop Entry", "Categories", NULL), *exec = g_key_file_get_string(kf, "Desktop Entry", "Exec", NULL);
            if (cats && exec && strstr(cats, "TerminalEmulator")) {
                char **argv = NULL; int argc = 0;
                if (g_shell_parse_argv(exec, &argc, &argv, NULL) && argc > 0) {
                    char *prog = g_path_get_basename(argv[0]); char *found = g_find_program_in_path(prog);
                    gboolean ok = found != NULL; for (const char *c = prog; *c; c++) if (!g_ascii_isalnum(*c) && !strchr("._-+", *c)) ok = FALSE;
                    if (ok) { char *name = g_key_file_get_locale_string(kf, "Desktop Entry", "Name", NULL, NULL); term_add(r, prog, name ? name : prog); g_free(name); }
                    g_free(found); g_free(prog);
                }
                g_strfreev(argv);
            }
            g_free(cats); g_free(exec);
        }
        g_key_file_free(kf); g_free(path);
    }
    if (d) g_dir_close(d);
    g_free(apps);
}
static gint term_cmp(gconstpointer a, gconstpointer b) {
    return g_utf8_collate((*(NemaApp *const *)a)->name, (*(NemaApp *const *)b)->name);
}
/* Installed terminal emulators: every application whose desktop file has the TerminalEmulator category
 * (the standard way programs declare it) plus a list of well-known ones found in PATH. */
GPtrArray *nema_terminals(void) {
    GPtrArray *r = g_ptr_array_new_with_free_func(app_free);
    const char *const *sys = g_get_system_data_dirs();
    term_scan_dir(r, g_get_user_data_dir());
    for (int i = 0; sys[i]; i++) term_scan_dir(r, sys[i]);
    for (guint i = 0; i < G_N_ELEMENTS(TERMS); i++) { char *p = g_find_program_in_path(TERMS[i].prog); if (p) { term_add(r, TERMS[i].prog, TERMS[i].name); g_free(p); } }
    g_ptr_array_sort(r, term_cmp);
    return r;
}
char *nema_terminal_name(const char *program) {
    GPtrArray *l = nema_terminals(); char *n = NULL;
    for (guint i = 0; i < l->len && !n; i++) if (!strcmp(((NemaApp *)l->pdata[i])->id, program)) n = g_strdup(((NemaApp *)l->pdata[i])->name);
    g_ptr_array_unref(l);
    return n ? n : g_strdup(program);
}
