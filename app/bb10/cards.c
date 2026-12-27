/*
 * Megler on BlackBerry 10: what a Java app asks of other apps (megler_system_host), done by BB10's cards, as the W10M
 * shell does it with Windows' pickers:
 *
 *   pick           The phone's file picker card (sys.filepicker.target: Pictures, Documents, Music, Videos, the SD card,
 *                  Box and the rest), its camera card (sys.camera.card: a photo or a video, taken in the camera app's
 *                  own card), or for Android's ACTION_OPEN_DOCUMENT_TREE a list of the phone's folders the app's /sdcard
 *                  has (folders.c). Each file the user picked or took is copied into the request's folder, on a thread of
 *                  its own, and megler_pick_done names them: the app reads them later, from any thread, and a file the
 *                  user picked on the SD card or in Box is not one the player may read the day after.
 *   share_text     The phone's Share: the targets that take text (navigator_invoke_query of bb.action.SHARE,
 *                  text/plain -- BBM, Email, Text Messages, Remember, Twitter...), a list to choose from when there are
 *                  several, and the text handed to the one chosen.
 *   uninstall_app  Megler's library asks the user and takes the app away (its invoke target megler.library.uninstall):
 *                  the player is not the library's user and cannot take a BAR away itself.
 *   background_app Another app of Megler's started out of sight for a request of this one's (the Play Store, for a licence
 *                  check or feature modules): its card target megler.<package>.background, invoked as this app's child card
 *                  with the request as data -- its own BAR in its own sandbox, which shows no window (player.c,
 *                  background_invoked) -- and closed (navigator_card_close_child) when the request is let go of. The
 *                  request itself is served through the shared folder (megler.PlayLicensing, megler.PlaySplits); the state
 *                  asked is whether the card is up: FAILED once the navigator refused it or it closed by itself.
 *
 * The card's request: the file picker takes its settings as a PPS object (bb::PpsObject::encode of the Cascades
 * FilePicker's map: Type, Mode, Filter, Title, ImageCrop...), and answers, as the card closes, with what was picked
 * ("uri":"file://..." per file); the camera card takes "photo" or "video" and answers with the file's path. The answers
 * are read loosely (every uri, else every filepath, else the data as a path) and logged, for a picker that says it
 * otherwise.
 *
 * The app asks on its own threads and every call returns at once; BPS's calls are the main loop's (player_cards_apply,
 * player_cards_event).
 */
#include "player.h"

#include <bps/dialog.h>
#include <bps/navigator.h>
#include <bps/navigator_invoke.h>
#include <ctype.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SHARED_DIR "/accounts/1000/shared/misc/megler"
#define MAX_PICKED 64
#define MAX_TARGETS 24

enum { CARD_NONE, CARD_PICK, CARD_SHARE, CARD_BACKGROUND };
enum { LIST_NONE, LIST_SHARE, LIST_FOLDER };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_package[256];

/* A pick: asked (g_pick_wanted) on the app's thread, opened and answered on the main loop. */
static bool g_pick_busy, g_pick_wanted;
static unsigned g_pick_id;
static int g_pick_kind, g_pick_max, g_pick_start, g_pick_duration;
static bool g_pick_multiple;
static char g_pick_types[1024], g_pick_folder[1024];

static bool g_bg_open, g_bg_close;
static int g_bg_state = MEGLER_BACKGROUND_NONE;
static char g_bg_package[256], g_bg_request[300];
/* The requests that hold the card (a licence check and feature modules may at once): it closes when the last is let go. */
static char g_bg_held[8][300];
static int g_bg_holds;
static bool g_bg_again;      /* the last invocation was to a card already up (a second request) */

static bool g_share_wanted;
static char *g_share_text;
static char g_uninstall[256];

/* The main loop's own. */
static int g_card;                                /* the card up: CARD_* */
static long long g_card_closed_ms;                /* when the last card closed (CLOCK_MONOTONIC) */
static dialog_instance_t g_list;                  /* the list up: g_list_kind */
static int g_list_kind;
static char g_target_key[MAX_TARGETS][128];
static int g_targets;
static char *g_sharing;                           /* the text the list of targets is for */
static const char *g_folder_name[16];
static int g_folders;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ------------------------------------------------------------------------------------------------- the answer */

typedef struct pick_job {
    unsigned id;
    int count;
    char folder[1024];
    char *from[MAX_PICKED];
} pick_job;

static void pick_answer(unsigned id, int status, int count, const char *const *names)
{
    player_log("pick %u: %s, %d file%s", id, status == MEGLER_PICK_OK ? "picked" : status == MEGLER_PICK_CANCELED ? "the user backed out" : "failed",
               count, count == 1 ? "" : "s");
    megler_pick_done(id, status, count, names);
    pthread_mutex_lock(&g_lock);
    if (g_pick_id == id) g_pick_busy = false;
    pthread_mutex_unlock(&g_lock);
}

static bool copy_into(const char *from, const char *to)
{
    char buf[65536];
    ssize_t n;
    bool ok = true;
    int in = open(from, O_RDONLY), out;
    if (in < 0) return false;
    out = open(to, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (out < 0) {
        close(in);
        return false;
    }
    while ((n = read(in, buf, sizeof(buf))) > 0)
        if (write(out, buf, (size_t)n) != n) {
            ok = false;
            break;
        }
    if (n < 0) ok = false;
    close(in);
    if (close(out) != 0) ok = false;
    if (!ok) unlink(to);
    return ok;
}

/* The files copied into the request's folder, each under its own name made unique there ("a (2).jpg"), then the answer. */
static void *pick_copy_main(void *arg)
{
    pick_job *j = (pick_job *)arg;
    char *names[MAX_PICKED];
    int i, done = 0;
    bool failed = false;
    player_thread_works();
    mkdir(j->folder, 0775);
    for (i = 0; i < j->count; i++) {
        const char *base = strrchr(j->from[i], '/'), *ext;
        char name[512], to[1600], stem[512];
        int k;
        base = base ? base + 1 : j->from[i];
        if (!base[0]) base = "file";
        ext = strrchr(base, '.');
        if (ext == base) ext = NULL;
        snprintf(stem, sizeof(stem), "%.*s", ext ? (int)(ext - base) : (int)strlen(base), base);
        snprintf(name, sizeof(name), "%s", base);
        for (k = 1; k < 1000; k++) {
            struct stat st;
            if (k > 1) snprintf(name, sizeof(name), "%s (%d)%s", stem, k, ext ? ext : "");
            snprintf(to, sizeof(to), "%s/%s", j->folder, name);
            if (stat(to, &st) != 0) break;
        }
        if (!copy_into(j->from[i], to)) {
            player_log("pick %u: %s could not be copied into %s", j->id, j->from[i], j->folder);
            failed = true;
            continue;
        }
        names[done++] = strdup(name);
    }
    pick_answer(j->id, done ? MEGLER_PICK_OK : failed ? MEGLER_PICK_FAILED : MEGLER_PICK_CANCELED, done, (const char *const *)names);
    for (i = 0; i < done; i++) free(names[i]);
    for (i = 0; i < j->count; i++) free(j->from[i]);
    free(j);
    return NULL;
}

/* "file:///accounts/1000/shared/photos/a%20b.jpg" as a path: the scheme off, %XX undone. */
static char *path_of_uri(const char *s, size_t n)
{
    char *out = (char *)malloc(n + 1), *o = out;
    size_t i = 0;
    if (!out) return NULL;
    if (n >= 7 && !strncmp(s, "file://", 7)) i = 7;
    for (; i < n; i++) {
        if (s[i] == '%' && i + 2 < n && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            char hex[3] = { s[i + 1], s[i + 2], 0 };
            *o++ = (char)strtol(hex, NULL, 16);
            i += 2;
        } else if (s[i] == '\\' && i + 1 < n) {
            *o++ = s[++i];                          /* (JSON's \/ and \") */
        } else {
            *o++ = s[i];
        }
    }
    *o = 0;
    return out;
}

/* Every "<key>":"<value>" of the card's answer, as paths. */
static int values_of(const char *data, const char *key, char **out, int max)
{
    char pat[64];
    const char *p = data;
    int n = 0;
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    while (n < max && (p = strstr(p, pat)) != NULL) {
        const char *v = p + strlen(pat), *e;
        while (*v == ' ' || *v == ':') v++;
        if (*v != '"') {
            p = v;
            continue;
        }
        v++;
        for (e = v; *e && *e != '"'; e++)
            if (*e == '\\' && e[1]) e++;
        if (e > v) out[n++] = path_of_uri(v, (size_t)(e - v));
        p = e;
    }
    return n;
}

static int paths_in(const char *data, char **out, int max)
{
    int n;
    if (!data || !data[0]) return 0;
    n = values_of(data, "uri", out, max);
    if (!n) n = values_of(data, "filepath", out, max);
    if (!n) n = values_of(data, "path", out, max);
    if (!n) {
        /* A path, or a path a line: the camera card's answer. */
        const char *p = data;
        while (n < max && *p) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            while (len && (p[len - 1] == '\r' || p[len - 1] == ' ')) len--;
            if (len && (p[0] == '/' || !strncmp(p, "file://", 7))) out[n++] = path_of_uri(p, len);
            if (!e) break;
            p = e + 1;
        }
    }
    return n;
}

/* ---------------------------------------------------------------------------------------------- the pickers */

static void add_type(char *types, size_t cap, const char *t)
{
    char q[32];
    snprintf(q, sizeof(q), "\"%s\"", t);
    if (strstr(types, q)) return;
    if (strlen(types) > 1) strncat(types, ",", cap - strlen(types) - 1);
    strncat(types, q, cap - strlen(types) - 1);
}

/* Android's MIME types as the picker's kinds of file, and the endings of the files the app takes where it named them all. */
static void picker_kinds(const char *mimes, char *types, size_t tcap, char *filter, size_t fcap)
{
    static const char *const ext[][2] = {
        { "application/pdf", "*.pdf" }, { "text/plain", "*.txt" }, { "application/zip", "*.zip" },
        { "application/vnd.android.package-archive", "*.apk" }, { "image/jpeg", "*.jpg;*.jpeg" }, { "image/png", "*.png" },
        { "image/gif", "*.gif" }, { "image/webp", "*.webp" }, { "image/bmp", "*.bmp" }, { "video/mp4", "*.mp4" },
        { "video/3gpp", "*.3gp" }, { "audio/mpeg", "*.mp3" }, { "audio/mp4", "*.m4a" }, { "audio/ogg", "*.ogg" },
        { "application/json", "*.json" }, { "text/csv", "*.csv" }, { "text/html", "*.htm;*.html" }, { "text/xml", "*.xml" },
        { "application/msword", "*.doc" }, { "application/vnd.openxmlformats-officedocument.wordprocessingml.document", "*.docx" },
        { "application/vnd.ms-excel", "*.xls" }, { "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "*.xlsx" },
        { "application/vnd.ms-powerpoint", "*.ppt" },
        { "application/vnd.openxmlformats-officedocument.presentationml.presentation", "*.pptx" }, { "application/epub+zip", "*.epub" },
        { "text/x-vcard", "*.vcf" }, { "text/vcard", "*.vcf" }, { "application/x-x509-ca-cert", "*.crt;*.cer;*.der;*.pem" },
    };
    const char *p = mimes;
    bool any = false, all_named = true;
    snprintf(types, tcap, "[");
    filter[0] = 0;
    while (p && *p) {
        const char *e = strchr(p, '\n');
        char m[160];
        size_t len = e ? (size_t)(e - p) : strlen(p);
        size_t i;
        snprintf(m, sizeof(m), "%.*s", (int)(len < sizeof(m) ? len : sizeof(m) - 1), p);
        p = e ? e + 1 : NULL;
        if (!m[0]) continue;
        any = true;
        if (!strncmp(m, "image/", 6)) add_type(types, tcap, "Picture");
        else if (!strncmp(m, "video/", 6)) add_type(types, tcap, "Video");
        else if (!strncmp(m, "audio/", 6)) add_type(types, tcap, "Music");
        else if (!strcmp(m, "*/*") || !strcmp(m, "*")) {
            add_type(types, tcap, "Picture"), add_type(types, tcap, "Document"), add_type(types, tcap, "Music");
            add_type(types, tcap, "Video"), add_type(types, tcap, "Other");
        } else {
            add_type(types, tcap, "Document"), add_type(types, tcap, "Other");
        }
        if (strchr(m, '*')) {
            all_named = false;
            continue;
        }
        for (i = 0; i < sizeof(ext) / sizeof(ext[0]); i++)
            if (!strcasecmp(m, ext[i][0])) break;
        if (i == sizeof(ext) / sizeof(ext[0])) {
            all_named = false;
            continue;
        }
        if (!strstr(filter, ext[i][1])) {
            if (filter[0]) strncat(filter, ";", fcap - strlen(filter) - 1);
            strncat(filter, ext[i][1], fcap - strlen(filter) - 1);
        }
    }
    if (!any) {
        add_type(types, tcap, "Picture"), add_type(types, tcap, "Document"), add_type(types, tcap, "Music");
        add_type(types, tcap, "Video"), add_type(types, tcap, "Other");
    }
    strncat(types, "]", tcap - strlen(types) - 1);
    if (!all_named) filter[0] = 0;
}

static bool invoke_card(const char *id, const char *target, const char *action, const char *type, const char *data)
{
    navigator_invoke_invocation_t *inv = NULL;
    int r;
    if (navigator_invoke_invocation_create(&inv) != BPS_SUCCESS) return false;
    navigator_invoke_invocation_set_id(inv, id);
    navigator_invoke_invocation_set_target(inv, target);
    navigator_invoke_invocation_set_action(inv, action);
    if (type) navigator_invoke_invocation_set_type(inv, type);
    if (data) navigator_invoke_invocation_set_data(inv, data, (int)strlen(data));
    r = navigator_invoke_invocation_send(inv);
    navigator_invoke_invocation_destroy(inv);
    return r == BPS_SUCCESS;
}

static void open_file_picker(void)
{
    char types[200], filter[400], data[1200];
    picker_kinds(g_pick_types, types, sizeof(types), filter, sizeof(filter));
    /* (Where the app asked for pictures, videos or music, the picker opens on those: its first kind.) */
    if (g_pick_start == MEGLER_PICK_START_PICTURES && !strstr(types, "Picture")) snprintf(types, sizeof(types), "[\"Picture\"]");
    snprintf(data, sizeof(data), "Mode::%s\nType:json:%s\n%s%s%sImageCrop:b:false\n", g_pick_multiple ? "PickerMultiple" : "Picker", types,
             filter[0] ? "Filter::" : "", filter, filter[0] ? "\n" : "");
    player_log("pick %u: the file picker, %s", g_pick_id, data);
    if (invoke_card("megler.card", "sys.filepicker.target", "bb.action.OPEN", "application/vnd.blackberry.file_picker", data)) {
        g_card = CARD_PICK;
        return;
    }
    pick_answer(g_pick_id, MEGLER_PICK_FAILED, 0, NULL);
}

static void open_camera(void)
{
    const char *what = g_pick_kind == MEGLER_PICK_VIDEO ? "video" : "photo";
    player_log("pick %u: the camera card, a %s%s", g_pick_id, what, g_pick_duration > 0 ? " (the app wants it short)" : "");
    if (invoke_card("megler.card", "sys.camera.card", "bb.action.CAPTURE", NULL, what)) {
        g_card = CARD_PICK;
        return;
    }
    pick_answer(g_pick_id, MEGLER_PICK_FAILED, 0, NULL);
}

/* A list on the main loop: popup list dialog, one tap picks, Cancel backs out. */
static bool show_list(int kind, const char *title, const char **items, int n)
{
    char cancel[64], ok[64];
    dialog_request_events(0);
    if (dialog_create_popuplist(&g_list) != BPS_SUCCESS) {
        g_list = NULL;
        return false;
    }
    dialog_set_title_text(g_list, title);
    dialog_set_popuplist_items(g_list, items, n);
    dialog_set_popuplist_multiselect(g_list, false);
    /* (a tap on an item marks it; OK takes it -- the list's own close on selection did not come on the Leap) */
    dialog_set_popuplist_cancel_on_selection(g_list, false);
    snprintf(cancel, sizeof(cancel), "%s", DIALOG_CANCEL_LABEL);
    dialog_add_button(g_list, cancel, true, NULL, true);
    snprintf(ok, sizeof(ok), "%s", DIALOG_OK_LABEL);
    dialog_add_button(g_list, ok, true, NULL, true);
    dialog_set_cancel_required(g_list, true);
    if (dialog_show(g_list) != BPS_SUCCESS) {
        dialog_destroy(g_list);
        g_list = NULL;
        return false;
    }
    g_list_kind = kind;
    return true;
}

/* Android's ACTION_OPEN_DOCUMENT_TREE: one of the phone's folders the app's /sdcard has (folders.c), by its name there. */
static void open_folders(void)
{
    static const char *const k[][2] = {
        { "Download", "/accounts/1000/shared/downloads" }, { "Documents", "/accounts/1000/shared/documents" },
        { "Music", "/accounts/1000/shared/music" }, { "Pictures", "/accounts/1000/shared/photos" },
        { "Movies", "/accounts/1000/shared/videos" }, { "DCIM", "/accounts/1000/shared/camera" },
        { "Books", "/accounts/1000/shared/books" }, { "Podcasts", "/accounts/1000/shared/voice" },
    };
    size_t i;
    g_folders = 0;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        struct stat st;
        if (stat(k[i][1], &st) == 0 && S_ISDIR(st.st_mode)) g_folder_name[g_folders++] = k[i][0];
    }
    player_log("pick %u: a folder, of %d", g_pick_id, g_folders);
    if (g_folders && show_list(LIST_FOLDER, "Android storage", g_folder_name, g_folders)) return;
    pick_answer(g_pick_id, MEGLER_PICK_FAILED, 0, NULL);
}

static bool MEGLER_CB s_pick(void *user, const megler_pick_request *r)
{
    (void)user;
    if (!r) return false;
    pthread_mutex_lock(&g_lock);
    if (g_pick_busy) {
        pthread_mutex_unlock(&g_lock);
        player_log("pick %u: a picker is up already", r->id);
        return false;
    }
    g_pick_busy = g_pick_wanted = true;
    g_pick_id = r->id;
    g_pick_kind = r->kind;
    g_pick_multiple = r->multiple;
    g_pick_max = r->max;
    g_pick_start = r->start;
    g_pick_duration = r->duration_s;
    snprintf(g_pick_types, sizeof(g_pick_types), "%s", r->types ? r->types : "");
    snprintf(g_pick_folder, sizeof(g_pick_folder), "%s", r->folder ? r->folder : "");
    pthread_mutex_unlock(&g_lock);
    player_wake();
    return true;
}

/* The card closed: what it answered, copied in on a thread of its own. */
static void pick_closed(const char *reason, const char *type, const char *data)
{
    pick_job *j;
    pthread_t t;
    int max = g_pick_multiple ? (g_pick_max > 0 && g_pick_max < MAX_PICKED ? g_pick_max : MAX_PICKED) : 1;
    player_log("pick %u: the card closed, %s (%s): %.600s", g_pick_id, reason ? reason : "?", type ? type : "-", data ? data : "");
    if (reason && (!strcasecmp(reason, "cancel") || !strcasecmp(reason, "closed") || !strcasecmp(reason, "canceled"))) {
        pick_answer(g_pick_id, MEGLER_PICK_CANCELED, 0, NULL);
        return;
    }
    j = (pick_job *)calloc(1, sizeof(*j));
    if (!j) {
        pick_answer(g_pick_id, MEGLER_PICK_FAILED, 0, NULL);
        return;
    }
    j->id = g_pick_id;
    snprintf(j->folder, sizeof(j->folder), "%s", g_pick_folder);
    j->count = paths_in(data, j->from, max);
    if (!j->count) {
        free(j);
        pick_answer(g_pick_id, reason && !strcasecmp(reason, "error") ? MEGLER_PICK_FAILED : MEGLER_PICK_CANCELED, 0, NULL);
        return;
    }
    if (pthread_create(&t, NULL, pick_copy_main, j) != 0) {
        int i;
        for (i = 0; i < j->count; i++) free(j->from[i]);
        free(j);
        pick_answer(g_pick_id, MEGLER_PICK_FAILED, 0, NULL);
        return;
    }
    pthread_detach(t);
}

/* ------------------------------------------------------------------------------------------------------ Share */

static void MEGLER_CB s_share_text(void *user, const char *text, const char *subject)
{
    char *s;
    size_t n;
    (void)user;
    if (!text) return;
    /* (Android's EXTRA_SUBJECT is an email's subject; BB10's Share takes the text alone, so a subject the text lacks
       goes first, on a line of its own.) */
    n = strlen(text) + (subject ? strlen(subject) : 0) + 2;
    s = (char *)malloc(n);
    if (!s) return;
    if (subject && subject[0] && !strstr(text, subject)) snprintf(s, n, "%s\n%s", subject, text);
    else snprintf(s, n, "%s", text);
    pthread_mutex_lock(&g_lock);
    free(g_share_text);
    g_share_text = s;
    g_share_wanted = true;
    pthread_mutex_unlock(&g_lock);
    player_wake();
}

static void share_to(const char *target, const char *text)
{
    bool ok = invoke_card("megler.share", target, "bb.action.SHARE", "text/plain", text);
    player_log("share: to %s (%s)", target, ok ? "invoked" : "not invoked");
    if (ok) g_card = CARD_SHARE;
}

static void share_query(void)
{
    navigator_invoke_query_t *q = NULL;
    if (navigator_invoke_query_create(&q) != BPS_SUCCESS) return;
    navigator_invoke_query_set_id(q, "megler.share");
    navigator_invoke_query_set_action(q, "bb.action.SHARE");
    navigator_invoke_query_set_type(q, "text/plain");
    navigator_invoke_query_set_action_type(q, NAVIGATOR_INVOKE_QUERY_ACTION_TYPE_ALL);
    navigator_invoke_query_set_target_type_mask(q, NAVIGATOR_INVOKE_TARGET_TYPE_APPLICATION | NAVIGATOR_INVOKE_TARGET_TYPE_CARD);
    if (navigator_invoke_query_send(q) != BPS_SUCCESS) player_log("share: the phone's targets could not be asked");
    navigator_invoke_query_destroy(q);
}

static void share_targets(bps_event_t *ev)
{
    const char *labels[MAX_TARGETS];
    static char label_buf[MAX_TARGETS][128];
    int a, na = navigator_invoke_event_get_query_result_action_count(ev);
    g_targets = 0;
    for (a = 0; a < na; a++) {
        const navigator_invoke_query_result_action_t *act = navigator_invoke_event_get_query_result_action(ev, a);
        int t, nt = act ? navigator_invoke_query_result_action_get_target_count(act) : 0;
        for (t = 0; t < nt && g_targets < MAX_TARGETS; t++) {
            const navigator_invoke_query_result_target_t *tg = navigator_invoke_query_result_action_get_target(act, t);
            const char *key = tg ? navigator_invoke_query_result_target_get_key(tg) : NULL;
            const char *label = tg ? navigator_invoke_query_result_target_get_label(tg) : NULL;
            int i;
            if (!key || !key[0]) continue;
            for (i = 0; i < g_targets; i++)
                if (!strcmp(g_target_key[i], key)) break;
            if (i < g_targets) continue;
            snprintf(g_target_key[g_targets], sizeof(g_target_key[0]), "%s", key);
            snprintf(label_buf[g_targets], sizeof(label_buf[0]), "%s", label && label[0] ? label : key);
            labels[g_targets] = label_buf[g_targets];
            g_targets++;
        }
    }
    player_log("share: %d targets take text", g_targets);
    if (!g_sharing) return;
    if (g_targets == 1) {
        share_to(g_target_key[0], g_sharing);
    } else if (g_targets > 1 && show_list(LIST_SHARE, "Share", labels, g_targets)) {
        return;
    }
    free(g_sharing);
    g_sharing = NULL;
}

/* -------------------------------------------------------------------------------------------------- uninstall */

static bool MEGLER_CB s_uninstall(void *user, const char *package)
{
    (void)user;
    if (!package || !package[0]) return false;
    pthread_mutex_lock(&g_lock);
    snprintf(g_uninstall, sizeof(g_uninstall), "%s", package);
    pthread_mutex_unlock(&g_lock);
    player_wake();
    return true;
}

static char g_uninstalling[256];

/* What the app's installer reads when the library was not reached (megler.Installs: installs/<package>.uninstall.txt). */
static void uninstall_failed(const char *package)
{
    char p[600];
    FILE *f;
    mkdir(SHARED_DIR "/apps", 0775);
    mkdir(SHARED_DIR "/apps/installs", 0775);
    snprintf(p, sizeof(p), SHARED_DIR "/apps/installs/%s.uninstall.txt", package);
    if ((f = fopen(p, "w")) != NULL) {
        fprintf(f, "%lld\tfailed\tMegler's library could not be opened.\n", (long long)time(NULL) * 1000);
        fclose(f);
    }
}

static void uninstall_ask(const char *package)
{
    char data[600];
    bool ok;
    snprintf(data, sizeof(data), "%s\n%s\n", package, g_package);
    snprintf(g_uninstalling, sizeof(g_uninstalling), "%s", package);
    ok = invoke_card("megler.uninstall", "megler.library.uninstall", "bb.action.OPEN", "application/x-megler-uninstall", data);
    player_log("uninstall: %s, the library asks the user (%s)", package, ok ? "invoked" : "not invoked");
    if (!ok) uninstall_failed(package);
}

/* ---------------------------------------------------------------------------------------- another app, out of sight */

static int MEGLER_CB s_background(void *user, const char *package, const char *request, int what)
{
    int r = 0;
    (void)user;
    if (!package || !package[0]) return 0;
    pthread_mutex_lock(&g_lock);
    if (what == MEGLER_BACKGROUND_START) {
        int i;
        if (strcmp(g_bg_package, package)) g_bg_holds = 0;          /* (another package: one card at a time) */
        snprintf(g_bg_package, sizeof(g_bg_package), "%s", package);
        snprintf(g_bg_request, sizeof(g_bg_request), "%s", request ? request : "");
        for (i = 0; i < g_bg_holds; i++)
            if (!strcmp(g_bg_held[i], g_bg_request)) break;
        if (i == g_bg_holds && g_bg_holds < 8) snprintf(g_bg_held[g_bg_holds++], sizeof(g_bg_held[0]), "%s", g_bg_request);
        g_bg_open = true;
        g_bg_close = false;
        if (g_bg_state != MEGLER_BACKGROUND_OPEN) g_bg_state = MEGLER_BACKGROUND_OPENING;
        r = 1;
    } else if (what == MEGLER_BACKGROUND_STATE) {
        r = !strcmp(g_bg_package, package) ? g_bg_state : MEGLER_BACKGROUND_NONE;
    } else if (!strcmp(g_bg_package, package)) {
        int i;
        for (i = 0; i < g_bg_holds; i++)
            if (!strcmp(g_bg_held[i], request ? request : "")) {
                memmove(g_bg_held[i], g_bg_held[i + 1], (size_t)(g_bg_holds - i - 1) * sizeof(g_bg_held[0]));
                g_bg_holds--;
                break;
            }
        if (g_bg_holds == 0) {
            g_bg_close = g_bg_state == MEGLER_BACKGROUND_OPEN || g_bg_state == MEGLER_BACKGROUND_OPENING;
            g_bg_open = false;
            g_bg_state = MEGLER_BACKGROUND_NONE;
        }
    }
    pthread_mutex_unlock(&g_lock);
    if (what != MEGLER_BACKGROUND_STATE) player_wake();
    return r;
}

static void background_apply(void)
{
    bool open, close;
    char package[256], request[300], target[320];
    pthread_mutex_lock(&g_lock);
    open = g_bg_open, close = g_bg_close;
    g_bg_open = g_bg_close = false;
    snprintf(package, sizeof(package), "%s", g_bg_package);
    snprintf(request, sizeof(request), "%s", g_bg_request);
    pthread_mutex_unlock(&g_lock);
    if (close && g_card == CARD_BACKGROUND) {
        g_card = CARD_NONE;
        player_log("background: %s let go of: its card closed (%s)", package, navigator_card_close_child() == BPS_SUCCESS ? "asked" : "not asked");
    }
    if (!open) return;
    snprintf(target, sizeof(target), "megler.%s.background", package);
    g_bg_again = g_card == CARD_BACKGROUND;
    if (invoke_card("megler.background", target, "bb.action.OPEN", "application/x-megler-background", request)) {
        g_card = CARD_BACKGROUND;
        player_log("background: %s started out of sight for %s (its card invoked)", package, request);
        return;
    }
    player_log("background: %s could not be started out of sight (no card %s)", package, target);
    pthread_mutex_lock(&g_lock);
    if (!strcmp(g_bg_package, package)) g_bg_state = MEGLER_BACKGROUND_FAILED;
    pthread_mutex_unlock(&g_lock);
}

static void background_lost(const char *why)
{
    player_log("background: %s is not to be had: %s", g_bg_package, why);
    pthread_mutex_lock(&g_lock);
    if (g_bg_state != MEGLER_BACKGROUND_NONE) g_bg_state = MEGLER_BACKGROUND_FAILED;
    pthread_mutex_unlock(&g_lock);
}

/* ------------------------------------------------------------------------------------------------ the main loop */

void player_cards_host(megler_system_host *h, const char *package)
{
    snprintf(g_package, sizeof(g_package), "%s", package ? package : "");
    h->pick = s_pick;
    h->share_text = s_share_text;
    h->uninstall_app = s_uninstall;
    h->background_app = s_background;
}

void player_cards_apply(void)
{
    bool pick, share;
    char *text = NULL, uninstall[256];
    pthread_mutex_lock(&g_lock);
    /* (and not at once after a card closed: the camera card asked again within the second closed by itself on the Leap) */
    pick = g_pick_wanted && g_card != CARD_PICK && !g_list && now_ms() - g_card_closed_ms >= 1500;   /* (a share target that is an app never closes as a card) */
    if (pick) g_pick_wanted = false;
    share = g_share_wanted && !g_list && !g_sharing;
    if (share) {
        text = g_share_text;
        g_share_text = NULL;
        g_share_wanted = false;
    }
    snprintf(uninstall, sizeof(uninstall), "%s", g_uninstall);
    g_uninstall[0] = 0;
    pthread_mutex_unlock(&g_lock);
    if (pick) {
        if (g_pick_kind == MEGLER_PICK_PHOTO || g_pick_kind == MEGLER_PICK_VIDEO) open_camera();
        else if (g_pick_kind == MEGLER_PICK_FOLDER) open_folders();
        else open_file_picker();
    }
    if (share && text) {
        g_sharing = text;
        share_query();
    }
    if (uninstall[0]) uninstall_ask(uninstall);
    background_apply();
}

bool player_cards_event(bps_event_t *ev)
{
    int domain = bps_event_get_domain(ev), code = (int)bps_event_get_code(ev);
    if (domain == dialog_get_domain()) {
        int *picked = NULL, n = 0, kind = g_list_kind;
        if (!g_list || dialog_event_get_dialog_instance(ev) != g_list) return false;
        if (code != DIALOG_RESPONSE) return true;
        dialog_event_get_popuplist_selected_indices(ev, &picked, &n);
        if (dialog_event_get_selected_index(ev) == 0) n = 0;      /* (Cancel, the first button) */
        dialog_destroy(g_list);
        g_list = NULL;
        g_list_kind = LIST_NONE;
        if (kind == LIST_SHARE) {
            if (n > 0 && picked[0] >= 0 && picked[0] < g_targets && g_sharing) share_to(g_target_key[picked[0]], g_sharing);
            else player_log("share: the user backed out");
            free(g_sharing);
            g_sharing = NULL;
        } else if (kind == LIST_FOLDER) {
            if (n > 0 && picked[0] >= 0 && picked[0] < g_folders) {
                const char *name = g_folder_name[picked[0]];
                pick_answer(g_pick_id, MEGLER_PICK_OK, 1, &name);
            } else {
                pick_answer(g_pick_id, MEGLER_PICK_CANCELED, 0, NULL);
            }
        }
        bps_free(picked);
        return true;
    }
    if (domain != navigator_get_domain()) return false;
    if (code == NAVIGATOR_INVOKE_QUERY_RESULT) {
        const char *id = navigator_event_get_id(ev), *err = navigator_event_get_err(ev);
        if (!id || strcmp(id, "megler.share")) return false;
        if (err) {
            player_log("share: the phone's targets: %s", err);
            free(g_sharing);
            g_sharing = NULL;
        } else {
            share_targets(ev);
        }
        return true;
    }
    if (code == NAVIGATOR_INVOKE_TARGET_RESULT) {
        const char *id = navigator_event_get_id(ev), *err = navigator_event_get_err(ev);
        if (id && !strcmp(id, "megler.background")) {
            if (err && g_card != CARD_BACKGROUND) {
                /* (the answer to a card's invocation comes as it closes: one the app let go of, closed as asked) */
            } else if (err && g_bg_again) {
                /* (a second request to the card that is up: the navigator would not hand it over; the first goes on) */
                player_log("background: a second request to %s's card refused (%s): the card goes on with the first", g_bg_package, err);
            } else if (err) {
                if (g_card == CARD_BACKGROUND) g_card = CARD_NONE;
                background_lost(err);
            } else {
                pthread_mutex_lock(&g_lock);
                if (g_bg_state == MEGLER_BACKGROUND_OPENING) g_bg_state = MEGLER_BACKGROUND_OPEN;
                pthread_mutex_unlock(&g_lock);
            }
            return true;
        }
        if (!id || (strcmp(id, "megler.card") && strcmp(id, "megler.share") && strcmp(id, "megler.uninstall"))) return false;
        if (err && strcmp(id, "megler.card")) {
            player_log("%s: the phone said %s", id + 7, err);
            if (!strcmp(id, "megler.share")) g_card = CARD_NONE;
            else if (g_uninstalling[0]) uninstall_failed(g_uninstalling);
        } else if (err) {
            player_log("card: the phone said %s", err);
            if (g_card == CARD_PICK) pick_answer(g_pick_id, MEGLER_PICK_FAILED, 0, NULL);
            g_card = CARD_NONE;
        }
        return true;
    }
    if (code == NAVIGATOR_CHILD_CARD_CLOSED) {
        int card = g_card;
        g_card = CARD_NONE;
        g_card_closed_ms = now_ms();
        if (card == CARD_BACKGROUND)
            background_lost("its card closed by itself");
        else if (card == CARD_PICK)
            pick_closed(navigator_event_get_card_closed_reason(ev), navigator_event_get_card_closed_data_type(ev), navigator_event_get_card_closed_data(ev));
        else
            player_log("card: closed (%s)", navigator_event_get_card_closed_reason(ev) ? navigator_event_get_card_closed_reason(ev) : "?");
        return true;
    }
    return false;
}
