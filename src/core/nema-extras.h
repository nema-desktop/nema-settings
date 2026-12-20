/*
 * Services beyond plain settings keys: displays (xrandr), audio devices (pactl),
 * keyboard shortcuts (IceWM keys file), backup / profiles / undo of the Nema
 * settings file, and system information. No GTK; used by the GUI and nemactl.
 */
#ifndef NEMA_EXTRAS_H
#define NEMA_EXTRAS_H
#include <glib.h>
#include "nema-core.h"
G_BEGIN_DECLS

/* ---- displays ---- */
typedef struct {
    char *name;
    gboolean connected, primary, active;
    int x, y, w, h;           /* current geometry (active outputs) */
    char *rotation;           /* normal | left | right | inverted */
    char *current;            /* "1920x1080" or NULL */
    double rate;              /* current refresh rate, 0 = unknown */
    GPtrArray *modes;         /* of char*: "1920x1080@60.00" */
} NemaOutput;
GPtrArray *nema_display_list(void);                         /* of NemaOutput*; g_ptr_array_unref() */
gboolean nema_display_set(const char *name, const char *mode, double rate, const char *rotation, GError **err);
gboolean nema_display_off(const char *name, GError **err);
gboolean nema_display_primary(const char *name, GError **err);
/* relation: right-of | left-of | above | below | same-as (mirror) */
gboolean nema_display_arrange(const char *name, const char *relation, const char *other, GError **err);
gboolean nema_display_scale(const char *name, double scale, GError **err);   /* 0.5 .. 2.0, 1 = none */

/* ---- audio devices ---- */
typedef struct { char *name; char *desc; gboolean is_default, mute; int volume; } NemaAudioDev;   /* volume -1 unknown */
GPtrArray *nema_audio_list(gboolean sources);               /* of NemaAudioDev*; g_ptr_array_unref() */
gboolean nema_audio_set_default(const char *name, gboolean source, GError **err);
gboolean nema_audio_set_volume(const char *name, int percent, gboolean source, GError **err);
gboolean nema_audio_set_mute(const char *name, gboolean mute, gboolean source, GError **err);

/* ---- keyboard shortcuts (IceWM keys file of the Nema session) ---- */
typedef struct { char *combo; char *command; } NemaShortcut;
char *nema_shortcuts_path(void);
GPtrArray *nema_shortcuts_list(void);                       /* of NemaShortcut*; g_ptr_array_unref() */
char *nema_shortcut_normalize(const char *combo, GError **err);  /* "super+e" -> "Super+E"; NULL if invalid */
const char *nema_shortcut_owner(const char *combo);         /* command using it, or NULL (valid until next call) */
gboolean nema_shortcut_set(const char *combo, const char *command, gboolean replace, GError **err);
gboolean nema_shortcut_remove(const char *combo, GError **err);
gboolean nema_shortcuts_reset(GError **err);                /* back to the shipped defaults (backup kept as keys.bak) */
gboolean nema_shortcuts_apply(void);                        /* ask IceWM to re-read (restart); needs a session */

/* ---- backup, profiles, undo ---- */
char *nema_snapshot_dir(void);
GPtrArray *nema_snapshot_list(void);                        /* of char* names, newest first; g_ptr_array_unref() */
gboolean nema_snapshot_save(NemaCore *core, const char *name, GError **err);
/* Restore a stored snapshot (by name) or any settings file (path with '/'): every known key is
 * validated; keys missing in the file go back to the default. A snapshot "auto-<time>" of the
 * current state is saved first (the last 10 are kept) so that nema_snapshot_undo() can return. */
gboolean nema_snapshot_restore(NemaCore *core, const char *name_or_path, guint *n_set, guint *n_skipped, GError **err);
gboolean nema_snapshot_undo(NemaCore *core, GError **err);
gboolean nema_snapshot_export(NemaCore *core, const char *path, GError **err);
gboolean nema_snapshot_delete(const char *name, GError **err);

/* ---- system information ---- */
typedef struct { char *label; char *value; } NemaInfoRow;
GPtrArray *nema_about(void);                                /* of NemaInfoRow*; g_ptr_array_unref() */

G_END_DECLS
#endif
