/*
 * The phone's text messages and calls for an app that may have them (megler_sms_received, megler_call_logged), as the W10M shell's player/PhoneEvents.cpp tells them.
 * BlackBerry 10 has them for Qt programs alone: megler-phonewatch (app/bb10-phone), which the library puts into Megler's shared folder (bin/), is started here with this
 * app's own permissions, and says a line for each that comes. Only for an app the user has given them to in the library (the app's settings, "Text Messages and Calls":
 * app.<package>.phone=on) and whose manifest asks Android for them: its BAR asks BlackBerry 10 for them then (app/bb10-library/megler-lib.sh), and BlackBerry 10 the user, at
 * its next start. It asked for every such app at first: Google Play's first word was that it wants to read, send and delete the user's messages, and with "Cancel" it did not
 * start at all. Begun some seconds after the app's start, and it ends with the app.
 */
#include "player.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PROGRAM "/accounts/1000/shared/misc/megler/bin/megler-phonewatch"

extern char **environ;
static bool g_messages, g_calls;

/* The line's next field, its escapes undone in place; NULL at its end. */
static char *field(char **at)
{
    char *s = *at, *end, *in, *out;
    if (!s) return NULL;
    end = strchr(s, '\t');
    *at = end ? end + 1 : NULL;
    if (end) *end = 0;
    for (in = out = s; *in; in++) {
        if (*in == '\\' && in[1]) {
            in++;
            *out++ = *in == 't' ? '\t' : *in == 'n' ? '\n' : *in;
        } else {
            *out++ = *in;
        }
    }
    *out = 0;
    return s;
}

static void told(char *line)
{
    char *at = line, *what = field(&at), *a = field(&at), *b = field(&at), *c = field(&at), *d = field(&at);
    if (what && !strcmp(what, "sms") && a && b && c) {
        megler_sms_received(b, c, strtoll(a, NULL, 10));
        player_log("phone: a text message came in: told to the app");
    } else if (what && !strcmp(what, "call") && a && b && c && d) {
        megler_call_logged(d, strtoll(a, NULL, 10), atoi(b), atoi(c));
        player_log("phone: a call is over: told to the app");
    } else if (what && !strcmp(what, "ready")) {
        player_log("phone: %s watched: what comes is told to the app", a && b ? "text messages and calls" : a && !strcmp(a, "calls") ? "calls" : a ? "text messages" : "nothing is");
    }
}

/* The next line of what the program says, without its end; false at the end. (BB10's C library has no getline.) */
static bool line_of(FILE *f, char **line, size_t *cap)
{
    size_t n = 0;
    int c;
    while ((c = getc(f)) != EOF && c != '\n') {
        if (n + 2 > *cap) {
            char *more = (char *)realloc(*line, *cap ? *cap * 2 : 512);
            if (!more) return false;
            *line = more;
            *cap = *cap ? *cap * 2 : 512;
        }
        (*line)[n++] = (char)c;
    }
    if (c == EOF || !*cap) return c != EOF;
    (*line)[n] = 0;
    return true;
}

static void *watch_main(void *arg)
{
    char *argv[4], **env, *line = NULL;
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t how;
    sigset_t none;
    size_t cap = 0;
    pid_t pid = 0;
    int pipes[2], n = 0, err, status = 0, have = 0, i;
    FILE *f;
    (void)arg;
    sleep(8);                                /* (the app's own start first) */
    argv[n++] = (char *)PROGRAM;
    if (g_messages) argv[n++] = (char *)"sms";
    if (g_calls) argv[n++] = (char *)"calls";
    argv[n] = NULL;
    /* (its environment is this app's, with Qt's libraries, which BB10 keeps in a folder of their own) */
    while (environ[have]) have++;
    env = (char **)calloc((size_t)have + 2, sizeof(*env));
    if (!env || pipe(pipes) != 0) {
        free(env);
        return NULL;
    }
    for (i = 0, n = 0; i < have; i++) if (strncmp(environ[i], "LD_LIBRARY_PATH=", 16)) env[n++] = environ[i];
    env[n++] = (char *)"LD_LIBRARY_PATH=/usr/lib/qt4/lib";
    fcntl(pipes[0], F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pipes[1], 1);
    posix_spawn_file_actions_addclose(&fa, pipes[1]);
    /* (This process's threads hold SIGTERM back, player.c: the program is to end of it.) */
    sigemptyset(&none);
    posix_spawnattr_init(&how);
    posix_spawnattr_setsigmask(&how, &none);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_SETSIGMASK);
    err = posix_spawn(&pid, PROGRAM, &fa, &how, argv, env);
    posix_spawnattr_destroy(&how);
    posix_spawn_file_actions_destroy(&fa);
    free(env);
    close(pipes[1]);
    if (err) {
        player_log("phone: the program that watches text messages and calls could not be started (%d): an app hears of none", err);
        close(pipes[0]);
        return NULL;
    }
    f = fdopen(pipes[0], "r");
    while (f && line_of(f, &line, &cap)) if (line) told(line);
    if (f) fclose(f);
    free(line);
    waitpid(pid, &status, 0);
    player_log("phone: text messages and calls are watched no longer (0x%x)", status);
    return NULL;
}

/* By the APK's report: what its manifest asks for, or that it waits for a message with a code (Google Play services' SMS Retriever). */
void player_phonewatch(const char *package, const char *report)
{
    struct stat st;
    pthread_t t;
    char on[16];
    if (!report || !player_setting(package, "phone", on, sizeof(on)) || strcmp(on, "on")) return;
    g_messages = strstr(report, "\"android.permission.RECEIVE_SMS\"") || strstr(report, "\"android.permission.READ_SMS\"") || strstr(report, "\"smsRetriever\":true");
    g_calls = strstr(report, "\"android.permission.READ_CALL_LOG\"") != NULL;
    if ((!g_messages && !g_calls) || stat(PROGRAM, &st) != 0) return;
    if (pthread_create(&t, NULL, watch_main, NULL) == 0) pthread_detach(t);
}
