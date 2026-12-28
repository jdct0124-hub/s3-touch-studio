#include "web_server.h"
#include <Arduino.h>
#include <esp_http_server.h>
#include <sys/socket.h>
#include <string.h>
#include "bridge.h"
#include "web_assets.h"
#include "../core/log.h"

namespace web {

static httpd_handle_t s_srv = nullptr;
static portMUX_TYPE   s_mux = portMUX_INITIALIZER_UNLOCKED;

struct Slot { int fd; bool used; bool needsSync; };
static Slot s_slots[MAX_CLIENTS] = {};

/* ── Registro de clientes WebSocket ── */
static bool addClient(int fd) {
    bool ok = false;
    portENTER_CRITICAL(&s_mux);
    for (Slot& s : s_slots) if (s.used && s.fd == fd) { s.needsSync = true; ok = true; break; }
    if (!ok) for (Slot& s : s_slots) if (!s.used) { s = { fd, true, true }; ok = true; break; }
    portEXIT_CRITICAL(&s_mux);
    return ok;
}

static void removeClient(int fd) {
    portENTER_CRITICAL(&s_mux);
    for (Slot& s : s_slots) if (s.used && s.fd == fd) s.used = false;
    portEXIT_CRITICAL(&s_mux);
}

int clientCount() {
    int n = 0;
    portENTER_CRITICAL(&s_mux);
    for (const Slot& s : s_slots) n += s.used;
    portEXIT_CRITICAL(&s_mux);
    return n;
}

int clients(ClientInfo* out, int max) {
    int n = 0;
    portENTER_CRITICAL(&s_mux);
    for (const Slot& s : s_slots) if (s.used && n < max) out[n++] = { s.fd, s.needsSync };
    portEXIT_CRITICAL(&s_mux);
    return n;
}

void markSynced(int fd) {
    portENTER_CRITICAL(&s_mux);
    for (Slot& s : s_slots) if (s.used && s.fd == fd) s.needsSync = false;
    portEXIT_CRITICAL(&s_mux);
}

void requestSync(int fd) {
    portENTER_CRITICAL(&s_mux);
    for (Slot& s : s_slots) if (s.used && (fd < 0 || s.fd == fd)) s.needsSync = true;
    portEXIT_CRITICAL(&s_mux);
}

bool send(int fd, const char* data, size_t len) {
    if (!s_srv) return false;
    httpd_ws_frame_t f = {};
    f.type = HTTPD_WS_TYPE_TEXT;
    f.final = true;
    f.payload = (uint8_t*)data;
    f.len = len;
    /* httpd_ws_send_data: hace el envío en la tarea del servidor y espera;
     * es la variante segura desde otra tarea (esp_http_server.h). */
    if (httpd_ws_send_data(s_srv, fd, &f) == ESP_OK) return true;
    LOG_W("WS: envio fallido al cliente %d, se cierra", fd);
    removeClient(fd);
    httpd_sess_trigger_close(s_srv, fd);
    return false;
}

/* ── Manejadores HTTP ── */
static esp_err_t assetHandler(httpd_req_t* req) {
    const assets::Asset* a = (const assets::Asset*)req->user_ctx;
    httpd_resp_set_type(req, a->mime);
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    /* Sin caché: tras actualizar el firmware, la web nueva llega a la primera. */
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char*)a->data, a->len);
}

static esp_err_t notFound(httpd_req_t* req, httpd_err_code_t) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/");
    return httpd_resp_send(req, nullptr, 0);
}

static const size_t MAX_IN = 512;       /* los mensajes entrantes son cortos */

static esp_err_t wsHandler(httpd_req_t* req) {
    const int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) {                /* apretón de manos hecho */
        if (!addClient(fd)) {
            LOG_W("WS: maximo de %d clientes; se rechaza %d", MAX_CLIENTS, fd);
            httpd_sess_trigger_close(req->handle, fd);
            return ESP_OK;
        }
        LOG_I("WS: cliente %d conectado (%d en total)", fd, clientCount());
        return ESP_OK;
    }
    httpd_ws_frame_t f = {};
    esp_err_t r = httpd_ws_recv_frame(req, &f, 0);          /* solo la longitud */
    if (r != ESP_OK) return r;
    if (f.len == 0) return ESP_OK;
    if (f.len > MAX_IN) {
        LOG_W("WS: mensaje de %u B del cliente %d rechazado", (unsigned)f.len, fd);
        return ESP_FAIL;                                    /* cierra la sesión */
    }
    char buf[MAX_IN + 1];
    f.payload = (uint8_t*)buf;
    r = httpd_ws_recv_frame(req, &f, f.len);
    if (r != ESP_OK) return r;
    buf[f.len] = 0;
    /* El esp_http_server del core 3.3.11 NO llama al manejador en el apretón
     * de manos (comprobado: el cliente recibía 101 y aquí no llegaba nada),
     * así que el cliente se registra con su primer mensaje. El protocolo
     * obliga a la web a enviar {"t":"sync"} nada más abrir. */
    bool known = false;
    portENTER_CRITICAL(&s_mux);
    for (const Slot& s : s_slots) if (s.used && s.fd == fd) known = true;
    portEXIT_CRITICAL(&s_mux);
    if (!known) {
        if (!addClient(fd)) {
            LOG_W("WS: maximo de %d clientes; se rechaza %d", MAX_CLIENTS, fd);
            return ESP_FAIL;
        }
        LOG_I("WS: cliente %d conectado (%d en total)", fd, clientCount());
    }
    if (f.type == HTTPD_WS_TYPE_TEXT) bridge::onMessage(req, fd, buf, f.len);
    return ESP_OK;
}

/* Cada socket nuevo sin Nagle. Medido sin esto: ping mediana 430 ms y
 * 4,8 s para sincronizar 15 marcos en la LAN, porque el final de cada marco
 * esperaba el ACK retardado (200 ms) de Windows. Mensajes pequeños e
 * interactivos: se envían ya. */
static esp_err_t onOpen(httpd_handle_t, int fd) {
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    return ESP_OK;
}

/* Cierre de sesión (de cualquier tipo): el servidor exige cerrar el socket
 * aquí si se define esta función. */
static void onClose(httpd_handle_t, int fd) {
    bool wasWs = false;
    portENTER_CRITICAL(&s_mux);
    for (const Slot& s : s_slots) if (s.used && s.fd == fd) wasWs = true;
    portEXIT_CRITICAL(&s_mux);
    removeClient(fd);
    if (wasWs) LOG_I("WS: cliente %d desconectado", fd);
    close(fd);
}

bool begin() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.core_id = 0;                    /* la UI y el táctil viven en el núcleo 1 */
    cfg.stack_size = 8192;              /* análisis JSON en el manejador */
    cfg.max_open_sockets = 7;
    cfg.lru_purge_enable = true;        /* sin sockets libres, se cierra el más viejo */
    cfg.send_wait_timeout = 2;          /* s: un cliente atascado no frena a los demás */
    cfg.recv_wait_timeout = 5;
    cfg.open_fn = onOpen;
    cfg.close_fn = onClose;
    if (httpd_start(&s_srv, &cfg) != ESP_OK) { LOG_E("HTTP: no arranca el servidor"); s_srv = nullptr; return false; }

    for (int i = 0; i < assets::COUNT; i++) {
        httpd_uri_t u = {};
        u.uri = assets::LIST[i].path;
        u.method = HTTP_GET;
        u.handler = assetHandler;
        u.user_ctx = (void*)&assets::LIST[i];
        httpd_register_uri_handler(s_srv, &u);
    }
    httpd_uri_t ws = {};
    ws.uri = "/ws";
    ws.method = HTTP_GET;
    ws.handler = wsHandler;
    ws.is_websocket = true;
    httpd_register_uri_handler(s_srv, &ws);
    httpd_register_err_handler(s_srv, HTTPD_404_NOT_FOUND, notFound);
    LOG_I("HTTP: servidor en el puerto 80 (%d archivos web, %u B gzip)", assets::COUNT,
          (unsigned)assets::TOTAL_BYTES);
    return true;
}

} /* namespace web */
