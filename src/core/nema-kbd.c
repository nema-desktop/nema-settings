/* XKB layout catalogue from evdev.lst ("! layout" and "! variant" sections). */
#include "nema-system.h"
#include "nema-core.h"
#include <string.h>

static GPtrArray *g_all;

static void kl_free(gpointer p) { NemaKbdLayout *k = p; g_free(k->token); g_free(k->desc); g_free(k); }

GPtrArray *nema_kbd_all(void) {
    const char *env = g_getenv("NEMA_XKB_LST");
    char *data = NULL, **lines; int sect = 0;
    if (g_all) return g_all;
    g_all = g_ptr_array_new_with_free_func(kl_free);
    if (!g_file_get_contents(env && *env ? env : "/usr/share/X11/xkb/rules/evdev.lst", &data, NULL, NULL)) return g_all;
    lines = g_strsplit(data, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char *l = g_strstrip(lines[i]);
        if (!*l) continue;
        if (l[0] == '!') { sect = strstr(l, "layout") ? 1 : strstr(l, "variant") ? 2 : 0; continue; }
        if (!sect) continue;
        char *sp = l + strcspn(l, " \t");
        if (!*sp) continue;
        *sp++ = 0;
        while (*sp == ' ' || *sp == '\t') sp++;
        NemaKbdLayout *k = g_new0(NemaKbdLayout, 1);
        if (sect == 1) { k->token = g_strdup(l); k->desc = g_strdup(sp); }
        else {                                    /* "variant layout: description" */
            char *colon = strchr(sp, ':');
            if (!colon) { g_free(k); continue; }
            *colon = 0;
            k->token = g_strdup_printf("%s(%s)", g_strstrip(sp), l);
            k->desc = g_strdup(g_strstrip(colon + 1));
        }
        g_ptr_array_add(g_all, k);
    }
    g_strfreev(lines); g_free(data);
    return g_all;
}

static gboolean token_syntax(const char *t) {
    const char *p = t; size_t n = 0;
    while (g_ascii_isalnum(*p) || *p == '_') { p++; n++; }
    if (!n) return FALSE;
    if (*p == '(') { p++; size_t m = 0; while (g_ascii_isalnum(*p) || *p == '_') { p++; m++; } if (!m || *p != ')') return FALSE; p++; }
    return *p == 0;
}

gboolean nema_kbd_valid_layouts(const char *list, gboolean check, GError **err) {
    char **t = g_strsplit(list, ",", -1); guint n = g_strv_length(t); gboolean ok = TRUE;
    if (!*list) { g_strfreev(t); return TRUE; }
    if (n > 4) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_RANGE, "at most 4 keyboard layouts are supported (got %u)", n); ok = FALSE; }
    for (guint i = 0; ok && i < n; i++) {
        g_strstrip(t[i]);
        if (!token_syntax(t[i])) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_INVALID, "'%s' is not a layout (expected e.g. us or ara(azerty))", t[i]); ok = FALSE; break; }
        if (check) {
            GPtrArray *all = nema_kbd_all(); gboolean f = all->len == 0;      /* no catalogue installed: trust the syntax */
            for (guint j = 0; j < all->len && !f; j++) if (!strcmp(((NemaKbdLayout *)all->pdata[j])->token, t[i])) f = TRUE;
            if (!f) { g_set_error(err, NEMA_CORE_ERROR, NEMA_CORE_ERROR_CHOICE, "unknown keyboard layout '%s'", t[i]); ok = FALSE; }
        }
    }
    g_strfreev(t);
    return ok;
}
