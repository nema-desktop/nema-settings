/* Pages for the build phases that are not implemented yet. Each lists what
 * the module will cover (from the spec) and is searchable. A phase replaces
 * its function here with a real page; nothing else changes. */
#include "nema-ui.h"

GtkWidget *nema_page_planned(const char *title, const char *blurb, const char *const *items) {
    GtkWidget *content, *page = nema_page_new(&content), *g, *list;
    nema_page_header(content, title, NULL, NULL);
    g = nema_group_new(_("Planned for this page"), &list);
    for (int i = 0; items[i]; i++) {
        GtkWidget *tag = gtk_label_new(_("Coming soon"));
        gtk_style_context_add_class(gtk_widget_get_style_context(tag), "dim-label");
        gtk_list_box_insert(GTK_LIST_BOX(list), nema_row_new(_(items[i]), NULL, tag), -1);
    }
    {
        GtkWidget *b = gtk_label_new(blurb);
        gtk_label_set_xalign(GTK_LABEL(b), 0); gtk_label_set_line_wrap(GTK_LABEL(b), TRUE);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "dim-label");
        gtk_box_pack_start(GTK_BOX(content), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);
    return page;
}

#define PLANNED(fn, pid, title, blurb, ...) \
    GtkWidget *fn(NemaCore *core) { \
        static const char *const items[] = {__VA_ARGS__, NULL}; \
        nema_search_begin_page(pid); \
        return nema_page_planned(_(title), _(blurb), items); }

PLANNED(nema_page_desktop, "desktop", N_("Desktop"), N_("How the desktop behaves."),
        N_("Desktop behavior"), N_("Show and hide icons"), N_("Menus and click behavior"), N_("Workspace settings"))
PLANNED(nema_page_windows, "windows", N_("Windows"), N_("How windows are placed, focused and decorated."),
        N_("Window behavior"), N_("Focus"), N_("Window borders"), N_("Control buttons"), N_("Rules for opening windows"))
PLANNED(nema_page_panel, "panel", N_("Panel"), N_("The bar with the menu, tasks and tray."),
        N_("Panel position"), N_("Panel size"), N_("Panel behavior"), N_("Panel items"))
PLANNED(nema_page_keyboard, "keyboard", N_("Keyboard"), N_("Keyboard shortcuts."),
        N_("System shortcuts"), N_("Application shortcuts"), N_("Manage shortcuts"))
PLANNED(nema_page_mouse, "mouse", N_("Mouse"), N_("Pointer and button behavior."),
        N_("Pointer speed"), N_("Scrolling"), N_("Double-click"), N_("Window behavior"))
PLANNED(nema_page_workspaces, "workspaces", N_("Workspaces"), N_("Virtual desktops."),
        N_("Number of workspaces"), N_("Switching between them"), N_("Navigation shortcuts"))
PLANNED(nema_page_system, "system", N_("System"), N_("Session and defaults."),
        N_("Default applications"), N_("Lock screen"), N_("Session management"), N_("Startup applications"))
