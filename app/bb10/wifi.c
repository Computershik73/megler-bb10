/*
 * Megler on BlackBerry 10: the phone's Wi-Fi for an app's WifiManager (megler_wifi_host), by BB10's Wi-Fi service
 * (wifi/wifi_service.h, the access_wifi_public permission every BAR Megler makes asks for): whether the radio is on, the
 * network the phone is connected to, what the last scan heard (and with it Google's network location, which finds the
 * phone from the access points), the networks the user saved, and the radio turned on or off. Joining a network is the
 * phone's Settings' own here: BB10 lets an app add only a hotspot aggregator's profiles.
 */
#include "player.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <wifi/wifi_service.h>

static int channel_mhz(int ch)
{
    if (ch <= 0) return 0;
    if (ch == 14) return 2484;
    if (ch < 14) return 2407 + 5 * ch;
    return 5000 + 5 * ch;
}

static unsigned long long bssid_of(const uint8_t *b)
{
    unsigned long long v = 0;
    int i;
    for (i = 0; i < WIFI_BSSID_ADDR_LEN; i++) v = v << 8 | b[i];
    return v;
}

static int security_of(wifi_key_management_t km, uint32_t flags)
{
    if (flags & (WIFI_NETWORK_FLAGS_WPA2_ENTERPRISE)) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA, MEGLER_WIFI_CIPHER_CCMP);
    if (flags & (WIFI_NETWORK_FLAGS_WPA_ENTERPRISE)) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_WPA, MEGLER_WIFI_CIPHER_TKIP);
    if (flags & WIFI_NETWORK_FLAGS_WPA2_PERSONAL) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA_PSK, MEGLER_WIFI_CIPHER_CCMP);
    if (flags & WIFI_NETWORK_FLAGS_WPA_PERSONAL) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_WPA_PSK, MEGLER_WIFI_CIPHER_TKIP);
    if (km == WIFI_KEY_MANAGEMENT_WEP) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_SHARED_KEY, MEGLER_WIFI_CIPHER_WEP);
    if (km == WIFI_KEY_MANAGEMENT_WPA) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA_PSK, MEGLER_WIFI_CIPHER_CCMP);
    return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_OPEN, MEGLER_WIFI_CIPHER_NONE);
}

static int MEGLER_CB w_state(void *user, bool ask)
{
    wifi_status_t st;
    static int said = -1;
    int r;
    (void)user;
    (void)ask;
    if (wifi_get_status(&st) != WIFI_SUCCESS) r = errno == EPERM || errno == EACCES ? MEGLER_WIFI_DENIED : MEGLER_WIFI_UNKNOWN;
    else r = st == WIFI_STATUS_RADIO_OFF ? MEGLER_WIFI_OFF : MEGLER_WIFI_ON;
    if (r != said) player_log("wifi: %s", r == MEGLER_WIFI_ON ? "on" : r == MEGLER_WIFI_OFF ? "off" : r == MEGLER_WIFI_DENIED ? "not let (access_wifi_public)" : "not known");
    said = r;
    return r;
}

/* What the last scan heard; `want` set: only that access point, into out[0]. */
static int heard(megler_wifi_network *out, int max, unsigned long long want)
{
    wifi_scan_results_t *res = NULL;
    wifi_scan_report_t report;
    int n = 0, i, got = 0;
    if (wifi_get_scan_results(&res, &report, &n) != WIFI_SUCCESS || !res) return -1;
    for (i = 0; i < n && got < max; i++) {
        megler_wifi_network *w = &out[got];
        char ssid[WIFI_MAX_SSID_BUFFER_LEN];
        uint8_t b[WIFI_BSSID_ADDR_LEN];
        int freq = 0, level = 0;
        wifi_key_management_t km = WIFI_KEY_MANAGEMENT_NONE;
        uint32_t flags = 0;
        if (wifi_get_scan_result_bssid(res, i, b) != WIFI_SUCCESS) continue;
        if (want && bssid_of(b) != want) continue;
        memset(w, 0, sizeof(*w));
        w->bssid = bssid_of(b);
        memset(ssid, 0, sizeof(ssid));
        if (wifi_get_scan_result_ssid(res, i, ssid) == WIFI_SUCCESS) {
            w->ssid_size = (int)strnlen(ssid, 32);
            memcpy(w->ssid, ssid, (size_t)w->ssid_size);
        }
        wifi_get_scan_result_freq(res, i, &freq);
        wifi_get_scan_result_signal_level(res, i, &level);
        wifi_get_scan_result_flags(res, i, &km, &flags);
        w->frequency_mhz = freq;
        w->rssi_dbm = level;
        w->security = security_of(km, flags);
        w->phy = freq >= 5000 ? MEGLER_WIFI_PHY_OFDM : MEGLER_WIFI_PHY_ERP;
        w->adhoc = (flags & WIFI_NETWORK_FLAGS_ESS) ? 0 : (flags & WIFI_NETWORK_FLAGS_P2P) ? 1 : 0;
        got++;
    }
    wifi_free_scan_results(res);
    return got;
}

/*
 * BB10 lets an app read the Wi-Fi service's last scan, never ask for one: a scan made for the connection may hold the one
 * access point it looked for (on the Leap, 2026-12-17: one network of several). So what the scans heard is kept two
 * minutes, each access point as it was heard last, as Android's scan results are what recent scans heard.
 */
#define KEPT_MAX 64
#define KEPT_NS (120LL * 1000000000LL)
static megler_wifi_network g_kept[KEPT_MAX];
static long long g_kept_at[KEPT_MAX];
static int g_kept_n;

static int MEGLER_CB w_scan(void *user, megler_wifi_network *out, int max, long long *time_ns)
{
    megler_wifi_network now_heard[KEPT_MAX];
    int n, i, j, got = 0;
    struct timespec now;
    long long t;
    if (w_state(user, false) != MEGLER_WIFI_ON) return -1;
    n = heard(now_heard, KEPT_MAX, 0);
    clock_gettime(CLOCK_REALTIME, &now);
    t = (long long)now.tv_sec * 1000000000LL + now.tv_nsec;
    for (i = 0; i < n; i++) {
        for (j = 0; j < g_kept_n; j++)
            if (g_kept[j].bssid == now_heard[i].bssid) break;
        if (j == g_kept_n) {
            if (g_kept_n < KEPT_MAX) g_kept_n++;
            else {
                int oldest = 0;
                for (j = 1; j < KEPT_MAX; j++)
                    if (g_kept_at[j] < g_kept_at[oldest]) oldest = j;
                j = oldest;
            }
        }
        g_kept[j] = now_heard[i];
        g_kept_at[j] = t;
    }
    for (j = 0; j < g_kept_n && got < max; j++)
        if (t - g_kept_at[j] <= KEPT_NS) out[got++] = g_kept[j];
    if (time_ns) *time_ns = t;
    return n < 0 && !got ? -1 : got;
}

static bool MEGLER_CB w_connection(void *user, megler_wifi_network *out)
{
    wifi_station_connection_state_t st;
    char ssid[WIFI_MAX_SSID_BUFFER_LEN];
    uint8_t b[WIFI_BSSID_ADDR_LEN];
    int ch = 0;
    megler_wifi_network seen;
    (void)user;
    if (wifi_station_connection_get_state(&st) != WIFI_SUCCESS || st != WIFI_STATION_CONNECTED) return false;
    memset(out, 0, sizeof(*out));
    memset(ssid, 0, sizeof(ssid));
    if (wifi_station_connection_get_ssid(ssid) == WIFI_SUCCESS) {
        out->ssid_size = (int)strnlen(ssid, 32);
        memcpy(out->ssid, ssid, (size_t)out->ssid_size);
    }
    if (wifi_station_connection_get_bssid(b) == WIFI_SUCCESS) out->bssid = bssid_of(b);
    if (wifi_station_connection_get_channel(&ch) == WIFI_SUCCESS) out->frequency_mhz = channel_mhz(ch);
    out->rssi_dbm = -60;
    out->security = MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA_PSK, MEGLER_WIFI_CIPHER_CCMP);
    out->phy = out->frequency_mhz >= 5000 ? MEGLER_WIFI_PHY_OFDM : MEGLER_WIFI_PHY_ERP;
    if (out->bssid && heard(&seen, 1, out->bssid) == 1) {
        out->rssi_dbm = seen.rssi_dbm;
        out->security = seen.security;
        if (!out->frequency_mhz) out->frequency_mhz = seen.frequency_mhz;
    }
    return true;
}

static bool MEGLER_CB w_power(void *user, bool on)
{
    (void)user;
    player_log("wifi: the app turns the radio %s", on ? "on" : "off");
    return wifi_set_sta_power(on) == WIFI_SUCCESS;
}

static int MEGLER_CB w_known(void *user, char *out, int size)
{
    wifi_user_profile_list_t *p = NULL;
    int n = 0, i, used = 0;
    (void)user;
    if (size > 0) out[0] = 0;
    if (wifi_get_user_profiles(&p, &n) != WIFI_SUCCESS || !p) return -1;
    for (i = 0; i < n; i++) {
        char ssid[WIFI_MAX_SSID_BUFFER_LEN];
        wifi_security_type_t sec = WIFI_SECURITY_TYPE_OPEN;
        const char *kind;
        int w;
        memset(ssid, 0, sizeof(ssid));
        if (wifi_get_user_profile_ssid(p, i, ssid) != WIFI_SUCCESS) continue;
        wifi_get_user_profile_security(p, i, &sec);
        kind = sec == WIFI_SECURITY_TYPE_OPEN ? "open" : sec == WIFI_SECURITY_TYPE_WEP ? "wep" : sec == WIFI_SECURITY_TYPE_PSK ? "psk" : "eap";
        w = snprintf(out + used, size > used ? (size_t)(size - used) : 0, "%s\t%s\n", kind, ssid);
        if (w < 0 || used + w >= size) break;
        used += w;
    }
    wifi_free_user_profiles(&p);
    return n;
}

megler_wifi_host player_wifi_host(void)
{
    megler_wifi_host h;
    memset(&h, 0, sizeof(h));
    h.state = w_state;
    h.scan = w_scan;
    h.connection = w_connection;
    h.power = w_power;
    h.known = w_known;
    return h;
}
