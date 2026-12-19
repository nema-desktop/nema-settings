/* Private to libnemacore: the writer layer (how a value reaches the session). */
#ifndef NEMA_INTERNAL_H
#define NEMA_INTERNAL_H
#include "nema-core.h"

/* Apply one value (as text) through the named writer. TRUE when the writer
 * did something (file written / command run); FALSE when it does not apply
 * on this machine (tool missing, no X display, ...). */
gboolean nema_writer_apply(NemaCore *core, const char *writer, const char *key, const char *text);

/* Writers batch slow side effects (xrdb merge, panel reload, window manager
 * restart) by marking them; the core flushes once after a set/reset/apply. */
void nema_core_mark_dirty(NemaCore *core, const char *what);
void nema_writers_flush(NemaCore *core, GHashTable *dirty, gboolean allow_restart);

/* helpers shared by writers and tests */
char *nema_config_file(const char *name);                  /* $XDG_CONFIG_HOME/nema/<name> */
char *nema_icewm_dir(void);                                /* $ICEWM_PRIVCFG or ~/.config/nema/icewm */
gboolean nema_conf_set(const char *path, const char *key, const char *value, gboolean spaced);
char *nema_conf_get(const char *path, const char *key);
char *nema_pango_to_xft(const char *pango);                /* "Sans Bold 10" -> "Sans:size=10:bold" */
char *nema_pango_family(const char *pango);

#endif
