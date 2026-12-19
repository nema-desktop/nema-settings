/* Workspaces: IceWM prefs for the count and edge switching, panel.conf for the taskbar behaviour. */
#include "nema-core.h"
#define E {NULL, NULL, NULL}
static const NemaTarget T_COUNT[] = {{"icewm", "@count:WorkspaceNames", NULL}, E};
static const NemaTarget T_EDGE[] = {{"icewm", "EdgeSwitch", NULL}, E};
static const NemaTarget T_EDGE_D[] = {{"icewm", "EdgeSwitchDelay", NULL}, E};
static const NemaTarget T_ALLWS[] = {{"panel", "all_workspaces", NULL}, E};
static const NemaTarget T_SHORT[] = {{"panel", "shortcuts", NULL}, E};

const NemaKeyDef nema_keys_workspaces[] = {
    {"workspaces.count", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "4", 1, 12, NULL, T_COUNT},
    {"workspaces.edge_switch", NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, "false", 0, 0, NULL, T_EDGE},
    {"workspaces.edge_switch_delay", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "600", 100, 2000, NULL, T_EDGE_D},
    {"workspaces.taskbar_all", NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, "false", 0, 0, NULL, T_ALLWS},
    {"workspaces.shortcuts", NEMA_VALUE_BOOL, NEMA_KIND_PLAIN, "true", 0, 0, NULL, T_SHORT},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
