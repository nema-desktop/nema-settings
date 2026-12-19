/* Keyboard: layouts (edits panel.conf through the core), switching, Caps Lock, repeat. */
#include "page-common.h"
#include <string.h>

typedef struct { NemaCore *core; GtkWidget *list, *entry; } KbdUi;

static const char *layout_desc(const char *tok) {
    GPtrArray *all = nema_kbd_all();
    for (guint i = 0; i < all->len; i++) { NemaKbdLayout *k = all->pdata[i]; if (!strcmp(k->token, tok)) return k->desc; }
    return NULL;
}

static void save_layouts(KbdUi *u, char **v) {
    char *joined = g_strjoinv(",", v); GError *e = NULL;
    if (!*joined) { g_free(joined); nema_ui_toast(_("Keep at least one layout"), TRUE); return; }
    if (!nema_core_set_text(u->core, "keyboard.layouts", joined, &e)) { nema_ui_toast(e->message, TRUE); g_clear_error(&e); }
    g_free(joined);
}

static char **current(KbdUi *u) { char *t = nema_core_get_text(u->core, "keyboard.layouts"); char **v = g_strsplit(t, ",", -1); g_free(t); for (int i = 0; v[i]; i++) g_strstrip(v[i]); return v; }

static void on_remove(GtkButton *b, gpointer d) {
    KbdUi *u = d; int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "idx")); char **v = current(u); GPtrArray *o = g_ptr_array_new();
    for (int i = 0; v[i]; i++) if (i != idx) g_ptr_array_add(o, v[i]);
    g_ptr_array_add(o, NULL); save_layouts(u, (char **)o->pdata);
    g_ptr_array_free(o, TRUE); g_strfreev(v);
}
static void on_up(GtkButton *b, gpointer d) {
    KbdUi *u = d; int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "idx")); char **v = current(u);
    if (idx > 0) { char *t = v[idx]; v[idx] = v[idx - 1]; v[idx - 1] = t; save_layouts(u, v); }
    g_strfreev(v);
}

static void rebuild(KbdUi *u) {
    GList *kids = gtk_container_get_children(GTK_CONTAINER(u->list)); char **v = current(u);
    for (GList *k = kids; k; k = k->next) gtk_widget_destroy(k->data);
    g_list_free(kids);
    for (int i = 0; v[i]; i++) {
        const char *d = layout_desc(v[i]); char *title = g_strdup_printf("%s%s", d ? d : v[i], i == 0 ? _("  (default)") : "");
        GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6), *up = gtk_button_new_from_icon_name("go-up-symbolic", GTK_ICON_SIZE_BUTTON), *rm = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_BUTTON);
        g_object_set_data(G_OBJECT(up), "idx", GINT_TO_POINTER(i)); g_object_set_data(G_OBJECT(rm), "idx", GINT_TO_POINTER(i));
        gtk_widget_set_sensitive(up, i > 0);
        gtk_widget_set_tooltip_text(up, _("Move up")); gtk_widget_set_tooltip_text(rm, _("Remove"));
        g_signal_connect(up, "clicked", G_CALLBACK(on_up), u); g_signal_connect(rm, "clicked", G_CALLBACK(on_remove), u);
        gtk_box_pack_start(GTK_BOX(box), up, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(box), rm, FALSE, FALSE, 0);
        gtk_list_box_insert(GTK_LIST_BOX(u->list), nema_row_new(title, v[i], box), -1);
        g_free(title);
    }
    g_strfreev(v);
    gtk_widget_show_all(u->list);
}

static void on_changed(NemaCore *c, const char *id, GVariant *v, gpointer d) { if (!strcmp(id, "keyboard.layouts")) rebuild(d); }

static void on_add(GtkWidget *w, gpointer d) {
    KbdUi *u = d; char *tok = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(u->entry)))); char **v = current(u); GPtrArray *o = g_ptr_array_new();
    char *paren = strstr(tok, "  ·");              /* the completion shows "token  ·  description" */
    if (paren) *paren = 0;
    g_strstrip(tok);
    if (*tok) {
        for (int i = 0; v[i]; i++) g_ptr_array_add(o, v[i]);
        g_ptr_array_add(o, tok); g_ptr_array_add(o, NULL);
        save_layouts(u, (char **)o->pdata);
        gtk_entry_set_text(GTK_ENTRY(u->entry), "");
    }
    g_ptr_array_free(o, TRUE); g_strfreev(v); g_free(tok);
}

static gboolean match(GtkEntryCompletion *c, const char *key, GtkTreeIter *it, gpointer d) {
    GtkTreeModel *m = gtk_entry_completion_get_model(c); char *s = NULL, *k = g_utf8_casefold(key, -1), *h; gboolean ok;
    gtk_tree_model_get(m, it, 0, &s, -1);
    h = g_utf8_casefold(s, -1);
    ok = strstr(h, k) != NULL;
    g_free(s); g_free(h); g_free(k);
    return ok;
}
static gboolean selected(GtkEntryCompletion *c, GtkTreeModel *m, GtkTreeIter *it, gpointer d) {
    char *tok = NULL; gtk_tree_model_get(m, it, 1, &tok, -1);
    gtk_entry_set_text(GTK_ENTRY(d), tok); gtk_editable_set_position(GTK_EDITABLE(d), -1);
    g_free(tok);
    return TRUE;
}

GtkWidget *nema_page_keyboard(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l, *box;
    KbdUi *u = g_new0(KbdUi, 1);
    GtkListStore *st = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING); GtkEntryCompletion *comp = gtk_entry_completion_new();
    GPtrArray *all = nema_kbd_all();
    u->core = core;
    nema_search_begin_page("keyboard");
    nema_page_header(c, _("Keyboard"), "keyboard", core);

    nema_section(c, _("Languages"), &u->list);
    l = u->list;
    rebuild(u);
    nema_core_connect_changed(core, on_changed, u);
    box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    u->entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(u->entry), _("Type a language, e.g. Arabic or ara(azerty)"));
    gtk_widget_set_size_request(u->entry, 280, -1);
    for (guint i = 0; i < all->len; i++) {
        NemaKbdLayout *k = all->pdata[i]; GtkTreeIter it; char *show = g_strdup_printf("%s  ·  %s", k->token, k->desc);
        gtk_list_store_append(st, &it); gtk_list_store_set(st, &it, 0, show, 1, k->token, -1); g_free(show);
    }
    gtk_entry_completion_set_model(comp, GTK_TREE_MODEL(st));
    gtk_entry_completion_set_text_column(comp, 0);
    gtk_entry_completion_set_match_func(comp, match, NULL, NULL);
    gtk_entry_completion_set_minimum_key_length(comp, 2);
    g_signal_connect(comp, "match-selected", G_CALLBACK(selected), u->entry);
    gtk_entry_set_completion(GTK_ENTRY(u->entry), comp);
    { GtkWidget *add = gtk_button_new_with_label(_("Add")); g_signal_connect(add, "clicked", G_CALLBACK(on_add), u); g_signal_connect(u->entry, "activate", G_CALLBACK(on_add), u);
      gtk_box_pack_start(GTK_BOX(box), u->entry, TRUE, TRUE, 0); gtk_box_pack_start(GTK_BOX(box), add, FALSE, FALSE, 0); }
    nema_section(c, _("Add a language"), &l);
    nema_add(l, _("Layout"), all->len ? _("Up to 4 layouts. The first one is the default.") : _("The XKB layout list (evdev.lst) was not found; type the layout code."), box);

    nema_section(c, _("Switching and keys"), &l);
    nema_add(l, _("Switch layout with"), _("Handled by the keyboard system (XKB)"), CB("keyboard.switch"));
    nema_add(l, _("Extra shortcut managed by the panel"), NULL, CB("keyboard.panel_shortcut"));
    nema_add(l, _("Caps Lock key"), NULL, CB("keyboard.caps"));
    nema_section(c, _("Key repeat"), &l);
    nema_add(l, _("Delay before repeating (ms)"), NULL, SP("keyboard.repeat.delay", 50, 0));
    nema_add(l, _("Repeat speed (per second)"), NULL, SP("keyboard.repeat.rate", 1, 0));
    return page;
}
