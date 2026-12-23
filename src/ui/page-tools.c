/* Users, Software, Power and time: each page embeds a Nema tool in this window (X11 XEmbed). */
#include "page-common.h"
#include <gtk/gtkx.h>

static void on_socket_map(GtkWidget *socket, gpointer program) {
    if (g_object_get_data(G_OBJECT(socket), "started")) return;
    char *id = g_strdup_printf("%lu", (unsigned long)gtk_socket_get_id(GTK_SOCKET(socket)));
    char *argv[] = {(char *)program, (char *)"--socket", id, NULL};
    GError *e = NULL;
    if (g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &e))
        g_object_set_data(G_OBJECT(socket), "started", GINT_TO_POINTER(1));
    else { nema_ui_toast(e->message, TRUE); g_clear_error(&e); }
    g_free(id);
}

/* keep the socket when the tool quits, so that opening the page again starts it again */
static gboolean on_plug_removed(GtkSocket *socket, gpointer d) {
    g_object_set_data(G_OBJECT(socket), "started", NULL);
    return TRUE;
}

static GtkWidget *tool_page(const char *id, const char *program) {
    GtkWidget *page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *socket = gtk_socket_new();
    nema_search_begin_page(id);
    g_signal_connect(socket, "map", G_CALLBACK(on_socket_map), (gpointer)program);
    g_signal_connect(socket, "plug-removed", G_CALLBACK(on_plug_removed), NULL);
    gtk_box_pack_start(GTK_BOX(page), socket, TRUE, TRUE, 0);
    return page;
}

GtkWidget *nema_page_users(NemaCore *core) { return tool_page("users", "nema-users"); }
GtkWidget *nema_page_software(NemaCore *core) { return tool_page("software", "nema-software"); }
GtkWidget *nema_page_power(NemaCore *core) { return tool_page("power", "nema-control"); }
GtkWidget *nema_page_a11y(NemaCore *core) { return tool_page("a11y", "nema-a11y"); }
