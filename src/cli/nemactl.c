/* nemactl - command line front end of libnemacore (scripts, session start, Nema Core). */
#include "nema-core.h"
#include "nema-system.h"
#include "nema-extras.h"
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
         "  nemactl display list|set <out> [WxH[@rate]] [rotation]|off <out>|primary <out>|arrange <out> <rel> <other>|scale <out> <f>\n"
         "  nemactl audio list [sources]|default <dev> [source]|volume <dev> <pct>|mute <dev> on|off\n"
         "  nemactl shortcuts list|set <combo> <command> [--replace]|remove <combo>|reset|apply\n"
         "  nemactl snapshot save <name>|list|restore <name|file>|undo|export <file>|delete <name>\n"
         "  nemactl about\n"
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
    } else if (!strcmp(cmd, "display") && argc > 2) {
        if (!strcmp(argv[2], "list")) {
            GPtrArray *l = nema_display_list();
            for (guint i = 0; i < l->len; i++) { NemaOutput *o = l->pdata[i];
                printf("%s  %s%s  ", o->name, o->connected ? (o->active ? "on" : "off") : "disconnected", o->primary ? " primary" : "");
                if (o->active) printf("%dx%d+%d+%d @%.2f %s  ", o->w, o->h, o->x, o->y, o->rate, o->rotation);
                printf("modes:"); for (guint k = 0; k < o->modes->len && k < 6; k++) printf(" %s", (char *)o->modes->pdata[k]); puts(""); }
            g_ptr_array_unref(l);
        } else if (!strcmp(argv[2], "set") && argc > 3) {
            char mode[32] = ""; double rate = 0; const char *rot = NULL;
            for (int i = 4; i < argc; i++) { if (strchr(argv[i], 'x') && g_ascii_isdigit(argv[i][0])) { char *at = strchr(argv[i], '@'); g_strlcpy(mode, argv[i], sizeof mode); if (at) { rate = atof(at + 1); mode[at - argv[i]] = 0; } } else rot = argv[i]; }
            if (!nema_display_set(argv[3], *mode ? mode : NULL, rate, rot, &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; }
        } else if (!strcmp(argv[2], "off") && argc > 3) { if (!nema_display_off(argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "primary") && argc > 3) { if (!nema_display_primary(argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "arrange") && argc > 5) { if (!nema_display_arrange(argv[3], argv[4], argv[5], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "scale") && argc > 4) { if (!nema_display_scale(argv[3], atof(argv[4]), &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else { usage(); rc = 2; }
    } else if (!strcmp(cmd, "audio") && argc > 2) {
        gboolean src = argc > 3 && !strcmp(argv[argc - 1], "source");
        if (!strcmp(argv[2], "list")) {
            src = argc > 3 && !strcmp(argv[3], "sources"); GPtrArray *l = nema_audio_list(src);
            for (guint i = 0; i < l->len; i++) { NemaAudioDev *d = l->pdata[i]; printf("%s %s  %d%%%s  %s\n", d->is_default ? "*" : " ", d->name, d->volume, d->mute ? " muted" : "", d->desc); }
            g_ptr_array_unref(l);
        } else if (!strcmp(argv[2], "default") && argc > 3) { if (!nema_audio_set_default(argv[3], src, &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "volume") && argc > 4) { if (!nema_audio_set_volume(argv[3], atoi(argv[4]), argc > 5 && !strcmp(argv[5], "source"), &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "mute") && argc > 4) { if (!nema_audio_set_mute(argv[3], !strcmp(argv[4], "on"), argc > 5 && !strcmp(argv[5], "source"), &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else { usage(); rc = 2; }
    } else if (!strcmp(cmd, "shortcuts") && argc > 2) {
        if (!strcmp(argv[2], "list")) { GPtrArray *l = nema_shortcuts_list(); for (guint i = 0; i < l->len; i++) { NemaShortcut *s = l->pdata[i]; printf("%-24s %s\n", s->combo, s->command); } g_ptr_array_unref(l); }
        else if (!strcmp(argv[2], "set") && argc > 4) { if (!nema_shortcut_set(argv[3], argv[4], argc > 5 && !strcmp(argv[5], "--replace"), &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "remove") && argc > 3) { if (!nema_shortcut_remove(argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "reset")) { if (!nema_shortcuts_reset(&err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "apply")) { if (!nema_shortcuts_apply()) { fprintf(stderr, "nemactl: could not restart IceWM (no session?)\n"); rc = 1; } }
        else { usage(); rc = 2; }
    } else if (!strcmp(cmd, "snapshot") && argc > 2) {
        if (!strcmp(argv[2], "list")) { GPtrArray *l = nema_snapshot_list(); for (guint i = 0; i < l->len; i++) puts((char *)l->pdata[i]); g_ptr_array_unref(l); }
        else if (!strcmp(argv[2], "save") && argc > 3) { if (!nema_snapshot_save(core, argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "restore") && argc > 3) { guint a = 0, b = 0; if (!nema_snapshot_restore(core, argv[3], &a, &b, &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } else printf("restored: %u keys set, %u skipped\n", a, b); }
        else if (!strcmp(argv[2], "undo")) { if (!nema_snapshot_undo(core, &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "export") && argc > 3) { if (!nema_snapshot_export(core, argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else if (!strcmp(argv[2], "delete") && argc > 3) { if (!nema_snapshot_delete(argv[3], &err)) { fprintf(stderr, "nemactl: %s\n", err->message); rc = 1; } }
        else { usage(); rc = 2; }
    } else if (!strcmp(cmd, "about")) {
        GPtrArray *l = nema_about(); for (guint i = 0; i < l->len; i++) { NemaInfoRow *r = l->pdata[i]; printf("%-8s %s\n", r->label, r->value); } g_ptr_array_unref(l);
    } else if (!strcmp(cmd, "path")) {
        puts(nema_core_get_path(core));
    } else { usage(); rc = argc > 1 ? 2 : 0; }

    g_clear_error(&err);
    nema_core_free(core);
    return rc;
}
