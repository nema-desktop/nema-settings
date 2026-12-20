#include "nema-internal.h"
#include "nema-system.h"

#include <glib/gstdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <pango/pango.h>
#include <math.h>
#include <string.h>

G_DEFINE_QUARK(nema-core-error-quark, nema_core_error)

/* key modules (one file per settings area) */
extern const NemaKeyDef nema_keys_appearance[], nema_keys_desktop[], nema_keys_windows[], nema_keys_workspaces[],
    nema_keys_panel[], nema_keys_keyboard[], nema_keys_mouse[], nema_keys_system[];
static const NemaKeyDef *const BUILTIN_MODULES[] = {
    nema_keys_appearance, nema_keys_desktop, nema_keys_windows, nema_keys_workspaces,
    nema_keys_panel, nema_keys_keyboard, nema_keys_mouse, nema_keys_system, NULL };

typedef struct { guint id; NemaChangedFn fn; gpointer data; } Listener;
typedef struct { gint64 t; GPtrArray *names; } ScanCache;

struct _NemaCore {
    char *path;
    GKeyFile *kf;
    GHashTable *defs;   /* id -> const NemaKeyDef* */
    GPtrArray *order;   /* registration order */
    GList *listeners;
    guint next_listener;
    GFileMonitor *mon;
    guint reload_src;
    guint last_applied;
    GHashTable *dirty;  /* slow side effects queued by writers */
    ScanCache scan[3];
};

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

static gboolean fail(GError **e, NemaCoreError c, const char *fmt, ...) G_GNUC_PRINTF(3, 4);
static gboolean fail(GError **e, NemaCoreError c, const char *fmt, ...) {
    va_list ap; char *m;
    va_start(ap, fmt); m = g_strdup_vprintf(fmt, ap); va_end(ap);
    g_set_error_literal(e, NEMA_CORE_ERROR, c, m);
    g_free(m);
    return FALSE;
}

char *nema_key_group(const NemaKeyDef *def) {
    const char *dot = strchr(def->id, '.');
    return g_strndup(def->id, (gsize)(dot - def->id));
}
static void split_id(const char *id, char **grp, char **key) {
    const char *dot = strchr(id, '.');
    *grp = g_strndup(id, (gsize)(dot - id));
    *key = g_strdup(dot + 1);
}

static const GVariantType *type_for(NemaValueType t) {
    switch (t) {
        case NEMA_VALUE_BOOL: return G_VARIANT_TYPE_BOOLEAN;
        case NEMA_VALUE_INT: return G_VARIANT_TYPE_INT32;
        case NEMA_VALUE_DOUBLE: return G_VARIANT_TYPE_DOUBLE;
        default: return G_VARIANT_TYPE_STRING;
    }
}

static gboolean choice_ok(const char *choices, const char *v) {
    gboolean ok = FALSE;
    char **parts = g_strsplit(choices ? choices : "", "|", -1);
    for (int i = 0; parts[i]; i++) if (!strcmp(parts[i], v)) ok = TRUE;
    g_strfreev(parts);
    return ok;
}

/* text -> typed variant (strict) */
static GVariant *parse_text(const NemaKeyDef *d, const char *text, GError **err) {
    char *end = NULL;
    switch (d->type) {
    case NEMA_VALUE_BOOL:
        if (!g_ascii_strcasecmp(text, "true") || !strcmp(text, "1") || !g_ascii_strcasecmp(text, "on") || !g_ascii_strcasecmp(text, "yes"))
            return g_variant_ref_sink(g_variant_new_boolean(TRUE));
        if (!g_ascii_strcasecmp(text, "false") || !strcmp(text, "0") || !g_ascii_strcasecmp(text, "off") || !g_ascii_strcasecmp(text, "no"))
            return g_variant_ref_sink(g_variant_new_boolean(FALSE));
        fail(err, NEMA_CORE_ERROR_TYPE, "'%s' is not a boolean (use true/false)", text);
        return NULL;
    case NEMA_VALUE_INT: {
        gint64 v = g_ascii_strtoll(text, &end, 10);
        if (!*text || *end || v < G_MININT32 || v > G_MAXINT32) { fail(err, NEMA_CORE_ERROR_TYPE, "'%s' is not an integer", text); return NULL; }
        return g_variant_ref_sink(g_variant_new_int32((gint32)v));
    }
    case NEMA_VALUE_DOUBLE: {
        double v = g_ascii_strtod(text, &end);
        if (!*text || *end || !isfinite(v)) { fail(err, NEMA_CORE_ERROR_TYPE, "'%s' is not a number", text); return NULL; }
        return g_variant_ref_sink(g_variant_new_double(v));
    }
    default:
        return g_variant_ref_sink(g_variant_new_string(text));
    }
}

/* 4 decimals, trailing zeros trimmed: 1.35, not 1.3500000000000001 */
static char *fmt_double(double x) {
    char b[G_ASCII_DTOSTR_BUF_SIZE]; char *dot;
    g_ascii_formatd(b, sizeof b, "%.4f", x);
    dot = strchr(b, '.');
    if (dot) { char *e = b + strlen(b) - 1; while (e > dot && *e == '0') *e-- = 0; if (e == dot) *e = 0; }
    return g_strdup(b);
}

static char *variant_text(GVariant *v) {
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_BOOLEAN)) return g_strdup(g_variant_get_boolean(v) ? "true" : "false");
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_INT32)) return g_strdup_printf("%d", g_variant_get_int32(v));
    if (g_variant_is_of_type(v, G_VARIANT_TYPE_DOUBLE)) return fmt_double(g_variant_get_double(v));
    return g_strdup(g_variant_get_string(v, NULL));
}

/* ------------------------------------------------------------------ */
/* installed themes                                                    */
/* ------------------------------------------------------------------ */

static int cmp_str(gconstpointer a, gconstpointer b) { return g_ascii_strcasecmp(*(char *const *)a, *(char *const *)b); }

static void scan_dir(GPtrArray *out, const char *base, NemaKind kind) {
    GDir *d = g_dir_open(base, 0, NULL);
    const char *name;
    if (!d) return;
    while ((name = g_dir_read_name(d)) != NULL) {
        char *p = NULL; gboolean ok = FALSE;
        if (kind == NEMA_KIND_THEME_GTK) {
            p = g_build_filename(base, name, "gtk-3.0", NULL);
            ok = g_file_test(p, G_FILE_TEST_IS_DIR);
        } else if (kind == NEMA_KIND_THEME_CURSOR) {
            p = g_build_filename(base, name, "cursors", NULL);
            ok = g_file_test(p, G_FILE_TEST_IS_DIR);
        } else {
            GKeyFile *kf = g_key_file_new();
            p = g_build_filename(base, name, "index.theme", NULL);
            if (g_key_file_load_from_file(kf, p, G_KEY_FILE_NONE, NULL) &&
                g_key_file_has_key(kf, "Icon Theme", "Directories", NULL) &&
                !g_key_file_get_boolean(kf, "Icon Theme", "Hidden", NULL) && strcmp(name, "hicolor") != 0)
                ok = TRUE;
            g_key_file_free(kf);
        }
        g_free(p);
        if (!ok) continue;
        gboolean dup = FALSE;
        for (guint i = 0; i < out->len; i++) if (!strcmp(out->pdata[i], name)) dup = TRUE;
        if (!dup) g_ptr_array_add(out, g_strdup(name));
    }
    g_dir_close(d);
}

static GPtrArray *theme_list(NemaCore *core, NemaKind kind) {
    int idx = kind == NEMA_KIND_THEME_GTK ? 0 : kind == NEMA_KIND_THEME_ICON ? 1 : 2;
    ScanCache *c = &core->scan[idx];
    gint64 now = g_get_monotonic_time();
    if (c->names && now - c->t < 3 * G_USEC_PER_SEC) return c->names;
    if (c->names) g_ptr_array_unref(c->names);
    c->names = g_ptr_array_new_with_free_func(g_free);
    c->t = now;
    const char *sub = kind == NEMA_KIND_THEME_GTK ? "themes" : "icons";
    {
        char *p = g_build_filename(g_get_home_dir(), kind == NEMA_KIND_THEME_GTK ? ".themes" : ".icons", NULL);
        scan_dir(c->names, p, kind); g_free(p);
        p = g_build_filename(g_get_user_data_dir(), sub, NULL);
        scan_dir(c->names, p, kind); g_free(p);
        for (const char *const *d = g_get_system_data_dirs(); *d; d++) {
            p = g_build_filename(*d, sub, NULL);
            scan_dir(c->names, p, kind); g_free(p);
        }
    }
    g_ptr_array_sort(c->names, cmp_str);
    return c->names;
}

char **nema_core_list_choices(NemaCore *core, const char *id) {
    const NemaKeyDef *d = nema_core_lookup(core, id);
    GPtrArray *out = g_ptr_array_new();
    if (!d) { g_ptr_array_add(out, NULL); return (char **)g_ptr_array_free(out, FALSE); }
    if (d->kind == NEMA_KIND_CHOICE) {
        char **p = g_strsplit(d->choices, "|", -1);
        for (int i = 0; p[i]; i++) g_ptr_array_add(out, p[i]);
        g_free(p);
    } else if (d->kind == NEMA_KIND_THEME_GTK || d->kind == NEMA_KIND_THEME_ICON || d->kind == NEMA_KIND_THEME_CURSOR) {
        GPtrArray *l = theme_list(core, d->kind);
        gboolean has_def = FALSE;
        for (guint i = 0; i < l->len; i++) { g_ptr_array_add(out, g_strdup(l->pdata[i])); if (!strcmp(l->pdata[i], d->def)) has_def = TRUE; }
        if (!has_def) g_ptr_array_insert(out, 0, g_strdup(d->def));
    } else if (d->kind == NEMA_KIND_TERMINAL) {
        GPtrArray *l = nema_terminals();
        g_ptr_array_add(out, g_strdup(""));
        for (guint i = 0; i < l->len; i++) g_ptr_array_add(out, g_strdup(((NemaApp *)l->pdata[i])->id));
        g_ptr_array_unref(l);
    } else if (d->kind == NEMA_KIND_APP) {
        GPtrArray *l = nema_apps_for_mime(d->choices);
        g_ptr_array_add(out, g_strdup(""));
        for (guint i = 0; i < l->len; i++) g_ptr_array_add(out, g_strdup(((NemaApp *)l->pdata[i])->id));
        g_ptr_array_unref(l);
    }
    g_ptr_array_add(out, NULL);
    return (char **)g_ptr_array_free(out, FALSE);
}

/* ------------------------------------------------------------------ */
/* validation                                                          */
/* ------------------------------------------------------------------ */

static gboolean validate_font(const char *s, GError **err) {
    PangoFontDescription *fd = pango_font_description_from_string(s);
    PangoFontMask m = pango_font_description_get_set_fields(fd);
    const char *fam = pango_font_description_get_family(fd);
    double size = pango_font_description_get_size(fd) / (double)PANGO_SCALE;
    gboolean ok = (m & PANGO_FONT_MASK_FAMILY) && (m & PANGO_FONT_MASK_SIZE) && fam && *fam && size >= 4 && size <= 96;
    pango_font_description_free(fd);
    if (!ok) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a valid font (expected e.g. \"Sans Bold 11\", size 4-96)", s);
    return TRUE;
}

/* `fs` also checks things that depend on the machine (themes, files) */
static gboolean validate(NemaCore *core, const NemaKeyDef *d, GVariant *v, gboolean fs, GError **err) {
    if (!g_variant_is_of_type(v, type_for(d->type)))
        return fail(err, NEMA_CORE_ERROR_TYPE, "%s expects a value of type '%s'", d->id, g_variant_type_peek_string(type_for(d->type)));
    switch (d->type) {
    case NEMA_VALUE_INT: {
        gint32 i = g_variant_get_int32(v);
        if (d->max > d->min && (i < d->min || i > d->max))
            return fail(err, NEMA_CORE_ERROR_RANGE, "%s must be between %g and %g (got %d)", d->id, d->min, d->max, i);
        return TRUE;
    }
    case NEMA_VALUE_DOUBLE: {
        double x = g_variant_get_double(v);
        if (!isfinite(x)) return fail(err, NEMA_CORE_ERROR_INVALID, "%s must be a finite number", d->id);
        if (d->max > d->min && (x < d->min || x > d->max))
            return fail(err, NEMA_CORE_ERROR_RANGE, "%s must be between %g and %g (got %g)", d->id, d->min, d->max, x);
        return TRUE;
    }
    case NEMA_VALUE_STRING: {
        const char *s = g_variant_get_string(v, NULL);
        if (!g_utf8_validate(s, -1, NULL) || strlen(s) > 1024) return fail(err, NEMA_CORE_ERROR_INVALID, "%s: invalid text", d->id);
        for (const char *p = s; *p; p++) if ((unsigned char)*p < 0x20) return fail(err, NEMA_CORE_ERROR_INVALID, "%s: control characters are not allowed", d->id);
        switch (d->kind) {
        case NEMA_KIND_CHOICE:
            if (!choice_ok(d->choices, s)) return fail(err, NEMA_CORE_ERROR_CHOICE, "'%s' is not valid for %s (one of: %s)", s, d->id, d->choices);
            return TRUE;
        case NEMA_KIND_FONT:
            return validate_font(s, err);
        case NEMA_KIND_THEME_GTK: case NEMA_KIND_THEME_ICON: case NEMA_KIND_THEME_CURSOR: {
            if (!*s || strchr(s, '/') || strstr(s, "..")) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a valid theme name", s);
            if (!fs || !strcmp(s, d->def)) return TRUE;
            GPtrArray *l = theme_list(core, d->kind);
            for (guint i = 0; i < l->len; i++) if (!strcmp(l->pdata[i], s)) return TRUE;
            return fail(err, NEMA_CORE_ERROR_CHOICE, "theme '%s' is not installed", s);
        }
        case NEMA_KIND_IMAGE:
            if (!fs || !*s) return TRUE;
            if (!g_path_is_absolute(s)) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' must be an absolute path", s);
            if (!g_file_test(s, G_FILE_TEST_IS_REGULAR)) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a readable file", s);
            if (!gdk_pixbuf_get_file_info(s, NULL, NULL)) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a supported image", s);
            return TRUE;
        case NEMA_KIND_COLOR:
            if (!*s) return TRUE;
            if (strlen(s) != 7 || s[0] != '#') return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a color (expected #rrggbb)", s);
            for (int i = 1; i < 7; i++) if (!g_ascii_isxdigit(s[i])) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a color (expected #rrggbb)", s);
            return TRUE;
        case NEMA_KIND_APP: {
            if (!*s || !fs) return TRUE;
            GPtrArray *l = nema_apps_for_mime(d->choices);
            for (guint i = 0; i < l->len; i++) if (!strcmp(((NemaApp *)l->pdata[i])->id, s)) { g_ptr_array_unref(l); return TRUE; }
            g_ptr_array_unref(l);
            return fail(err, NEMA_CORE_ERROR_CHOICE, "'%s' is not an installed application for this task", s);
        }
        case NEMA_KIND_TERMINAL: {
            if (!*s) return TRUE;
            for (const char *p = s; *p; p++)
                if (!g_ascii_isalnum(*p) && !strchr("._-+", *p)) return fail(err, NEMA_CORE_ERROR_INVALID, "'%s' is not a valid program name", s);
            if (!fs) return TRUE;
            GPtrArray *l = nema_terminals();
            for (guint i = 0; i < l->len; i++) if (!strcmp(((NemaApp *)l->pdata[i])->id, s)) { g_ptr_array_unref(l); return TRUE; }
            g_ptr_array_unref(l);
            return fail(err, NEMA_CORE_ERROR_CHOICE, "'%s' is not an installed terminal emulator", s);
        }
        case NEMA_KIND_KBD_LAYOUTS:
            return nema_kbd_valid_layouts(s, fs, err) ? TRUE : FALSE;
        default:
            return TRUE;
        }
    }
    default:
        return TRUE;
    }
}

/* ------------------------------------------------------------------ */
/* registry                                                            */
/* ------------------------------------------------------------------ */

gboolean nema_core_register_keys(NemaCore *core, const NemaKeyDef *defs) {
    gboolean ok = TRUE;
    for (const NemaKeyDef *d = defs; d->id; d++) {
        GError *e = NULL; GVariant *dv;
        if (!strchr(d->id, '.') || g_hash_table_contains(core->defs, d->id)) { g_warning("nema: bad or duplicate key id '%s'", d->id); ok = FALSE; continue; }
        dv = parse_text(d, d->def, &e);
        if (!dv || !validate(core, d, dv, FALSE, &e)) { g_warning("nema: invalid default for %s: %s", d->id, e ? e->message : "?"); g_clear_error(&e); ok = FALSE; if (dv) g_variant_unref(dv); continue; }
        g_variant_unref(dv);
        g_hash_table_insert(core->defs, (gpointer)d->id, (gpointer)d);
        g_ptr_array_add(core->order, (gpointer)d);
    }
    return ok;
}

const NemaKeyDef *nema_core_lookup(NemaCore *core, const char *id) { return id ? g_hash_table_lookup(core->defs, id) : NULL; }
const NemaKeyDef *const *nema_core_list_keys(NemaCore *core, guint *n) { if (n) *n = core->order->len; return (const NemaKeyDef *const *)core->order->pdata; }
const char *nema_core_get_path(NemaCore *core) { return core->path; }
guint nema_core_last_applied(NemaCore *core) { return core->last_applied; }

/* ------------------------------------------------------------------ */
/* reading                                                             */
/* ------------------------------------------------------------------ */

static GVariant *read_stored(NemaCore *core, GKeyFile *kf, const NemaKeyDef *d) {
    char *g, *k; GError *e = NULL; GVariant *v = NULL;
    split_id(d->id, &g, &k);
    switch (d->type) {
    case NEMA_VALUE_BOOL: { gboolean b = g_key_file_get_boolean(kf, g, k, &e); if (!e) v = g_variant_new_boolean(b); break; }
    case NEMA_VALUE_INT: { gint i = g_key_file_get_integer(kf, g, k, &e); if (!e) v = g_variant_new_int32(i); break; }
    case NEMA_VALUE_DOUBLE: { double x = g_key_file_get_double(kf, g, k, &e); if (!e) v = g_variant_new_double(x); break; }
    default: { char *s = g_key_file_get_string(kf, g, k, &e); if (!e) v = g_variant_new_take_string(s); break; }
    }
    g_clear_error(&e); g_free(g); g_free(k);
    (void)core;
    return v ? g_variant_ref_sink(v) : NULL;
}

GVariant *nema_core_get(NemaCore *core, const char *id) {
    const NemaKeyDef *d = nema_core_lookup(core, id);
    GVariant *v;
    if (!d) return NULL;
    v = read_stored(core, core->kf, d);
    return v ? v : parse_text(d, d->def, NULL);
}
char *nema_core_get_text(NemaCore *core, const char *id) {
    GVariant *v = nema_core_get(core, id); char *t;
    if (!v) return NULL;
    t = variant_text(v); g_variant_unref(v);
    return t;
}
gboolean nema_core_is_default(NemaCore *core, const char *id) {
    const NemaKeyDef *d = nema_core_lookup(core, id); char *g, *k; gboolean r;
    if (!d) return TRUE;
    split_id(id, &g, &k); r = !g_key_file_has_key(core->kf, g, k, NULL); g_free(g); g_free(k);
    return r;
}

/* ------------------------------------------------------------------ */
/* appliers (live session)                                             */
/* ------------------------------------------------------------------ */

static char *map_lookup(const char *map, const char *v) {
    char **pairs = g_strsplit(map, ",", -1); char *r = NULL;
    for (int i = 0; pairs[i] && !r; i++) {
        char *eq = strchr(pairs[i], '=');
        if (!eq) continue;
        *eq = 0;
        if (!strcmp(pairs[i], v)) r = g_strdup(eq + 1);
    }
    g_strfreev(pairs);
    return r;
}

void nema_core_mark_dirty(NemaCore *core, const char *what) { g_hash_table_add(core->dirty, g_strdup(what)); }

/* run every writer of the key; slow side effects are flushed by finish() */
static guint apply_key(NemaCore *core, const NemaKeyDef *d, GVariant *v) {
    char *text = variant_text(v); guint n = 0;
    if (d->targets) for (const NemaTarget *t = d->targets; t->writer; t++) {
        char *mapped = t->map ? map_lookup(t->map, text) : NULL;
        if (t->map && !mapped) continue;
        if (nema_writer_apply(core, t->writer, t->key, mapped ? mapped : text)) n++;
        g_free(mapped);
    }
    g_free(text);
    return n;
}

static void finish(NemaCore *core, gboolean allow_restart) {
    nema_writers_flush(core, core->dirty, allow_restart);
    g_hash_table_remove_all(core->dirty);
}

guint nema_core_apply_all(NemaCore *core, gboolean include_defaults) {
    guint total = 0;
    for (guint i = 0; i < core->order->len; i++) {
        const NemaKeyDef *d = core->order->pdata[i];
        GVariant *v;
        if (!include_defaults && nema_core_is_default(core, d->id)) continue;
        v = nema_core_get(core, d->id);
        total += apply_key(core, d, v);
        g_variant_unref(v);
    }
    finish(core, FALSE);       /* at login the window manager is already running with these values */
    return total;
}

/* ------------------------------------------------------------------ */
/* store                                                               */
/* ------------------------------------------------------------------ */

static gboolean save(NemaCore *core, GError **err) {
    gsize len; char *data, *dir; GError *e = NULL; gboolean ok;
    dir = g_path_get_dirname(core->path);
    g_mkdir_with_parents(dir, 0700); g_free(dir);
    data = g_key_file_to_data(core->kf, &len, NULL);
    ok = g_file_set_contents(core->path, data, (gssize)len, &e); /* atomic: temp file + rename */
    g_free(data);
    if (!ok) { fail(err, NEMA_CORE_ERROR_IO, "cannot save %s: %s", core->path, e->message); g_error_free(e); }
    return ok;
}

static void emit(NemaCore *core, const char *id, GVariant *v) {
    GList *copy = g_list_copy(core->listeners);
    for (GList *l = copy; l; l = l->next) {
        Listener *ln = l->data;
        if (g_list_find(core->listeners, ln)) ln->fn(core, id, v, ln->data);
    }
    g_list_free(copy);
}

static void store_variant(NemaCore *core, const NemaKeyDef *d, GVariant *v) {
    char *g, *k; split_id(d->id, &g, &k);
    switch (d->type) {
    case NEMA_VALUE_BOOL: g_key_file_set_boolean(core->kf, g, k, g_variant_get_boolean(v)); break;
    case NEMA_VALUE_INT: g_key_file_set_integer(core->kf, g, k, g_variant_get_int32(v)); break;
    case NEMA_VALUE_DOUBLE: { char *t = fmt_double(g_variant_get_double(v)); g_key_file_set_value(core->kf, g, k, t); g_free(t); break; }
    default: g_key_file_set_string(core->kf, g, k, g_variant_get_string(v, NULL)); break;
    }
    g_free(g); g_free(k);
}

gboolean nema_core_set(NemaCore *core, const char *id, GVariant *value, GError **error) {
    const NemaKeyDef *d = nema_core_lookup(core, id);
    GVariant *old, *snapshot = NULL; gboolean ok = FALSE; char *g, *k, *prev;
    g_variant_ref_sink(value);
    if (!d) { fail(error, NEMA_CORE_ERROR_UNKNOWN_KEY, "unknown setting '%s'", id ? id : "(null)"); goto out; }
    if (!validate(core, d, value, TRUE, error)) goto out;
    old = nema_core_get(core, id);
    if (g_variant_equal(old, value) && !nema_core_is_default(core, id)) { g_variant_unref(old); core->last_applied = 0; ok = TRUE; goto out; }
    g_variant_unref(old);

    split_id(id, &g, &k);
    prev = g_key_file_get_value(core->kf, g, k, NULL);
    store_variant(core, d, value);
    if (!save(core, error)) {
        if (prev) g_key_file_set_value(core->kf, g, k, prev); else g_key_file_remove_key(core->kf, g, k, NULL);
        g_free(g); g_free(k); g_free(prev);
        goto out;
    }
    g_free(g); g_free(k); g_free(prev);
    core->last_applied = apply_key(core, d, value); finish(core, TRUE);
    emit(core, id, value);
    ok = TRUE;
out:
    g_variant_unref(value);
    (void)snapshot;
    return ok;
}

gboolean nema_core_set_text(NemaCore *core, const char *id, const char *text, GError **error) {
    const NemaKeyDef *d = nema_core_lookup(core, id);
    GVariant *v;
    if (!d) return fail(error, NEMA_CORE_ERROR_UNKNOWN_KEY, "unknown setting '%s'", id ? id : "(null)");
    v = parse_text(d, text, error);
    if (!v) return FALSE;
    { gboolean r = nema_core_set(core, id, v, error); g_variant_unref(v); return r; }
}

gboolean nema_core_reset(NemaCore *core, const char *id, GError **error) {
    const NemaKeyDef *d = nema_core_lookup(core, id);
    char *g, *k, *prev; GVariant *dv;
    if (!d) return fail(error, NEMA_CORE_ERROR_UNKNOWN_KEY, "unknown setting '%s'", id ? id : "(null)");
    if (nema_core_is_default(core, id)) return TRUE;
    split_id(id, &g, &k);
    prev = g_key_file_get_value(core->kf, g, k, NULL);
    g_key_file_remove_key(core->kf, g, k, NULL);
    if (!save(core, error)) { g_key_file_set_value(core->kf, g, k, prev); g_free(g); g_free(k); g_free(prev); return FALSE; }
    g_free(g); g_free(k); g_free(prev);
    dv = parse_text(d, d->def, NULL);
    core->last_applied = apply_key(core, d, dv); finish(core, TRUE);
    emit(core, id, dv);
    g_variant_unref(dv);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* listeners, external edits                                           */
/* ------------------------------------------------------------------ */

gulong nema_core_connect_changed(NemaCore *core, NemaChangedFn fn, gpointer data) {
    Listener *l = g_new0(Listener, 1);
    l->id = ++core->next_listener; l->fn = fn; l->data = data;
    core->listeners = g_list_append(core->listeners, l);
    return l->id;
}
void nema_core_disconnect(NemaCore *core, gulong h) {
    for (GList *l = core->listeners; l; l = l->next)
        if (((Listener *)l->data)->id == h) { g_free(l->data); core->listeners = g_list_delete_link(core->listeners, l); return; }
}

/* drop stored values that are structurally invalid (keeps the file untouched) */
static void sanitize(NemaCore *core, GKeyFile *kf) {
    for (guint i = 0; i < core->order->len; i++) {
        const NemaKeyDef *d = core->order->pdata[i];
        char *g, *k; split_id(d->id, &g, &k);
        if (g_key_file_has_key(kf, g, k, NULL)) {
            GVariant *v = read_stored(core, kf, d); GError *e = NULL;
            if (!v || !validate(core, d, v, FALSE, &e)) {
                g_warning("nema: ignoring invalid stored value for %s%s%s", d->id, e ? ": " : "", e ? e->message : "");
                g_key_file_remove_key(kf, g, k, NULL);
            }
            g_clear_error(&e); if (v) g_variant_unref(v);
        }
        g_free(g); g_free(k);
    }
}

static gboolean reload_cb(gpointer data) {
    NemaCore *core = data;
    GKeyFile *nk = g_key_file_new(); GKeyFile *old = core->kf;
    core->reload_src = 0;
    if (!g_key_file_load_from_file(nk, core->path, G_KEY_FILE_NONE, NULL)) { g_key_file_free(nk); nk = g_key_file_new(); }
    sanitize(core, nk);
    core->kf = nk;
    for (guint i = 0; i < core->order->len; i++) {
        const NemaKeyDef *d = core->order->pdata[i];
        char *g, *k, *a, *b; split_id(d->id, &g, &k);
        a = g_key_file_get_value(old, g, k, NULL); b = g_key_file_get_value(nk, g, k, NULL);
        if (g_strcmp0(a, b)) {
            GVariant *v = nema_core_get(core, d->id);
            core->last_applied = apply_key(core, d, v); finish(core, TRUE);
            emit(core, d->id, v);
            g_variant_unref(v);
        }
        g_free(g); g_free(k); g_free(a); g_free(b);
    }
    g_key_file_free(old);
    return G_SOURCE_REMOVE;
}

static void mon_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent ev, gpointer data) {
    NemaCore *core = data;
    (void)m; (void)f; (void)o; (void)ev;
    if (!core->reload_src) core->reload_src = g_timeout_add(150, reload_cb, core);
}

void nema_core_watch(NemaCore *core) {
    GFile *f; char *dir;
    if (core->mon) return;
    dir = g_path_get_dirname(core->path); g_mkdir_with_parents(dir, 0700); g_free(dir);
    f = g_file_new_for_path(core->path);
    core->mon = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
    g_object_unref(f);
    if (core->mon) g_signal_connect(core->mon, "changed", G_CALLBACK(mon_changed), core);
}

/* ------------------------------------------------------------------ */
/* lifecycle                                                           */
/* ------------------------------------------------------------------ */

NemaCore *nema_core_new(const char *config_path) {
    NemaCore *c = g_new0(NemaCore, 1);
    const char *env = g_getenv("NEMA_CONFIG");
    c->path = config_path ? g_strdup(config_path) : (env && *env) ? g_strdup(env)
              : g_build_filename(g_get_user_config_dir(), "nema", "settings.ini", NULL);
    c->kf = g_key_file_new();
    c->defs = g_hash_table_new(g_str_hash, g_str_equal);
    c->order = g_ptr_array_new();
    c->dirty = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (const NemaKeyDef *const *m = BUILTIN_MODULES; *m; m++) nema_core_register_keys(c, *m);
    g_key_file_load_from_file(c->kf, c->path, G_KEY_FILE_NONE, NULL);
    sanitize(c, c->kf);
    return c;
}

void nema_core_free(NemaCore *c) {
    if (!c) return;
    if (c->reload_src) g_source_remove(c->reload_src);
    if (c->mon) g_object_unref(c->mon);
    g_list_free_full(c->listeners, g_free);
    for (int i = 0; i < 3; i++) if (c->scan[i].names) g_ptr_array_unref(c->scan[i].names);
    g_key_file_free(c->kf); g_hash_table_destroy(c->defs); g_hash_table_destroy(c->dirty); g_ptr_array_free(c->order, TRUE);
    g_free(c->path); g_free(c);
}
