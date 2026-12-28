#include "wifi_manager.h"
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <esp_random.h>
#include <string.h>
#include "../config.h"
#include "../core/log.h"

namespace wifi {

static const char* KEY_SSID = "wssid";
static const char* KEY_PASS = "wpass";
static const char* KEY_APPASS = "appass";
static const uint32_t CONNECT_TIMEOUT_MS = 15000;
static const uint32_t RETRY_MIN_MS = 15000, RETRY_MAX_MS = 300000;

static Status       s_st = {};
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static char     s_ssid[33] = "", s_pass[65] = "";
static StaState s_sta = STA_OFF;
static uint32_t s_t0 = 0, s_nextAt = 0, s_lastTick = 0;
static uint8_t  s_failures = 0;

static void ipToStr(const IPAddress& ip, char* out, size_t n) {
    snprintf(out, n, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

/* Clave del AP: 10 caracteres sin ambiguos (0/O, 1/l/I). esp_random() da
 * entropía real con la radio encendida, por eso se llama tras WiFi.mode(). */
static void loadOrCreateApPass(char* out) {
    Preferences p;
    out[0] = 0;
    if (p.begin(NVS_NAMESPACE, false)) {
        if (p.isKey(KEY_APPASS)) p.getString(KEY_APPASS, out, 17);
        if (strlen(out) < 8) {
            static const char ABC[] = "abcdefghjkmnpqrstuvwxyz23456789";
            for (int i = 0; i < 10; i++) out[i] = ABC[esp_random() % (sizeof(ABC) - 1)];
            out[10] = 0;
            p.putString(KEY_APPASS, out);
            LOG_I("WiFi: clave nueva del punto de acceso generada");
        }
        p.end();
    }
    if (strlen(out) < 8) strcpy(out, "s3touch-2026");   /* NVS caída: clave fija documentada */
}

static void startConnect() {
    WiFi.begin(s_ssid, s_pass);
    s_sta = STA_CONNECTING;
    s_t0 = millis();
    LOG_I("WiFi: conectando a '%s'", s_ssid);
}

static void publish() {
    Status st = {};
    st.apOn = true;
    snprintf(st.apSsid, sizeof(st.apSsid), "%s", s_st.apSsid);
    snprintf(st.apPass, sizeof(st.apPass), "%s", s_st.apPass);
    ipToStr(WiFi.softAPIP(), st.apIp, sizeof(st.apIp));
    st.apClients = (uint8_t)WiFi.softAPgetStationNum();
    st.sta = s_sta;
    snprintf(st.staSsid, sizeof(st.staSsid), "%s", s_ssid);
    if (s_sta == STA_CONNECTED) {
        ipToStr(WiFi.localIP(), st.staIp, sizeof(st.staIp));
        st.rssi = (int8_t)WiFi.RSSI();
    }
    if (s_sta == STA_WAITING) st.retryInS = (s_nextAt - millis()) / 1000;
    portENTER_CRITICAL(&s_mux);
    s_st = st;
    portEXIT_CRITICAL(&s_mux);
}

void begin() {
    WiFi.persistent(false);             /* las credenciales las guarda este módulo */
    WiFi.setAutoReconnect(false);       /* reintentos con espera propia (tick) */
    WiFi.mode(WIFI_AP_STA);
    /* Sin ahorro de energía: el modo por defecto duerme la radio entre
     * balizas y añade cientos de ms a cada mensaje (medido: 0,5-4,7 s por
     * archivo web). El equipo va enchufado al USB, el consumo no manda. */
    WiFi.setSleep(false);

    uint64_t mac = ESP.getEfuseMac();
    snprintf(s_st.apSsid, sizeof(s_st.apSsid), "S3-Touch-%02X%02X",
             (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
    loadOrCreateApPass(s_st.apPass);
    bool ap = WiFi.softAP(s_st.apSsid, s_st.apPass, 6, 0, 4);
    char ip[16];
    ipToStr(WiFi.softAPIP(), ip, sizeof(ip));
    if (ap) LOG_I("WiFi: punto de acceso '%s' en %s", s_st.apSsid, ip);
    else    LOG_E("WiFi: no se pudo crear el punto de acceso");

    if (MDNS.begin("s3touch")) { MDNS.addService("http", "tcp", 80); LOG_I("mDNS: http://s3touch.local"); }
    else LOG_W("mDNS no disponible");

    Preferences p;
    if (p.begin(NVS_NAMESPACE, true)) {
        if (p.isKey(KEY_SSID)) p.getString(KEY_SSID, s_ssid, sizeof(s_ssid));
        if (p.isKey(KEY_PASS)) p.getString(KEY_PASS, s_pass, sizeof(s_pass));
        p.end();
    }
    if (s_ssid[0]) startConnect();
    publish();
}

void tick() {
    uint32_t now = millis();
    if (now - s_lastTick < 500) return;
    s_lastTick = now;
    wl_status_t w = WiFi.status();
    switch (s_sta) {
        case STA_CONNECTING:
            if (w == WL_CONNECTED) {
                s_sta = STA_CONNECTED;
                s_failures = 0;
                char ip[16];
                ipToStr(WiFi.localIP(), ip, sizeof(ip));
                LOG_I("WiFi: conectado a '%s', IP %s, %d dBm", s_ssid, ip, (int)WiFi.RSSI());
            } else if (now - s_t0 >= CONNECT_TIMEOUT_MS) {
                WiFi.disconnect(false, false);
                if (s_failures < 8) s_failures++;
                uint32_t wait = RETRY_MIN_MS << (s_failures - 1);
                if (wait > RETRY_MAX_MS) wait = RETRY_MAX_MS;
                s_nextAt = now + wait;
                s_sta = STA_WAITING;
                LOG_W("WiFi: '%s' no responde (estado %d); reintento en %lu s", s_ssid, (int)w,
                      (unsigned long)(wait / 1000));
            }
            break;
        case STA_CONNECTED:
            if (w != WL_CONNECTED) { LOG_W("WiFi: conexion con '%s' perdida", s_ssid); startConnect(); }
            break;
        case STA_WAITING:
            if ((int32_t)(now - s_nextAt) >= 0) startConnect();
            break;
        default:
            break;
    }
    publish();
}

Status status() {
    portENTER_CRITICAL(&s_mux);
    Status st = s_st;
    portEXIT_CRITICAL(&s_mux);
    return st;
}

const char* staStateName(StaState s) {
    switch (s) {
        case STA_CONNECTING: return "conectando";
        case STA_CONNECTED:  return "conectado";
        case STA_WAITING:    return "reintentando";
        default:             return "sin configurar";
    }
}

bool setCredentials(const char* ssid, const char* pass) {
    size_t ls = ssid ? strlen(ssid) : 0, lp = pass ? strlen(pass) : 0;
    if (ls < 1 || ls > 32 || (lp != 0 && (lp < 8 || lp > 63))) return false;
    snprintf(s_ssid, sizeof(s_ssid), "%s", ssid);
    snprintf(s_pass, sizeof(s_pass), "%s", pass ? pass : "");
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) {
        p.putString(KEY_SSID, s_ssid);
        p.putString(KEY_PASS, s_pass);
        p.end();
    }
    if (s_sta != STA_OFF) WiFi.disconnect(false, false);
    s_failures = 0;
    startConnect();
    publish();
    return true;
}

void forget() {
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) { p.remove(KEY_SSID); p.remove(KEY_PASS); p.end(); }
    WiFi.disconnect(false, false);
    s_ssid[0] = s_pass[0] = 0;
    s_sta = STA_OFF;
    LOG_I("WiFi: red del usuario olvidada; queda solo el punto de acceso");
    publish();
}

} /* namespace wifi */
