/* Displays, Sound, Shortcuts, Backup and About: pages over libnemacore services (nema-extras.h).
 * Each page can rebuild its content from the live state (Refresh). */
#include "page-common.h"
#include <gdk/gdkkeysyms.h>

typedef struct { GtkWidget *box; NemaCore *core; void (*fill)(GtkWidget *box, NemaCore *core); } Live;

static void clear_box(GtkWidget *box) {
    GList *c = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList *l = c; l; l = l->next) gtk_widget_destroy(l->data);
    g_list_free(c);
}
static void refresh(Live *lv) {
    clear_box(lv->box); lv->fill(lv->box, lv->core); gtk_widget_show_all(lv->box);
}
static void on_refresh(GtkButton *b, gpointer data) { refresh(data); }
static void free_str(gpointer d, GClosure *c) { g_free(d); }
static void report(GError **e) { if (*e) { nema_ui_toast((*e)->message, TRUE); g_clear_error(e); } }

static GtkWidget *live_page(NemaCore *core, const char *id, const char *title, void (*fill)(GtkWidget *, NemaCore *)) {
    GtkWidget *c, *page = nema_page_new(&c);
    nema_search_begin_page(id);
    nema_page_header(c, title, NULL, core);
    GtkWidget *rb = gtk_button_new_with_label(_("Refresh"));
    Live *lv = g_new0(Live, 1); lv->core = core; lv->fill = fill; lv->box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 18);
    g_signal_connect(rb, "clicked", G_CALLBACK(on_refresh), lv);
    gtk_box_pack_start(GTK_BOX(c), rb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(c), lv->box, FALSE, FALSE, 0);
    g_object_set_data(G_OBJECT(lv->box), "live", lv);
    fill(lv->box, core);
    gtk_widget_show_all(lv->box);
    return page;
}
static GtkWidget *info_label(const char *s) { GtkWidget *l = gtk_label_new(s); gtk_label_set_xalign(GTK_LABEL(l), 0); gtk_label_set_line_wrap(GTK_LABEL(l), TRUE); return l; }

/* ------------------------------ Displays ------------------------------ */
typedef struct { char *name; GtkWidget *res, *rate, *rot, *scale, *other, *rel; GHashTable *rates; } DispCtx;
static void disp_free(gpointer p) { DispCtx *d = p; g_free(d->name); g_hash_table_unref(d->rates); g_free(d); }
static void disp_fill_rates(DispCtx *d) {
    char *res = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(d->res)); if (!res) return;
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(d->rate));
    GPtrArray *r = g_hash_table_lookup(d->rates, res);
    for (guint i = 0; r && i < r->len; i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(d->rate), r->pdata[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->rate), 0);
    g_free(res);
}
static void on_res_changed(GtkComboBox *b, gpointer data) { disp_fill_rates(data); }
static void on_disp_apply(GtkButton *b, gpointer data) {
    DispCtx *d = data; GError *e = NULL;
    char *res = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(d->res)), *rate = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(d->rate)),
         *rot = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(d->rot));
    if (nema_display_set(d->name, res, rate ? atof(rate) : 0, rot, &e)) {
        double sc = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->scale));
        if (!nema_display_scale(d->name, sc, &e)) report(&e); else nema_ui_toast(_("Display settings applied"), FALSE);
    } else report(&e);
    g_free(res); g_free(rate); g_free(rot);
}
static void on_disp_off(GtkButton *b, gpointer data) { DispCtx *d = data; GError *e = NULL; if (nema_display_off(d->name, &e)) nema_ui_toast(_("Display switched off"), FALSE); else report(&e); }
static void on_disp_primary(GtkButton *b, gpointer data) { DispCtx *d = data; GError *e = NULL; if (nema_display_primary(d->name, &e)) nema_ui_toast(_("Primary display set"), FALSE); else report(&e); }
static void on_disp_arrange(GtkButton *b, gpointer data) {
    DispCtx *d = data; GError *e = NULL;
    char *rel = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(d->rel)), *o = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(d->other));
    if (rel && o && nema_display_arrange(d->name, rel, o, &e)) nema_ui_toast(_("Arrangement applied"), FALSE); else report(&e);
    g_free(rel); g_free(o);
}
static void fill_display(GtkWidget *box, NemaCore *core) {
    GPtrArray *outs = nema_display_list(); guint connected = 0;
    for (guint i = 0; i < outs->len; i++) if (((NemaOutput *)outs->pdata[i])->connected) connected++;
    if (!connected) gtk_box_pack_start(GTK_BOX(box), info_label(_("No display information is available (is a graphical session running?)")), FALSE, FALSE, 0);
    for (guint i = 0; i < outs->len; i++) {
        NemaOutput *o = outs->pdata[i]; if (!o->connected) continue;
        GtkWidget *l, *g = nema_group_new(o->name, &l); gtk_box_pack_start(GTK_BOX(box), g, FALSE, FALSE, 0);
        DispCtx *d = g_new0(DispCtx, 1); d->name = g_strdup(o->name); d->rates = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_ptr_array_unref);
        d->res = gtk_combo_box_text_new(); d->rate = gtk_combo_box_text_new(); d->rot = gtk_combo_box_text_new();
        GPtrArray *resl = g_ptr_array_new_with_free_func(g_free);
        for (guint k = 0; k < o->modes->len; k++) {
            char *m = g_strdup(o->modes->pdata[k]), *at = strchr(m, '@'); if (!at) { g_free(m); continue; }
            *at = 0; GPtrArray *r = g_hash_table_lookup(d->rates, m);
            if (!r) { r = g_ptr_array_new_with_free_func(g_free); g_hash_table_insert(d->rates, g_strdup(m), r); g_ptr_array_add(resl, g_strdup(m)); }
            g_ptr_array_add(r, g_strdup(at + 1)); g_free(m);
        }
        int act = 0;
        for (guint k = 0; k < resl->len; k++) { gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(d->res), resl->pdata[k]); if (o->current && !strcmp(o->current, resl->pdata[k])) act = k; }
        gtk_combo_box_set_active(GTK_COMBO_BOX(d->res), act); disp_fill_rates(d);
        if (o->rate > 0) {
            char *rs = g_strdup_printf("%.2f", o->rate); GPtrArray *r = o->current ? g_hash_table_lookup(d->rates, o->current) : NULL;
            for (guint k = 0; r && k < r->len; k++) {
                if (!strcmp(r->pdata[k], rs)) gtk_combo_box_set_active(GTK_COMBO_BOX(d->rate), k);
            }
            g_free(rs);
        }
        static const char *rots[] = {"normal", "left", "right", "inverted"}; int ra = 0;
        for (int k = 0; k < 4; k++) { gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(d->rot), rots[k]); if (!strcmp(rots[k], o->rotation)) ra = k; }
        gtk_combo_box_set_active(GTK_COMBO_BOX(d->rot), ra);
        g_signal_connect(d->res, "changed", G_CALLBACK(on_res_changed), d);
        d->scale = gtk_spin_button_new_with_range(0.5, 2.0, 0.25); gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->scale), 1.0);
        nema_add(l, _("Resolution"), o->active ? NULL : _("This display is off; applying turns it on"), d->res);
        nema_add(l, _("Refresh rate (Hz)"), NULL, d->rate);
        nema_add(l, _("Orientation"), NULL, d->rot);
        nema_add(l, _("Scale"), _("Below 1 sharper but smaller, above 1 larger; applied with the resolution"), d->scale);
        GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6), *ap = gtk_button_new_with_label(_("Apply")), *pr = gtk_button_new_with_label(_("Make primary")), *of = gtk_button_new_with_label(_("Turn off"));
        gtk_box_pack_start(GTK_BOX(hb), ap, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), pr, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), of, FALSE, FALSE, 0);
        g_signal_connect_data(ap, "clicked", G_CALLBACK(on_disp_apply), d, NULL, 0);
        g_signal_connect(pr, "clicked", G_CALLBACK(on_disp_primary), d); g_signal_connect(of, "clicked", G_CALLBACK(on_disp_off), d);
        nema_add(l, o->primary ? _("Primary display") : _("Actions"), NULL, hb);
        if (connected > 1) {
            d->rel = gtk_combo_box_text_new(); d->other = gtk_combo_box_text_new();
            static const char *rels[] = {"right-of", "left-of", "above", "below", "same-as"};
            for (int k = 0; k < 5; k++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(d->rel), rels[k]);
            gtk_combo_box_set_active(GTK_COMBO_BOX(d->rel), 0);
            for (guint k = 0; k < outs->len; k++) { NemaOutput *p = outs->pdata[k]; if (p->connected && p != o) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(d->other), p->name); }
            gtk_combo_box_set_active(GTK_COMBO_BOX(d->other), 0);
            GtkWidget *ab = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6), *go = gtk_button_new_with_label(_("Arrange"));
            gtk_box_pack_start(GTK_BOX(ab), d->rel, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(ab), d->other, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(ab), go, FALSE, FALSE, 0);
            g_signal_connect(go, "clicked", G_CALLBACK(on_disp_arrange), d);
            nema_add(l, _("Position"), _("\"same-as\" mirrors the other display"), ab);
        }
        g_object_set_data_full(G_OBJECT(d->res), "ctx", d, disp_free);   /* freed with the page */
        g_ptr_array_unref(resl);
    }
    g_ptr_array_unref(outs);
}
GtkWidget *nema_page_display(NemaCore *core) { return live_page(core, "display", _("Displays"), fill_display); }

/* ------------------------------ Sound ------------------------------ */
typedef struct { char *name; gboolean source; } DevCtx;
static void dev_free(gpointer p, GClosure *c) { DevCtx *d = p; g_free(d->name); g_free(d); }
static void on_dev_volume(GtkRange *r, gpointer data) { DevCtx *d = data; GError *e = NULL; if (!nema_audio_set_volume(d->name, (int)gtk_range_get_value(r), d->source, &e)) report(&e); }
static void on_dev_mute(GtkSwitch *s, gboolean state, gpointer data) { DevCtx *d = data; GError *e = NULL; if (!nema_audio_set_mute(d->name, state, d->source, &e)) report(&e); }
static void on_dev_default(GtkButton *b, gpointer data) { DevCtx *d = data; GError *e = NULL; if (nema_audio_set_default(d->name, d->source, &e)) { nema_ui_toast(_("Default device changed"), FALSE); gtk_widget_set_sensitive(GTK_WIDGET(b), FALSE); } else report(&e); }
static void fill_sound_group(GtkWidget *box, gboolean sources) {
    GPtrArray *devs = nema_audio_list(sources); GtkWidget *l, *g = nema_group_new(sources ? _("Input") : _("Output"), &l);
    gtk_box_pack_start(GTK_BOX(box), g, FALSE, FALSE, 0);
    if (!devs->len) nema_add(l, _("No devices found"), _("Needs PipeWire or PulseAudio (pactl)"), gtk_label_new(""));
    for (guint i = 0; i < devs->len; i++) {
        NemaAudioDev *d = devs->pdata[i];
        GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *sc = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1), *mu = gtk_switch_new(), *df = gtk_button_new_with_label(d->is_default ? _("Default") : _("Use"));
        gtk_widget_set_size_request(sc, 180, -1); gtk_scale_set_draw_value(GTK_SCALE(sc), TRUE);
        gtk_range_set_value(GTK_RANGE(sc), d->volume < 0 ? 0 : d->volume); gtk_switch_set_active(GTK_SWITCH(mu), d->mute);
        gtk_widget_set_tooltip_text(mu, _("Mute")); gtk_widget_set_sensitive(df, !d->is_default);
        gtk_box_pack_start(GTK_BOX(hb), sc, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), mu, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), df, FALSE, FALSE, 0);
        DevCtx *c = g_new0(DevCtx, 1); c->name = g_strdup(d->name); c->source = sources;
        g_signal_connect_data(sc, "value-changed", G_CALLBACK(on_dev_volume), c, dev_free, 0);
        DevCtx *c2 = g_new0(DevCtx, 1); c2->name = g_strdup(d->name); c2->source = sources;
        g_signal_connect_data(mu, "state-set", G_CALLBACK(on_dev_mute), c2, dev_free, 0);
        DevCtx *c3 = g_new0(DevCtx, 1); c3->name = g_strdup(d->name); c3->source = sources;
        g_signal_connect_data(df, "clicked", G_CALLBACK(on_dev_default), c3, dev_free, 0);
        nema_add(l, d->desc, d->is_default ? _("Default device") : NULL, hb);
    }
    g_ptr_array_unref(devs);
}
static void fill_sound(GtkWidget *box, NemaCore *core) { fill_sound_group(box, FALSE); fill_sound_group(box, TRUE); }
GtkWidget *nema_page_sound(NemaCore *core) { return live_page(core, "sound", _("Sound"), fill_sound); }

/* ------------------------------ Shortcuts ------------------------------ */
static GtkWidget *g_sc_combo, *g_sc_cmd;
static void on_sc_remove(GtkButton *b, gpointer data) { GError *e = NULL; Live *lv = g_object_get_data(G_OBJECT(b), "live");
    if (nema_shortcut_remove(data, &e)) refresh(lv); else report(&e); }
static void on_sc_add(GtkButton *b, gpointer data) {
    Live *lv = data; GError *e = NULL; const char *combo = gtk_entry_get_text(GTK_ENTRY(g_sc_combo)), *cmd = gtk_entry_get_text(GTK_ENTRY(g_sc_cmd));
    if (nema_shortcut_set(combo, cmd, FALSE, &e)) { nema_ui_toast(_("Shortcut saved. Press \"Apply\" to use it now"), FALSE); refresh(lv); } else report(&e);
}
static void on_sc_apply(GtkButton *b, gpointer data) { if (nema_shortcuts_apply()) nema_ui_toast(_("Window manager restarted"), FALSE); else nema_ui_toast(_("Could not restart the window manager. Log out and in instead"), TRUE); }
static void on_sc_reset(GtkButton *b, gpointer data) { GError *e = NULL; if (nema_shortcuts_reset(&e)) { nema_ui_toast(_("Default shortcuts restored (backup: keys.bak)"), FALSE); refresh(data); } else report(&e); }
static gboolean on_capture(GtkWidget *w, GdkEventKey *ev, gpointer data) {   /* press the keys instead of typing the name */
    guint k = gdk_keyval_to_lower(ev->keyval);
    if (k == GDK_KEY_Tab || k == GDK_KEY_ISO_Left_Tab) return FALSE;
    if (k == GDK_KEY_Control_L || k == GDK_KEY_Control_R || k == GDK_KEY_Shift_L || k == GDK_KEY_Shift_R || k == GDK_KEY_Alt_L || k == GDK_KEY_Alt_R || k == GDK_KEY_Super_L || k == GDK_KEY_Super_R || k == GDK_KEY_Meta_L || k == GDK_KEY_Meta_R) return TRUE;
    if (k == GDK_KEY_BackSpace && !(ev->state & GDK_MODIFIER_MASK & ~GDK_LOCK_MASK)) { gtk_entry_set_text(GTK_ENTRY(w), ""); return TRUE; }
    const char *n = gdk_keyval_name(k); if (!n) return TRUE;
    GString *s = g_string_new(NULL);
    if (ev->state & GDK_CONTROL_MASK) g_string_append(s, "Ctrl+");
    if (ev->state & GDK_MOD1_MASK) g_string_append(s, "Alt+");
    if (ev->state & GDK_SHIFT_MASK) g_string_append(s, "Shift+");
    if (ev->state & GDK_SUPER_MASK) g_string_append(s, "Super+");
    g_string_append(s, n); gtk_entry_set_text(GTK_ENTRY(w), s->str); g_string_free(s, TRUE); return TRUE;
}
static void fill_shortcuts(GtkWidget *box, NemaCore *core) {
    Live *lv = g_object_get_data(G_OBJECT(box), "live");
    GtkWidget *l, *g = nema_group_new(_("Add a shortcut"), &l); gtk_box_pack_start(GTK_BOX(box), g, FALSE, FALSE, 0);
    g_sc_combo = gtk_entry_new(); g_sc_cmd = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(g_sc_combo), _("Click here and press the keys")); gtk_entry_set_placeholder_text(GTK_ENTRY(g_sc_cmd), "nema-open terminal");
    g_signal_connect(g_sc_combo, "key-press-event", G_CALLBACK(on_capture), NULL);
    GtkWidget *add = gtk_button_new_with_label(_("Add"));
    g_signal_connect(add, "clicked", G_CALLBACK(on_sc_add), lv);
    nema_add(l, _("Keys"), _("Needs Ctrl, Alt or Super; a clash with an existing shortcut is refused"), g_sc_combo);
    nema_add(l, _("Command"), NULL, g_sc_cmd);
    nema_add(l, _("Save"), NULL, add);
    GtkWidget *l2, *g2 = nema_group_new(_("Your shortcuts"), &l2); gtk_box_pack_start(GTK_BOX(box), g2, FALSE, FALSE, 0);
    GPtrArray *sc = nema_shortcuts_list();
    if (!sc->len) nema_add(l2, _("No shortcuts file yet"), _("Log in to the Nema session once, or press \"Restore defaults\""), gtk_label_new(""));
    for (guint i = 0; i < sc->len; i++) {
        NemaShortcut *s = sc->pdata[i]; GtkWidget *rm = gtk_button_new_from_icon_name("edit-delete-symbolic", GTK_ICON_SIZE_BUTTON);
        gtk_widget_set_tooltip_text(rm, _("Remove")); g_object_set_data(G_OBJECT(rm), "live", lv);
        g_signal_connect_data(rm, "clicked", G_CALLBACK(on_sc_remove), g_strdup(s->combo), free_str, 0);
        nema_add(l2, s->combo, s->command, rm);
    }
    g_ptr_array_unref(sc);
    GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *ap = gtk_button_new_with_label(_("Apply now")), *rs = gtk_button_new_with_label(_("Restore defaults"));
    g_signal_connect(ap, "clicked", G_CALLBACK(on_sc_apply), NULL); g_signal_connect(rs, "clicked", G_CALLBACK(on_sc_reset), lv);
    gtk_box_pack_start(GTK_BOX(hb), ap, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), rs, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), hb, FALSE, FALSE, 0);
}
static void fill_shortcuts_w(GtkWidget *box, NemaCore *core) { fill_shortcuts(box, core); }
GtkWidget *nema_page_shortcuts(NemaCore *core) {
    GtkWidget *p = live_page(core, "shortcuts", _("Shortcuts"), fill_shortcuts_w); (void)p;
    return p;
}

/* ------------------------------ Backup and profiles ------------------------------ */
static void do_restore_done(guint a, guint b) { char *m = g_strdup_printf(_("Settings restored (%u applied, %u skipped). \"Undo\" returns to the previous state"), a, b); nema_ui_toast(m, FALSE); g_free(m); }
static void on_snap_restore(GtkButton *b, gpointer data) {
    Live *lv = g_object_get_data(G_OBJECT(b), "live"); GError *e = NULL; guint a = 0, k = 0;
    if (nema_snapshot_restore(lv->core, data, &a, &k, &e)) { do_restore_done(a, k); refresh(lv); } else report(&e);
}
static void on_snap_delete(GtkButton *b, gpointer data) { Live *lv = g_object_get_data(G_OBJECT(b), "live"); GError *e = NULL; if (nema_snapshot_delete(data, &e)) refresh(lv); else report(&e); }
static GtkWidget *g_snap_name;
static void on_snap_save(GtkButton *b, gpointer data) { Live *lv = data; GError *e = NULL;
    if (nema_snapshot_save(lv->core, gtk_entry_get_text(GTK_ENTRY(g_snap_name)), &e)) { nema_ui_toast(_("Profile saved"), FALSE); refresh(lv); } else report(&e); }
static void on_snap_undo(GtkButton *b, gpointer data) { Live *lv = data; GError *e = NULL; if (nema_snapshot_undo(lv->core, &e)) { nema_ui_toast(_("Undone"), FALSE); refresh(lv); } else report(&e); }
static void on_export(GtkButton *b, gpointer data) {
    Live *lv = data; GtkFileChooserNative *d = gtk_file_chooser_native_new(_("Export settings"), NULL, GTK_FILE_CHOOSER_ACTION_SAVE, _("Export"), _("Cancel"));
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), "nema-settings.ini");
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(d)) == GTK_RESPONSE_ACCEPT) { char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d)); GError *e = NULL;
        if (nema_snapshot_export(lv->core, f, &e)) nema_ui_toast(_("Settings exported"), FALSE); else report(&e); g_free(f); }
    g_object_unref(d);
}
static void on_import(GtkButton *b, gpointer data) {
    Live *lv = data; GtkFileChooserNative *d = gtk_file_chooser_native_new(_("Import settings"), NULL, GTK_FILE_CHOOSER_ACTION_OPEN, _("Import"), _("Cancel"));
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(d)) == GTK_RESPONSE_ACCEPT) { char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d)); GError *e = NULL; guint a = 0, k = 0;
        if (nema_snapshot_restore(lv->core, f, &a, &k, &e)) { do_restore_done(a, k); refresh(lv); } else report(&e); g_free(f); }
    g_object_unref(d);
}
static void fill_backup(GtkWidget *box, NemaCore *core) {
    Live *lv = g_object_get_data(G_OBJECT(box), "live");
    GtkWidget *l, *g = nema_group_new(_("Save the current settings"), &l); gtk_box_pack_start(GTK_BOX(box), g, FALSE, FALSE, 0);
    g_snap_name = gtk_entry_new(); gtk_entry_set_placeholder_text(GTK_ENTRY(g_snap_name), _("Name, e.g. work or gaming"));
    GtkWidget *sv = gtk_button_new_with_label(_("Save profile")); g_signal_connect(sv, "clicked", G_CALLBACK(on_snap_save), lv);
    nema_add(l, _("Profile name"), _("Letters, digits, . _ -"), g_snap_name); nema_add(l, _("Save"), _("Appearance, windows, panel, keyboard, mouse and system settings"), sv);
    GtkWidget *l2, *g2 = nema_group_new(_("Profiles and automatic snapshots"), &l2); gtk_box_pack_start(GTK_BOX(box), g2, FALSE, FALSE, 0);
    GPtrArray *s = nema_snapshot_list();
    if (!s->len) nema_add(l2, _("No profiles yet"), NULL, gtk_label_new(""));
    for (guint i = 0; i < s->len; i++) {
        const char *n = s->pdata[i]; gboolean au = g_str_has_prefix(n, "auto-");
        GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6), *rs = gtk_button_new_with_label(_("Restore")), *dl = gtk_button_new_from_icon_name("edit-delete-symbolic", GTK_ICON_SIZE_BUTTON);
        g_object_set_data(G_OBJECT(rs), "live", lv); g_object_set_data(G_OBJECT(dl), "live", lv);
        g_signal_connect_data(rs, "clicked", G_CALLBACK(on_snap_restore), g_strdup(n), free_str, 0);
        g_signal_connect_data(dl, "clicked", G_CALLBACK(on_snap_delete), g_strdup(n), free_str, 0);
        gtk_box_pack_start(GTK_BOX(hb), rs, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), dl, FALSE, FALSE, 0);
        nema_add(l2, n, au ? _("Automatic: saved before a restore or import") : NULL, hb);
    }
    g_ptr_array_unref(s);
    GtkWidget *hb = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *u = gtk_button_new_with_label(_("Undo last restore")), *ex = gtk_button_new_with_label(_("Export to a file…")), *im = gtk_button_new_with_label(_("Import from a file…"));
    g_signal_connect(u, "clicked", G_CALLBACK(on_snap_undo), lv); g_signal_connect(ex, "clicked", G_CALLBACK(on_export), lv); g_signal_connect(im, "clicked", G_CALLBACK(on_import), lv);
    gtk_box_pack_start(GTK_BOX(hb), u, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), ex, FALSE, FALSE, 0); gtk_box_pack_start(GTK_BOX(hb), im, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), hb, FALSE, FALSE, 0);
}
GtkWidget *nema_page_backup(NemaCore *core) { return live_page(core, "backup", _("Backup"), fill_backup); }

/* ------------------------------ About ------------------------------ */
static const char *about_label(const char *k) {
    if (!strcmp(k, "os")) return _("System");
    if (!strcmp(k, "host")) return _("Computer name");
    if (!strcmp(k, "kernel")) return _("Kernel");
    if (!strcmp(k, "cpu")) return _("Processor");
    if (!strcmp(k, "memory")) return _("Memory");
    if (!strcmp(k, "disk")) return _("Storage");
    if (!strcmp(k, "uptime")) return _("Running for");
    if (!strcmp(k, "screen")) return _("Screen");
    if (!strcmp(k, "nema")) return _("Nema packages");
    return k;
}
static void fill_about(GtkWidget *box, NemaCore *core) {
    GtkWidget *l, *g = nema_group_new(_("This computer"), &l); gtk_box_pack_start(GTK_BOX(box), g, FALSE, FALSE, 0);
    GPtrArray *a = nema_about();
    for (guint i = 0; i < a->len; i++) { NemaInfoRow *r = a->pdata[i]; GtkWidget *v = info_label(r->value); gtk_label_set_selectable(GTK_LABEL(v), TRUE); nema_add(l, about_label(r->label), NULL, v); }
    g_ptr_array_unref(a);
    char *p = g_strdup_printf(_("Settings file: %s"), nema_core_get_path(core)); gtk_box_pack_start(GTK_BOX(box), info_label(p), FALSE, FALSE, 0); g_free(p);
}
GtkWidget *nema_page_about(NemaCore *core) { return live_page(core, "about", _("About"), fill_about); }
