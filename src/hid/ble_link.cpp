#include "ble_link.h"
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLESecurity.h>
#include <Preferences.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs_mbuf.h>
#include <host/ble_store.h>
#include "ble_hid_service.h"
#include "report_map.h"
#include "../config.h"
#include "../core/log.h"

#if !defined(CONFIG_NIMBLE_ENABLED)
#error "Se espera la pila NimBLE del core esp32 3.3.x (sdkconfig del ESP32-S3)."
#endif

namespace hid {
namespace ble {

static const uint16_t NO_CONN = 0xFFFF;         /* BLE_HS_CONN_HANDLE_NONE */
/* Intervalo pedido a la PC: 7,5-15 ms (unidades de 1,25 ms), sin latencia
 * de esclavo, supervisión 2 s (unidades de 10 ms). La PC decide. */
static const uint16_t ITVL_MIN = 6, ITVL_MAX = 12, SUP_TIMEOUT = 200;
static const int      CRITICAL_RETRIES = 20;    /* x 1 ms: tope de bloqueo de la UI */
static const uint32_t READVERTISE_MS = 1000;
static const uint32_t CONFIRM_TIMEOUT_MS = 25000;  /* < 30 s del temporizador SMP */
static const uint16_t APPEARANCE_KEYBOARD = 0x03C1;
/* Versión de la tabla GATT. Las PCs guardan en caché los handles de los
 * equipos vinculados: si cambia la tabla, se borran los vínculos UNA vez
 * para obligar a emparejar de nuevo (2 = servicio HID propio, F6). */
static const uint8_t  GATT_VERSION = 3;              /* 3 = + puntero relativo (ID 3) */

static BLEServer*         s_server = nullptr;
static SemaphoreHandle_t  s_confirmSem = nullptr;

static volatile bool       s_started = false, s_enabled = false;
static volatile uint16_t   s_conn = NO_CONN;
static volatile bool       s_secure = false, s_pairing = false, s_subKbd = false, s_subMouse = false;
static volatile bool       s_subRel = false, s_ptrRel = false;
static volatile uint16_t   s_ptrFor = 0xFFFF;   /* conexión cuyo modo de puntero está cargado */
static volatile uint32_t   s_passkey = 0;
static volatile bool       s_compare = false, s_answer = false;
static volatile PairResult s_result = PAIR_NONE;
static uint8_t             s_peer[6];       /* dirección de identidad (tras emparejar) */
static volatile bool       s_otaPrivate = false;  /* conectó con dirección privada resoluble */
static Stats               s_stats = {};
static char                s_name[20] = "";
static uint32_t            s_lastAdvTry = 0, s_lastBondCount = 0;
static volatile int        s_bonds = -1;     /* caché: la tarea de red lo lee */
static ble_gap_event_listener s_listener;

static void countBonds();
static void checkGattVersion();

static void resetLink() {
    s_conn = NO_CONN;
    s_secure = false;
    s_subKbd = false;
    s_subMouse = false;
    s_subRel = false;
    s_ptrRel = false;
    s_ptrFor = NO_CONN;             /* aunque el handle nuevo coincida con el viejo */
}

/* ── Llamadas de la pila (tarea NimBLE): solo anotan estado ── */

class ServerCb : public BLEServerCallbacks {
    using BLEServerCallbacks::onConnect;        /* las otras sobrecargas siguen */
    using BLEServerCallbacks::onDisconnect;
    void onConnect(BLEServer*, ble_gap_conn_desc* d) override {
        resetLink();
        memcpy(s_peer, d->peer_id_addr.val, sizeof(s_peer));
        /* Privada resoluble = aleatoria con los 2 bits altos a 01: lo típico
         * de Android e iPhone; Windows suele usar la pública. */
        s_otaPrivate = d->peer_ota_addr.type == BLE_ADDR_RANDOM && (d->peer_ota_addr.val[5] & 0xC0) == 0x40;
        s_conn = d->conn_handle;
        s_stats.connects++;
        /* Se pasó a Solo USB justo mientras conectaba: fuera. */
        if (!s_enabled) ble_gap_terminate(d->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    void onDisconnect(BLEServer*, ble_gap_conn_desc* d) override {
        if (d->conn_handle != s_conn) return;
        resetLink();
        if (s_pairing) { s_pairing = false; s_result = PAIR_FAILED; s_stats.pairFail++; }
    }
};

class SecurityCb : public BLESecurityCallbacks {
    /* Capacidad "pantalla + sí/no": el equipo nunca escribe un código. */
    uint32_t onPassKeyRequest() override { return 0; }
    bool onSecurityRequest() override { return true; }
    bool onAuthorizationRequest(uint16_t, uint16_t, bool) override { return false; }

    /* Método "escribe el código" (emparejamiento antiguo, LE Legacy). */
    void onPassKeyNotify(uint32_t pk) override {
        s_compare = false;
        s_passkey = pk;
        s_pairing = true;
    }

    /* Comparación numérica (Secure Connections: Android, iPhone, Windows).
     * La librería necesita la respuesta al volver de aquí, así que la tarea
     * de NimBLE ESPERA a que se toque Sí/No en la pantalla (máx. 25 s, por
     * debajo de los 30 s del protocolo SMP). Mientras, la pila no procesa
     * otros eventos: solo hay una conexión y está emparejando. */
    bool onConfirmPIN(uint32_t pin) override {
        xSemaphoreTake(s_confirmSem, 0);    /* descarta una respuesta vieja */
        s_answer = false;
        s_passkey = pin;
        s_compare = true;
        s_pairing = true;
        bool got = xSemaphoreTake(s_confirmSem, pdMS_TO_TICKS(CONFIRM_TIMEOUT_MS)) == pdTRUE;
        bool ok = got && s_answer;
        LOG_I("BLE: comparacion numerica %s", !got ? "sin respuesta" : ok ? "aceptada" : "rechazada");
        return ok;
    }

    void onAuthenticationComplete(ble_gap_conn_desc* d) override {
        bool wasPairing = s_pairing;
        s_pairing = false;
        s_compare = false;
        if (d->sec_state.encrypted && d->sec_state.authenticated) {
            s_secure = true;
            /* Al emparejar por primera vez, la dirección de identidad solo se
             * conoce ahora (antes era la privada, que cambia): se recarga el
             * modo de puntero con la buena. */
            memcpy(s_peer, d->peer_id_addr.val, sizeof(s_peer));
            s_ptrFor = NO_CONN;
            if (wasPairing) { s_result = PAIR_OK; s_stats.pairOk++; }
            s_server->requestConnParams(d->conn_handle, ITVL_MIN, ITVL_MAX, 0, SUP_TIMEOUT);
            return;
        }
        /* Sin cifrar, o cifrado sin código (Just Works): no es de fiar para
         * un teclado. Se borra el vínculo que hubiera podido quedar. */
        s_stats.rejected++;
        LOG_W("BLE: enlace rechazado (cifrado %u, autenticado %u, vinculado %u)", d->sec_state.encrypted,
              d->sec_state.authenticated, d->sec_state.bonded);
        if (wasPairing) { s_result = PAIR_FAILED; s_stats.pairFail++; }
        if (d->sec_state.encrypted) ble_store_util_delete_peer(&d->peer_id_addr);
        ble_gap_terminate(d->conn_handle, BLE_ERR_AUTH_FAIL);
    }
};

/* Oyente de TODOS los eventos GAP de NimBLE (además del de la librería):
 * deja constancia en el log de lo que decide la seguridad y anota la
 * suscripción a cada informe (el servicio HID es propio: la librería no
 * sabe de él). */
static int onGapEvent(ble_gap_event* e, void*) {
    switch (e->type) {
        case BLE_GAP_EVENT_SUBSCRIBE: {
            if (e->subscribe.conn_handle != s_conn) break;
            s_stats.subEvents++;
            uint16_t h = e->subscribe.attr_handle;
            const char* which = "otro";
            const HidHandles& hh = hidHandles();
            if (h == hh.kbdIn) { s_subKbd = e->subscribe.cur_notify; which = "teclado"; }
            else if (h == hh.mouseIn) { s_subMouse = e->subscribe.cur_notify; which = "puntero"; }
            else if (h == hh.mouseRelIn) { s_subRel = e->subscribe.cur_notify; which = "puntero relativo"; }
            LOG_I("BLE: suscripcion %s (attr %u) notify=%u motivo=%u", which, h, e->subscribe.cur_notify,
                  e->subscribe.reason);
            break;
        }
        case BLE_GAP_EVENT_ENC_CHANGE:
            LOG_I("BLE: cifrado, estado %d", e->enc_change.status);
            break;
        case BLE_GAP_EVENT_PASSKEY_ACTION:
            LOG_I("BLE: metodo de emparejamiento %u (3 mostrar codigo, 4 comparar)", e->passkey.params.action);
            break;
        case BLE_GAP_EVENT_REPEAT_PAIRING:
            s_stats.repeatPair++;
            LOG_W("BLE: la PC pide emparejar otra vez; la libreria borra el vinculo viejo");
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            LOG_I("BLE: desconectado, motivo 0x%03X", e->disconnect.reason);
            break;
        default: break;
    }
    return 0;
}

static ServerCb   s_serverCb;
static SecurityCb s_securityCb;

/* ── Tarea de UI ── */

static void startAdvertising() {
    s_lastAdvTry = millis();
    if (BLEDevice::getAdvertising()->start()) LOG_I("BLE: visible como '%s'", s_name);
    else LOG_W("BLE: no se pudo anunciar");
}

bool begin() {
    s_enabled = true;
    if (s_started) return true;             /* tick() vuelve a anunciar */

    uint64_t mac = ESP.getEfuseMac();
    snprintf(s_name, sizeof(s_name), "S3 Touch %02X%02X",
             (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
    if (!BLEDevice::init(s_name)) { LOG_E("BLE: no arranca la pila"); s_enabled = false; return false; }

    s_confirmSem = xSemaphoreCreateBinary();
    BLESecurity::setCapability(ESP_IO_CAP_IO);                  /* pantalla + sí/no */
    BLESecurity::setAuthenticationMode(true, true, true);       /* vínculo, MITM, SC */
    BLESecurity::setKeySize(16);
    BLESecurity::setInitEncryptionKey();
    BLESecurity::setRespEncryptionKey();
    BLESecurity::setPassKey(false);                             /* aleatorio... */
    BLESecurity::regenPassKeyOnConnect(true);                   /* ...y nuevo cada vez */
    BLESecurity::setForceAuthentication(true);
    BLEDevice::setSecurityCallbacks(&s_securityCb);

    s_server = BLEDevice::createServer();
    s_server->setCallbacks(&s_serverCb);
    s_server->advertiseOnDisconnect(false);                     /* lo hace tick() */

    /* Información del dispositivo y batería con la librería (UUID únicos);
     * el servicio HID, propio (ble_hid_service.h). Objetos de por vida. */
    BLEService* dis = s_server->createService(BLEUUID((uint16_t)0x180A));
    /* PnP ID en little endian: fuente 0x02 (VID del USB-IF), VID, PID, versión.
     * (BLEHIDDevice::pnp() los escribía al revés: Windows leía VID 3A30.) */
    uint8_t pnp[7] = { 0x02, (uint8_t)USB_VID, (uint8_t)(USB_VID >> 8), (uint8_t)USB_PID,
                       (uint8_t)(USB_PID >> 8), 0x00, 0x01 };
    dis->createCharacteristic(BLEUUID((uint16_t)0x2A50), BLECharacteristic::PROPERTY_READ)->setValue(pnp, sizeof(pnp));
    dis->createCharacteristic(BLEUUID((uint16_t)0x2A29), BLECharacteristic::PROPERTY_READ)->setValue("S3 Touch Studio");
    BLEService* bat = s_server->createService(BLEUUID((uint16_t)0x180F));
    uint8_t level = 100;                                        /* va enchufado */
    bat->createCharacteristic(BLEUUID((uint16_t)0x2A19),
                              BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY)
        ->setValue(&level, 1);
    dis->start();
    bat->start();
    int src = registerService();
    if (src) { LOG_E("BLE: no se pudo registrar el servicio HID (rc=%d)", src); s_enabled = false; return false; }
    s_server->start();
    const HidHandles& hh = hidHandles();
    LOG_I("BLE HID: informes teclado %u/%u, puntero %u, relativo %u", hh.kbdIn, hh.kbdOut, hh.mouseIn,
          hh.mouseRelIn);

    BLEAdvertising* adv = BLEDevice::getAdvertising();
    adv->setAppearance(APPEARANCE_KEYBOARD);
    adv->addServiceUUID(BLEUUID((uint16_t)0x1812));

    int lrc = ble_gap_event_listener_register(&s_listener, onGapEvent, nullptr);
    if (lrc) LOG_W("BLE: sin oyente de eventos GAP (rc=%d)", lrc);
    s_started = true;
    checkGattVersion();
    countBonds();
    LOG_I("BLE HID: '%s', %d PC emparejada(s); mapa de informes %u B", s_name, bondCount(),
          (unsigned)REPORT_MAP_LEN);
    startAdvertising();
    return true;
}

void stop() {
    s_enabled = false;
    if (!s_started) return;
    BLEDevice::getAdvertising()->stop();
    uint16_t c = s_conn;
    if (c != NO_CONN) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
    LOG_I("BLE: detenido (Solo USB)");
}

static void checkGattVersion() {
    Preferences p;
    if (!p.begin(NVS_NAMESPACE, false)) return;
    if (p.getUChar("gattv", 0) != GATT_VERSION) {
        int rc = ble_store_clear();
        LOG_W("BLE: tabla GATT nueva (v%u): vinculos borrados (rc=%d); quitar el equipo en la PC y emparejar",
              GATT_VERSION, rc);
        if (rc == 0) p.putUChar("gattv", GATT_VERSION);
    }
    p.end();
}

static void countBonds() {
    int n = 0;
    s_bonds = ble_store_util_count(BLE_STORE_OBJ_TYPE_OUR_SEC, &n) == 0 ? n : -1;
    s_lastBondCount = millis();
}

/* Clave NVS del modo de puntero de una dirección: "bp" + 12 hex (14 < 15). */
static void ptrKey(char* k, size_t n) {
    snprintf(k, n, "bp%02X%02X%02X%02X%02X%02X", s_peer[5], s_peer[4], s_peer[3], s_peer[2], s_peer[1], s_peer[0]);
}

/* El modo de puntero se lee de la NVS aquí (tarea de UI), no en el
 * callback de conexión (tarea de NimBLE). Sin nada guardado se supone por
 * la dirección: privada → celular [hipótesis: Android/iPhone la usan,
 * Windows no]; el botón Modo PC/cel. lo corrige y queda guardado. */
static void loadPointerMode() {
    uint16_t c = s_conn;
    if (c == NO_CONN || c == s_ptrFor) return;
    s_ptrFor = c;
    char k[16];
    ptrKey(k, sizeof(k));
    Preferences p;
    bool guess = s_otaPrivate, rel = guess, saved = false;
    if (p.begin(NVS_NAMESPACE, true)) {
        saved = p.isKey(k);
        if (saved) rel = p.getUChar(k, 0) != 0;
        p.end();
    }
    s_ptrRel = rel;
    LOG_I("BLE: puntero %s (%s)", rel ? "relativo, modo celular" : "absoluto, modo PC",
          saved ? "guardado" : "supuesto por la direccion");
}

void tick(uint32_t now) {
    if (s_started && now - s_lastBondCount >= 2000) countBonds();
    if (s_conn == NO_CONN) s_ptrFor = NO_CONN;
    else loadPointerMode();
    if (!s_started || !s_enabled || s_conn != NO_CONN) return;
    if (now - s_lastAdvTry < READVERTISE_MS) return;
    if (!BLEDevice::getAdvertising()->isAdvertising()) startAdvertising();
    else s_lastAdvTry = now;
}

State state() {
    if (!s_started || !s_enabled) return OFF;
    if (s_conn == NO_CONN) return ADVERTISING;
    if (s_pairing) return PAIRING;
    if (s_secure && (s_subKbd || s_subMouse || s_subRel)) return READY;
    return CONNECTED;
}

const char* stateName(State s) {
    switch (s) {
        case ADVERTISING: return "esperando PC";
        case CONNECTED:   return "conectando";
        case PAIRING:     return "emparejando";
        case READY:       return "conectado";
        default:          return "apagado";
    }
}

bool ready() { return state() == READY; }
bool started() { return s_started; }

uint32_t passkey() { return s_passkey; }

PairResult takePairResult() {
    PairResult r = s_result;
    s_result = PAIR_NONE;
    return r;
}

bool pairNeedsConfirm() { return s_pairing && s_compare; }

void confirmPairing(bool accept) {
    if (!pairNeedsConfirm()) return;
    s_answer = accept;
    xSemaphoreGive(s_confirmSem);
}

/* En comparación numérica la tarea de NimBLE está esperando: se le
 * contesta "no" en vez de cortar la conexión desde otra tarea. */
void cancelPairing() {
    if (pairNeedsConfirm()) { confirmPairing(false); return; }
    uint16_t c = s_conn;
    if (c != NO_CONN && s_pairing) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
}

/* Envío directo por la API de NimBLE (toma su propio cerrojo). Solo con
 * BLE_HS_ENOMEM (sin búferes, 12 bloques en este sdkconfig) tiene sentido
 * reintentar: los demás errores no se arreglan esperando. */
static bool notify(uint16_t handle, bool subscribed, const void* data, size_t len, bool critical) {
    if (!handle || !subscribed || state() != READY) return false;
    for (int i = 0;; i++) {
        uint16_t conn = s_conn;
        if (conn == NO_CONN) return false;
        os_mbuf* om = ble_hs_mbuf_from_flat(data, (uint16_t)len);
        int rc = om ? ble_gatts_notify_custom(conn, handle, om) : BLE_HS_ENOMEM;
        if (rc == 0) return true;
        if (!critical || rc != BLE_HS_ENOMEM || i >= CRITICAL_RETRIES) {
            s_stats.notifyFail++;
            return false;
        }
        s_stats.retries++;
        vTaskDelay(1);
    }
}

bool sendMouse(const MouseReport& r, bool critical) {
    return notify(hidHandles().mouseIn, s_subMouse, &r, sizeof(r), critical);
}

bool sendMouseRel(const RelMouseReport& r, bool critical) {
    return notify(hidHandles().mouseRelIn, s_subRel, &r, sizeof(r), critical);
}

bool pointerRelative() { return s_ptrRel; }

bool setPointerRelative(bool rel) {
    if (s_conn == NO_CONN) return false;
    loadPointerMode();
    s_ptrRel = rel;
    char k[16];
    ptrKey(k, sizeof(k));
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) {
        p.putUChar(k, rel ? 1 : 0);          /* explícito: gana a la suposición */
        p.end();
    }
    LOG_I("BLE: puntero %s para este dispositivo", rel ? "relativo (celular)" : "absoluto (PC)");
    return true;
}

bool sendKeys(const KbdReport& r) {
    return notify(hidHandles().kbdIn, s_subKbd, &r, sizeof(r), true);
}

const char* deviceName() { return s_name; }

int bondCount() { return s_started ? s_bonds : -1; }

bool forgetAll() {
    if (!s_started) return false;
    uint16_t c = s_conn;
    if (c != NO_CONN) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM);
    int rc = ble_store_clear();
    if (rc) LOG_E("BLE: no se pudieron borrar los vinculos (rc=%d)", rc);
    else LOG_I("BLE: vinculos borrados");
    countBonds();
    return rc == 0;
}

void peer(char* out, size_t n) {
    if (!n) return;
    if (s_conn == NO_CONN) { out[0] = 0; return; }
    snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", s_peer[5], s_peer[4], s_peer[3], s_peer[2],
             s_peer[1], s_peer[0]);
}

Stats stats() { return s_stats; }

LinkDiag linkDiag() {
    const HidHandles& hh = hidHandles();
    LinkDiag d = { s_secure, s_subKbd, s_subMouse, s_subRel, s_ptrRel, hh.kbdIn, hh.mouseIn, hh.mouseRelIn };
    return d;
}

} /* namespace ble */
} /* namespace hid */
