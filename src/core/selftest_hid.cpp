/*
 * selftest_hid.cpp — Pruebas de los informes HID comunes a USB y BLE (F6):
 * secuencia de una pulsación, coordenadas absolutas y el descriptor que
 * se publica por Bluetooth.
 */
#include "selftest.h"
#include <Arduino.h>
#include <string.h>
#include "log.h"
#include "../hid/hid_report.h"
#include "../hid/kb_layouts.h"
#include "../hid/report_map.h"

namespace selftest {

static Result s_r;

static void check(bool ok, const char* name) {
    if (ok) s_r.passed++;
    else { s_r.failed++; LOG_E("SELFTEST [FALLO] %s", name); }
}

static bool rep(const hid::KbdReport& r, uint8_t mods, uint8_t key) {
    static const uint8_t ZERO[5] = {};
    return r.mods == mods && r.reserved == 0 && r.keys[0] == key && !memcmp(r.keys + 1, ZERO, 5);
}

/* Busca el elemento corto "Report ID n" (0x85 n) en el descriptor. */
static bool hasReportId(uint8_t id) {
    for (size_t i = 0; i + 1 < hid::REPORT_MAP_LEN; i++)
        if (hid::REPORT_MAP[i] == 0x85 && hid::REPORT_MAP[i + 1] == id) return true;
    return false;
}

Result runHid() {
    s_r = Result{0, 0};
    using namespace hid;
    KbdReport q[MAX_KEY_SEQ];

    int n = keySequence(0, 0x04, q);
    check(n == 2 && rep(q[0], 0, 0x04) && rep(q[1], 0, 0), "tecla sola: pulsa y suelta");

    n = keySequence(kb::MOD_CTRL | kb::MOD_SHIFT, 0x1D, q);
    check(n == 4 && rep(q[0], 0x01, 0) && rep(q[1], 0x03, 0) && rep(q[2], 0x03, 0x1D) && rep(q[3], 0, 0),
          "Ctrl+Shift+Z: modificadores de uno en uno, luego tecla, luego suelta");

    n = keySequence(kb::MOD_ALTGR, 0x14, q);
    check(n == 3 && rep(q[0], 0x40, 0) && rep(q[1], 0x40, 0x14) && rep(q[2], 0, 0), "AltGr+Q (@ en LA)");

    n = keySequence(0xFF, 0x04, q);
    check(n == MAX_KEY_SEQ && rep(q[3], 0x47, 0) && rep(q[MAX_KEY_SEQ - 1], 0, 0),
          "solo se usan Ctrl/Shift/Alt/AltGr y cabe en MAX_KEY_SEQ");

    check(letterKey('z') == 0x1D && letterKey('Y') == 0x1C && letterKey('a') == 0x04 && letterKey('1') == 0,
          "letras a codigos HID");

    check(normToAbs(0) == 0 && normToAbs(1) == ABS_MAX && normToAbs(0.5f) == 16384 && normToAbs(-3) == 0 &&
          normToAbs(7) == ABS_MAX && normToAbs(NAN) == 0, "coordenada absoluta recortada a 0..32767");

    /* Teclado (Usage Page Desktop 0x05 0x01, Usage Keyboard 0x09 0x06)
     * seguido del puntero; la longitud exacta sale en el log. */
    check(REPORT_MAP_LEN > 100 && REPORT_MAP[0] == 0x05 && REPORT_MAP[1] == 0x01 && REPORT_MAP[2] == 0x09 &&
          REPORT_MAP[3] == 0x06, "descriptor BLE empieza por el teclado");
    check(hasReportId(RID_KEYBOARD) && hasReportId(RID_MOUSE) && hasReportId(RID_MOUSE_REL),
          "descriptor BLE con los ID 1, 2 y 3");

    int8_t st[4];
    n = relSteps(300, st, 4);
    check(n == 3 && st[0] == 127 && st[1] == 127 && st[2] == 46, "relativo: 300 = 127+127+46");
    n = relSteps(-5, st, 4);
    check(n == 1 && st[0] == -5 && relSteps(0, st, 4) == 0, "relativo: negativo y cero");
    n = relSteps(1000, st, 2);
    check(n == 2 && st[0] == 127 && st[1] == 127, "relativo: se corta en max");

    LOG_I("SELFTEST hid: %d OK / %d fallos (descriptor %u B)", s_r.passed, s_r.failed, (unsigned)REPORT_MAP_LEN);
    return s_r;
}

} /* namespace selftest */
