/* System: idle lock (idle.conf, read by the idle service) and default applications (mimeapps.list). */
#include "nema-core.h"
#define E {NULL, NULL, NULL}
static const NemaTarget T_LOCK[] = {{"idle", "lock_seconds", NULL}, E};
static const NemaTarget T_BLANK[] = {{"idle", "blank_seconds", NULL}, E};
#define M(n, mimes) static const NemaTarget T_##n[] = {{"mimeapps", mimes, NULL}, E}
M(web, "x-scheme-handler/http;x-scheme-handler/https;text/html"); M(mail, "x-scheme-handler/mailto"); M(files, "inode/directory");
M(text, "text/plain"); M(image, "image/png;image/jpeg;image/gif;image/webp"); M(video, "video/mp4;video/x-matroska;video/webm");
M(audio, "audio/mpeg;audio/flac;audio/ogg"); M(pdf, "application/pdf");
static const NemaTarget T_TERM[] = {{"nemaconf", "NEMA_TERMINAL", NULL}, E};
#define A(id, k, mimes) {id, NEMA_VALUE_STRING, NEMA_KIND_APP, "", 0, 0, mimes, T_##k}

const NemaKeyDef nema_keys_system[] = {
    {"system.idle.lock_seconds", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "600", 0, 7200, NULL, T_LOCK},
    {"system.idle.blank_seconds", NEMA_VALUE_INT, NEMA_KIND_PLAIN, "0", 0, 7200, NULL, T_BLANK},
    A("system.default.web", web, "x-scheme-handler/http;x-scheme-handler/https;text/html"),
    A("system.default.mail", mail, "x-scheme-handler/mailto"),
    A("system.default.files", files, "inode/directory"),
    A("system.default.text", text, "text/plain"),
    A("system.default.image", image, "image/png;image/jpeg;image/gif;image/webp"),
    A("system.default.video", video, "video/mp4;video/x-matroska;video/webm"),
    A("system.default.audio", audio, "audio/mpeg;audio/flac;audio/ogg"),
    A("system.default.pdf", pdf, "application/pdf"),
    {"system.default.terminal", NEMA_VALUE_STRING, NEMA_KIND_TERMINAL, "", 0, 0, NULL, T_TERM},
    {NULL, 0, 0, NULL, 0, 0, NULL, NULL}};
