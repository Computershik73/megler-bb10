/*
 * megler.LocationNative: the phone's location behind a Java app's android.location.LocationManager, over the shell's
 * (megler_location_host, core/include/megler.h). The Java side (framework-overlay/megler/LocationService.java) keeps the app's
 * requests and delivers to its listeners; this only asks the host: whether the app may have the location, to start and
 * stop finding it, and the newest fix.
 *
 * What the host answers is said in the log as it changes: whether the app may have the location, and each start and stop. How often the phone is asked is decided here,
 * from the framework's list of requests: a passive one asks for nothing (asked_for).
 */
#include "mg_java.h"

#include <string.h>

#include "../dvm/mg_dvm.h"
#include "../host/mg_host.h"

#define N(name) static void name(mg_jcall *c)

static megler_location_host g_host;
static mg_lock g_lock = MG_LOCK_INIT;
static int g_said_access = -1;

void mg_java_location_set_host(const megler_location_host *host)
{
    if (host) g_host = *host;
    else memset(&g_host, 0, sizeof(g_host));
    g_said_access = -1;
}

static const char *access_name(int a)
{
    switch (a) {
    case MEGLER_LOCATION_ON: return "on: the app may have it";
    case MEGLER_LOCATION_OFF: return "off: the phone's location is switched off in its settings";
    case MEGLER_LOCATION_DENIED: return "denied: the user has not let Megler have the location";
    case MEGLER_LOCATION_UNKNOWN: return "not asked yet";
    default: return "none: nothing finds where the phone is";
    }
}

int mg_jlocation_access(bool ask)
{
    int a = g_host.access ? g_host.access(g_host.user, ask) : MEGLER_LOCATION_NONE;
    bool say;
    mg_lock_acquire(&g_lock);
    say = a != g_said_access;
    g_said_access = a;
    mg_lock_release(&g_lock);
    if (say) mg_info("location: %s%s", access_name(a), ask ? " (asked)" : "");
    return a;
}

bool mg_jlocation_start(int interval_ms)
{
    bool ok = g_host.start && g_host.start(g_host.user, interval_ms);
    mg_info("location: the phone's location %s, every %d ms", ok ? "is followed" : "could not be followed", interval_ms);
    return ok;
}

void mg_jlocation_stop(void)
{
    if (g_host.stop) g_host.stop(g_host.user);
    mg_info("location: no longer followed");
}

bool mg_jlocation_last(megler_location *fix)
{
    memset(fix, 0, sizeof(*fix));
    return g_host.last && g_host.last(g_host.user, fix);
}

/*
 * there(): whether the phone has a location to find at all, for its features (PackageManager.hasSystemFeature). Of a shell that has the calls, its answer
 * to `access` is only waited for where none has come yet and it may be that there is none: Windows' always has one, and finding out whether an app may have it
 * took 45 to 95 ms of the main thread as Subway Surfers and Lichess started.
 */
N(Location_there)
{
#if defined(_WIN32)
    c->ret.z = g_host.access != NULL;
#else
    c->ret.z = g_host.access && (g_said_access >= 0 ? g_said_access : mg_jlocation_access(false)) != MEGLER_LOCATION_NONE;
#endif
}
/* access(boolean ask) */
N(Location_access) { c->ret.i = mg_jlocation_access(c->args[0].i != 0); }

/*
 * How often the phone is asked where it is: by the app's own requests (LocationService.REQUESTS), not by what the framework makes of them. It counts one of the passive
 * provider, which is to be told of what is found for others and has nothing found itself, as one for a fix every second. Google Play services' network location makes one as
 * it starts, in every app they run in, and so the phone's satellites were followed every second for as long as the app was open, and what Google does with each fix took a
 * fifth to a third of the phone's processors, out of sight as well: Play Store on a BlackBerry Q10 18 to 31 % so, and 0 to 2 % without. Here nothing is found for such
 * requests alone; and for an app out of sight, with none of its services in the foreground, every ten minutes at most, which is Android's "a few times each hour".
 *
 * (In the core and not in the framework, whose change has every app's code compiled anew. The next version's framework does so itself, LocationService.interval, and then
 * this goes.)
 */
#define FASTEST_MS 1000
#define SLOWEST_MS 60000
#define BEHIND_MS 600000
#define FOREGROUND_SERVICE 125          /* RunningAppProcessInfo's: what an app out of sight counts for with a service in the foreground */

enum { NOT_FOLLOWED = -1, FOR_OTHERS = -2, AS_BEFORE = -3 };
static volatile i32 g_java_ms = NOT_FOLLOWED;  /* what the framework asked for last */
static i32 g_host_ms = NOT_FOLLOWED;           /* what the host was told, or FOR_OTHERS where nobody asks for a fix */
static u64 g_looked_at;

static int asked_for(int java_ms)
{
    mg_jvalue list, n, i, r, v;
    int ms = FOR_OTHERS;
    if (java_ms < 0) return NOT_FOLLOWED;
    if (!mg_dvm_get_static("megler/LocationService", "REQUESTS", &list) || !list.l || !mg_dvm_call_virtual(list.l, "size", "()I", NULL, &n)) {
        mg_dvm_clear_pending();
        return java_ms;
    }
    if (n.i <= 0) ms = java_ms;     /* (getLastKnownLocation's half a minute, for a first fix) */
    for (i.j = 0; i.i < n.i; i.i++) {
        const char *provider;
        if (!mg_dvm_call_virtual(list.l, "get", "(I)Ljava/lang/Object;", &i, &r)) {
            /* (One taken out by another thread meanwhile: they are looked at again in a second.) */
            mg_dvm_clear_pending();
            return AS_BEFORE;
        }
        if (!r.l || !mg_dvm_get_field(r.l, "passive", &v) || v.z) continue;
        if (!mg_dvm_get_field(r.l, "provider", &v)) continue;
        provider = v.l ? mg_dvm_string_utf8(v.l) : NULL;
        if (provider && !strcmp(provider, "passive")) continue;
        if (!mg_dvm_get_field(r.l, "minTimeMs", &v)) continue;
        if (ms < 0 || v.j < ms) ms = v.j > SLOWEST_MS ? SLOWEST_MS : v.j < FASTEST_MS ? FASTEST_MS : (int)v.j;
    }
    if (ms > 0 && ms < BEHIND_MS) {
        if (!mg_dvm_call_static("megler/Importance", "mine", "()I", NULL, &v)) mg_dvm_clear_pending();
        else if (v.i > FOREGROUND_SERVICE) ms = BEHIND_MS;
    }
    return ms;
}

/* The host told, where it is to be told another thing than before. */
static bool follow(void)
{
    const int ms = asked_for(g_java_ms);
    int was;
    mg_lock_acquire(&g_lock);
    was = g_host_ms;
    if (ms != AS_BEFORE) g_host_ms = ms;
    g_looked_at = mg_time_monotonic_ns();
    mg_lock_release(&g_lock);
    if (ms == AS_BEFORE || ms == was) return true;
    if (was > 0) mg_jlocation_stop();
    if (ms > 0) return mg_jlocation_start(ms);
    if (ms == FOR_OTHERS) mg_info("location: the app asks for what is found for others alone: the phone is not asked where it is");
    return true;
}

/* start(int intervalMs), stop(): the framework's thread's alone. */
N(Location_start)
{
    g_java_ms = c->args[0].i;
    c->ret.i = follow() ? 1 : 0;
}
N(Location_stop)
{
    g_java_ms = NOT_FOLLOWED;
    follow();
}

/* last(): the newest fix as {latitude, longitude, altitude, accuracy, altitude accuracy, speed, bearing, time ms, has, source}; null for none */
N(Location_last)
{
    megler_location fix;
    mg_jobj *a;
    c->ret.l = NULL;
    /* (Asked for four times a second while anybody wants the location: once a second the requests are looked at again, and whether the app is out of sight.) */
    if (g_java_ms > 0 && mg_time_monotonic_ns() - g_looked_at > 1000000000ull) follow();
    if (!mg_jlocation_last(&fix)) return;
    a = mg_dvm_new_array("[D", 10);
    if (a) {
        double *v = (double *)a->u.arr.data;
        v[0] = fix.latitude;
        v[1] = fix.longitude;
        v[2] = fix.altitude;
        v[3] = fix.accuracy_m;
        v[4] = fix.altitude_accuracy_m;
        v[5] = fix.speed_mps;
        v[6] = fix.bearing_deg;
        v[7] = (double)fix.time_ms;
        v[8] = fix.has;
        v[9] = fix.source;
    }
    c->ret.l = a;
}

static const mg_jhle k_location[] = {
    { "megler/LocationNative", "access", NULL, Location_access },
    { "megler/LocationNative", "there", NULL, Location_there },
    { "megler/LocationNative", "start", NULL, Location_start },
    { "megler/LocationNative", "stop", NULL, Location_stop },
    { "megler/LocationNative", "last", NULL, Location_last },
    { NULL, NULL, NULL, NULL },
};

const mg_jhle *mg_java_location_natives(void) { return k_location; }
