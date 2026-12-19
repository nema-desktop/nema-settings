/*
 * nema-xsettingsd - a minimal XSETTINGS manager (freedesktop XSETTINGS spec).
 *
 * GTK (and Qt) applications read theme, icons, fonts, cursor and rendering
 * options from the XSETTINGS manager of the X screen and follow changes live.
 * Normally a desktop environment's settings daemon plays that role; Nema has
 * none, so this 200-line daemon does: it serves the entries listed in
 *   ~/.config/nema/xsettings.conf   ([XSettings] "i:Name=int" / "s:Name=text")
 * and re-publishes them when the file changes. Written by nema-settings.
 *
 *   nema-xsettingsd [--replace] [--print]
 */
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <glib.h>
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Display *dpy;
static Window win;
static Atom a_sel, a_prop, a_manager;
static guint32 serial;
static char *conf_path;
static GMainLoop *loop;

#define PAD4(n) (((n) + 3) & ~3)

static void put32(GByteArray *b, guint32 v) { guint8 x[4]; memcpy(x, &v, 4); g_byte_array_append(b, x, 4); }
static void put16(GByteArray *b, guint16 v) { guint8 x[2]; memcpy(x, &v, 2); g_byte_array_append(b, x, 2); }
static void pad(GByteArray *b, guint n) { static const guint8 z[4] = {0}; g_byte_array_append(b, z, n); }

/* native byte order throughout; the first byte tells the client which one */
static GByteArray *build(guint *n_out) {
    GKeyFile *kf = g_key_file_new(); GByteArray *b = g_byte_array_new(); guint n = 0;
    GByteArray *body = g_byte_array_new();
    gsize len = 0; char **keys = NULL;
    guint16 one = 1; guint8 order = (*(guint8 *)&one) ? 0 /* LSBFirst */ : 1;
    if (g_key_file_load_from_file(kf, conf_path, G_KEY_FILE_NONE, NULL)) keys = g_key_file_get_keys(kf, "XSettings", &len, NULL);
    for (gsize i = 0; keys && keys[i]; i++) {
        char *val = g_key_file_get_string(kf, "XSettings", keys[i], NULL);
        const char *k = keys[i];
        if (!val || strlen(k) < 3 || k[1] != ':' || (k[0] != 'i' && k[0] != 's')) { g_free(val); continue; }
        const char *name = k + 2; guint nl = strlen(name);
        g_byte_array_append(body, (guint8 *)(k[0] == 'i' ? "\0" : "\1"), 1);
        pad(body, 1);
        put16(body, nl);
        g_byte_array_append(body, (const guint8 *)name, nl); pad(body, PAD4(nl) - nl);
        put32(body, serial);
        if (k[0] == 'i') put32(body, (guint32)atoi(val));
        else { guint vl = strlen(val); put32(body, vl); g_byte_array_append(body, (const guint8 *)val, vl); pad(body, PAD4(vl) - vl); }
        g_free(val); n++;
    }
    g_strfreev(keys);
    g_byte_array_append(b, &order, 1); pad(b, 3);
    put32(b, serial); put32(b, n);
    g_byte_array_append(b, body->data, body->len);
    g_byte_array_free(body, TRUE); g_key_file_free(kf);
    *n_out = n;
    return b;
}

static void publish(void) {
    guint n; GByteArray *b;
    serial++;
    b = build(&n);
    XChangeProperty(dpy, win, a_prop, a_prop, 8, PropModeReplace, b->data, b->len);
    XFlush(dpy);
    g_message("published %u setting(s), serial %u", n, serial);
    g_byte_array_free(b, TRUE);
}

static gboolean x_ready(GIOChannel *src, GIOCondition cond, gpointer data) {
    while (XPending(dpy)) {
        XEvent ev; XNextEvent(dpy, &ev);
        if (ev.type == SelectionClear) { g_message("another XSETTINGS manager took over, exiting"); g_main_loop_quit(loop); }
    }
    if (cond & (G_IO_HUP | G_IO_ERR)) g_main_loop_quit(loop);
    return TRUE;
}

static guint reload_src;
static gboolean reload_cb(gpointer d) { reload_src = 0; publish(); return G_SOURCE_REMOVE; }
static void conf_changed(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent e, gpointer d) {
    if (!reload_src) reload_src = g_timeout_add(100, reload_cb, NULL);
}

static Time server_time(void) {
    XEvent ev;
    XChangeProperty(dpy, win, a_prop, a_prop, 8, PropModeAppend, (unsigned char *)"", 0);
    for (;;) { XWindowEvent(dpy, win, PropertyChangeMask, &ev); if (ev.type == PropertyNotify) return ev.xproperty.time; }
}

int main(int argc, char **argv) {
    gboolean replace = FALSE, print = FALSE;
    char name[64]; int scr;
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--replace")) replace = TRUE; else if (!strcmp(argv[i], "--print")) print = TRUE; }
    conf_path = g_build_filename(g_get_user_config_dir(), "nema", "xsettings.conf", NULL);
    if (print) { guint n; GByteArray *b = build(&n); printf("%u setting(s), %u bytes\n", n, b->len); return 0; }
    dpy = XOpenDisplay(NULL);
    if (!dpy) { fprintf(stderr, "nema-xsettingsd: cannot open display\n"); return 1; }
    scr = DefaultScreen(dpy);
    snprintf(name, sizeof name, "_XSETTINGS_S%d", scr);
    a_sel = XInternAtom(dpy, name, False);
    a_prop = XInternAtom(dpy, "_XSETTINGS_SETTINGS", False);
    a_manager = XInternAtom(dpy, "MANAGER", False);
    if (XGetSelectionOwner(dpy, a_sel) != None && !replace) { fprintf(stderr, "nema-xsettingsd: another XSETTINGS manager is running (use --replace)\n"); return 1; }
    win = XCreateSimpleWindow(dpy, RootWindow(dpy, scr), -10, -10, 1, 1, 0, 0, 0);
    XSelectInput(dpy, win, PropertyChangeMask);
    {
        Time t = server_time();
        XSetSelectionOwner(dpy, a_sel, win, t);
        if (XGetSelectionOwner(dpy, a_sel) != win) { fprintf(stderr, "nema-xsettingsd: could not own %s\n", name); return 1; }
        publish();
        XEvent ev; memset(&ev, 0, sizeof ev);
        ev.xclient.type = ClientMessage; ev.xclient.window = RootWindow(dpy, scr); ev.xclient.message_type = a_manager;
        ev.xclient.format = 32; ev.xclient.data.l[0] = t; ev.xclient.data.l[1] = a_sel; ev.xclient.data.l[2] = win;
        XSendEvent(dpy, RootWindow(dpy, scr), False, StructureNotifyMask, &ev);
        XFlush(dpy);
    }
    {
        GFile *f = g_file_new_for_path(conf_path); char *dir = g_path_get_dirname(conf_path);
        GFileMonitor *m; g_mkdir_with_parents(dir, 0755);
        m = g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
        if (m) g_signal_connect(m, "changed", G_CALLBACK(conf_changed), NULL);
        g_free(dir);
    }
    {
        GIOChannel *ch = g_io_channel_unix_new(ConnectionNumber(dpy));
        g_io_add_watch(ch, G_IO_IN | G_IO_HUP | G_IO_ERR, x_ready, NULL);
    }
    loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(loop);
    return 0;
}
