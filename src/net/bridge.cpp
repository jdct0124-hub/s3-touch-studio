#include "bridge.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_http_server.h>
#include <freertos/message_buffer.h>
#include <string.h>
#include "web_server.h"
#include "wifi_manager.h"
#include "../config.h"
#include "../core/events.h"
#include "../core/log.h"
#include "../core/psram.h"
#include "../core/resetinfo.h"
#include "../draw/engine.h"
#include "../hal/touch.h"
#include "../hid/ble_link.h"
#include "../hid/hid.h"
#include "../hid/usb_link.h"
#include "../ui/theme.h"

namespace bridge {

/* ── Recursos ── */
static const size_t MB_BYTES = 12 * 1024;        /* ~400 eventos de trazo   */
static const size_t FRAME_CAP = 8 * 1024;
static const size_t PRE_CAP = MB_BYTES + MB_BYTES / 4;
static const uint32_t BATCH_MS = 15, STAT_MS = 2000;

static uint8_t              s_mbStorage[MB_BYTES + 1];
static StaticMessageBuffer_t s_mbStruct;
static MessageBufferHandle_t s_mb = nullptr;
static QueueHandle_t        s_cmdq = nullptr;
static char                 s_frame[FRAME_CAP];
static size_t               s_len = 0;
static int                  s_count = 0;
static draw::Op*            s_snapOps = nullptr;
static draw::Point*         s_snapPts = nullptr;
static uint8_t*             s_pre = nullptr;      /* cola drenada durante un sync */
static size_t               s_preLen = 0;
static volatile bool        s_overflow = false;
static volatile uint8_t     s_mode = 0;
static Stats                s_stats = {};

/* ── Codificación ── */
static size_t jsonEscape(char* out, size_t cap, const char* s) {
    size_t n = 0;
    for (; *s && n + 7 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = (char)c; }
        else if (c < 0x20) n += snprintf(out + n, cap - n, "\\u%04x", c);
        else out[n++] = (char)c;
    }
    out[n] = 0;
    return n;
}

static int encodeEvent(const events::Event& e, char* m, size_t cap) {
    switch (e.type) {
        case events::DRAW_START:
            return snprintf(m, cap, "{\"t\":\"ds\",\"id\":%u,\"tl\":%u,\"w\":%u,\"c\":\"%06lx\",\"x\":%d,\"y\":%d}",
                            e.stroke, e.tool, e.width, (unsigned long)e.rgb, e.x, e.y);
        case events::DRAW_MOVE:  return snprintf(m, cap, "{\"t\":\"dm\",\"id\":%u,\"x\":%d,\"y\":%d}", e.stroke, e.x, e.y);
        case events::DRAW_END:   return snprintf(m, cap, "{\"t\":\"de\",\"id\":%u}", e.stroke);
        case events::DRAW_CLEAR: return snprintf(m, cap, "{\"t\":\"clr\",\"id\":%u}", e.stroke);
        case events::DRAW_UNDO:  return snprintf(m, cap, "{\"t\":\"undo\"}");
        case events::DRAW_REDO:  return snprintf(m, cap, "{\"t\":\"redo\"}");
        case events::MODE_CHANGE: return snprintf(m, cap, "{\"t\":\"mode\",\"m\":%u}", e.tool);
        case events::KEY_PRESS:
            return snprintf(m, cap, "{\"t\":\"key\",\"k\":%u,\"c\":%d,\"m\":%d}", e.tool, e.x, e.y);
        case events::MOUSE_ACTION: return snprintf(m, cap, "{\"t\":\"ma\",\"a\":%u}", e.tool);
        case events::TOOL_CHANGE:
            return snprintf(m, cap, "{\"t\":\"tool\",\"tl\":%u,\"w\":%u,\"c\":\"%06lx\"}", e.tool, e.width,
                            (unsigned long)e.rgb);
        default: return 0;
    }
}

/* Suscriptor del bus, en la tarea de UI: nunca espera. */
static void onEvent(const events::Event& e) {
    if (e.type == events::MODE_CHANGE) s_mode = e.tool;
    if (web::clientCount() == 0) return;
    char m[128];
    int n = encodeEvent(e, m, sizeof(m));
    if (n <= 0 || n >= (int)sizeof(m)) return;
    if (xMessageBufferSend(s_mb, m, (size_t)n, 0) != (size_t)n) { s_overflow = true; s_stats.dropped++; }
}

/* ── Marcos: cada marco es un array JSON de mensajes ── */
static void fBegin() { s_frame[0] = '['; s_len = 1; s_count = 0; }
static bool fRoom(size_t need) { return s_len + need + 2 < FRAME_CAP; }
static void fOpen() { if (s_count) s_frame[s_len++] = ','; s_count++; }
static void fRaw(const char* p, size_t n) { memcpy(s_frame + s_len, p, n); s_len += n; }
static bool fAdd(const char* m, size_t n) {
    if (!fRoom(n + 1)) return false;
    fOpen();
    fRaw(m, n);
    return true;
}

/* Envía el marco a un cliente (fd >= 0) o a todos los sincronizados. */
static void fSend(int fd) {
    if (!s_count) return;
    s_frame[s_len++] = ']';
    if (fd >= 0) {
        if (web::send(fd, s_frame, s_len)) { s_stats.framesSent++; s_stats.bytesSent += s_len; }
    } else {
        web::ClientInfo cl[web::MAX_CLIENTS];
        int n = web::clients(cl, web::MAX_CLIENTS);
        for (int i = 0; i < n; i++)
            if (!cl[i].needsSync && web::send(cl[i].fd, s_frame, s_len)) {
                s_stats.framesSent++;
                s_stats.bytesSent += s_len;
            }
    }
    fBegin();
}

static void addOrFlush(const char* m, size_t n, int fd) {
    if (!fAdd(m, n)) { fSend(fd); fAdd(m, n); }
}

/* ── Sincronización de clientes nuevos ── */
static void drainInLock(void*) {
    s_preLen = 0;
    char m[128];
    size_t k;
    while ((k = xMessageBufferReceive(s_mb, m, sizeof(m), 0)) > 0) {
        if (s_preLen + 2 + k > PRE_CAP) { s_overflow = true; continue; }
        s_pre[s_preLen++] = (uint8_t)(k & 0xFF);
        s_pre[s_preLen++] = (uint8_t)(k >> 8);
        memcpy(s_pre + s_preLen, m, k);
        s_preLen += k;
    }
}

static void sendHello(int fd, const draw::Snapshot& sn) {
    char m[384];
    int n = snprintf(m, sizeof(m),
        "{\"t\":\"hello\",\"name\":\"%s\",\"fw\":\"%s\",\"build\":\"%s %s\",\"chip\":\"%s\",\"rev\":%d,"
        "\"cores\":%d,\"mhz\":%lu,\"flashMB\":%lu,\"psramKB\":%u,\"reset\":\"%s\",\"touch\":%s,\"cal\":\"%s\"}",
        FW_NAME, FW_VERSION, __DATE__, __TIME__, ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
        (unsigned long)ESP.getCpuFreqMHz(), (unsigned long)(ESP.getFlashChipSize() >> 20),
        (unsigned)(psram::size() / 1024), resetinfo::name(resetinfo::last()),
        touch::available() ? "true" : "false", touch::calibrationSource());
    addOrFlush(m, (size_t)n, fd);
    n = snprintf(m, sizeof(m),
        "{\"t\":\"sync\",\"w\":%d,\"h\":%d,\"v\":%u,\"n\":%u,\"m\":%u,\"tl\":%u,\"pw\":%u,\"ew\":%u,\"c\":\"%06lx\",\"bg\":\"%06lx\"}",
        draw::CANVAS_W, draw::CANVAS_H, sn.visible, sn.total, (unsigned)s_mode, sn.tools.tool, sn.tools.width,
        sn.tools.eraserWidth, (unsigned long)sn.tools.rgb, (unsigned long)theme::CANVAS_RGB);
    addOrFlush(m, (size_t)n, fd);
}

static void sendSnapshot(int fd, const draw::Snapshot& sn) {
    fBegin();
    sendHello(fd, sn);
    char head[112], pt[16];
    for (uint16_t i = 0; i < sn.total; i++) {
        const draw::Op& o = sn.ops[i];
        if (o.kind == draw::OP_CLEAR) {
            int n = snprintf(head, sizeof(head), "{\"t\":\"op\",\"k\":2,\"id\":%u}", o.id);
            addOrFlush(head, (size_t)n, fd);
            continue;
        }
        int hl = snprintf(head, sizeof(head), "{\"t\":\"op\",\"k\":1,\"id\":%u,\"tl\":%u,\"w\":%u,\"c\":\"%06lx\",\"p\":[",
                          o.id, o.tool, o.width, (unsigned long)o.rgb);
        if (!fRoom((size_t)hl + 24)) fSend(fd);
        fOpen();
        fRaw(head, (size_t)hl);
        bool first = true;
        const draw::Point* p = sn.pts + o.first;
        for (uint16_t k = 0; k < o.count; k++) {
            int pl = snprintf(pt, sizeof(pt), "%s%d,%d", first ? "" : ",", p[k].x, p[k].y);
            if (!fRoom((size_t)pl + 3)) {
                /* Trazo largo: se cierra este mensaje y sigue en "opp". */
                fRaw("]}", 2);
                fSend(fd);
                hl = snprintf(head, sizeof(head), "{\"t\":\"opp\",\"id\":%u,\"p\":[", o.id);
                fOpen();
                fRaw(head, (size_t)hl);
                pl = snprintf(pt, sizeof(pt), "%d,%d", p[k].x, p[k].y);
            }
            fRaw(pt, (size_t)pl);
            first = false;
        }
        fRaw("]}", 2);
    }
    addOrFlush("{\"t\":\"synced\"}", 14, fd);
    fSend(fd);
}

static void syncPending() {
    if (s_overflow) {
        s_overflow = false;
        s_stats.resyncs++;
        web::requestSync(-1);
        LOG_W("WS: cola llena (cliente lento): se resincroniza a todos");
    }
    web::ClientInfo cl[web::MAX_CLIENTS];
    int n = web::clients(cl, web::MAX_CLIENTS);
    bool any = false;
    for (int i = 0; i < n; i++) any |= cl[i].needsSync;
    if (!any) return;

    draw::Snapshot sn;
    if (!draw::snapshot(sn, s_snapOps, s_snapPts, drainInLock, nullptr)) return;
    /* Lo drenado ocurrió ANTES de la copia: solo para los ya sincronizados. */
    fBegin();
    for (size_t off = 0; off + 2 <= s_preLen;) {
        size_t k = s_pre[off] | (s_pre[off + 1] << 8);
        addOrFlush((const char*)s_pre + off + 2, k, -1);
        off += 2 + k;
    }
    fSend(-1);
    for (int i = 0; i < n; i++) {
        if (!cl[i].needsSync) continue;
        uint32_t t0 = millis();
        sendSnapshot(cl[i].fd, sn);
        web::markSynced(cl[i].fd);
        LOG_I("WS: cliente %d sincronizado (%u operaciones, %lu puntos) en %lu ms", cl[i].fd, sn.total,
              (unsigned long)sn.nPts, (unsigned long)(millis() - t0));
    }
}

static void sendStats() {
    if (web::clientCount() == 0) return;
    wifi::Status w = wifi::status();
    char ssid[70], ap[70];
    jsonEscape(ssid, sizeof(ssid), w.staSsid);
    jsonEscape(ap, sizeof(ap), w.apSsid);
    const draw::StrokeLog& lg = draw::strokes();
    char m[640];
    int n = snprintf(m, sizeof(m),
        "{\"t\":\"stat\",\"up\":%lu,\"heap\":%u,\"heapMin\":%u,\"psram\":%u,\"sta\":\"%s\",\"ssid\":\"%s\","
        "\"ip\":\"%s\",\"rssi\":%d,\"ap\":\"%s\",\"apIp\":\"%s\",\"apCli\":%u,\"ws\":%d,\"retry\":%lu,"
        "\"pts\":%lu,\"cap\":%lu,\"ops\":%u,\"saved\":%s,\"tx\":%lu,\"drop\":%lu,\"rs\":%lu,"
        "\"usb\":\"%s\",\"kb\":\"%s\",\"ble\":\"%s\",\"bt\":\"%s\","
        "\"bonds\":%d,\"link\":\"%s\",\"route\":%u}",
        (unsigned long)(millis() / 1000), (unsigned)psram::heapFree(), (unsigned)ESP.getMinFreeHeap(),
        (unsigned)(psram::freeBytes() / 1024), wifi::staStateName(w.sta), ssid, w.staIp, (int)w.rssi, ap,
        w.apIp, w.apClients, web::clientCount(), (unsigned long)w.retryInS,
        (unsigned long)lg.pointsUsed(), (unsigned long)lg.pointCapacity(), lg.visible(),
        draw::dirtySinceSave() ? "false" : "true", (unsigned long)s_stats.bytesSent,
        (unsigned long)s_stats.dropped, (unsigned long)s_stats.resyncs,
        hid::usb::stateName(hid::usb::state()), kb::layoutName(hid::layout()),
        hid::ble::stateName(hid::ble::state()), hid::ble::deviceName(), hid::ble::bondCount(), hid::statusName(),
        (unsigned)hid::route());
    if (n <= 0 || n >= (int)sizeof(m)) return;
    fBegin();
    fAdd(m, (size_t)n);
    fSend(-1);
}

static void netTask(void*) {
    char m[128];
    uint32_t lastStat = 0;
    for (;;) {
        syncPending();
        size_t k = xMessageBufferReceive(s_mb, m, sizeof(m), pdMS_TO_TICKS(20));
        if (k) {
            /* Ventana de agrupado: menos marcos (y menos cabeceras TCP) a
             * cambio de ≤ 15 ms de latencia añadida. */
            fBegin();
            fAdd(m, k);
            uint32_t t0 = millis();
            while (millis() - t0 < BATCH_MS) {
                k = xMessageBufferReceive(s_mb, m, sizeof(m), pdMS_TO_TICKS(5));
                if (k) addOrFlush(m, k, -1);
            }
            fSend(-1);
        }
        if (millis() - lastStat >= STAT_MS) { lastStat = millis(); sendStats(); }
    }
}

bool begin() {
    s_mb = xMessageBufferCreateStatic(MB_BYTES, s_mbStorage, &s_mbStruct);
    s_cmdq = xQueueCreate(8, sizeof(Command));
    s_snapOps = (draw::Op*)psram::alloc(draw::MAX_OPS * sizeof(draw::Op));
    s_snapPts = (draw::Point*)psram::alloc(draw::MAX_POINTS * sizeof(draw::Point));
    s_pre = (uint8_t*)psram::alloc(PRE_CAP);
    if (!s_mb || !s_cmdq || !s_snapOps || !s_snapPts || !s_pre) { LOG_E("Puente web: sin memoria"); return false; }
    events::subscribe(onEvent);
    /* Núcleo 0 con la pila de red; prioridad baja-media: la radio manda. */
    if (xTaskCreatePinnedToCore(netTask, "net", 6144, nullptr, 3, nullptr, 0) != pdPASS) {
        LOG_E("Puente web: no se pudo crear la tarea");
        return false;
    }
    return true;
}

bool nextCommand(Command& c) { return s_cmdq && xQueueReceive(s_cmdq, &c, 0) == pdTRUE; }

Stats stats() { return s_stats; }

/* ── Entrada (tarea del servidor HTTP) ── */
static void reply(httpd_req* req, const char* json) {
    httpd_ws_frame_t f = {};
    f.type = HTTPD_WS_TYPE_TEXT;
    f.final = true;
    f.payload = (uint8_t*)json;
    f.len = strlen(json);
    httpd_ws_send_frame(req, &f);
}

static bool parseHex(const char* s, int32_t* out) {
    if (!s) return false;
    if (*s == '#') s++;
    if (strlen(s) != 6) return false;
    char* end = nullptr;
    long v = strtol(s, &end, 16);
    if (*end) return false;
    *out = (int32_t)v;
    return true;
}

static void enqueue(httpd_req* req, const Command& c) {
    if (xQueueSend(s_cmdq, &c, 0) != pdTRUE) reply(req, "[{\"t\":\"err\",\"msg\":\"equipo ocupado, reintente\"}]");
}

void onMessage(httpd_req* req, int fd, const char* json, size_t len) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) { reply(req, "[{\"t\":\"err\",\"msg\":\"JSON invalido\"}]"); return; }
    const char* t = doc["t"] | "";
    Command c = {};
    c.tool = c.width = -1;
    c.rgb = -1;
    if (!strcmp(t, "ping")) {
        char out[64];
        snprintf(out, sizeof(out), "[{\"t\":\"pong\",\"id\":%ld}]", (long)(doc["id"] | 0L));
        reply(req, out);
    } else if (!strcmp(t, "sync")) {
        web::requestSync(fd);
    } else if (!strcmp(t, "undo"))  { c.type = CMD_UNDO;  enqueue(req, c); }
    else if (!strcmp(t, "redo"))    { c.type = CMD_REDO;  enqueue(req, c); }
    else if (!strcmp(t, "clear"))   { c.type = CMD_CLEAR; enqueue(req, c); }
    else if (!strcmp(t, "save"))    { c.type = CMD_SAVE;  enqueue(req, c); }
    else if (!strcmp(t, "wifi_forget")) { c.type = CMD_WIFI_FORGET; enqueue(req, c); }
    else if (!strcmp(t, "route")) {
        int r = doc["r"] | -1;
        if (r < 0 || r >= hid::ROUTE_COUNT) { reply(req, "[{\"t\":\"err\",\"msg\":\"ruta invalida (0 auto, 1 USB, 2 BT)\"}]"); return; }
        c.type = CMD_ROUTE;
        c.tool = (int16_t)r;
        enqueue(req, c);
    }
    else if (!strcmp(t, "tool")) {
        c.type = CMD_TOOL;
        if (doc["tl"].is<int>()) { int v = doc["tl"]; if (v == 0 || v == 1) c.tool = (int16_t)v; }
        if (doc["w"].is<int>())  { int v = doc["w"];  if (v >= 1 && v <= draw::MAX_BRUSH) c.width = (int16_t)v; }
        if (doc["c"].is<const char*>()) parseHex(doc["c"], &c.rgb);
        if (c.tool < 0 && c.width < 0 && c.rgb < 0) { reply(req, "[{\"t\":\"err\",\"msg\":\"herramienta invalida\"}]"); return; }
        enqueue(req, c);
    } else if (!strcmp(t, "wifi")) {
        const char* ssid = doc["ssid"] | "";
        const char* pass = doc["pass"] | "";
        size_t ls = strlen(ssid), lp = strlen(pass);
        if (ls < 1 || ls > 32 || (lp != 0 && (lp < 8 || lp > 63))) {
            reply(req, "[{\"t\":\"err\",\"msg\":\"SSID 1-32 caracteres; clave vacia o de 8-63\"}]");
            return;
        }
        c.type = CMD_WIFI;
        memcpy(c.ssid, ssid, ls + 1);
        memcpy(c.pass, pass, lp + 1);
        enqueue(req, c);
    } else {
        reply(req, "[{\"t\":\"err\",\"msg\":\"tipo de mensaje desconocido\"}]");
    }
}

} /* namespace bridge */
