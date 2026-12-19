/* Windows: focus, placement, snapping and dragging. All IceWM preferences. */
#include "nema-core.h"
#define I(k) static const NemaTarget T_##k[] = {{"icewm", #k, NULL}, {NULL, NULL, NULL}}
I(ClickToFocus); I(RaiseOnFocus); I(AutoRaise); I(FocusOnMap); I(SmartPlacement); I(ManualPlacement);
I(SnapMove); I(SnapDistance); I(OpaqueMove); I(OpaqueResize); I(ShowMoveSizeStatus);
I(HideTitleBarWhenMaximized); I(FullscreenUseAllMonitors); I(MouseWinMove); I(MinimizeToDesktop);
#define B(id, def, k) {id, NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, def, 0, 0, NULL, T_##k}

const NemaKeyDef nema_keys_windows[] = {
    B("windows.focus.click_to_focus", "true", ClickToFocus),
    B("windows.focus.raise_on_focus", "false", RaiseOnFocus),
    B("windows.focus.auto_raise", "false", AutoRaise),
    B("windows.focus.on_map", "true", FocusOnMap),
    B("windows.placement.smart", "true", SmartPlacement),
    B("windows.placement.manual", "false", ManualPlacement),
    B("windows.snap.enabled", "true", SnapMove),
    {"windows.snap.distance", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "8", 0, 64, NULL, T_SnapDistance},
    B("windows.drag.opaque_move", "true", OpaqueMove),
    B("windows.drag.opaque_resize", "true", OpaqueResize),
    B("windows.drag.show_size", "true", ShowMoveSizeStatus),
    {"windows.drag.modifier", NEMA_VALUE_STRING, NEMA_KIND_CHOICE, "Alt+Pointer_Button1", 0, 0,
     "Alt+Pointer_Button1|Super+Pointer_Button1|Ctrl+Alt+Pointer_Button1", T_MouseWinMove},
    B("windows.maximize.hide_titlebar", "false", HideTitleBarWhenMaximized),
    B("windows.minimize.to_desktop", "false", MinimizeToDesktop),
    B("windows.fullscreen.all_monitors", "false", FullscreenUseAllMonitors),
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
