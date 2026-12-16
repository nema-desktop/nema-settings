/* libnemacore tests: validation, persistence, appliers, reset, external edits. */
#include "nema-core.h"
#include <glib/gstdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

static char *tmp;   /* sandbox dir */
static char *cfg;

static NemaCore *fresh(void) { g_remove(cfg); return nema_core_new(cfg); }

static void expect_err(NemaCore *c, const char *id, const char *text, NemaCoreError code) {
    GError *e = NULL; char *before = nema_core_get_text(c, id);
    g_assert_false(nema_core_set_text(c, id, text, &e));
    g_assert_error(e, NEMA_CORE_ERROR, (int)code);
    char *after = nema_core_get_text(c, id);
    if (before) g_assert_cmpstr(before, ==, after);   /* nothing changed */
    g_clear_error(&e); g_free(before); g_free(after);
}

static void test_defaults_valid(void) {
    NemaCore *c = fresh(); guint n; const NemaKeyDef *const *k = nema_core_list_keys(c, &n);
    g_assert_cmpuint(n, >=, 16);
    for (guint i = 0; i < n; i++) { char *t = nema_core_get_text(c, k[i]->id); g_assert_nonnull(t); g_assert_true(nema_core_is_default(c, k[i]->id)); g_free(t); }
    nema_core_free(c);
}

static void test_validation(void) {
    NemaCore *c = fresh();
    expect_err(c, "nope.nothing", "1", NEMA_CORE_ERROR_UNKNOWN_KEY);
    expect_err(c, "appearance.cursor.size", "9", NEMA_CORE_ERROR_RANGE);
    expect_err(c, "appearance.cursor.size", "500", NEMA_CORE_ERROR_RANGE);
    expect_err(c, "appearance.cursor.size", "big", NEMA_CORE_ERROR_TYPE);
    expect_err(c, "appearance.font.scale", "nan", NEMA_CORE_ERROR_TYPE);
    expect_err(c, "appearance.font.scale", "9", NEMA_CORE_ERROR_RANGE);
    expect_err(c, "appearance.theme.mode", "purple", NEMA_CORE_ERROR_CHOICE);
    expect_err(c, "appearance.color.accent", "blue;rm -rf /", NEMA_CORE_ERROR_CHOICE);
    expect_err(c, "appearance.font.interface", "Sans", NEMA_CORE_ERROR_INVALID);       /* no size */
    expect_err(c, "appearance.font.interface", "Sans 500", NEMA_CORE_ERROR_INVALID);
    expect_err(c, "appearance.font.interface", "Sans 10\nx=1", NEMA_CORE_ERROR_INVALID);
    expect_err(c, "appearance.theme.gtk", "../../etc", NEMA_CORE_ERROR_INVALID);
    expect_err(c, "appearance.theme.gtk", "NoSuchTheme", NEMA_CORE_ERROR_CHOICE);
    expect_err(c, "appearance.theme.icons", "NoSuchIcons", NEMA_CORE_ERROR_CHOICE);
    expect_err(c, "appearance.background.image", "relative.png", NEMA_CORE_ERROR_INVALID);
    expect_err(c, "appearance.background.image", "/etc/hostname", NEMA_CORE_ERROR_INVALID); /* not an image */
    expect_err(c, "appearance.background.image", "/does/not/exist.png", NEMA_CORE_ERROR_INVALID);
    g_assert_false(g_file_test(cfg, G_FILE_TEST_EXISTS));   /* failed sets never write */
    GError *e = NULL;                                       /* wrong variant type */
    g_assert_false(nema_core_set(c, "appearance.cursor.size", g_variant_new_string("x"), &e));
    g_assert_error(e, NEMA_CORE_ERROR, (int)NEMA_CORE_ERROR_TYPE); g_clear_error(&e);
    nema_core_free(c);
}

static void test_store_roundtrip(void) {
    NemaCore *c = fresh(); GError *e = NULL;
    g_assert_true(nema_core_set_text(c, "appearance.theme.mode", "dark", &e)); g_assert_no_error(e);
    g_assert_true(nema_core_set_text(c, "appearance.cursor.size", "48", &e));
    g_assert_true(nema_core_set_text(c, "appearance.font.scale", "1.25", &e));
    g_assert_true(nema_core_set_text(c, "appearance.font.interface", "DejaVu Sans Bold 11", &e));
    g_assert_true(nema_core_set_text(c, "appearance.theme.gtk", "TestTheme", &e)); g_assert_no_error(e);
    g_assert_true(nema_core_set_text(c, "appearance.theme.icons", "TestIcons", &e));
    g_assert_true(nema_core_set_text(c, "appearance.theme.cursor", "TestCursor", &e));
    nema_core_free(c);

    c = nema_core_new(cfg);                       /* new instance reads the file */
    char *t = nema_core_get_text(c, "appearance.theme.mode"); g_assert_cmpstr(t, ==, "dark"); g_free(t);
    t = nema_core_get_text(c, "appearance.cursor.size"); g_assert_cmpstr(t, ==, "48"); g_free(t);
    t = nema_core_get_text(c, "appearance.font.scale"); g_assert_cmpstr(t, ==, "1.25"); g_free(t);
    t = nema_core_get_text(c, "appearance.font.interface"); g_assert_cmpstr(t, ==, "DejaVu Sans Bold 11"); g_free(t);
    g_assert_false(nema_core_is_default(c, "appearance.theme.mode"));
    g_assert_true(nema_core_is_default(c, "appearance.font.hinting"));
    char **ch = nema_core_list_choices(c, "appearance.theme.gtk");
    g_assert_true(g_strv_contains((const char *const *)ch, "TestTheme")); g_assert_true(g_strv_contains((const char *const *)ch, "Adwaita"));
    g_strfreev(ch);
    nema_core_free(c);
}

static void test_reset(void) {
    NemaCore *c = fresh(); GError *e = NULL;
    nema_core_set_text(c, "appearance.cursor.size", "64", &e);
    g_assert_true(nema_core_reset(c, "appearance.cursor.size", &e));
    char *t = nema_core_get_text(c, "appearance.cursor.size"); g_assert_cmpstr(t, ==, "24"); g_free(t);
    g_assert_true(nema_core_is_default(c, "appearance.cursor.size"));
    nema_core_free(c);
}

static int n_changed; static char last_id[128];
static void on_changed(NemaCore *c, const char *id, GVariant *v, gpointer d) { n_changed++; g_strlcpy(last_id, id, sizeof last_id); }

static void test_signals(void) {
    NemaCore *c = fresh(); GError *e = NULL; n_changed = 0;
    gulong h = nema_core_connect_changed(c, on_changed, NULL);
    nema_core_set_text(c, "appearance.theme.mode", "light", &e);
    g_assert_cmpint(n_changed, ==, 1); g_assert_cmpstr(last_id, ==, "appearance.theme.mode");
    nema_core_set_text(c, "appearance.theme.mode", "light", &e);   /* same value: no event */
    g_assert_cmpint(n_changed, ==, 1);
    nema_core_set_text(c, "appearance.theme.mode", "bogus", NULL); /* rejected: no event */
    g_assert_cmpint(n_changed, ==, 1);
    nema_core_disconnect(c, h);
    nema_core_set_text(c, "appearance.theme.mode", "dark", &e);
    g_assert_cmpint(n_changed, ==, 1);
    nema_core_free(c);
}

static void test_appliers(void) {
    NemaCore *c = fresh(); GError *e = NULL;
    GSettings *gi = g_settings_new("org.gnome.desktop.interface");
    GSettings *bg = g_settings_new("org.gnome.desktop.background");
    g_assert_true(nema_core_set_text(c, "appearance.theme.mode", "dark", &e));
    g_assert_cmpuint(nema_core_last_applied(c), ==, 1);            /* org.cinnamon.* absent -> skipped */
    char *s = g_settings_get_string(gi, "color-scheme"); g_assert_cmpstr(s, ==, "prefer-dark"); g_free(s);
    g_assert_true(nema_core_set_text(c, "appearance.theme.mode", "auto", &e));
    s = g_settings_get_string(gi, "color-scheme"); g_assert_cmpstr(s, ==, "default"); g_free(s);
    g_assert_true(nema_core_set_text(c, "appearance.cursor.size", "48", &e));
    g_assert_cmpint(g_settings_get_int(gi, "cursor-size"), ==, 48);
    g_assert_true(nema_core_set_text(c, "appearance.font.scale", "1.5", &e));
    g_assert_cmpfloat(g_settings_get_double(gi, "text-scaling-factor"), ==, 1.5);
    g_assert_true(nema_core_set_text(c, "appearance.theme.gtk", "TestTheme", &e));
    s = g_settings_get_string(gi, "gtk-theme"); g_assert_cmpstr(s, ==, "TestTheme"); g_free(s);
    /* wallpaper: path -> file:// URI; key missing in schema (picture-uri-dark) is skipped */
    char *img = g_build_filename(tmp, "wall.png", NULL);
    GdkPixbuf *pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 8, 8); gdk_pixbuf_save(pb, img, "png", NULL, NULL); g_object_unref(pb);
    g_assert_true(nema_core_set_text(c, "appearance.background.image", img, &e)); g_assert_no_error(e);
    s = g_settings_get_string(bg, "picture-uri"); g_assert_true(g_str_has_prefix(s, "file://")); g_assert_true(g_str_has_suffix(s, "wall.png")); g_free(s);
    g_assert_true(nema_core_set_text(c, "appearance.background.image", "", &e));
    s = g_settings_get_string(bg, "picture-uri"); g_assert_cmpstr(s, ==, ""); g_free(s);
    /* reset re-applies the default */
    g_assert_true(nema_core_reset(c, "appearance.cursor.size", &e));
    g_assert_cmpint(g_settings_get_int(gi, "cursor-size"), ==, 24);
    /* apply_all pushes stored values only */
    g_settings_reset(gi, "color-scheme"); g_settings_reset(gi, "gtk-theme");
    nema_core_set_text(c, "appearance.theme.mode", "dark", &e);
    g_settings_reset(gi, "color-scheme");
    g_assert_cmpuint(nema_core_apply_all(c, FALSE), >=, 2);
    s = g_settings_get_string(gi, "color-scheme"); g_assert_cmpstr(s, ==, "prefer-dark"); g_free(s);
    g_free(img); g_object_unref(gi); g_object_unref(bg); nema_core_free(c);
}

static void test_invalid_file_ignored(void) {
    g_file_set_contents(cfg, "[appearance]\ntheme.mode=banana\ncursor.size=9999\nfont.scale=abc\nfont.hinting=full\n", -1, NULL);
    for (int i = 0; i < 3; i++) g_test_expect_message(NULL, G_LOG_LEVEL_WARNING, "*ignoring invalid stored value*");
    NemaCore *c = nema_core_new(cfg);
    g_test_assert_expected_messages();
    char *t = nema_core_get_text(c, "appearance.theme.mode"); g_assert_cmpstr(t, ==, "auto"); g_free(t);
    t = nema_core_get_text(c, "appearance.cursor.size"); g_assert_cmpstr(t, ==, "24"); g_free(t);
    t = nema_core_get_text(c, "appearance.font.scale"); g_assert_cmpstr(t, ==, "1"); g_free(t);
    t = nema_core_get_text(c, "appearance.font.hinting"); g_assert_cmpstr(t, ==, "full"); g_free(t);
    nema_core_free(c);
}

static gboolean quit_loop(gpointer l) { g_main_loop_quit(l); return G_SOURCE_REMOVE; }
static void test_external_edit(void) {
    NemaCore *c = fresh(); GError *e = NULL; n_changed = 0;
    nema_core_set_text(c, "appearance.theme.mode", "light", &e);
    nema_core_watch(c); nema_core_connect_changed(c, on_changed, NULL);
    n_changed = 0;
    nema_core_set_text(c, "appearance.theme.mode", "dark", &e);   /* own write must not echo twice */
    GMainLoop *l = g_main_loop_new(NULL, FALSE);
    g_timeout_add(600, quit_loop, l); g_main_loop_run(l);
    g_assert_cmpint(n_changed, ==, 1);
    g_file_set_contents(cfg, "[appearance]\ntheme.mode=light\ncursor.size=96\n", -1, NULL);   /* another process edits */
    g_timeout_add(900, quit_loop, l); g_main_loop_run(l);
    char *t = nema_core_get_text(c, "appearance.cursor.size"); g_assert_cmpstr(t, ==, "96"); g_free(t);
    t = nema_core_get_text(c, "appearance.theme.mode"); g_assert_cmpstr(t, ==, "light"); g_free(t);
    g_assert_cmpint(n_changed, ==, 3);
    g_main_loop_unref(l); nema_core_free(c);
}

int main(int argc, char **argv) {
    tmp = g_dir_make_tmp("nema-test-XXXXXX", NULL);
    cfg = g_build_filename(tmp, "cfg", "settings.ini", NULL);
    /* private data dir with fake themes, private GSettings schema + memory backend */
    char *data = g_build_filename(tmp, "data", NULL), *sd = g_build_filename(tmp, "schemas", NULL);
    char *p;
    p = g_build_filename(data, "themes", "TestTheme", "gtk-3.0", NULL); g_mkdir_with_parents(p, 0700); g_free(p);
    p = g_build_filename(data, "icons", "TestIcons", NULL); g_mkdir_with_parents(p, 0700); g_free(p);
    p = g_build_filename(data, "icons", "TestIcons", "index.theme", NULL);
    g_file_set_contents(p, "[Icon Theme]\nName=TestIcons\nDirectories=16x16\n", -1, NULL); g_free(p);
    p = g_build_filename(data, "icons", "TestCursor", "cursors", NULL); g_mkdir_with_parents(p, 0700); g_free(p);
    g_mkdir_with_parents(sd, 0700);
    p = g_build_filename(sd, "test.gschema.xml", NULL);
    g_file_set_contents(p,
        "<schemalist>"
        "<enum id='org.gnome.desktop.interface.ColorScheme'><value nick='default' value='0'/><value nick='prefer-dark' value='1'/><value nick='prefer-light' value='2'/></enum>"
        "<schema id='org.gnome.desktop.interface' path='/org/gnome/desktop/interface/'>"
        " <key name='color-scheme' enum='org.gnome.desktop.interface.ColorScheme'><default>'default'</default></key>"
        " <key name='gtk-theme' type='s'><default>'Adwaita'</default></key>"
        " <key name='cursor-size' type='i'><default>24</default></key>"
        " <key name='text-scaling-factor' type='d'><default>1.0</default></key>"
        "</schema>"
        "<schema id='org.gnome.desktop.background' path='/org/gnome/desktop/background/'>"
        " <key name='picture-uri' type='s'><default>''</default></key>"
        "</schema></schemalist>", -1, NULL);
    g_free(p);
    g_assert_cmpint(g_spawn_command_line_sync(g_strdup_printf("glib-compile-schemas %s", sd), NULL, NULL, NULL, NULL), ==, TRUE);
    g_setenv("XDG_DATA_HOME", data, TRUE);
    g_setenv("GSETTINGS_SCHEMA_DIR", sd, TRUE);
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    g_setenv("HOME", tmp, TRUE);

    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/core/defaults", test_defaults_valid);
    g_test_add_func("/core/validation", test_validation);
    g_test_add_func("/core/store", test_store_roundtrip);
    g_test_add_func("/core/reset", test_reset);
    g_test_add_func("/core/signals", test_signals);
    g_test_add_func("/core/appliers", test_appliers);
    g_test_add_func("/core/invalid-file", test_invalid_file_ignored);
    g_test_add_func("/core/external-edit", test_external_edit);
    return g_test_run();
}
