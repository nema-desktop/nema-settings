/* Windows, Panel, Workspaces and Mouse: plain bound controls over data keys. */
#include "page-common.h"

GtkWidget *nema_page_windows(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l;
    nema_search_begin_page("windows");
    nema_page_header(c, _("Windows"), "windows", core);
    nema_section(c, _("Focus"), &l);
    nema_add(l, _("Click to focus"), _("Off: the window under the pointer gets the keyboard"), SW("windows.focus.click_to_focus"));
    nema_add(l, _("Raise window when focused"), NULL, SW("windows.focus.raise_on_focus"));
    nema_add(l, _("Raise window automatically under the pointer"), NULL, SW("windows.focus.auto_raise"));
    nema_add(l, _("Focus new windows"), NULL, SW("windows.focus.on_map"));
    nema_section(c, _("Placement"), &l);
    nema_add(l, _("Smart placement"), _("Open new windows where they overlap the least"), SW("windows.placement.smart"));
    nema_add(l, _("Place windows manually"), _("Click to position every new window"), SW("windows.placement.manual"));
    nema_section(c, _("Moving and resizing"), &l);
    nema_add(l, _("Snap to edges"), NULL, SW("windows.snap.enabled"));
    nema_add(l, _("Snap distance"), _("Pixels"), SP("windows.snap.distance", 1, 0));
    nema_add(l, _("Show contents while moving"), NULL, SW("windows.drag.opaque_move"));
    nema_add(l, _("Show contents while resizing"), NULL, SW("windows.drag.opaque_resize"));
    nema_add(l, _("Show size while resizing"), NULL, SW("windows.drag.show_size"));
    nema_add(l, _("Move a window by dragging with"), NULL, CB("windows.drag.modifier"));
    nema_section(c, _("Other"), &l);
    nema_add(l, _("Hide the title bar when maximized"), NULL, SW("windows.maximize.hide_titlebar"));
    nema_add(l, _("Minimize to the desktop"), NULL, SW("windows.minimize.to_desktop"));
    nema_add(l, _("Full screen spans all monitors"), NULL, SW("windows.fullscreen.all_monitors"));
    nema_section(c, _("Title bar"), &l);
    nema_add(l, _("Window title font"), NULL, nema_bind_font(core, "appearance.font.titlebar"));
    return page;
}

GtkWidget *nema_page_panel(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l;
    nema_search_begin_page("panel");
    nema_page_header(c, _("Panel"), "panel", core);
    nema_section(c, _("Position and size"), &l);
    nema_add(l, _("Position"), NULL, CB("panel.position"));
    nema_add(l, _("Height"), _("Pixels (scaled by the display DPI)"), SP("panel.height", 2, 0));
    nema_add(l, _("Hide automatically"), NULL, SW("panel.autohide"));
    nema_add(l, _("Opacity"), _("Needs a compositor"), SP("panel.opacity", 0.05, 2));
    nema_add(l, _("Scale"), _("0 follows the display DPI"), SP("panel.scale", 0.25, 2));
    nema_add(l, _("Style"), NULL, CB("panel.theme"));
    nema_section(c, _("Taskbar"), &l);
    nema_add(l, _("Task button width"), NULL, SP("panel.task_width", 10, 0));
    nema_add(l, _("Show windows of all workspaces"), NULL, SW("workspaces.taskbar_all"));
    nema_section(c, _("Clock"), &l);
    nema_add(l, _("Time format"), NULL, CB("panel.clock_format"));
    nema_add(l, _("Date format"), NULL, CB("panel.date_format"));
    nema_add(l, _("First day of the week"), NULL, CB("panel.week_start"));
    nema_section(c, _("Notifications and tray"), &l);
    nema_add(l, _("Show notifications"), _("The panel acts as the notification server"), SW("panel.notifications"));
    nema_add(l, _("Notification duration (ms)"), NULL, SP("panel.toast_ms", 500, 0));
    nema_add(l, _("Application indicators"), _("Modern tray icons (StatusNotifier)"), SW("panel.tray_sni"));
    nema_add(l, _("Classic tray icons"), _("XEmbed"), SW("panel.tray_xembed"));
    nema_add(l, _("Hidden tray items"), _("Names separated by commas"), nema_bind_text(core, "panel.tray_hide"));
    nema_section(c, _("Sound and power"), &l);
    nema_add(l, _("Volume step"), _("Percent per key press or scroll"), SP("panel.volume_step", 1, 0));
    nema_add(l, _("Power button"), NULL, SW("panel.power_button"));
    nema_add(l, _("Ask before logout, restart or shutdown"), NULL, SW("panel.confirm_power"));
    nema_add(l, _("Lock the screen before suspend"), NULL, SW("panel.lock_on_suspend"));
    return page;
}

GtkWidget *nema_page_workspaces(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l;
    nema_search_begin_page("workspaces");
    nema_page_header(c, _("Workspaces"), "workspaces", core);
    nema_section(c, _("Workspaces"), &l);
    nema_add(l, _("Number of workspaces"), _("Applied by restarting the window manager; open windows stay"), SP("workspaces.count", 1, 0));
    nema_add(l, _("Super + 1…9 switches workspace"), _("Super + Shift + 1…9 moves the window"), SW("workspaces.shortcuts"));
    nema_section(c, _("Screen edges"), &l);
    nema_add(l, _("Switch workspace at the screen edge"), NULL, SW("workspaces.edge_switch"));
    nema_add(l, _("Edge delay (ms)"), NULL, SP("workspaces.edge_switch_delay", 50, 0));
    return page;
}

GtkWidget *nema_page_mouse(NemaCore *core) {
    GtkWidget *c, *page = nema_page_new(&c), *l;
    nema_search_begin_page("mouse");
    nema_page_header(c, _("Mouse"), "mouse", core);
    nema_section(c, _("Pointer"), &l);
    nema_add(l, _("Pointer speed"), _("-1 slowest, 1 fastest"), SP("mouse.pointer.speed", 0.1, 1));
    nema_add(l, _("Left-handed buttons"), NULL, SW("mouse.left_handed"));
    nema_add(l, _("Middle click by pressing both buttons"), NULL, SW("mouse.middle_emulation"));
    nema_add(l, _("Pointer theme"), NULL, CB("appearance.theme.cursor"));
    nema_add(l, _("Pointer size"), NULL, SP("appearance.cursor.size", 8, 0));
    nema_section(c, _("Touchpad"), &l);
    nema_add(l, _("Tap to click"), NULL, SW("mouse.tap_to_click"));
    nema_add(l, _("Natural scrolling"), _("Content follows your fingers"), SW("mouse.natural_scroll"));
    nema_add(l, _("Disable while typing"), NULL, SW("mouse.disable_while_typing"));
    nema_section(c, _("Clicks"), &l);
    nema_add(l, _("Double-click speed (ms)"), NULL, SP("mouse.double_click_ms", 50, 0));
    nema_add(l, _("Drag threshold (pixels)"), NULL, SP("mouse.drag_threshold", 1, 0));
    return page;
}
