/*
 * Megler on BlackBerry 10: Bluetooth Low Energy for an app's android.bluetooth (megler_bluetooth_host), the central's side,
 * by BB10's btapi (btapi/btdevice.h, btle.h, btgatt.h), as the W10M shell has it by Windows.Devices.Bluetooth:
 *
 *   state, power, settings   the local radio (bt_ldev_*), its name; the phone's Bluetooth settings (settings://bluetooth).
 *   scan                     advertisements of every device (bt_le_add_scan_device of BT_LE_BDADDR_ANY), a scan response
 *                            after its advertisement's data as Android has them; the address's kind from the stack's
 *                            record of the device (LE public or private).
 *   connect ... rssi         GATT. BB10 connects a device's services, each a connection of its own ("instance"), not the
 *                            device: Android's one connection is every primary service of the device connected together
 *                            -- the services the stack knows of it (bt_rdev_get_services_gatt), found first where it knows
 *                            none (bt_rdev_refresh_gatt_services). Discovery is each instance's characteristics,
 *                            descriptors and included services; a service's own handle is the one before its first
 *                            characteristic's declaration (where the service begins on the device), each handle kept with
 *                            the instance that reaches it. The Client Characteristic Configuration descriptor written is
 *                            bt_gatt_enable_notify / _indicate of its characteristic; notifications come per instance.
 *   bond                     the stack's pairing (BB10 asks the user itself: pairing_reply has nothing to answer).
 *
 * Every host call returns at once: the work is a job for one thread of this file's, in order; btapi's callbacks come on its
 * own thread and only note what they heard (no btapi call is made in one), the rest a job again.
 */
#include "player.h"

#include <btapi/btdevice.h>
#include <btapi/btgatt.h>
#include <btapi/btle.h>
#include <bps/bps.h>
#include <bps/navigator.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define MAX_CONNS 8
#define MAX_SERVICES 24
#define MAX_HANDLES 512
#define MAX_CHARS 256
#define MAX_HEARD 64

/* ------------------------------------------------------------------------------------------------------ helpers */

static void addr_text(unsigned long long a, char *out)
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)(a >> 40) & 255, (unsigned)(a >> 32) & 255, (unsigned)(a >> 24) & 255,
             (unsigned)(a >> 16) & 255, (unsigned)(a >> 8) & 255, (unsigned)a & 255);
}

static unsigned long long addr_value(const char *s)
{
    unsigned long long v = 0;
    int n = 0;
    for (; s && *s && n < 12; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
        if (d < 0) continue;
        v = v << 4 | (unsigned)d;
        n++;
    }
    return v;
}

/* "0x180F", "0x0000180F-0000-1000-8000-00805F9B34FB", "F0000000-0451-..." as its 16 bytes, written order. */
static void uuid_bytes(const char *s, unsigned char out[16])
{
    static const unsigned char base[16] = { 0, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0x80, 0x5f, 0x9b, 0x34, 0xfb };
    char hex[40];
    int n = 0, i;
    if (s && (s[0] == '0') && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (; s && *s && n < 32; s++)
        if ((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f') || (*s >= 'A' && *s <= 'F')) hex[n++] = *s;
    hex[n] = 0;
    memcpy(out, base, 16);
    if (n == 32) {
        for (i = 0; i < 16; i++) {
            char b[3] = { hex[2 * i], hex[2 * i + 1], 0 };
            out[i] = (unsigned char)strtol(b, NULL, 16);
        }
    } else if (n == 4 || n == 8) {
        unsigned long v = strtoul(hex, NULL, 16);
        out[0] = (unsigned char)(v >> 24), out[1] = (unsigned char)(v >> 16), out[2] = (unsigned char)(v >> 8), out[3] = (unsigned char)v;
    }
}

static bool is_cccd(const char *uuid)
{
    unsigned char u[16], c[16];
    uuid_bytes(uuid, u);
    uuid_bytes("0x2902", c);
    return !memcmp(u, c, 16);
}

static void push(int kind, int conn, unsigned long long addr, int addr_type, int status, int handle, int value, int extra,
                 const unsigned char *data, int size, const char *name)
{
    megler_bluetooth_event e;
    memset(&e, 0, sizeof(e));
    e.kind = kind, e.conn = conn, e.address = addr, e.address_type = addr_type, e.status = status, e.handle = handle;
    e.value = value, e.extra = extra, e.data = data, e.size = size, e.name = name;
    megler_bluetooth_push(&e);
}

/* ----------------------------------------------------------------------------------------------- the connections */

typedef struct handle_ref {
    uint16_t handle;
    int instance;
    int chr;                     /* the characteristic it belongs to (an index of chars), -1 for none */
    bool cccd;
} handle_ref;

typedef struct conn_t {
    bool used, closing, auto_connect, connected;
    int conn, addr_type;
    unsigned long long addr;
    char addr_s[18];
    int nsvc, pending;
    char svc[MAX_SERVICES][BT_GATT_UUID_STRING_LENGTH];
    int inst[MAX_SERVICES];      /* -1 until connected */
    handle_ref refs[MAX_HANDLES];
    int nrefs;
    bt_gatt_characteristic_t chars[MAX_CHARS];
    int char_inst[MAX_CHARS];
    int nchars;
    unsigned char *reading;      /* a long read's bytes so far */
    int read_size, read_handle;
} conn_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static conn_t g_conns[MAX_CONNS];

static conn_t *conn_of(int conn)
{
    int i;
    for (i = 0; i < MAX_CONNS; i++)
        if (g_conns[i].used && g_conns[i].conn == conn) return &g_conns[i];
    return NULL;
}

static conn_t *conn_of_instance(int instance)
{
    int i, j;
    for (i = 0; i < MAX_CONNS; i++)
        if (g_conns[i].used)
            for (j = 0; j < g_conns[i].nsvc; j++)
                if (g_conns[i].inst[j] == instance) return &g_conns[i];
    return NULL;
}

static handle_ref *ref_of(conn_t *c, int handle)
{
    int i;
    for (i = 0; i < c->nrefs; i++)
        if (c->refs[i].handle == handle) return &c->refs[i];
    return NULL;
}

/* ------------------------------------------------------------------------------------------------------ the jobs */

enum { J_STATE, J_SCAN, J_CONNECT, J_SERVICES_KNOWN, J_CONNECTED, J_DISCONNECT, J_DISCOVER, J_READ, J_READ_MORE, J_WRITE, J_MTU, J_RSSI,
       J_BOND, J_SETTINGS, J_POWER };

typedef struct job {
    int kind, conn, value, handle, type, size;
    unsigned long long addr;
    unsigned char *data;
    struct job *next;
} job;

static pthread_mutex_t g_jobs_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_jobs_cond = PTHREAD_COND_INITIALIZER;
static job *g_first, *g_last;
static bool g_started, g_ready;
static int g_radio = MEGLER_BT_RADIO_NONE;
static char g_name[128];

static void enqueue(int kind, int conn, unsigned long long addr, int value, int handle, int type, const unsigned char *data, int size)
{
    job *j = (job *)calloc(1, sizeof(*j));
    if (!j) return;
    j->kind = kind, j->conn = conn, j->addr = addr, j->value = value, j->handle = handle, j->type = type, j->size = size;
    if (data && size > 0 && (j->data = (unsigned char *)malloc((size_t)size)) != NULL) memcpy(j->data, data, (size_t)size);
    pthread_mutex_lock(&g_jobs_lock);
    if (g_last) g_last->next = j;
    else g_first = j;
    g_last = j;
    pthread_cond_signal(&g_jobs_cond);
    pthread_mutex_unlock(&g_jobs_lock);
}

/* -------------------------------------------------------------------------------------------- btapi's callbacks */

static void radio_said(void)
{
    char name[128] = "";
    bool on = bt_ldev_get_power();
    if (bt_ldev_get_friendly_name(name, sizeof(name)) != 0) name[0] = 0;
    pthread_mutex_lock(&g_lock);
    g_radio = on ? MEGLER_BT_RADIO_ON : MEGLER_BT_RADIO_OFF;
    if (name[0]) snprintf(g_name, sizeof(g_name), "%s", name);
    pthread_mutex_unlock(&g_lock);
    push(MEGLER_BT_EVENT_STATE, 0, 0, 0, 0, 0, on ? MEGLER_BT_RADIO_ON : MEGLER_BT_RADIO_OFF, 0, NULL, 0, name[0] ? name : NULL);
}

static void cb_device(const int event, const char *bt_addr, const char *event_data)
{
    switch (event) {
    case BT_EVT_RADIO_INIT:
    case BT_EVT_RADIO_SHUTDOWN:
        enqueue(J_STATE, 0, 0, 1, 0, 0, NULL, 0);
        break;
    case BT_EVT_PAIRING_DELETED:
        push(MEGLER_BT_EVENT_BOND, 0, addr_value(bt_addr), MEGLER_BT_ADDRESS_UNKNOWN, 9 /* UNBOND_REASON_REMOVED */, 0, MEGLER_BT_BOND_NONE, 0, NULL, 0, NULL);
        break;
    case BT_EVT_PAIRING_COMPLETE:
        push(MEGLER_BT_EVENT_BOND, 0, addr_value(bt_addr), event_data && event_data[0] == '1' ? MEGLER_BT_ADDRESS_RANDOM : MEGLER_BT_ADDRESS_PUBLIC, 0, 0,
             MEGLER_BT_BOND_BONDED, 0, NULL, 0, NULL);
        break;
    default:
        break;
    }
}

/* What a scan heard last of each device: a scan response goes after its advertisement's data. */
typedef struct heard_t {
    unsigned long long addr;
    int type, connectable, size;
    unsigned char data[31];
} heard_t;
static heard_t g_heard[MAX_HEARD];
static int g_heard_next;
/* What a scan heard, said every 10 s while it hears: advertisements, devices new to it. */
static unsigned g_adverts, g_new_devices;
static time_t g_said_at;

static int type_of(const char *bdaddr)
{
    bt_remote_device_t *r = bt_rdev_get_le_device(bdaddr);
    int t;
    if (!r) return MEGLER_BT_ADDRESS_UNKNOWN;
    t = bt_rdev_get_type(r);
    bt_rdev_free(r);
    return t == BT_DEVICE_TYPE_LE_PRIVATE ? MEGLER_BT_ADDRESS_RANDOM : t == BT_DEVICE_TYPE_LE_PUBLIC ? MEGLER_BT_ADDRESS_PUBLIC : MEGLER_BT_ADDRESS_UNKNOWN;
}

static void cb_advert(const char *bdaddr, int8_t rssi, bt_le_advert_packet_event_t type, const char *data, int len, void *user)
{
    unsigned long long a = addr_value(bdaddr);
    unsigned char all[62];
    int i, n = 0, at, connectable;
    heard_t *h = NULL;
    (void)user;
    if (len < 0) len = 0;
    if (len > 31) len = 31;
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < MAX_HEARD; i++)
        if (g_heard[i].addr == a) h = &g_heard[i];
    if (!h) {
        h = &g_heard[g_heard_next];
        g_heard_next = (g_heard_next + 1) % MAX_HEARD;
        memset(h, 0, sizeof(*h));
        h->addr = a;
        h->type = -1;
        g_new_devices++;
    }
    g_adverts++;
    if (!g_said_at) g_said_at = time(NULL);
    if (time(NULL) - g_said_at >= 10) {
        player_log("bluetooth: 10 s: %u advertisements, %u devices not heard before", g_adverts, g_new_devices);
        g_adverts = g_new_devices = 0;
        g_said_at = time(NULL);
    }
    if (type == BT_LE_ADVERT_TYPE_SCAN_RESPONSE) {
        memcpy(all, h->data, (size_t)h->size);
        n = h->size;
        memcpy(all + n, data, (size_t)len);
        n += len;
    } else {
        memcpy(h->data, data, (size_t)len);
        h->size = len;
        h->connectable = type == BT_LE_ADVERT_TYPE_CONNECTABLE_UNDIRECTED || type == BT_LE_ADVERT_TYPE_CONNECTABLE_DIRECTED;
        memcpy(all, data, (size_t)len);
        n = len;
    }
    at = h->type;
    connectable = h->connectable;
    pthread_mutex_unlock(&g_lock);
    if (at < 0) {
        at = type_of(bdaddr);
        pthread_mutex_lock(&g_lock);
        h->type = at;
        pthread_mutex_unlock(&g_lock);
    }
    push(MEGLER_BT_EVENT_ADVERTISEMENT, 0, a, at, 0, 0, rssi == 127 ? -100 : rssi, connectable, all, n, NULL);
}

static void cb_connected(const char *bdaddr, const char *service, int instance, int err, uint16_t ci, uint16_t lat, uint16_t sto, void *user)
{
    int conn = (int)(intptr_t)user, i;
    conn_t *c;
    bool done = false;
    (void)bdaddr, (void)ci, (void)lat, (void)sto;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && !c->closing) {
        for (i = 0; i < c->nsvc; i++)
            if (!strcasecmp(c->svc[i], service ? service : "")) {
                c->inst[i] = err == 0 ? instance : -1;
                break;
            }
        if (c->pending > 0 && --c->pending == 0) done = true;
    }
    pthread_mutex_unlock(&g_lock);
    player_log("bluetooth %d: service %s %s (%d)", conn, service ? service : "?", err == 0 ? "connected" : "not connected", err);
    if (done) enqueue(J_CONNECTED, conn, 0, 0, 0, 0, NULL, 0);
}

static int reason_of(int err)
{
    switch (err) {
    case ECONNRESET: return 19;              /* the device ended it */
    case EACCES: return 5;                   /* GATT_INSUFFICIENT_AUTHENTICATION */
    case 0: return 0;
    default: return 8;                       /* the link's supervision timeout */
    }
}

static void *reconnect_main(void *arg)
{
    int conn = (int)(intptr_t)arg;
    sleep(3);
    enqueue(J_CONNECT, conn, 0, 1, 0, 0, NULL, 0);
    return NULL;
}

static void cb_disconnected(const char *bdaddr, const char *service, int instance, int reason, void *user)
{
    int conn = (int)(intptr_t)user, i;
    conn_t *c;
    bool tell = false, again = false;
    unsigned long long a = 0;
    (void)bdaddr;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (!c) c = conn_of_instance(instance);
    if (c && !c->closing) {
        for (i = 0; i < c->nsvc; i++)
            if (c->inst[i] == instance) c->inst[i] = -1;
        if (c->connected) {
            c->connected = false;
            tell = true;
            again = c->auto_connect;
            a = c->addr;
            conn = c->conn;
        }
    }
    pthread_mutex_unlock(&g_lock);
    player_log("bluetooth %d: service %s dropped (%d)", conn, service ? service : "?", reason);
    if (tell) push(MEGLER_BT_EVENT_CONNECTION, conn, a, 0, reason_of(reason), 0, 0, 0, NULL, 0, NULL);
    if (again) {
        pthread_t t;
        if (pthread_create(&t, NULL, reconnect_main, (void *)(intptr_t)conn) == 0) pthread_detach(t);
    }
}

static void cb_notify(int instance, uint16_t handle, const uint8_t *val, uint16_t len, void *user)
{
    conn_t *c;
    int conn = -1;
    (void)user;
    pthread_mutex_lock(&g_lock);
    c = conn_of_instance(instance);
    if (c && c->connected) conn = c->conn;
    pthread_mutex_unlock(&g_lock);
    if (conn >= 0) push(MEGLER_BT_EVENT_CHANGED, conn, 0, 0, 0, handle, 0, 0, val, len, NULL);
}

static void cb_read(int instance, uint16_t handle, uint16_t offset, uint8_t *data, uint16_t size, uint8_t more, bt_gatt_att_error_t error, void *user)
{
    int conn = (int)(intptr_t)user;
    conn_t *c;
    unsigned char *bytes = NULL;
    int n = 0;
    bool again = false;
    (void)instance, (void)offset;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && error == BT_GATT_ATT_ERROR_NONE && size) {
        unsigned char *b = (unsigned char *)realloc(c->reading, (size_t)c->read_size + size);
        if (b) {
            memcpy(b + c->read_size, data, size);
            c->reading = b;
            c->read_size += size;
        }
    }
    if (c && error == BT_GATT_ATT_ERROR_NONE && more && c->read_size < 512) {
        again = true;
    } else if (c) {
        bytes = c->reading;
        n = c->read_size;
        c->reading = NULL;
        c->read_size = 0;
    }
    pthread_mutex_unlock(&g_lock);
    if (again) {
        enqueue(J_READ_MORE, conn, 0, 0, handle, 0, NULL, 0);
        return;
    }
    push(MEGLER_BT_EVENT_READ, conn, 0, 0, error, handle, 0, 0, error ? NULL : bytes, error ? 0 : n, NULL);
    free(bytes);
}

static void cb_written(int instance, uint16_t handle, bt_gatt_att_error_t error, void *user)
{
    (void)instance;
    push(MEGLER_BT_EVENT_WRITTEN, (int)(intptr_t)user, 0, 0, error, handle, 0, 0, NULL, 0, NULL);
}

static void cb_paired(void *user, uint8_t error)
{
    unsigned long long a = (unsigned long long)(uintptr_t)user;
    push(MEGLER_BT_EVENT_BOND, 0, a, MEGLER_BT_ADDRESS_UNKNOWN, error ? 1 /* UNBOND_REASON_AUTH_FAILED */ : 0, 0, error ? MEGLER_BT_BOND_NONE : MEGLER_BT_BOND_BONDED, 0,
         NULL, 0, NULL);
}

static void cb_unpaired(void *user, uint8_t error)
{
    unsigned long long a = (unsigned long long)(uintptr_t)user;
    if (!error) push(MEGLER_BT_EVENT_BOND, 0, a, MEGLER_BT_ADDRESS_UNKNOWN, 9 /* UNBOND_REASON_REMOVED */, 0, MEGLER_BT_BOND_NONE, 0, NULL, 0, NULL);
}

static void cb_services_found(void *user, uint8_t error)
{
    enqueue(J_SERVICES_KNOWN, (int)(intptr_t)user, 0, error, 0, 0, NULL, 0);
}

/* ---------------------------------------------------------------------------------------------------- the work */

static void start_up(void)
{
    static bt_gatt_callbacks_t gatt = { cb_connected, cb_disconnected, NULL };
    static bt_le_callbacks_t le = { NULL, NULL, NULL, cb_advert };
    bt_remote_device_t **paired;
    int n = 0, i;
    if (bt_device_init(cb_device) != 0) {
        player_log("bluetooth: the stack refused (%d): the app is told there is no Bluetooth", errno);
        pthread_mutex_lock(&g_lock);
        g_radio = MEGLER_BT_RADIO_NONE;
        g_ready = true;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (bt_gatt_init(&gatt) != 0) player_log("bluetooth: GATT refused (%d)", errno);
    if (bt_le_init(&le) != 0) player_log("bluetooth: LE scanning refused (%d)", errno);
    radio_said();
    pthread_mutex_lock(&g_lock);
    g_ready = true;
    pthread_mutex_unlock(&g_lock);
    player_log("bluetooth: the radio is %s, \"%s\"", g_radio == MEGLER_BT_RADIO_ON ? "on" : "off", g_name);
    /* The devices paired before, as the shell says them at its start. */
    paired = bt_disc_retrieve_devices(BT_DISCOVERY_PREKNOWN, &n);
    for (i = 0; paired && i < n; i++) {
        char a[18] = "", name[128] = "";
        bool is = false;
        int t = bt_rdev_get_type(paired[i]);
        if (t != BT_DEVICE_TYPE_LE_PUBLIC && t != BT_DEVICE_TYPE_LE_PRIVATE) continue;
        if (bt_rdev_is_paired(paired[i], &is) != 0 || !is) continue;
        bt_rdev_get_address(paired[i], a);
        bt_rdev_get_friendly_name(paired[i], name, sizeof(name));
        push(MEGLER_BT_EVENT_PAIRED, 0, addr_value(a), t == BT_DEVICE_TYPE_LE_PRIVATE ? MEGLER_BT_ADDRESS_RANDOM : MEGLER_BT_ADDRESS_PUBLIC, 0, 0, 0, 0, NULL, 0,
             name[0] ? name : NULL);
    }
    if (paired) bt_rdev_free_array(paired);
}

static void fail_connect(conn_t *c, int conn, unsigned long long a, const char *why)
{
    player_log("bluetooth %d: no connection: %s", conn, why);
    pthread_mutex_lock(&g_lock);
    if (c) c->pending = 0;
    pthread_mutex_unlock(&g_lock);
    push(MEGLER_BT_EVENT_CONNECTION, conn, a, 0, 133, 0, 0, 0, NULL, 0, NULL);
}

/* The device's services, as the stack knows them, connected all together. */
static void connect_services(int conn, bool may_look)
{
    conn_t *c;
    bt_remote_device_t *r;
    char **svc;
    const char *list[MAX_SERVICES + 1];
    char addr[18];
    unsigned long long a;
    int n = 0, i;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (!c || c->closing) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    snprintf(addr, sizeof(addr), "%s", c->addr_s);
    a = c->addr;
    pthread_mutex_unlock(&g_lock);
    r = bt_rdev_get_le_device(addr);
    if (!r) r = bt_rdev_get_device(addr);
    if (!r) {
        fail_connect(c, conn, a, "the stack does not know the device (not heard by a scan)");
        return;
    }
    svc = bt_rdev_get_services_gatt(r);
    if ((!svc || !svc[0]) && may_look) {
        if (svc) bt_rdev_free_services(svc);
        player_log("bluetooth %d: the device's services looked for", conn);
        if (bt_rdev_refresh_gatt_services_async(r, cb_services_found, (void *)(intptr_t)conn) != 0) fail_connect(c, conn, a, "its services could not be looked for");
        bt_rdev_free(r);
        return;
    }
    bt_rdev_free(r);
    if (!svc || !svc[0]) {
        if (svc) bt_rdev_free_services(svc);
        fail_connect(c, conn, a, "the device has no services the stack knows");
        return;
    }
    pthread_mutex_lock(&g_lock);
    for (i = 0; svc[i] && n < MAX_SERVICES; i++, n++) {
        snprintf(c->svc[n], sizeof(c->svc[0]), "%s", svc[i]);
        c->inst[n] = -1;
        list[n] = c->svc[n];
    }
    list[n] = NULL;
    c->nsvc = n;
    c->pending = n;
    pthread_mutex_unlock(&g_lock);
    bt_rdev_free_services(svc);
    player_log("bluetooth %d: connecting %d services of %s", conn, n, addr);
    if (bt_gatt_connect_services(addr, list, NULL, NULL, (void *)(intptr_t)conn) != 0) fail_connect(c, conn, a, "bt_gatt_connect_services refused");
}

static void connected(int conn)
{
    conn_t *c;
    int inst[MAX_SERVICES], n = 0, i;
    unsigned long long a = 0;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && !c->closing)
        for (i = 0; i < c->nsvc; i++)
            if (c->inst[i] >= 0) inst[n++] = c->inst[i];
    if (c) a = c->addr;
    if (c && n) c->connected = true;
    pthread_mutex_unlock(&g_lock);
    if (!c || c->closing) return;
    if (!n) {
        fail_connect(c, conn, a, "none of its services connected");
        return;
    }
    for (i = 0; i < n; i++) bt_gatt_reg_notifications(inst[i], cb_notify);
    push(MEGLER_BT_EVENT_CONNECTION, conn, a, 0, 0, 0, 1, 0, NULL, 0, NULL);
}

static void add_ref(conn_t *c, int handle, int instance, int chr, bool cccd)
{
    if (c->nrefs >= MAX_HANDLES || ref_of(c, handle)) return;
    c->refs[c->nrefs].handle = (uint16_t)handle, c->refs[c->nrefs].instance = instance, c->refs[c->nrefs].chr = chr, c->refs[c->nrefs].cccd = cccd;
    c->nrefs++;
}

static void discover(int conn)
{
    conn_t *c;
    char svc[MAX_SERVICES][BT_GATT_UUID_STRING_LENGTH];
    int inst[MAX_SERVICES], ns = 0, i, j, k, count = 0, synthetic = 0xff00;
    megler_bluetooth_attribute *at = (megler_bluetooth_attribute *)calloc(MAX_HANDLES, sizeof(*at));
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && c->connected)
        for (i = 0; i < c->nsvc; i++)
            if (c->inst[i] >= 0) {
                snprintf(svc[ns], sizeof(svc[0]), "%s", c->svc[i]);
                inst[ns++] = c->inst[i];
            }
    if (c) c->nrefs = c->nchars = 0;
    pthread_mutex_unlock(&g_lock);
    if (!c || !at || !ns) {
        push(MEGLER_BT_EVENT_SERVICES, conn, 0, 0, 257, 0, 0, 0, NULL, 0, NULL);
        free(at);
        return;
    }
    for (i = 0; i < ns && count < MAX_HANDLES; i++) {
        int nc = bt_gatt_characteristics_count(inst[i]), ni = bt_gatt_included_services_count(inst[i]), first = 0xffff, sidx;
        bt_gatt_characteristic_t *chars = nc > 0 ? (bt_gatt_characteristic_t *)calloc((size_t)nc, sizeof(*chars)) : NULL;
        bt_gatt_included_service_t *inc = ni > 0 ? (bt_gatt_included_service_t *)calloc((size_t)ni, sizeof(*inc)) : NULL;
        if (chars) nc = bt_gatt_characteristics(inst[i], chars, (uint16_t)nc);
        else nc = 0;
        if (inc) ni = bt_gatt_included_services(inst[i], inc, (uint16_t)ni);
        else ni = 0;
        if (nc < 0) nc = 0;
        if (ni < 0) ni = 0;
        for (j = 0; j < nc; j++)
            if (chars[j].handle && chars[j].handle < first) first = chars[j].handle;
        sidx = count++;
        at[sidx].kind = MEGLER_BT_ATTR_SERVICE;
        at[sidx].handle = first != 0xffff && first > 1 ? first - 1 : synthetic++;
        uuid_bytes(svc[i], at[sidx].uuid);
        for (j = 0; j < ni && count < MAX_HANDLES; j++) {
            at[count].kind = MEGLER_BT_ATTR_INCLUDED;
            at[count].handle = inc[j].start_handle ? inc[j].start_handle : inc[j].handle;
            uuid_bytes(inc[j].uuid, at[count].uuid);
            count++;
        }
        for (j = 0; j < nc && count < MAX_HANDLES; j++) {
            int nd = bt_gatt_descriptors_count(inst[i], &chars[j]), cidx;
            bt_gatt_descriptor_t *d = nd > 0 ? (bt_gatt_descriptor_t *)calloc((size_t)nd, sizeof(*d)) : NULL;
            if (d) nd = bt_gatt_descriptors(inst[i], &chars[j], d, (uint16_t)nd);
            else nd = 0;
            if (nd < 0) nd = 0;
            at[count].kind = MEGLER_BT_ATTR_CHARACTERISTIC;
            at[count].handle = chars[j].value_handle;
            at[count].properties = chars[j].properties;
            uuid_bytes(chars[j].uuid, at[count].uuid);
            count++;
            pthread_mutex_lock(&g_lock);
            cidx = c->nchars < MAX_CHARS ? c->nchars++ : -1;
            if (cidx >= 0) {
                c->chars[cidx] = chars[j];
                c->char_inst[cidx] = inst[i];
            }
            add_ref(c, chars[j].value_handle, inst[i], cidx, false);
            for (k = 0; k < nd; k++) add_ref(c, d[k].handle, inst[i], cidx, is_cccd(d[k].uuid));
            pthread_mutex_unlock(&g_lock);
            for (k = 0; k < nd && count < MAX_HANDLES; k++) {
                at[count].kind = MEGLER_BT_ATTR_DESCRIPTOR;
                at[count].handle = d[k].handle;
                uuid_bytes(d[k].uuid, at[count].uuid);
                count++;
            }
            free(d);
        }
        free(chars);
        free(inc);
    }
    player_log("bluetooth %d: %d services, %d attributes in all", conn, ns, count);
    {
        megler_bluetooth_event e;
        memset(&e, 0, sizeof(e));
        e.kind = MEGLER_BT_EVENT_SERVICES, e.conn = conn, e.attributes = at, e.count = count;
        megler_bluetooth_push(&e);
    }
    free(at);
}

static void do_read(int conn, int handle)
{
    conn_t *c;
    handle_ref *r;
    int instance = -1, offset = 0;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && c->connected && (r = ref_of(c, handle)) != NULL) instance = r->instance;
    if (c) offset = c->read_size;
    pthread_mutex_unlock(&g_lock);
    if (instance < 0 || bt_gatt_read_value_async(instance, (uint16_t)handle, (uint16_t)offset, cb_read, (void *)(intptr_t)conn) != 0) {
        pthread_mutex_lock(&g_lock);
        if (c) {
            free(c->reading);
            c->reading = NULL;
            c->read_size = 0;
        }
        pthread_mutex_unlock(&g_lock);
        push(MEGLER_BT_EVENT_READ, conn, 0, 0, instance < 0 ? 1 /* invalid handle */ : 257, handle, 0, 0, NULL, 0, NULL);
    }
}

static void do_write(int conn, int handle, int type, const unsigned char *data, int size)
{
    conn_t *c;
    handle_ref *r;
    int instance = -1, rc, chr = -1;
    bool cccd = false;
    bt_gatt_characteristic_t ch;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && c->connected && (r = ref_of(c, handle)) != NULL) {
        instance = r->instance;
        cccd = r->cccd;
        chr = r->chr;
        if (chr >= 0) ch = c->chars[chr];
    }
    pthread_mutex_unlock(&g_lock);
    if (instance < 0) {
        push(MEGLER_BT_EVENT_WRITTEN, conn, 0, 0, 1, handle, 0, 0, NULL, 0, NULL);
        return;
    }
    if (cccd && chr >= 0) {
        /* The subscription: BB10 writes the descriptor itself and sends the notifications to the instance. */
        int v = size > 0 ? data[0] : 0;
        rc = bt_gatt_enable_notify(instance, &ch, (v & 1) ? 1 : 0);
        if (ch.properties & BT_GATT_CHARACTERISTIC_PROP_INDICATE) {
            int rc2 = bt_gatt_enable_indicate(instance, &ch, (v & 2) ? 1 : 0);
            if (v & 2) rc = rc2;
        }
        player_log("bluetooth %d: %s of handle %d %s", conn, v & 2 ? "indications" : v & 1 ? "notifications" : "no subscription", ch.value_handle, rc == 0 ? "set" : "refused");
        push(MEGLER_BT_EVENT_WRITTEN, conn, 0, 0, rc == 0 ? 0 : 257, handle, 0, 0, NULL, 0, NULL);
        return;
    }
    if (type == MEGLER_BT_WRITE_REQUEST) {
        if (bt_gatt_write_value_async(instance, (uint16_t)handle, 0, data, size, cb_written, (void *)(intptr_t)conn) != 0)
            push(MEGLER_BT_EVENT_WRITTEN, conn, 0, 0, 257, handle, 0, 0, NULL, 0, NULL);
        return;
    }
    rc = bt_gatt_write_value_noresp(instance, (uint16_t)handle, 0, data, size);
    push(MEGLER_BT_EVENT_WRITTEN, conn, 0, 0, rc < 0 ? 257 : 0, handle, 0, 0, NULL, 0, NULL);
}

static void do_disconnect(int conn)
{
    conn_t *c;
    int inst[MAX_SERVICES], n = 0, i;
    unsigned long long a = 0;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c) {
        c->closing = true;
        a = c->addr;
        for (i = 0; i < c->nsvc; i++)
            if (c->inst[i] >= 0) inst[n++] = c->inst[i];
    }
    pthread_mutex_unlock(&g_lock);
    for (i = 0; i < n; i++) bt_gatt_disconnect_instance(inst[i]);
    pthread_mutex_lock(&g_lock);
    if (c) {
        free(c->reading);
        memset(c, 0, sizeof(*c));
    }
    pthread_mutex_unlock(&g_lock);
    if (c) push(MEGLER_BT_EVENT_CONNECTION, conn, a, 0, 0, 0, 0, 0, NULL, 0, NULL);
}

static int first_instance(int conn)
{
    conn_t *c;
    int i, r = -1;
    pthread_mutex_lock(&g_lock);
    c = conn_of(conn);
    if (c && c->connected)
        for (i = 0; i < c->nsvc && r < 0; i++) r = c->inst[i];
    pthread_mutex_unlock(&g_lock);
    return r;
}

static void run_job(job *j)
{
    char a[18];
    switch (j->kind) {
    case J_STATE:
        if (j->value) radio_said();
        break;
    case J_SCAN:
        if (j->value == MEGLER_BT_SCAN_OFF) {
            bt_le_remove_scan_device(BT_LE_BDADDR_ANY);
            player_log("bluetooth: scan stopped");
        } else {
            bt_le_set_scan_params(0x50, 0x30, j->value == MEGLER_BT_SCAN_ACTIVE ? BT_LE_ADVERT_SCAN_ACTIVE : BT_LE_ADVERT_SCAN_PASSIVE);
            if (bt_le_add_scan_device(BT_LE_BDADDR_ANY, NULL) != 0 && errno != EALREADY && errno != EBUSY) {
                player_log("bluetooth: the scan did not start (%d)", errno);
                push(MEGLER_BT_EVENT_SCAN_FAILED, 0, 0, 0, 3 /* SCAN_FAILED_INTERNAL_ERROR */, 0, 0, 0, NULL, 0, NULL);
            } else {
                player_log("bluetooth: %s scan", j->value == MEGLER_BT_SCAN_ACTIVE ? "an active" : "a passive");
            }
        }
        break;
    case J_CONNECT:
        connect_services(j->conn, true);
        break;
    case J_SERVICES_KNOWN:
        connect_services(j->conn, false);
        break;
    case J_CONNECTED:
        connected(j->conn);
        break;
    case J_DISCONNECT:
        do_disconnect(j->conn);
        break;
    case J_DISCOVER:
        discover(j->conn);
        break;
    case J_READ:
        pthread_mutex_lock(&g_lock);
        {
            conn_t *c = conn_of(j->conn);
            if (c) {
                free(c->reading);
                c->reading = NULL;
                c->read_size = 0;
            }
        }
        pthread_mutex_unlock(&g_lock);
        do_read(j->conn, j->handle);
        break;
    case J_READ_MORE:
        do_read(j->conn, j->handle);
        break;
    case J_WRITE:
        do_write(j->conn, j->handle, j->type, j->data, j->size);
        break;
    case J_MTU: {
        int inst = first_instance(j->conn), m = inst >= 0 ? bt_gatt_get_mtu(inst) : -1;
        if (m <= 0) m = 23;
        push(MEGLER_BT_EVENT_MTU, j->conn, 0, 0, 0, 0, m < j->value ? m : j->value, 0, NULL, 0, NULL);
        break;
    }
    case J_RSSI: {
        conn_t *c;
        bt_remote_device_t *r;
        int rssi = -100, rc = -1;
        pthread_mutex_lock(&g_lock);
        c = conn_of(j->conn);
        if (c) snprintf(a, sizeof(a), "%s", c->addr_s);
        pthread_mutex_unlock(&g_lock);
        if (c && (r = bt_rdev_get_le_device(a)) != NULL) {
            rc = bt_rdev_get_current_rssi(r, &rssi);
            bt_rdev_free(r);
        }
        push(MEGLER_BT_EVENT_RSSI, j->conn, 0, 0, rc == 0 ? 0 : 257, 0, rssi, 0, NULL, 0, NULL);
        break;
    }
    case J_BOND: {
        bt_remote_device_t *r;
        addr_text(j->addr, a);
        r = bt_rdev_get_le_device(a);
        if (!r) r = bt_rdev_get_device(a);
        if (!r) {
            push(MEGLER_BT_EVENT_BOND, 0, j->addr, j->type, 1, 0, MEGLER_BT_BOND_NONE, 0, NULL, 0, NULL);
            break;
        }
        if (j->value) {
            push(MEGLER_BT_EVENT_BOND, 0, j->addr, j->type, 0, 0, MEGLER_BT_BOND_BONDING, 0, NULL, 0, NULL);
            if (bt_rdev_pair_async(r, cb_paired, (void *)(uintptr_t)j->addr) != 0) cb_paired((void *)(uintptr_t)j->addr, 1);
        } else if (bt_rdev_delete_async(r, cb_unpaired, (void *)(uintptr_t)j->addr) != 0) {
            player_log("bluetooth: the pairing with %s not removed (%d)", a, errno);
        }
        bt_rdev_free(r);
        break;
    }
    case J_SETTINGS: {
        char *err = NULL;
        player_log("bluetooth: the phone's settings (%s)", navigator_invoke("settings://bluetooth", &err) == BPS_SUCCESS ? "shown" : err ? err : "not shown");
        bps_free(err);
        break;
    }
    case J_POWER:
        player_log("bluetooth: the app turns the radio %s", j->value ? "on" : "off");
        if (bt_ldev_set_power(j->value != 0) != 0 && errno != EAGAIN) player_log("bluetooth: the radio was not turned (%d)", errno);
        radio_said();
        break;
    }
}

static void *bt_main(void *arg)
{
    (void)arg;
    bps_initialize();          /* (the settings' navigator_invoke is this thread's) */
    start_up();
    for (;;) {
        job *j;
        pthread_mutex_lock(&g_jobs_lock);
        while (!g_first) pthread_cond_wait(&g_jobs_cond, &g_jobs_lock);
        j = g_first;
        g_first = j->next;
        if (!g_first) g_last = NULL;
        pthread_mutex_unlock(&g_jobs_lock);
        run_job(j);
        free(j->data);
        free(j);
    }
    return NULL;
}

static void start_once(void)
{
    pthread_t t;
    pthread_mutex_lock(&g_lock);
    if (g_started) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    g_started = true;
    pthread_mutex_unlock(&g_lock);
    if (pthread_create(&t, NULL, bt_main, NULL) == 0) pthread_detach(t);
}

/* ------------------------------------------------------------------------------------------------- the host */

static int MEGLER_CB b_state(void *user, char *name, int size)
{
    int i, r;
    (void)user;
    start_once();
    /* (asked when the app first wants Bluetooth: it may wait until the stack has been looked at, two seconds at most) */
    for (i = 0; i < 40; i++) {
        bool ready;
        pthread_mutex_lock(&g_lock);
        ready = g_ready;
        pthread_mutex_unlock(&g_lock);
        if (ready) break;
        usleep(50000);
    }
    pthread_mutex_lock(&g_lock);
    r = g_radio;
    if (name && size > 0) snprintf(name, (size_t)size, "%s", g_name);
    pthread_mutex_unlock(&g_lock);
    return r;
}

static void MEGLER_CB b_scan(void *user, int mode)
{
    (void)user;
    start_once();
    enqueue(J_SCAN, 0, 0, mode, 0, 0, NULL, 0);
}

static void MEGLER_CB b_connect(void *user, int conn, unsigned long long address, int address_type, bool auto_connect)
{
    int i;
    (void)user;
    start_once();
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < MAX_CONNS; i++)
        if (!g_conns[i].used) break;
    if (i < MAX_CONNS) {
        memset(&g_conns[i], 0, sizeof(g_conns[i]));
        g_conns[i].used = true;
        g_conns[i].conn = conn;
        g_conns[i].addr = address;
        g_conns[i].addr_type = address_type;
        g_conns[i].auto_connect = auto_connect;
        addr_text(address, g_conns[i].addr_s);
    }
    pthread_mutex_unlock(&g_lock);
    if (i == MAX_CONNS) {
        push(MEGLER_BT_EVENT_CONNECTION, conn, address, address_type, 257, 0, 0, 0, NULL, 0, NULL);
        return;
    }
    enqueue(J_CONNECT, conn, address, 0, 0, 0, NULL, 0);
}

static void MEGLER_CB b_disconnect(void *user, int conn) { (void)user; enqueue(J_DISCONNECT, conn, 0, 0, 0, 0, NULL, 0); }
static void MEGLER_CB b_discover(void *user, int conn) { (void)user; enqueue(J_DISCOVER, conn, 0, 0, 0, 0, NULL, 0); }
static void MEGLER_CB b_read(void *user, int conn, int handle) { (void)user; enqueue(J_READ, conn, 0, 0, handle, 0, NULL, 0); }

static void MEGLER_CB b_write(void *user, int conn, int handle, const unsigned char *data, int size, int type)
{
    (void)user;
    enqueue(J_WRITE, conn, 0, 0, handle, type, data, size);
}

static void MEGLER_CB b_mtu(void *user, int conn, int mtu) { (void)user; enqueue(J_MTU, conn, 0, mtu, 0, 0, NULL, 0); }
static void MEGLER_CB b_rssi(void *user, int conn) { (void)user; enqueue(J_RSSI, conn, 0, 0, 0, 0, NULL, 0); }

static void MEGLER_CB b_bond(void *user, unsigned long long address, int address_type, bool create)
{
    (void)user;
    start_once();
    enqueue(J_BOND, 0, address, create ? 1 : 0, 0, address_type, NULL, 0);
}

/* BB10 asks the user for a PIN or a confirmation itself, in its own dialog: there is nothing to answer for it. */
static void MEGLER_CB b_pairing_reply(void *user, unsigned long long address, int answer, const char *pin)
{
    (void)user, (void)address, (void)answer, (void)pin;
}

static void MEGLER_CB b_settings(void *user) { (void)user; start_once(); enqueue(J_SETTINGS, 0, 0, 0, 0, 0, NULL, 0); }
static void MEGLER_CB b_power(void *user, bool on) { (void)user; start_once(); enqueue(J_POWER, 0, 0, on ? 1 : 0, 0, 0, NULL, 0); }

megler_bluetooth_host player_bluetooth_host(void)
{
    megler_bluetooth_host h;
    memset(&h, 0, sizeof(h));
    h.state = b_state;
    h.scan = b_scan;
    h.connect = b_connect;
    h.disconnect = b_disconnect;
    h.discover = b_discover;
    h.read = b_read;
    h.write = b_write;
    h.mtu = b_mtu;
    h.rssi = b_rssi;
    h.bond = b_bond;
    h.pairing_reply = b_pairing_reply;
    h.settings = b_settings;
    h.power = b_power;
    return h;
}
