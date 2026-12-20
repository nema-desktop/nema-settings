#include "nema-ui.h"
#include "nema-system.h"
#include <math.h>
#include <string.h>

/* ---------------- search index ---------------- */

static GPtrArray *g_items;
static const char *g_building;

static void item_free(gpointer p) { NemaSearchItem *i = p; g_free(i->page_id); g_free(i->title); g_free(i); }
GPtrArray *nema_search_items(void) { if (!g_items) g_items = g_ptr_array_new_with_free_func(item_free); return g_items; }
void nema_search_begin_page(const char *id) { g_building = id; }
void nema_search_add(const char *title) {
    NemaSearchItem *i;
    if (!g_building || !title) return;
    i = g_new0(NemaSearchItem, 1); i->page_id = g_strdup(g_building); i->title = g_strdup(title);
    g_ptr_array_add(nema_search_items(), i);
}

/* ---------------- toast ---------------- */

static GtkWidget *g_bar, *g_bar_label;
static guint g_bar_timer;
void nema_ui_set_toast_widget(GtkWidget *bar, GtkWidget *label) { g_bar = bar; g_bar_label = label; }
static gboolean hide_bar(gpointer d) { g_bar_timer = 0; if (g_bar) gtk_info_bar_set_revealed(GTK_INFO_BAR(g_bar), FALSE); return G_SOURCE_REMOVE; }
void nema_ui_toast(const char *msg, gboolean is_error) {
    if (!g_bar) return;
    gtk_label_set_text(GTK_LABEL(g_bar_label), msg);
    gtk_info_bar_set_message_type(GTK_INFO_BAR(g_bar), is_error ? GTK_MESSAGE_ERROR : GTK_MESSAGE_INFO);
    gtk_widget_show(g_bar);
    gtk_info_bar_set_revealed(GTK_INFO_BAR(g_bar), TRUE);
    if (g_bar_timer) g_source_remove(g_bar_timer);
    g_bar_timer = g_timeout_add_seconds(5, hide_bar, NULL);
}

/* ---------------- labels ---------------- */

const char *nema_choice_label(const char *v) {
    static const struct { const char *v, *l; } T[] = {
        {"light", N_("Light")}, {"dark", N_("Dark")}, {"auto", N_("Automatic")},
        {"zoom", N_("Zoom")}, {"centered", N_("Centered")}, {"scaled", N_("Fit")}, {"stretched", N_("Stretched")},
        {"spanned", N_("Spanned")}, {"wallpaper", N_("Tiled")}, {"none", N_("None")},
        {"grayscale", N_("Grayscale")}, {"rgba", N_("Subpixel (RGBA)")},
        {"slight", N_("Slight")}, {"medium", N_("Medium")}, {"full", N_("Full")},
        {"smallest", N_("Smallest")}, {"smaller", N_("Smaller")}, {"small", N_("Small")}, {"standard", N_("Standard")},
        {"large", N_("Large")}, {"larger", N_("Larger")}, {"largest", N_("Largest")},
        {"blue", N_("Blue")}, {"teal", N_("Teal")}, {"green", N_("Green")}, {"yellow", N_("Yellow")}, {"orange", N_("Orange")},
        {"red", N_("Red")}, {"pink", N_("Pink")}, {"purple", N_("Purple")}, {"slate", N_("Slate")},
        {"top", N_("Top")}, {"bottom", N_("Bottom")}, {"nema", N_("Nema")}, {"nord", N_("Nord")},
        {"6", N_("Saturday")}, {"0", N_("Sunday")}, {"1", N_("Monday")},
        {"Alt+Pointer_Button1", N_("Alt + drag")}, {"Super+Pointer_Button1", N_("Super + drag")}, {"Ctrl+Alt+Pointer_Button1", N_("Ctrl + Alt + drag")},
        {"grp:alt_shift_toggle", N_("Alt + Shift")}, {"grp:ctrl_shift_toggle", N_("Ctrl + Shift")}, {"grp:alt_space_toggle", N_("Alt + Space")},
        {"grp:win_space_toggle", N_("Super + Space")}, {"grp:ctrl_space_toggle", N_("Ctrl + Space")}, {"grp:caps_toggle", N_("Caps Lock")},
        {"grp:shifts_toggle", N_("Both Shift keys")}, {"grp:alts_toggle", N_("Both Alt keys")}, {"grp:ctrls_toggle", N_("Both Ctrl keys")},
        {"grp:ctrl_alt_toggle", N_("Ctrl + Alt")},
        {"default", N_("Normal")}, {"caps:escape", N_("Also acts as Esc")}, {"caps:swapescape", N_("Swap with Esc")}, {"ctrl:nocaps", N_("Acts as Ctrl")},
        {"caps:backspace", N_("Acts as Backspace")}, {"caps:super", N_("Acts as Super")}, {"caps:none", N_("Disabled")},
        {"super+space", N_("Super + Space")}, {"ctrl+space", N_("Ctrl + Space")}, {"alt+space", N_("Alt + Space")}, {"ctrl+alt+space", N_("Ctrl + Alt + Space")},
    };
    for (guint i = 0; i < G_N_ELEMENTS(T); i++) if (!strcmp(T[i].v, v)) return _(T[i].l);
    return v;
}

/* ---------------- layout ---------------- */

GtkWidget *nema_page_new(GtkWidget **content) {
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL), *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 22);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_margin_top(box, 24); gtk_widget_set_margin_bottom(box, 24);
    gtk_widget_set_margin_start(box, 24); gtk_widget_set_margin_end(box, 24);
    gtk_widget_set_halign(box, GTK_ALIGN_CENTER);
    gtk_widget_set_size_request(box, 600, -1);
    gtk_container_add(GTK_CONTAINER(sw), box);
    *content = box;
    return sw;
}

static void sep_header(GtkListBoxRow *row, GtkListBoxRow *before, gpointer d) {
    if (before && !gtk_list_box_row_get_header(row)) gtk_list_box_row_set_header(row, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
}

GtkWidget *nema_group_new(const char *title, GtkWidget **list_out) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8), *frame = gtk_frame_new(NULL), *list = gtk_list_box_new();
    if (title) {
        GtkWidget *l = gtk_label_new(title);
        gtk_style_context_add_class(gtk_widget_get_style_context(l), "nema-group-title");
        gtk_widget_set_halign(l, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
        nema_search_add(title);
    }
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    gtk_list_box_set_header_func(GTK_LIST_BOX(list), sep_header, NULL, NULL);
    gtk_container_add(GTK_CONTAINER(frame), list);
    gtk_box_pack_start(GTK_BOX(box), frame, FALSE, FALSE, 0);
    *list_out = list;
    return box;
}

GtkWidget *nema_row_new(const char *title, const char *subtitle, GtkWidget *control) {
    GtkWidget *row = gtk_list_box_row_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16), *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget *t = gtk_label_new(title);
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_widget_set_margin_top(h, 10); gtk_widget_set_margin_bottom(h, 10);
    gtk_widget_set_margin_start(h, 14); gtk_widget_set_margin_end(h, 14);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_label_set_xalign(GTK_LABEL(t), 0); gtk_label_set_line_wrap(GTK_LABEL(t), TRUE);
    gtk_box_pack_start(GTK_BOX(v), t, FALSE, FALSE, 0);
    if (subtitle) {
        GtkWidget *s = gtk_label_new(subtitle);
        gtk_label_set_xalign(GTK_LABEL(s), 0); gtk_label_set_line_wrap(GTK_LABEL(s), TRUE);
        gtk_style_context_add_class(gtk_widget_get_style_context(s), "dim-label");
        gtk_box_pack_start(GTK_BOX(v), s, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(h), v, TRUE, TRUE, 0);
    if (control) { gtk_widget_set_valign(control, GTK_ALIGN_CENTER); gtk_box_pack_end(GTK_BOX(h), control, FALSE, FALSE, 0); }
    gtk_container_add(GTK_CONTAINER(row), h);
    nema_search_add(title);
    return row;
}

typedef struct { NemaCore *core; char *group; } ResetCtx;
static void do_reset(GtkButton *b, gpointer d) {
    ResetCtx *r = d; guint n; const NemaKeyDef *const *k = nema_core_list_keys(r->core, &n); GError *e = NULL;
    for (guint i = 0; i < n; i++) {
        char *g = nema_key_group(k[i]);
        if (!strcmp(g, r->group) && !nema_core_reset(r->core, k[i]->id, &e)) { nema_ui_toast(e->message, TRUE); g_clear_error(&e); }
        g_free(g);
    }
    nema_ui_toast(_("Restored default settings"), FALSE);
}
static void free_reset(gpointer d, GClosure *c) { ResetCtx *r = d; g_free(r->group); g_free(r); }

void nema_page_header(GtkWidget *content, const char *title, const char *group, NemaCore *core) {
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12), *t = gtk_label_new(title);
    gtk_style_context_add_class(gtk_widget_get_style_context(t), "nema-page-title");
    gtk_box_pack_start(GTK_BOX(h), t, FALSE, FALSE, 0);
    if (group) {
        GtkWidget *b = gtk_button_new_with_label(_("Restore defaults"));
        ResetCtx *r = g_new0(ResetCtx, 1); r->core = core; r->group = g_strdup(group);
        g_signal_connect_data(b, "clicked", G_CALLBACK(do_reset), r, free_reset, 0);
        gtk_box_pack_end(GTK_BOX(h), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(content), h, FALSE, FALSE, 0);
}

/* ---------------- bindings ---------------- */

typedef enum { W_SWITCH, W_SPIN, W_COMBO, W_FONT, W_ACCENT, W_IMAGE, W_COLOR, W_TEXT } WKind;
typedef struct { NemaCore *core; char *id; GtkWidget *w; WKind kind; gboolean busy; GtkWidget *preview; GList *swatches; } Binding;
static GList *g_bindings;

static void refresh(Binding *b) {
    GVariant *v = nema_core_get(b->core, b->id);
    if (!v) return;
    b->busy = TRUE;
    switch (b->kind) {
    case W_SWITCH: gtk_switch_set_active(GTK_SWITCH(b->w), g_variant_get_boolean(v)); break;
    case W_SPIN: gtk_spin_button_set_value(GTK_SPIN_BUTTON(b->w), g_variant_is_of_type(v, G_VARIANT_TYPE_DOUBLE) ? g_variant_get_double(v) : g_variant_get_int32(v)); break;
    case W_COMBO: {
        const char *s = g_variant_get_string(v, NULL);
        if (!gtk_combo_box_set_active_id(GTK_COMBO_BOX(b->w), s)) {   /* e.g. a theme that was uninstalled */
            gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(b->w), s, s);
            gtk_combo_box_set_active_id(GTK_COMBO_BOX(b->w), s);
        }
        break;
    }
    case W_COLOR: {
        GdkRGBA c; const char *s = g_variant_get_string(v, NULL);
        if (gdk_rgba_parse(&c, *s ? s : "#233448")) gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(b->w), &c);
        break;
    }
    case W_TEXT: gtk_entry_set_text(GTK_ENTRY(b->w), g_variant_get_string(v, NULL)); break;
    case W_FONT: gtk_font_chooser_set_font(GTK_FONT_CHOOSER(b->w), g_variant_get_string(v, NULL)); break;
    case W_ACCENT:
        for (GList *l = b->swatches; l; l = l->next)
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(l->data), !strcmp(g_object_get_data(l->data, "val"), g_variant_get_string(v, NULL)));
        break;
    case W_IMAGE: {
        const char *p = g_variant_get_string(v, NULL);
        GdkPixbuf *pb = *p ? gdk_pixbuf_new_from_file_at_scale(p, 192, 108, TRUE, NULL) : NULL;
        if (pb) { gtk_image_set_from_pixbuf(GTK_IMAGE(b->preview), pb); g_object_unref(pb); }
        else gtk_image_set_from_icon_name(GTK_IMAGE(b->preview), "image-x-generic-symbolic", GTK_ICON_SIZE_DIALOG);
        gtk_widget_set_sensitive(g_object_get_data(G_OBJECT(b->w), "remove"), *p != 0);
        break;
    }
    }
    b->busy = FALSE;
    g_variant_unref(v);
}

static void commit(Binding *b, GVariant *v) {
    GError *e = NULL;
    if (b->busy) { g_variant_unref(g_variant_ref_sink(v)); return; }
    if (!nema_core_set(b->core, b->id, v, &e)) { nema_ui_toast(e->message, TRUE); g_clear_error(&e); refresh(b); }
}

static void on_core_changed(NemaCore *c, const char *id, GVariant *v, gpointer d) {
    for (GList *l = g_bindings; l; l = l->next) { Binding *b = l->data; if (!strcmp(b->id, id)) refresh(b); }
}
void nema_ui_init(NemaCore *core) { nema_core_connect_changed(core, on_core_changed, NULL); }

static void binding_free(GtkWidget *w, gpointer d) {
    Binding *b = d; g_bindings = g_list_remove(g_bindings, b);
    g_list_free(b->swatches); g_free(b->id); g_free(b);
}
static Binding *binding_new(NemaCore *core, const char *id, GtkWidget *w, WKind k) {
    Binding *b = g_new0(Binding, 1);
    b->core = core; b->id = g_strdup(id); b->w = w; b->kind = k;
    g_bindings = g_list_prepend(g_bindings, b);
    g_signal_connect(w, "destroy", G_CALLBACK(binding_free), b);
    return b;
}

static void sw_cb(GObject *o, GParamSpec *p, gpointer d) { Binding *b = d; commit(b, g_variant_new_boolean(gtk_switch_get_active(GTK_SWITCH(o)))); }
GtkWidget *nema_bind_switch(NemaCore *core, const char *id) {
    GtkWidget *w = gtk_switch_new(); Binding *b = binding_new(core, id, w, W_SWITCH);
    refresh(b); g_signal_connect(w, "notify::active", G_CALLBACK(sw_cb), b);
    return w;
}

static void spin_cb(GtkSpinButton *s, gpointer d) {
    Binding *b = d; const NemaKeyDef *k = nema_core_lookup(b->core, b->id);
    if (b->busy) return;
    commit(b, k->type == NEMA_VALUE_DOUBLE ? g_variant_new_double(gtk_spin_button_get_value(s)) : g_variant_new_int32((gint32)lround(gtk_spin_button_get_value(s))));
}
GtkWidget *nema_bind_spin(NemaCore *core, const char *id, double step, guint digits) {
    const NemaKeyDef *k = nema_core_lookup(core, id);
    GtkWidget *w = gtk_spin_button_new_with_range(k->min, k->max, step); Binding *b = binding_new(core, id, w, W_SPIN);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(w), digits);
    refresh(b); g_signal_connect(w, "value-changed", G_CALLBACK(spin_cb), b);
    return w;
}

static void combo_cb(GtkComboBox *c, gpointer d) {
    Binding *b = d; const char *id = gtk_combo_box_get_active_id(c);
    if (!b->busy && id) commit(b, g_variant_new_string(id));
}
GtkWidget *nema_bind_combo(NemaCore *core, const char *id) {
    const NemaKeyDef *k = nema_core_lookup(core, id);
    GtkWidget *w = gtk_combo_box_text_new(); char **ch = nema_core_list_choices(core, id); Binding *b;
    for (int i = 0; ch[i]; i++) {
        char *lab = NULL;
        if (k->kind == NEMA_KIND_TERMINAL) lab = *ch[i] ? nema_terminal_name(ch[i]) : g_strdup(_("Automatic"));
        else if (k->kind == NEMA_KIND_APP) lab = *ch[i] ? nema_app_name(ch[i]) : g_strdup(_("System default"));
        else if (k->kind == NEMA_KIND_CHOICE && strchr(ch[i], '%')) {      /* clock / date format: show today's date in it */
            GDateTime *now = g_date_time_new_now_local(); char *f = g_date_time_format(now, ch[i]); g_date_time_unref(now);
            lab = f ? f : g_strdup(ch[i]);
        }
        gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(w), ch[i], lab ? lab : k->kind == NEMA_KIND_CHOICE ? nema_choice_label(ch[i]) : ch[i]);
        g_free(lab);
    }
    g_strfreev(ch);
    b = binding_new(core, id, w, W_COMBO);
    refresh(b); g_signal_connect(w, "changed", G_CALLBACK(combo_cb), b);
    return w;
}

static void font_cb(GtkFontButton *f, gpointer d) {
    char *s = gtk_font_chooser_get_font(GTK_FONT_CHOOSER(f));
    if (s) { commit(d, g_variant_new_string(s)); g_free(s); }
}
GtkWidget *nema_bind_font(NemaCore *core, const char *id) {
    GtkWidget *w = gtk_font_button_new(); Binding *b = binding_new(core, id, w, W_FONT);
    gtk_font_button_set_use_font(GTK_FONT_BUTTON(w), TRUE);
    refresh(b); g_signal_connect(w, "font-set", G_CALLBACK(font_cb), b);
    return w;
}

static void swatch_cb(GtkToggleButton *t, gpointer d) {
    Binding *b = d;
    if (b->busy) return;
    if (gtk_toggle_button_get_active(t)) commit(b, g_variant_new_string(g_object_get_data(G_OBJECT(t), "val")));
    else refresh(b);   /* clicking the active swatch must not deselect it */
}
GtkWidget *nema_bind_accent(NemaCore *core, const char *id) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8); char **ch = nema_core_list_choices(core, id);
    Binding *b = binding_new(core, id, box, W_ACCENT);
    for (int i = 0; ch[i]; i++) {
        GtkWidget *t = gtk_toggle_button_new(); char *cls = g_strdup_printf("nema-swatch-%s", ch[i]);
        gtk_style_context_add_class(gtk_widget_get_style_context(t), "nema-swatch");
        gtk_style_context_add_class(gtk_widget_get_style_context(t), cls); g_free(cls);
        gtk_widget_set_size_request(t, 28, 28);
        gtk_widget_set_tooltip_text(t, nema_choice_label(ch[i]));
        g_object_set_data_full(G_OBJECT(t), "val", g_strdup(ch[i]), g_free);
        b->swatches = g_list_append(b->swatches, t);
        g_signal_connect(t, "toggled", G_CALLBACK(swatch_cb), b);
        gtk_box_pack_start(GTK_BOX(box), t, FALSE, FALSE, 0);
    }
    g_strfreev(ch); refresh(b);
    return box;
}

static void choose_cb(GtkButton *btn, gpointer d) {
    Binding *b = d; GtkWidget *top = gtk_widget_get_toplevel(b->w);
    GtkFileChooserNative *n = gtk_file_chooser_native_new(_("Choose a background"), GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : NULL,
                                                         GTK_FILE_CHOOSER_ACTION_OPEN, _("Select"), _("Cancel"));
    GtkFileFilter *f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Images")); gtk_file_filter_add_pixbuf_formats(f);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(n), f);
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(n)) == GTK_RESPONSE_ACCEPT) {
        char *p = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(n));
        if (p) { commit(b, g_variant_new_string(p)); g_free(p); }
    }
    g_object_unref(n);
}
static void remove_cb(GtkButton *btn, gpointer d) { commit(d, g_variant_new_string("")); }
GtkWidget *nema_bind_image(NemaCore *core, const char *id) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14), *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    GtkWidget *pv = gtk_image_new(), *choose = gtk_button_new_with_label(_("Choose image…")), *rm = gtk_button_new_with_label(_("Remove"));
    Binding *b = binding_new(core, id, box, W_IMAGE);
    b->preview = pv;
    gtk_widget_set_size_request(pv, 192, 108);
    gtk_style_context_add_class(gtk_widget_get_style_context(pv), "nema-preview");
    g_object_set_data(G_OBJECT(box), "remove", rm);
    gtk_box_pack_start(GTK_BOX(col), choose, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(col), rm, FALSE, FALSE, 0);
    gtk_widget_set_valign(col, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(box), pv, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(box), col, FALSE, FALSE, 0);
    g_signal_connect(choose, "clicked", G_CALLBACK(choose_cb), b);
    g_signal_connect(rm, "clicked", G_CALLBACK(remove_cb), b);
    refresh(b);
    return box;
}

static void color_cb(GtkColorButton *c, gpointer d) {
    GdkRGBA rgba; char *s;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(c), &rgba);
    s = g_strdup_printf("#%02x%02x%02x", (int)(rgba.red * 255 + 0.5), (int)(rgba.green * 255 + 0.5), (int)(rgba.blue * 255 + 0.5));
    commit(d, g_variant_new_take_string(s));
}
GtkWidget *nema_bind_color(NemaCore *core, const char *id) {
    GtkWidget *w = gtk_color_button_new(); Binding *b = binding_new(core, id, w, W_COLOR);
    refresh(b); g_signal_connect(w, "color-set", G_CALLBACK(color_cb), b);
    return w;
}

static void text_cb(GtkEntry *e, gpointer d) { commit(d, g_variant_new_string(gtk_entry_get_text(e))); }
static gboolean text_focus_out(GtkWidget *e, GdkEvent *ev, gpointer d) { text_cb(GTK_ENTRY(e), d); return FALSE; }
GtkWidget *nema_bind_text(NemaCore *core, const char *id) {
    GtkWidget *w = gtk_entry_new(); Binding *b = binding_new(core, id, w, W_TEXT);
    gtk_widget_set_size_request(w, 220, -1);
    refresh(b); g_signal_connect(w, "activate", G_CALLBACK(text_cb), b);
    g_signal_connect(w, "focus-out-event", G_CALLBACK(text_focus_out), b);
    return w;
}
