#ifndef NEMA_PAGE_COMMON_H
#define NEMA_PAGE_COMMON_H
#include "nema-ui.h"
static inline void nema_add(GtkWidget *list, const char *title, const char *sub, GtkWidget *ctl) {
    gtk_list_box_insert(GTK_LIST_BOX(list), nema_row_new(title, sub, ctl), -1);
}
static inline GtkWidget *nema_section(GtkWidget *content, const char *title, GtkWidget **list) {
    GtkWidget *g = nema_group_new(title, list);
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);
    return g;
}
#define SW(id) nema_bind_switch(core, id)
#define CB(id) nema_bind_combo(core, id)
#define SP(id, step, dig) nema_bind_spin(core, id, step, dig)
#endif
