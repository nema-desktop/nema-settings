#ifndef NEMA_UI_H
#define NEMA_UI_H

#include <gtk/gtk.h>
#include <glib/gi18n.h>
#include "nema-core.h"
#include "nema-system.h"
#include "nema-extras.h"

/* Layout helpers (widgets.c) */
GtkWidget *nema_page_new(GtkWidget **content);                       /* scrolled page, returns the vbox */
GtkWidget *nema_group_new(const char *title, GtkWidget **list_out);  /* titled boxed list */
GtkWidget *nema_row_new(const char *title, const char *subtitle, GtkWidget *control);
void nema_page_header(GtkWidget *content, const char *title, const char *reset_group, NemaCore *core);

/* Control <-> core bindings. The UI never writes settings itself: every
 * change goes through nema_core_set(); rejected values revert the widget and
 * show the error; external changes update the widget. */
void nema_ui_init(NemaCore *core);
GtkWidget *nema_bind_switch(NemaCore *core, const char *id);
GtkWidget *nema_bind_spin(NemaCore *core, const char *id, double step, guint digits);
GtkWidget *nema_bind_combo(NemaCore *core, const char *id);
GtkWidget *nema_bind_font(NemaCore *core, const char *id);
GtkWidget *nema_bind_accent(NemaCore *core, const char *id);
GtkWidget *nema_bind_image(NemaCore *core, const char *id);
GtkWidget *nema_bind_color(NemaCore *core, const char *id);
GtkWidget *nema_bind_text(NemaCore *core, const char *id);

const char *nema_choice_label(const char *value);
void nema_ui_toast(const char *message, gboolean is_error);
void nema_ui_set_toast_widget(GtkWidget *infobar, GtkWidget *label);

/* Search index: pages register their entries while building. */
void nema_search_begin_page(const char *page_id);
void nema_search_add(const char *title);
typedef struct { char *page_id; char *title; } NemaSearchItem;
GPtrArray *nema_search_items(void);

/* Pages. Each settings area is one module with this shape. */
typedef struct {
    const char *id, *icon, *title;
    GtkWidget *(*build)(NemaCore *core);
} NemaPageDef;

GtkWidget *nema_page_appearance(NemaCore *core);
GtkWidget *nema_page_planned(const char *title, const char *blurb, const char *const *items);
GtkWidget *nema_page_desktop(NemaCore *core);
GtkWidget *nema_page_windows(NemaCore *core);
GtkWidget *nema_page_panel(NemaCore *core);
GtkWidget *nema_page_keyboard(NemaCore *core);
GtkWidget *nema_page_mouse(NemaCore *core);
GtkWidget *nema_page_workspaces(NemaCore *core);
GtkWidget *nema_page_system(NemaCore *core);
GtkWidget *nema_page_display(NemaCore *core);
GtkWidget *nema_page_sound(NemaCore *core);
GtkWidget *nema_page_shortcuts(NemaCore *core);
GtkWidget *nema_page_backup(NemaCore *core);
GtkWidget *nema_page_about(NemaCore *core);
GtkWidget *nema_page_users(NemaCore *core);
GtkWidget *nema_page_software(NemaCore *core);
GtkWidget *nema_page_power(NemaCore *core);
GtkWidget *nema_page_a11y(NemaCore *core);

#endif
