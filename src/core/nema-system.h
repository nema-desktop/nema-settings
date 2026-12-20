/*
 * libnemacore helpers that are not "settings keys": live hardware state
 * (volume, brightness, radios), installed applications, startup applications
 * and the XKB layout catalogue. No GTK; used by the GUI and by nemactl.
 */
#ifndef NEMA_SYSTEM_H
#define NEMA_SYSTEM_H
#include <glib.h>
G_BEGIN_DECLS

/* hardware: -1 = unknown / not available on this machine */
int nema_sys_volume_get(void);          /* 0..100 */
gboolean nema_sys_volume_set(int percent);
int nema_sys_mute_get(void);            /* 0/1 */
gboolean nema_sys_mute_set(gboolean mute);
int nema_sys_brightness_get(void);      /* 1..100 */
gboolean nema_sys_brightness_set(int percent);
int nema_sys_wifi_get(void);            /* 0/1 */
gboolean nema_sys_wifi_set(gboolean on);
int nema_sys_bluetooth_get(void);
gboolean nema_sys_bluetooth_set(gboolean on);

/* installed applications handling at least one of the mime types ("a/b;c/d") */
typedef struct { char *id; char *name; } NemaApp;
GPtrArray *nema_apps_for_mime(const char *mimes);   /* of NemaApp*, sorted by name; g_ptr_array_unref() */
char *nema_app_name(const char *id);                /* display name or a copy of id */
char *nema_app_system_default(const char *mime);    /* desktop id from mimeapps.list or NULL */

/* terminal emulators found in PATH; id = program name, name = display name; g_ptr_array_unref() */
GPtrArray *nema_terminals(void);
char *nema_terminal_name(const char *program);      /* display name, or a copy of the program */

/* startup applications (XDG autostart) */
typedef struct { char *id; char *name; char *exec; gboolean enabled; gboolean user_created; } NemaStartup;
GPtrArray *nema_autostart_list(void);               /* of NemaStartup*; g_ptr_array_unref() */
gboolean nema_autostart_set_enabled(const char *id, gboolean enabled, GError **err);
gboolean nema_autostart_add(const char *name, const char *exec, GError **err);
gboolean nema_autostart_remove(const char *id, GError **err);

/* XKB layouts from evdev.lst */
typedef struct { char *token; char *desc; } NemaKbdLayout;   /* token: "ara" or "ara(azerty)" */
GPtrArray *nema_kbd_all(void);                      /* of NemaKbdLayout*, cached; do not free */
gboolean nema_kbd_valid_layouts(const char *list, gboolean check_catalogue, GError **err);

G_END_DECLS
#endif
