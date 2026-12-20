/* System: idle lock, default applications, startup applications. */
#include "page-common.h"

typedef struct { GtkWidget *list, *name, *cmd; } StartUi;

static void st_toggle(GObject *o, GParamSpec *p, gpointer d) {
    GError *e = NULL;
    if (!nema_autostart_set_enabled(g_object_get_data(o, "id"), gtk_switch_get_active(GTK_SWITCH(o)), &e)) { nema_ui_toast(e->message, TRUE); g_clear_error(&e); }
}
static void st_rebuild(StartUi *u);
static void st_remove(GtkButton *b, gpointer d) {
    GError *e = NULL;
    if (!nema_autostart_remove(g_object_get_data(G_OBJECT(b), "id"), &e)) { nema_ui_toast(e->message, TRUE); g_clear_error(&e); }
    st_rebuild(d);
}
static void st_rebuild(StartUi *u) {
    GList *kids = gtk_container_get_children(GTK_CONTAINER(u->list)); GPtrArray *all = nema_autostart_list();
    for (GList *k = kids; k; k = k->next) gtk_widget_destroy(k->data);
    g_list_free(kids);
    for (guint i = 0; i < all->len; i++) {
        NemaStartup *s = all->pdata[i]; GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *sw = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(sw), s->enabled);
        g_object_set_data_full(G_OBJECT(sw), "id", g_strdup(s->id), g_free);
        g_signal_connect(sw, "notify::active", G_CALLBACK(st_toggle), NULL);
        gtk_box_pack_start(GTK_BOX(box), sw, FALSE, FALSE, 0);
        if (s->user_created) {
            GtkWidget *rm = gtk_button_new_from_icon_name("user-trash-symbolic", GTK_ICON_SIZE_BUTTON);
            g_object_set_data_full(G_OBJECT(rm), "id", g_strdup(s->id), g_free);
            gtk_widget_set_tooltip_text(rm, _("Remove"));
            g_signal_connect(rm, "clicked", G_CALLBACK(st_remove), u);
            gtk_box_pack_start(GTK_BOX(box), rm, FALSE, FALSE, 0);
        }
        gtk_list_box_insert(GTK_LIST_BOX(u->list), nema_row_new(s->name, s->exec, box), -1);
    }
    if (!all->len) gtk_list_box_insert(GTK_LIST_BOX(u->list), nema_row_new(_("No startup applications"), NULL, NULL), -1);
    g_ptr_array_unref(all);
    gtk_widget_show_all(u->list);
}
static void st_add(GtkButton *b, gpointer d) {
    StartUi *u = d; GError *e = NULL;
    if (!nema_autostart_add(gtk_entry_get_text(GTK_ENTRY(u->name)), gtk_entry_get_text(GTK_ENTRY(u->cmd)), &e)) { nema_ui_toast(e->message, TRUE); g_clear_error(&e); return; }
    gtk_entry_set_text(GTK_ENTRY(u->name), ""); gtk_entry_set_text(GTK_ENTRY(u->cmd), "");
    st_rebuild(u);
}

GtkWidget *nema_page_system(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l, *box;
    StartUi *u = g_new0(StartUi, 1);
    nema_search_begin_page("system");
    nema_page_header(c, _("System"), "system", core);

    nema_section(c, _("Lock screen and screen blanking"), &l);
    nema_add(l, _("Lock after (seconds)"), _("0 never locks. Read by the idle service."), SP("system.idle.lock_seconds", 30, 0));
    nema_add(l, _("Turn the screen off after (seconds)"), _("0 never blanks"), SP("system.idle.blank_seconds", 30, 0));

    nema_section(c, _("Default applications"), &l);
    nema_add(l, _("Web browser"), NULL, CB("system.default.web"));
    nema_add(l, _("Email"), NULL, CB("system.default.mail"));
    nema_add(l, _("Files"), NULL, CB("system.default.files"));
    nema_add(l, _("Text editor"), NULL, CB("system.default.text"));
    nema_add(l, _("Terminal"), _("Used by the Terminal shortcut, the menu and \"Open in terminal\""), CB("system.default.terminal"));
    nema_add(l, _("Images"), NULL, CB("system.default.image"));
    nema_add(l, _("Video"), NULL, CB("system.default.video"));
    nema_add(l, _("Music"), NULL, CB("system.default.audio"));
    nema_add(l, _("PDF documents"), NULL, CB("system.default.pdf"));

    nema_section(c, _("Startup applications"), &u->list);
    st_rebuild(u);
    box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    u->name = gtk_entry_new(); u->cmd = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(u->name), _("Name")); gtk_entry_set_placeholder_text(GTK_ENTRY(u->cmd), _("Command"));
    { GtkWidget *add = gtk_button_new_with_label(_("Add"));
      g_signal_connect(add, "clicked", G_CALLBACK(st_add), u);
      gtk_box_pack_start(GTK_BOX(box), u->name, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(box), u->cmd, TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(box), add, FALSE, FALSE, 0); }
    nema_section(c, _("Add a startup application"), &l);
    nema_add(l, _("Program"), NULL, box);
    return page;
}
