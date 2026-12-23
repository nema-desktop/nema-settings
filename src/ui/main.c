#include "nema-ui.h"
#include <string.h>

static const NemaPageDef PAGES[] = {
    {"appearance", "preferences-desktop-wallpaper-symbolic", N_("Appearance"), nema_page_appearance},
    {"display", "preferences-desktop-display-symbolic", N_("Displays"), nema_page_display},
    {"sound", "audio-speakers-symbolic", N_("Sound"), nema_page_sound},
    {"desktop", "video-display-symbolic", N_("Desktop"), nema_page_desktop},
    {"windows", "window-new-symbolic", N_("Windows"), nema_page_windows},
    {"panel", "view-more-horizontal-symbolic", N_("Panel"), nema_page_panel},
    {"keyboard", "input-keyboard-symbolic", N_("Keyboard"), nema_page_keyboard},
    {"mouse", "input-mouse-symbolic", N_("Mouse"), nema_page_mouse},
    {"workspaces", "view-grid-symbolic", N_("Workspaces"), nema_page_workspaces},
    {"shortcuts", "preferences-desktop-keyboard-shortcuts-symbolic", N_("Shortcuts"), nema_page_shortcuts},
    {"power", "battery-symbolic", N_("Power and time"), nema_page_power},
    {"users", "system-users-symbolic", N_("Users"), nema_page_users},
    {"software", "system-software-install-symbolic", N_("Software"), nema_page_software},
    {"a11y", "preferences-desktop-accessibility-symbolic", N_("Accessibility"), nema_page_a11y},
    {"system", "emblem-system-symbolic", N_("System"), nema_page_system},
    {"backup", "document-save-symbolic", N_("Backup"), nema_page_backup},
    {"about", "help-about-symbolic", N_("About"), nema_page_about},
};

static NemaCore *g_core;
static GtkWidget *g_stack, *g_sidebar, *g_results, *g_search_entry, *g_search_bar;

static const char CSS[] =
    ".nema-page-title{font-size:150%;font-weight:700}"
    ".nema-group-title{font-weight:700;opacity:.8}"
    ".nema-swatch{border-radius:99px;min-width:28px;min-height:28px;padding:0;border:2px solid transparent;background-image:none}"
    ".nema-swatch:checked{border-color:@theme_fg_color}"
    ".nema-swatch-blue{background-color:#3584e4}.nema-swatch-teal{background-color:#2190a4}.nema-swatch-green{background-color:#3a944a}"
    ".nema-swatch-yellow{background-color:#c88800}.nema-swatch-orange{background-color:#ed5b00}.nema-swatch-red{background-color:#e62d42}"
    ".nema-swatch-pink{background-color:#d56199}.nema-swatch-purple{background-color:#9141ac}.nema-swatch-slate{background-color:#6f8396}"
    ".nema-preview{background-color:alpha(@theme_fg_color,.08);border-radius:8px}"
    ".nema-side row{padding:2px}";

static void show_page(const char *id) {
    gtk_stack_set_visible_child_name(GTK_STACK(g_stack), id);
}

static void on_row_selected(GtkListBox *lb, GtkListBoxRow *row, gpointer d) {
    if (!row) return;
    gtk_entry_set_text(GTK_ENTRY(g_search_entry), "");
    show_page(g_object_get_data(G_OBJECT(row), "page"));
}

static void select_sidebar(const char *id) {
    GList *rows = gtk_container_get_children(GTK_CONTAINER(g_sidebar));
    for (GList *l = rows; l; l = l->next)
        if (!strcmp(g_object_get_data(l->data, "page"), id)) gtk_list_box_select_row(GTK_LIST_BOX(g_sidebar), l->data);
    g_list_free(rows);
}

static void on_result_activated(GtkListBox *lb, GtkListBoxRow *row, gpointer d) {
    const char *id = g_object_get_data(G_OBJECT(row), "page");
    gtk_entry_set_text(GTK_ENTRY(g_search_entry), "");
    select_sidebar(id); show_page(id);
}

static const char *page_title(const char *id) {
    for (guint i = 0; i < G_N_ELEMENTS(PAGES); i++) if (!strcmp(PAGES[i].id, id)) return _(PAGES[i].title);
    return id;
}

static void on_search_changed(GtkSearchEntry *e, gpointer d) {
    const char *q = gtk_entry_get_text(GTK_ENTRY(e));
    GList *old = gtk_container_get_children(GTK_CONTAINER(g_results));
    for (GList *l = old; l; l = l->next) gtk_widget_destroy(l->data);
    g_list_free(old);
    if (!*q) {
        GtkListBoxRow *sel = gtk_list_box_get_selected_row(GTK_LIST_BOX(g_sidebar));
        if (sel) show_page(g_object_get_data(G_OBJECT(sel), "page"));
        return;
    }
    {
        char *needle = g_utf8_casefold(q, -1); guint found = 0; GPtrArray *items = nema_search_items();
        for (guint i = 0; i < items->len; i++) {
            NemaSearchItem *it = items->pdata[i]; char *hay = g_utf8_casefold(it->title, -1);
            if (strstr(hay, needle)) {
                GtkWidget *row = gtk_list_box_row_new(), *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
                GtkWidget *t = gtk_label_new(it->title), *s = gtk_label_new(page_title(it->page_id));
                gtk_label_set_xalign(GTK_LABEL(t), 0); gtk_label_set_xalign(GTK_LABEL(s), 0);
                gtk_style_context_add_class(gtk_widget_get_style_context(s), "dim-label");
                gtk_widget_set_margin_top(box, 8); gtk_widget_set_margin_bottom(box, 8);
                gtk_widget_set_margin_start(box, 12); gtk_widget_set_margin_end(box, 12);
                gtk_box_pack_start(GTK_BOX(box), t, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(box), s, FALSE, FALSE, 0);
                gtk_container_add(GTK_CONTAINER(row), box);
                g_object_set_data_full(G_OBJECT(row), "page", g_strdup(it->page_id), g_free);
                gtk_list_box_insert(GTK_LIST_BOX(g_results), row, -1); found++;
            }
            g_free(hay);
        }
        if (!found) {
            GtkWidget *row = gtk_list_box_row_new(), *l = gtk_label_new(_("No results"));
            gtk_widget_set_margin_top(l, 20); gtk_widget_set_margin_bottom(l, 20);
            gtk_container_add(GTK_CONTAINER(row), l); gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
            g_object_set_data(G_OBJECT(row), "page", (gpointer)"appearance");
            gtk_list_box_insert(GTK_LIST_BOX(g_results), row, -1);
        }
        g_free(needle);
    }
    gtk_widget_show_all(g_results);
    gtk_stack_set_visible_child_name(GTK_STACK(g_stack), "__search");
}

static gboolean take_shot(gpointer path) {
    GtkWidget *win = GTK_WIDGET(gtk_application_get_active_window(GTK_APPLICATION(g_application_get_default())));
    GdkWindow *gw = gtk_widget_get_window(win);
    GdkPixbuf *pb = gdk_pixbuf_get_from_window(gw, 0, 0, gdk_window_get_width(gw), gdk_window_get_height(gw));
    if (pb) { gdk_pixbuf_save(pb, path, "png", NULL, NULL); g_object_unref(pb); }
    g_application_quit(g_application_get_default());
    return G_SOURCE_REMOVE;
}

static void activate(GApplication *app, gpointer d) {
    GtkWidget *win, *hb, *outer, *main_box, *sw, *overlay, *search_btn;
    GtkCssProvider *css = gtk_css_provider_new();
    const char *shot = g_getenv("NEMA_SHOT"), *start = g_getenv("NEMA_PAGE");

    if (gtk_application_get_active_window(GTK_APPLICATION(app))) { gtk_window_present(gtk_application_get_active_window(GTK_APPLICATION(app))); return; }
    gtk_css_provider_load_from_data(css, CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    g_core = nema_core_new(NULL);
    nema_core_watch(g_core);
    nema_ui_init(g_core);

    win = gtk_application_window_new(GTK_APPLICATION(app));
    gtk_window_set_default_size(GTK_WINDOW(win), 1000, 700);
    gtk_window_set_title(GTK_WINDOW(win), "Nema Settings");
    hb = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(hb), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(hb), "Nema Settings");
    search_btn = gtk_toggle_button_new();
    gtk_button_set_image(GTK_BUTTON(search_btn), gtk_image_new_from_icon_name("edit-find-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_header_bar_pack_end(GTK_HEADER_BAR(hb), search_btn);
    gtk_window_set_titlebar(GTK_WINDOW(win), hb);

    outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    g_search_entry = gtk_search_entry_new();
    g_search_bar = gtk_search_bar_new();
    gtk_container_add(GTK_CONTAINER(g_search_bar), g_search_entry);
    gtk_search_bar_connect_entry(GTK_SEARCH_BAR(g_search_bar), GTK_ENTRY(g_search_entry));
    g_object_bind_property(search_btn, "active", g_search_bar, "search-mode-enabled", G_BINDING_BIDIRECTIONAL);
    gtk_container_add(GTK_CONTAINER(outer), g_search_bar);
    gtk_search_bar_set_show_close_button(GTK_SEARCH_BAR(g_search_bar), FALSE);
    g_signal_connect(win, "key-press-event", G_CALLBACK(gtk_search_bar_handle_event), NULL);
    gtk_search_bar_set_search_mode(GTK_SEARCH_BAR(g_search_bar), FALSE);

    main_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(outer), main_box, TRUE, TRUE, 0);

    g_sidebar = gtk_list_box_new();
    gtk_style_context_add_class(gtk_widget_get_style_context(g_sidebar), "nema-side");
    gtk_style_context_add_class(gtk_widget_get_style_context(g_sidebar), "sidebar");
    sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(sw, 220, -1);
    gtk_container_add(GTK_CONTAINER(sw), g_sidebar);
    gtk_box_pack_start(GTK_BOX(main_box), sw, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(main_box), gtk_separator_new(GTK_ORIENTATION_VERTICAL), FALSE, FALSE, 0);

    g_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(g_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    for (guint i = 0; i < G_N_ELEMENTS(PAGES); i++) {
        GtkWidget *row = gtk_list_box_row_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_set_margin_top(h, 10); gtk_widget_set_margin_bottom(h, 10);
        gtk_widget_set_margin_start(h, 10); gtk_widget_set_margin_end(h, 10);
        gtk_box_pack_start(GTK_BOX(h), gtk_image_new_from_icon_name(PAGES[i].icon, GTK_ICON_SIZE_BUTTON), FALSE, FALSE, 0);
        { GtkWidget *l = gtk_label_new(_(PAGES[i].title)); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_box_pack_start(GTK_BOX(h), l, TRUE, TRUE, 0); }
        gtk_container_add(GTK_CONTAINER(row), h);
        g_object_set_data(G_OBJECT(row), "page", (gpointer)PAGES[i].id);
        gtk_list_box_insert(GTK_LIST_BOX(g_sidebar), row, -1);
        gtk_stack_add_named(GTK_STACK(g_stack), PAGES[i].build(g_core), PAGES[i].id);
    }
    g_results = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(g_results), GTK_SELECTION_NONE);
    {
        GtkWidget *rs = gtk_scrolled_window_new(NULL, NULL), *clamp = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *frame = gtk_frame_new(NULL);
        gtk_widget_set_halign(clamp, GTK_ALIGN_CENTER); gtk_widget_set_size_request(clamp, 560, -1);
        gtk_widget_set_margin_top(clamp, 24);
        gtk_container_add(GTK_CONTAINER(frame), g_results);
        gtk_box_pack_start(GTK_BOX(clamp), frame, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(rs), clamp);
        gtk_stack_add_named(GTK_STACK(g_stack), rs, "__search");
    }

    overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(overlay), g_stack);
    {
        GtkWidget *bar = gtk_info_bar_new(), *label = gtk_label_new("");
        gtk_container_add(GTK_CONTAINER(gtk_info_bar_get_content_area(GTK_INFO_BAR(bar))), label);
        gtk_info_bar_set_show_close_button(GTK_INFO_BAR(bar), TRUE);
        g_signal_connect(bar, "response", G_CALLBACK(gtk_widget_hide), NULL);
        gtk_widget_set_valign(bar, GTK_ALIGN_START);
        gtk_info_bar_set_revealed(GTK_INFO_BAR(bar), FALSE);
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), bar);
        gtk_widget_show_all(label);
        nema_ui_set_toast_widget(bar, label);
    }
    gtk_box_pack_start(GTK_BOX(main_box), overlay, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(win), outer);

    g_signal_connect(g_sidebar, "row-selected", G_CALLBACK(on_row_selected), NULL);
    g_signal_connect(g_results, "row-activated", G_CALLBACK(on_result_activated), NULL);
    g_signal_connect(g_search_entry, "search-changed", G_CALLBACK(on_search_changed), NULL);

    gtk_widget_show_all(win);
    select_sidebar(start ? start : "appearance");
    if (shot) g_timeout_add(g_getenv("NEMA_SHOT_MS") ? atoi(g_getenv("NEMA_SHOT_MS")) : 1500, take_shot, (gpointer)shot);
}

int main(int argc, char **argv) {
    GtkApplication *app;
    int rc;
    /* --page ID / --page=ID opens that page (other Nema tools call it this way); same as NEMA_PAGE=ID. */
    for (int i = 1; i < argc; i++) {
        int used = 0;
        if (g_strcmp0(argv[i], "--page") == 0 && i + 1 < argc) { g_setenv("NEMA_PAGE", argv[i + 1], TRUE); used = 2; }
        else if (g_str_has_prefix(argv[i], "--page=")) { g_setenv("NEMA_PAGE", argv[i] + 7, TRUE); used = 1; }
        if (used) { for (int j = i; j + used <= argc; j++) argv[j] = argv[j + used]; argc -= used; i--; }
    }
    bindtextdomain(GETTEXT_PACKAGE, g_getenv("NEMA_LOCALEDIR") ? g_getenv("NEMA_LOCALEDIR") : "/usr/share/locale");
    bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
    textdomain(GETTEXT_PACKAGE);
    app = gtk_application_new("org.nema.Settings", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    rc = g_application_run(G_APPLICATION(app), argc, argv);
    nema_core_free(g_core);
    g_object_unref(app);
    return rc;
}
