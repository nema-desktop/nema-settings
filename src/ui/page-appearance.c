/* Appearance: background, theme, colors, fonts, desktop icons, cursor. */
#include "nema-ui.h"

static void add(GtkWidget *list, const char *title, const char *sub, GtkWidget *ctl) {
    gtk_list_box_insert(GTK_LIST_BOX(list), nema_row_new(title, sub, ctl), -1);
}

GtkWidget *nema_page_appearance(NemaCore *core) {
    GtkWidget *content, *page = nema_page_new(&content), *g, *list;
    nema_search_begin_page("appearance");
    nema_page_header(content, _("Appearance"), "appearance", core);

    g = nema_group_new(_("Background"), &list);
    add(list, _("Wallpaper"), _("Image shown on the desktop"), nema_bind_image(core, "appearance.background.image"));
    add(list, _("Picture mode"), NULL, nema_bind_combo(core, "appearance.background.mode"));
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);

    g = nema_group_new(_("Themes"), &list);
    add(list, _("Style"), _("Light, dark, or follow the time of day"), nema_bind_combo(core, "appearance.theme.mode"));
    add(list, _("Window theme"), _("Controls, windows and borders"), nema_bind_combo(core, "appearance.theme.gtk"));
    add(list, _("Icon theme"), NULL, nema_bind_combo(core, "appearance.theme.icons"));
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);

    g = nema_group_new(_("Colors"), &list);
    add(list, _("Accent color"), _("Highlights and selections"), nema_bind_accent(core, "appearance.color.accent"));
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);

    g = nema_group_new(_("Fonts"), &list);
    add(list, _("Interface font"), NULL, nema_bind_font(core, "appearance.font.interface"));
    add(list, _("Document font"), NULL, nema_bind_font(core, "appearance.font.document"));
    add(list, _("Monospace font"), NULL, nema_bind_font(core, "appearance.font.monospace"));
    add(list, _("Window title font"), NULL, nema_bind_font(core, "appearance.font.titlebar"));
    add(list, _("Text scaling"), _("Makes all text larger or smaller"), nema_bind_spin(core, "appearance.font.scale", 0.05, 2));
    add(list, _("Antialiasing"), NULL, nema_bind_combo(core, "appearance.font.antialiasing"));
    add(list, _("Hinting"), NULL, nema_bind_combo(core, "appearance.font.hinting"));
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);

    g = nema_group_new(_("Desktop icons"), &list);
    add(list, _("Icon size"), NULL, nema_bind_combo(core, "appearance.desktop-icons.size"));
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);

    g = nema_group_new(_("Mouse pointer"), &list);
    add(list, _("Pointer theme"), NULL, nema_bind_combo(core, "appearance.theme.cursor"));
    add(list, _("Pointer size"), NULL, nema_bind_spin(core, "appearance.cursor.size", 8, 0));
    gtk_box_pack_start(GTK_BOX(content), g, FALSE, FALSE, 0);

    return page;
}
