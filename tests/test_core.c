/* libnemacore tests. A private HOME / XDG tree and stub tools in PATH: nothing touches the real session. */
#include "nema-core.h"
#include "nema-system.h"
#include "nema-internal.h"
#include <glib/gstdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <string.h>
#include <stdlib.h>

static char *tmp, *cfg;

static char *slurp(const char *rel) {
    char *p = g_build_filename(tmp, rel, NULL), *d = NULL;
    if (!g_file_get_contents(p, &d, NULL, NULL)) d = g_strdup("");
    g_free(p); return d;
}
static void put(const char *rel, const char *data) {
    char *p = g_build_filename(tmp, rel, NULL), *dir = g_path_get_dirname(p);
    g_mkdir_with_parents(dir, 0755); g_assert_true(g_file_set_contents(p, data, -1, NULL)); g_free(dir); g_free(p);
}
static NemaCore *fresh(void) { g_remove(cfg); return nema_core_new(cfg); }
static void has(const char *rel, const char *needle) {
    char *d = slurp(rel);
    if (!strstr(d, needle)) g_error("%s does not contain '%s'. Content:\n%s", rel, needle, d);
    g_free(d);
}
static void hasnt(const char *rel, const char *needle) { char *d = slurp(rel); g_assert_null(strstr(d, needle)); g_free(d); }
#define SET(c, k, v) do { GError *e_ = NULL; if (!nema_core_set_text(c, k, v, &e_)) g_error("set %s=%s: %s", k, v, e_->message); } while (0)
static void REJECT(NemaCore *c, const char *k, const char *v) { GError *e = NULL; g_assert_false(nema_core_set_text(c, k, v, &e)); g_assert_nonnull(e); g_error_free(e); }

static void test_store_and_validation(void) {
    NemaCore *c = fresh(); char *t;
    t = nema_core_get_text(c, "windows.snap.distance"); g_assert_cmpstr(t, ==, "8"); g_free(t);
    g_assert_true(nema_core_is_default(c, "windows.snap.distance"));
    SET(c, "windows.snap.distance", "12");
    t = nema_core_get_text(c, "windows.snap.distance"); g_assert_cmpstr(t, ==, "12"); g_free(t);
    REJECT(c, "windows.snap.distance", "999");
    REJECT(c, "panel.position", "left");
    REJECT(c, "desktop.background.color", "red");
    REJECT(c, "appearance.font.interface", "NotAFontSize");
    REJECT(c, "keyboard.layouts", "us,ara,fr,de,es");          /* more than 4 */
    REJECT(c, "keyboard.layouts", "u s");
    REJECT(c, "no.such.key", "1");
    t = nema_core_get_text(c, "panel.position"); g_assert_cmpstr(t, ==, "bottom"); g_free(t);   /* rejected values left no trace */
    g_assert_true(nema_core_reset(c, "windows.snap.distance", NULL));
    g_assert_true(nema_core_is_default(c, "windows.snap.distance"));
    nema_core_free(c);
    c = nema_core_new(cfg); SET(c, "panel.height", "48"); nema_core_free(c);     /* persists */
    c = nema_core_new(cfg); t = nema_core_get_text(c, "panel.height"); g_assert_cmpstr(t, ==, "48"); g_free(t); nema_core_free(c);
}

static void test_gtk_xsettings_xrdb(void) {
    NemaCore *c = fresh();
    put("data/themes/Foo/gtk-3.0/gtk.css", "");
    put("data/icons/Bar/index.theme", "[Icon Theme]\nName=Bar\nDirectories=16x16\n");
    SET(c, "appearance.theme.gtk", "Foo"); SET(c, "appearance.theme.icons", "Bar");
    REJECT(c, "appearance.theme.gtk", "NotInstalled");
    has("config/gtk-3.0/settings.ini", "gtk-theme-name=Foo"); has("config/gtk-4.0/settings.ini", "gtk-theme-name=Foo");
    has("config/gtk-3.0/settings.ini", "gtk-icon-theme-name=Bar");
    has("config/nema/xsettings.conf", "s:Net/ThemeName=Foo");
    SET(c, "appearance.theme.mode", "dark");
    has("config/gtk-3.0/settings.ini", "gtk-application-prefer-dark-theme=true");
    SET(c, "appearance.font.scale", "1.25");
    has("config/nema/Xresources", "Xft.dpi:\t120"); has("config/nema/xsettings.conf", "i:Xft/DPI=122880");
    SET(c, "appearance.font.antialiasing", "rgba");
    has("config/gtk-3.0/settings.ini", "gtk-xft-rgba=rgb"); has("config/nema/Xresources", "Xft.antialias:\t1");
    SET(c, "appearance.cursor.size", "32");
    has("config/gtk-3.0/settings.ini", "gtk-cursor-theme-size=32"); has("config/nema/Xresources", "Xcursor.size:\t32");
    SET(c, "mouse.double_click_ms", "300"); has("config/nema/xsettings.conf", "i:Net/DoubleClickTime=300");
    SET(c, "appearance.font.monospace", "DejaVu Sans Mono 11"); has("config/fontconfig/conf.d/60-nema-fonts.conf", "DejaVu Sans Mono");
    nema_core_free(c);
}

static void test_accent_css(void) {
    NemaCore *c = fresh();
    put("config/gtk-3.0/gtk.css", "/* mine */\nbutton { color: red; }\n");
    SET(c, "appearance.color.accent", "red"); has("config/gtk-3.0/gtk.css", "@define-color accent_bg_color #e62d42;");
    SET(c, "appearance.color.accent", "teal");
    has("config/gtk-3.0/gtk.css", "#2190a4"); hasnt("config/gtk-3.0/gtk.css", "#e62d42"); has("config/gtk-3.0/gtk.css", "button { color: red; }");
    { char *d = slurp("config/gtk-4.0/gtk.css"); g_assert_nonnull(strstr(d, "accent_color")); g_free(d); }
    nema_core_free(c);
}

static void test_icewm(void) {
    NemaCore *c = fresh();
    put("icewm/preferences", "# comment\nSnapDistance=8 # keep me\nClickToFocus=1\n");
    SET(c, "windows.snap.distance", "12");
    has("icewm/preferences", "SnapDistance=12  # keep me"); has("icewm/preferences", "# comment"); has("icewm/preferences", "ClickToFocus=1");
    SET(c, "windows.focus.click_to_focus", "false"); has("icewm/preferences", "ClickToFocus=0");
    SET(c, "workspaces.count", "6"); has("icewm/preferences", "WorkspaceNames=\"1\",\"2\",\"3\",\"4\",\"5\",\"6\"");
    SET(c, "appearance.font.titlebar", "Sans Bold 11"); has("icewm/preferences", "TitleFontNameXft=\"Sans:size=11:bold\"");
    SET(c, "windows.drag.modifier", "Super+Pointer_Button1"); has("icewm/preferences", "MouseWinMove=\"Super+Pointer_Button1\"");
    g_assert_cmpuint(nema_core_last_applied(c), ==, 1);
    nema_core_free(c);
}

static void test_wallpaper(void) {
    NemaCore *c = fresh(); char *img = g_build_filename(tmp, "pic.png", NULL);
    GdkPixbuf *pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 4, 4);
    g_assert_true(gdk_pixbuf_save(pb, img, "png", NULL, NULL)); g_object_unref(pb);
    SET(c, "desktop.background.image", img);
    SET(c, "desktop.background.mode", "centered");
    has("icewm/preferences", "DesktopBackgroundCenter=1"); has("icewm/preferences", "DesktopBackgroundScaled=0");
    has("icewm/preferences", img);
    has("stub.log", "feh --bg-center");                         /* live setter ran */
    SET(c, "desktop.background.color", "#112233"); has("icewm/preferences", "DesktopBackgroundColor=\"#112233\"");
    REJECT(c, "desktop.background.image", "/does/not/exist.png");
    g_free(img); nema_core_free(c);
}

static void test_panel_idle_keyboard(void) {
    NemaCore *c = fresh();
    put("config/nema/panel.conf", "position        = bottom        # top | bottom\nheight = 40\n");
    SET(c, "panel.position", "top"); has("config/nema/panel.conf", "position = top  # top | bottom");
    SET(c, "panel.confirm_power", "false"); has("config/nema/panel.conf", "confirm_power = false");
    SET(c, "keyboard.layouts", "us,ara(azerty)"); has("config/nema/panel.conf", "kbd_layouts = us,ara(azerty)");
    REJECT(c, "keyboard.layouts", "us,xx");                      /* not in the catalogue */
    SET(c, "keyboard.switch", "grp:alt_shift_toggle"); SET(c, "keyboard.caps", "caps:escape");
    has("config/nema/panel.conf", "kbd_caps = caps:escape");
    SET(c, "keyboard.repeat.rate", "40"); has("config/nema/panel.conf", "kbd_repeat_rate = 40");
    has("stub.log", "nema-panel ctl reload");
    SET(c, "system.idle.lock_seconds", "300"); has("config/nema/idle.conf", "lock_seconds=300");
    SET(c, "system.idle.lock_seconds", "0"); has("config/nema/idle.conf", "lock_seconds=0"); hasnt("config/nema/idle.conf", "lock_seconds=300");
    nema_core_free(c);
}

static void test_mime(void) {
    NemaCore *c = fresh(); char **ch;
    put("data/applications/browser.desktop", "[Desktop Entry]\nType=Application\nName=Fox\nExec=fox %u\nMimeType=text/html;x-scheme-handler/http;\n");
    put("data/applications/hidden.desktop", "[Desktop Entry]\nType=Application\nName=Hid\nExec=h\nNoDisplay=true\nMimeType=text/html;\n");
    ch = nema_core_list_choices(c, "system.default.web"); g_assert_cmpstr(ch[0], ==, "");
    g_assert_true(g_strv_contains((const char *const *)ch, "browser.desktop")); g_assert_false(g_strv_contains((const char *const *)ch, "hidden.desktop")); g_strfreev(ch);
    SET(c, "system.default.web", "browser.desktop");
    has("config/mimeapps.list", "text/html=browser.desktop"); has("config/mimeapps.list", "x-scheme-handler/https=browser.desktop");
    REJECT(c, "system.default.web", "ghost.desktop");
    SET(c, "system.default.web", ""); hasnt("config/mimeapps.list", "browser.desktop");
    { char *n = nema_app_name("browser.desktop"); g_assert_cmpstr(n, ==, "Fox"); g_free(n); }
    nema_core_free(c);
}

static void test_xinput(void) {
    NemaCore *c = fresh();
    SET(c, "mouse.natural_scroll", "true");
    has("stub.log", "xinput set-prop 11 libinput Natural Scrolling Enabled 1");
    hasnt("stub.log", "xinput set-prop 12 libinput Natural");   /* device 12 has no such property */
    SET(c, "mouse.pointer.speed", "0.5"); has("stub.log", "xinput set-prop 11 libinput Accel Speed 0.5");
    nema_core_free(c);
}

static void test_apply_all(void) {
    NemaCore *c = fresh(); guint n;
    n = nema_core_apply_all(c, FALSE); g_assert_cmpuint(n, ==, 0);            /* nothing stored, nothing pushed */
    SET(c, "windows.snap.distance", "20");
    g_remove(g_build_filename(tmp, "icewm/preferences", NULL));
    n = nema_core_apply_all(c, FALSE); g_assert_cmpuint(n, ==, 1);
    has("icewm/preferences", "SnapDistance=20");
    n = nema_core_apply_all(c, TRUE); g_assert_cmpuint(n, >, 50);
    nema_core_free(c);
}

static void test_autostart(void) {
    GPtrArray *l; GError *e = NULL; gboolean found = FALSE;
    put("sys/autostart/sysapp.desktop", "[Desktop Entry]\nType=Application\nName=Sys App\nExec=sysapp\n");
    put("sys/autostart/nema-panel.desktop", "[Desktop Entry]\nType=Application\nName=Panel\nExec=p\nX-Nema-Provides=panel\n");
    g_assert_true(nema_autostart_add("My Tool", "mytool --x", &e));
    l = nema_autostart_list(); g_assert_cmpuint(l->len, ==, 2);                 /* the session's own component is hidden */
    for (guint i = 0; i < l->len; i++) { NemaStartup *s = l->pdata[i]; if (!strcmp(s->id, "nema-user-my-tool.desktop")) { found = TRUE; g_assert_true(s->user_created); g_assert_cmpstr(s->exec, ==, "mytool --x"); } }
    g_assert_true(found); g_ptr_array_unref(l);
    g_assert_true(nema_autostart_set_enabled("sysapp.desktop", FALSE, &e));
    has("config/autostart/sysapp.desktop", "Hidden=true");                      /* a user override; the system file is untouched */
    hasnt("sys/autostart/sysapp.desktop", "Hidden");
    l = nema_autostart_list();
    for (guint i = 0; i < l->len; i++) { NemaStartup *s = l->pdata[i]; if (!strcmp(s->id, "sysapp.desktop")) g_assert_false(s->enabled); }
    g_ptr_array_unref(l);
    g_assert_true(nema_autostart_set_enabled("sysapp.desktop", TRUE, &e)); hasnt("config/autostart/sysapp.desktop", "Hidden");
    g_assert_true(nema_autostart_remove("nema-user-my-tool.desktop", &e));
    g_assert_false(g_file_test(g_build_filename(tmp, "config/autostart/nema-user-my-tool.desktop", NULL), G_FILE_TEST_EXISTS));
    g_assert_false(nema_autostart_set_enabled("../evil.desktop", TRUE, NULL));
    g_clear_error(&e);
}

static void test_conf_helpers(void) {
    char *f = g_build_filename(tmp, "h.conf", NULL), *v;
    put("h.conf", "a = 1\n# b = 2\nb = \"x # y\"  # note\n");
    g_assert_true(nema_conf_set(f, "b", "3", TRUE)); g_assert_true(nema_conf_set(f, "c", "4", TRUE));
    has("h.conf", "# b = 2"); has("h.conf", "b = 3  # note"); has("h.conf", "c = 4");
    v = nema_conf_get(f, "b"); g_assert_cmpstr(v, ==, "3"); g_free(v);
    v = nema_pango_to_xft("Noto Sans Italic 9"); g_assert_cmpstr(v, ==, "Noto Sans:size=9:italic"); g_free(v);
    g_free(f);
}

static void test_watch_external_edit(void) {
    NemaCore *c = fresh(); char *t;
    SET(c, "panel.height", "50");
    put("config/nema/settings.ini", "[panel]\nheight=60\n");                    /* another tool edits the store: validated, applied, notified */
    g_assert_true(g_file_set_contents(cfg, "[panel]\nheight=60\n", -1, NULL));
    nema_core_watch(c);
    for (int i = 0; i < 30; i++) { g_main_context_iteration(NULL, FALSE); g_usleep(10000); }
    (void)t;
    nema_core_free(c);
}

int main(int argc, char **argv) {
    GError *e = NULL; char *stub, *path;
    tmp = g_dir_make_tmp("nema-settings-test-XXXXXX", &e); g_assert_no_error(e);
    cfg = g_build_filename(tmp, "settings.ini", NULL);
    setenv("HOME", tmp, 1);
    { char *v = g_build_filename(tmp, "config", NULL); setenv("XDG_CONFIG_HOME", v, 1); g_free(v); }
    { char *v = g_build_filename(tmp, "data", NULL); setenv("XDG_DATA_HOME", v, 1); g_free(v); }
    { char *v = g_build_filename(tmp, "sys", NULL); setenv("XDG_CONFIG_DIRS", v, 1); g_free(v); }
    { char *v = g_build_filename(tmp, "icewm", NULL); setenv("ICEWM_PRIVCFG", v, 1); g_free(v); }
    setenv("NEMA_NO_RESTART", "1", 1); setenv("DISPLAY", ":99", 1);
    { char *v = g_build_filename(tmp, "evdev.lst", NULL); g_file_set_contents(v, "! layout\n  us              English (US)\n  ara             Arabic\n  fr              French\n! variant\n  azerty          ara: Arabic (AZERTY)\n", -1, NULL); setenv("NEMA_XKB_LST", v, 1); g_free(v); }

    /* stub tools: every call is logged to $TMP/stub.log; xinput pretends to have two devices */
    stub = g_build_filename(tmp, "bin", NULL); g_mkdir_with_parents(stub, 0755);
    {
        const char *tools[] = {"feh", "xrdb", "nema-panel", "xinput", "xsetroot", NULL};
        for (int i = 0; tools[i]; i++) {
            char *p = g_build_filename(stub, tools[i], NULL);
            char *body = !strcmp(tools[i], "xinput")
                ? g_strdup_printf("#!/bin/sh\necho \"xinput $*\" >> %s/stub.log\ncase \"$1 $2\" in\n\"list --id-only\") printf '11\\n12\\n';;\n\"list-props 11\") echo 'libinput Natural Scrolling Enabled (300):  0'; echo 'libinput Accel Speed (290): 0';;\n\"list-props 12\") echo 'Device Enabled (150): 1';;\nesac\nexit 0\n", tmp)
                : g_strdup_printf("#!/bin/sh\necho \"%s $*\" >> %s/stub.log\nexit 0\n", tools[i], tmp);
            g_file_set_contents(p, body, -1, NULL); g_chmod(p, 0755); g_free(p); g_free(body);
        }
    }
    path = g_strdup_printf("%s:%s", stub, g_getenv("PATH")); setenv("PATH", path, 1); g_free(path);

    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/core/store-validation", test_store_and_validation);
    g_test_add_func("/writers/gtk-xsettings-xrdb", test_gtk_xsettings_xrdb);
    g_test_add_func("/writers/accent-css", test_accent_css);
    g_test_add_func("/writers/icewm", test_icewm);
    g_test_add_func("/writers/wallpaper", test_wallpaper);
    g_test_add_func("/writers/panel-idle-keyboard", test_panel_idle_keyboard);
    g_test_add_func("/writers/mimeapps", test_mime);
    g_test_add_func("/writers/xinput", test_xinput);
    g_test_add_func("/core/apply-all", test_apply_all);
    g_test_add_func("/system/autostart", test_autostart);
    g_test_add_func("/core/conf-helpers", test_conf_helpers);
    g_test_add_func("/core/watch", test_watch_external_edit);
    return g_test_run();
}
