/* nemactl - command line front end of libnemacore (scripts, session start, Nema Core). */
#include "nema-core.h"
#include "nema-system.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static void usage(void) {
    puts("nemactl - Nema settings from the command line\n\n"
         "  nemactl list [group]        all keys with current values\n"
         "  nemactl get <key>           print the value\n"
         "  nemactl set <key> <value>   validate, store and apply\n"
         "  nemactl reset <key>         back to the default\n"
         "  nemactl choices <key>       allowed values\n"
         "  nemactl apply [--all]       push stored values into the session\n"
         "  nemactl path                config file location\n"
         "  nemactl sys <volume|mute|brightness|wifi|bluetooth> [value]   live system state\n"
         "  nemactl startup list|add <name> <cmd>|on <id>|off <id>|remove <id>");
}

int main(int argc, char **argv) {
    NemaCore *core = nema_core_new(NULL);
    GError *err = NULL; int rc = 0;
    const char *cmd = argc > 1 ? argv[1] : "";

    if (!strcmp(cmd, "list")) {
        guint n; const NemaKeyDef *const *k = nema_core_list_keys(core, &n);
        for (guint i = 0; i < n; i++) {
            char *g = nema_key_group(k[i]);
            if (argc > 2 && strcmp(argv[2], g)) { g_free(g); continue; }
            char *t = nema_core_get_text(core, k[i]->id);
            printf("%s = %s%s\n", k[i]->id, t, nema_core_is_default(core, k[i]->id) ? "  (default)" : "");
            g_free(t); g_free(g);
        }
    } else if (!strcmp(cmd, "get") && argc > 2) {
        char *t = nema_core_get_text(core, argv[2]);
        if (!t) { fprintf(stderr, "nemactl: unknown setting '%s'\n", argv[2]); rc = 2; } else { puts(t); g_free(t); }
    } else if (!strcmp(cmd, "set") && argc > 3) {
        if (!nema_core_set_text(core, argv[2], argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; }
        else { char *t = nema_core_get_text(core, argv[2]); printf("%s = %s  (applied to %u session target%s)\n", argv[2], t, nema_core_last_applied(core), nema_core_last_applied(core) == 1 ? "" : "s"); g_free(t); }
    } else if (!strcmp(cmd, "reset") && argc > 2) {
        if (!nema_core_reset(core, argv[2], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; }
    } else if (!strcmp(cmd, "choices") && argc > 2) {
        char **c = nema_core_list_choices(core, argv[2]);
        for (int i = 0; c[i]; i++) puts(c[i]);
        g_strfreev(c);
    } else if (!strcmp(cmd, "apply")) {
        printf("applied %u target(s)\n", nema_core_apply_all(core, argc > 2 && !strcmp(argv[2], "--all")));
    } else if (!strcmp(cmd, "sys") && argc > 2) {
        static const struct { const char *n; int (*g)(void); gboolean (*s)(int); } S[] = {
            {"volume", nema_sys_volume_get, nema_sys_volume_set}, {"mute", nema_sys_mute_get, (gboolean (*)(int))nema_sys_mute_set},
            {"brightness", nema_sys_brightness_get, nema_sys_brightness_set}, {"wifi", nema_sys_wifi_get, (gboolean (*)(int))nema_sys_wifi_set},
            {"bluetooth", nema_sys_bluetooth_get, (gboolean (*)(int))nema_sys_bluetooth_set}};
        rc = 2;
        for (guint i = 0; i < G_N_ELEMENTS(S); i++) {
            if (strcmp(S[i].n, argv[2])) continue;
            if (argc > 3) { int v = !strcmp(argv[3], "on") ? 1 : !strcmp(argv[3], "off") ? 0 : atoi(argv[3]); rc = S[i].s(v) ? 0 : 1; if (rc) fprintf(stderr, "nemactl: %s is not available here\n", S[i].n); }
            else { int v = S[i].g(); if (v < 0) { fprintf(stderr, "nemactl: %s is not available here\n", S[i].n); rc = 1; } else { printf("%d\n", v); rc = 0; } }
        }
    } else if (!strcmp(cmd, "startup") && argc > 2) {
        if (!strcmp(argv[2], "list")) {
            GPtrArray *l = nema_autostart_list();
            for (guint i = 0; i < l->len; i++) { NemaStartup *s = l->pdata[i]; printf("%s  %s  %s  (%s)\n", s->enabled ? "on " : "off", s->id, s->name, s->exec ? s->exec : ""); }
            g_ptr_array_unref(l);
        } else if (!strcmp(argv[2], "add") && argc > 4) { if (!nema_autostart_add(argv[3], argv[4], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "on") && argc > 3) { if (!nema_autostart_set_enabled(argv[3], TRUE, &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "off") && argc > 3) { if (!nema_autostart_set_enabled(argv[3], FALSE, &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "remove") && argc > 3) { if (!nema_autostart_remove(argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else { usage(); rc = 2; }
    } else if (!strcmp(cmd, "path")) {
        puts(nema_core_get_path(core));
    } else { usage(); rc = argc > 1 ? 2 : 0; }

    g_clear_error(&err);
    nema_core_free(core);
    return rc;
}
