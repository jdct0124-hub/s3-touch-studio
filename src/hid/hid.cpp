#include "hid.h"
#include <Arduino.h>
#include <Preferences.h>
#include "ble_link.h"
#include "hid_report.h"
#include "usb_link.h"
#include "../config.h"
#include "../core/log.h"

namespace hid {

static Route      s_route = ROUTE_AUTO;
static Link       s_last = LINK_NONE;      /* enlace del último informe */
static int16_t    s_x = -1, s_y = -1;
static uint8_t    s_btn = 0;
static Stats      s_stats = {};
static kb::Layout s_layout = kb::LAYOUT_LA;
static bool       s_keyHeld = false;      /* keyDown() sin keyUp() */
static float      s_remX = 0, s_remY = 0;  /* fracción de cuenta pendiente (modo celular) */
static const int  MAX_REL_STEPS = 8;       /* 8 x 127 = 1016 cuentas por salto, de sobra */

static Route loadRoute() {
    Preferences p;
    uint8_t r = ROUTE_AUTO;
    if (p.begin(NVS_NAMESPACE, true)) { r = p.getUChar("hidrt", ROUTE_AUTO); p.end(); }
    return r < ROUTE_COUNT ? (Route)r : ROUTE_AUTO;
}

void begin() {
    s_route = loadRoute();
    usb::begin();
    if (s_route != ROUTE_USB) ble::begin();
    LOG_I("HID: ruta %s", routeName(s_route));
}

void tick(uint32_t now) { ble::tick(now); }

Route route() { return s_route; }

void setRoute(Route r) {
    if (r >= ROUTE_COUNT || r == s_route) return;
    s_route = r;
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) { p.putUChar("hidrt", r); p.end(); }
    if (r == ROUTE_USB) ble::stop();
    else ble::begin();
    LOG_I("HID: ruta %s", routeName(r));
}

const char* routeName(Route r) {
    switch (r) {
        case ROUTE_USB: return "Solo USB";
        case ROUTE_BLE: return "Solo Bluetooth";
        default:        return "Auto";
    }
}

Link link() {
    bool u = s_route != ROUTE_BLE && usb::ready();
    if (u) return LINK_USB;
    return s_route != ROUTE_USB && ble::ready() ? LINK_BLE : LINK_NONE;
}

bool ready() { return link() != LINK_NONE; }

const char* statusName() {
    switch (link()) {
        case LINK_USB: return "USB";
        case LINK_BLE: return "Bluetooth";
        default: break;
    }
    if (s_route != ROUTE_BLE && usb::state() == usb::SUSPENDED) return "PC en reposo";
    if (s_route != ROUTE_USB) {
        ble::State b = ble::state();
        if (b == ble::PAIRING) return "BT: emparejando";
        if (b == ble::CONNECTED) return "BT: conectando";
    }
    return "Sin PC";
}

uint8_t statusCode() {
    return (uint8_t)(link() | (usb::state() << 2) | (ble::state() << 4) | (usb::bootProtocol() << 7));
}

/* Al cambiar de enlace se olvida lo enviado: posición por reenviar y
 * botones sueltos (ver hid.h). Devuelve el enlace a usar. */
static Link current() {
    Link l = link();
    if (l != s_last) {
        if (l != LINK_NONE && s_last != LINK_NONE) s_stats.linkChanges++;
        s_last = l;
        s_x = s_y = -1;
        s_btn = 0;
        s_keyHeld = false;
        s_remX = s_remY = 0;
    }
    return l;
}

/* Modo celular: el puntero sale como desplazamientos (informe ID 3). */
static bool relative(Link l) {
    return (l == LINK_BLE && ble::pointerRelative()) || (l == LINK_USB && usb::pointerRelative());
}

static bool count(bool ok) {
    if (ok) s_stats.reports++; else s_stats.failed++;
    return ok;
}

/* En modo celular, botones y rueda salen por el informe ABSOLUTO y solo el
 * movimiento por el relativo. Android/Linux juntan las dos colecciones de
 * puntero en un único mouse y a los usos repetidos (botón 1, rueda) del
 * segundo les dan otro código (hid-input del kernel). Visto en Android el
 * 2026-11-03: la rueda del relativo no hacía nada y la del absoluto sí.
 * La posición absoluta la ignora: no mueve el cursor. */
static bool sendMouse(Link l, uint8_t b, int8_t w, bool critical) {
    /* Por USB el relativo va primero en el descriptor (usb_link.cpp): en modo
     * celular TODO sale por él. Si los botones fueran por el absoluto,
     * Windows (que ve cada colección como un mouse aparte) llevaría el
     * cursor a la posición absoluta y haría clic ahí (visto 2026-11-03). */
    if (l == LINK_USB && relative(l)) {
        RelMouseReport rr = { b, 0, 0, w, 0 };
        return count(usb::sendMouseRel(rr));
    }
    MouseReport r = { b, s_x < 0 ? (int16_t)0 : s_x, s_y < 0 ? (int16_t)0 : s_y, w, 0 };
    return count(l == LINK_USB ? usb::sendMouse(r) : ble::sendMouse(r, critical));
}

/* De la posición absoluta anterior a la nueva, en cuentas relativas
 * (REL_SPAN cuentas = todo el ancho) y en pasos de ±127. */
static void sendRelMove(Link l, int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    float fx = (float)(x1 - x0) * REL_SPAN / ABS_MAX + s_remX;
    float fy = (float)(y1 - y0) * REL_SPAN / ABS_MAX + s_remY;
    int32_t dx = (int32_t)fx, dy = (int32_t)fy;     /* hacia cero; el resto se guarda */
    s_remX = fx - dx;
    s_remY = fy - dy;
    int8_t sx[MAX_REL_STEPS], sy[MAX_REL_STEPS];
    int nx = relSteps(dx, sx, MAX_REL_STEPS), ny = relSteps(dy, sy, MAX_REL_STEPS);
    for (int i = 0; i < nx || i < ny; i++) {
        /* Botones dentro del relativo solo por USB (ver sendMouse). */
        uint8_t b = l == LINK_USB ? s_btn : 0;
        RelMouseReport r = { b, i < nx ? sx[i] : (int8_t)0, i < ny ? sy[i] : (int8_t)0, 0, 0 };
        count(l == LINK_USB ? usb::sendMouseRel(r) : ble::sendMouseRel(r, false));
    }
}

void pointerTo(float nx, float ny) {
    Link l = current();
    int16_t x = normToAbs(nx), y = normToAbs(ny);
    if (x == s_x && y == s_y) return;
    int16_t x0 = s_x, y0 = s_y;
    s_x = x; s_y = y;
    if (l == LINK_NONE) return;
    if (relative(l)) {
        /* La primera posición tras conectar solo sirve de referencia. */
        if (x0 >= 0) sendRelMove(l, x0, y0, x, y);
        return;
    }
    /* Una posición perdida la corrige la siguiente: sin reintento. */
    sendMouse(l, s_btn, 0, false);
}

bool pointerIsRelative() { return relative(link()); }

bool setPointerRelative(bool rel) {
    switch (link()) {
        case LINK_USB: usb::setPointerRelative(rel); return true;
        case LINK_BLE: return ble::setPointerRelative(rel);
        default: return false;
    }
}

void rebasePointer(float nx, float ny) {
    current();
    s_x = normToAbs(nx);
    s_y = normToAbs(ny);
}

void buttons(uint8_t b) {
    Link l = current();
    if (b == s_btn) return;
    s_btn = b;
    if (l != LINK_NONE) sendMouse(l, b, 0, true);
}

void click(uint8_t b) {
    Link l = current();
    if (l == LINK_NONE) return;
    sendMouse(l, (uint8_t)(s_btn | b), 0, true);
    sendMouse(l, s_btn, 0, true);
}

void wheel(int8_t w) {
    Link l = current();
    if (l == LINK_NONE || !w) return;
    sendMouse(l, s_btn, w, false);
}

void setLayout(kb::Layout l) { if (l < kb::LAYOUT_COUNT) s_layout = l; }
kb::Layout layout() { return s_layout; }

/* Pulsación completa: modificadores, tecla y suelta (hid_report.h). */
bool tapKey(uint8_t hidKey, uint8_t mods) {
    Link l = current();
    if (l == LINK_NONE) return false;
    KbdReport seq[MAX_KEY_SEQ];
    int n = keySequence(mods, hidKey, seq);
    bool ok = true;
    for (int i = 0; i < n; i++)
        ok = count(l == LINK_USB ? usb::sendKeys(seq[i]) : ble::sendKeys(seq[i])) && ok;
    return ok;
}

static bool sendKey(Link l, const KbdReport& r) {
    return count(l == LINK_USB ? usb::sendKeys(r) : ble::sendKeys(r));
}

bool keyDown(uint8_t hidKey, uint8_t mods) {
    Link l = current();
    if (l == LINK_NONE) return false;
    KbdReport r = {};
    r.mods = mods;
    r.keys[0] = hidKey;
    s_keyHeld = sendKey(l, r);
    return s_keyHeld;
}

void keyUp() {
    Link l = current();
    if (!s_keyHeld || l == LINK_NONE) { s_keyHeld = false; return; }
    KbdReport r = {};
    sendKey(l, r);
    s_keyHeld = false;
}

bool shortcut(uint8_t mods, char letter) {
    uint8_t k = letterKey(letter);
    return k && tapKey(k, mods);
}

bool typeChar(char c, uint8_t mods) {
    uint8_t key, m;
    if (!kb::plan(s_layout, c, &key, &m)) return false;
    return tapKey(key, (uint8_t)(m | mods));
}

bool typeSpecial(kb::Special s, uint8_t mods) {
    uint8_t key, m;
    if (!kb::planSpecial(s_layout, s, &key, &m)) return false;
    return tapKey(key, (uint8_t)(m | mods));
}

Stats stats() { return s_stats; }

} /* namespace hid */
