/*
 * libnemacore - the single settings layer of Nema.
 *
 * Everything that reads, validates, stores or applies a Nema setting goes
 * through this API. The GUI (nema-settings), the CLI (nemactl) and Nema Core
 * itself all use it; none of them touches config files or system schemas
 * directly.
 *
 *   key definition (data)  ->  validation  ->  Nema store (own file)
 *                                           ->  appliers (live session)
 *                                           ->  "changed" notification
 *
 * Depends only on GLib/GIO (+ Pango and gdk-pixbuf for validating fonts and
 * images). No GTK, no desktop-environment settings system.
 */
#ifndef NEMA_CORE_H
#define NEMA_CORE_H

#include <glib.h>
#include <gio/gio.h>

G_BEGIN_DECLS

#define NEMA_CORE_ERROR (nema_core_error_quark())
GQuark nema_core_error_quark(void);

typedef enum {
    NEMA_CORE_ERROR_UNKNOWN_KEY,
    NEMA_CORE_ERROR_TYPE,
    NEMA_CORE_ERROR_RANGE,
    NEMA_CORE_ERROR_CHOICE,
    NEMA_CORE_ERROR_INVALID,
    NEMA_CORE_ERROR_IO
} NemaCoreError;

typedef enum { NEMA_VALUE_BOOL, NEMA_VALUE_INT, NEMA_VALUE_DOUBLE, NEMA_VALUE_STRING } NemaValueType;

/* What a string value means; selects the validator (and the UI control). */
typedef enum {
    NEMA_KIND_PLAIN,
    NEMA_KIND_CHOICE,        /* one of `choices` ("a|b|c") */
    NEMA_KIND_FONT,          /* Pango font description, e.g. "Sans Bold 10" */
    NEMA_KIND_THEME_GTK,     /* an installed GTK3 theme */
    NEMA_KIND_THEME_ICON,    /* an installed icon theme */
    NEMA_KIND_THEME_CURSOR,  /* an installed cursor theme */
    NEMA_KIND_IMAGE,         /* "" or an absolute path to a readable image */
    NEMA_KIND_COLOR,         /* "" or #rrggbb */
    NEMA_KIND_APP,           /* "" or the desktop-file id of an app handling the mime types in `choices` ("a/b;c/d") */
    NEMA_KIND_KBD_LAYOUTS,   /* "us,ara(azerty)": up to 4 XKB layouts */
    NEMA_KIND_TERMINAL       /* "" (automatic) or the program name of an installed terminal emulator */
} NemaKind;

/* Where a validated value is pushed in the live session: a writer (see
 * nema-writers.c: gtk, xsettings, xrdb, icewm, wallpaper, panel, idle, gtkcss,
 * fontconfig, xinput, mimeapps, nightlight, cli) and the key inside it.
 * A writer that does not apply on this machine (tool missing, no X display)
 * is skipped silently.
 * map: NULL = pass the value as is; "a=x,b=y" = translate (no match = skip) */
typedef struct {
    const char *writer;
    const char *key;
    const char *map;
} NemaTarget;

typedef struct {
    const char *id;            /* "group.sub.name", e.g. "appearance.font.interface" */
    NemaValueType type;
    NemaKind kind;
    const char *def;           /* default, as text */
    double min, max;           /* numeric range (checked when max > min) */
    const char *choices;       /* NEMA_KIND_CHOICE */
    const NemaTarget *targets; /* terminated by schema == NULL, may be NULL */
} NemaKeyDef;

typedef struct _NemaCore NemaCore;
typedef void (*NemaChangedFn)(NemaCore *core, const char *id, GVariant *value, gpointer user_data);

/* config_path: NULL = $NEMA_CONFIG or $XDG_CONFIG_HOME/nema/settings.ini */
NemaCore *nema_core_new(const char *config_path);
void nema_core_free(NemaCore *core);
const char *nema_core_get_path(NemaCore *core);

/* Modules add their own keys (terminated by id == NULL). */
gboolean nema_core_register_keys(NemaCore *core, const NemaKeyDef *defs);

const NemaKeyDef *nema_core_lookup(NemaCore *core, const char *id);
const NemaKeyDef *const *nema_core_list_keys(NemaCore *core, guint *n_keys);
char *nema_key_group(const NemaKeyDef *def);

/* Reading. Never fails for a known key: falls back to the default. */
GVariant *nema_core_get(NemaCore *core, const char *id);       /* full ref */
char *nema_core_get_text(NemaCore *core, const char *id);      /* g_free() */
gboolean nema_core_is_default(NemaCore *core, const char *id);
char **nema_core_list_choices(NemaCore *core, const char *id); /* g_strfreev() */

/* Writing: validate -> store -> apply -> notify. A failure leaves everything
 * (memory, file, session) untouched. */
gboolean nema_core_set(NemaCore *core, const char *id, GVariant *value, GError **error);
gboolean nema_core_set_text(NemaCore *core, const char *id, const char *text, GError **error);
gboolean nema_core_reset(NemaCore *core, const char *id, GError **error);

/* Number of session targets the last set/reset reached. */
guint nema_core_last_applied(NemaCore *core);

/* Push stored values (and optionally defaults) into the session, e.g. at login. */
guint nema_core_apply_all(NemaCore *core, gboolean include_defaults);

gulong nema_core_connect_changed(NemaCore *core, NemaChangedFn fn, gpointer user_data);
void nema_core_disconnect(NemaCore *core, gulong handler);

/* Watch the config file; external edits are validated, applied and notified. */
void nema_core_watch(NemaCore *core);

G_END_DECLS
#endif
