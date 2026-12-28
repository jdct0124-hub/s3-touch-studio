/*
 * selftest_kb.cpp — Pruebas de la traducción carácter → tecla HID (F5).
 * Comprueba la tabla Latinoamericana propia y que las del core (ES, US)
 * están enlazadas y se decodifican igual que en USBHIDKeyboard::press().
 */
#include "selftest.h"
#include <Arduino.h>
#include "log.h"
#include "../hid/kb_layouts.h"

namespace selftest {

static Result s_r;

static void check(bool ok, const char* name) {
    if (ok) s_r.passed++;
    else { s_r.failed++; LOG_E("SELFTEST [FALLO] %s", name); }
}

static bool is(kb::Layout l, char c, uint8_t key, uint8_t mods) {
    uint8_t k = 0, m = 0;
    return kb::plan(l, c, &k, &m) && k == key && m == mods;
}

static bool isSp(kb::Layout l, kb::Special s, uint8_t key, uint8_t mods) {
    uint8_t k = 0, m = 0;
    return kb::planSpecial(l, s, &k, &m) && k == key && m == mods;
}

Result runKb() {
    s_r = Result{0, 0};
    using namespace kb;
    check(is(LAYOUT_LA, 'a', 0x04, 0) && is(LAYOUT_LA, 'A', 0x04, MOD_SHIFT), "LA: letras");
    check(is(LAYOUT_LA, '@', 0x14, MOD_ALTGR), "LA: @ = AltGr+Q");
    check(is(LAYOUT_LA, '<', 0x64, 0) && is(LAYOUT_LA, '>', 0x64, MOD_SHIFT), "LA: < > en la tecla ISO");
    check(is(LAYOUT_LA, '{', 0x34, 0) && is(LAYOUT_LA, '}', 0x31, 0), "LA: llaves");
    check(is(LAYOUT_LA, '?', 0x2d, MOD_SHIFT) && is(LAYOUT_LA, '/', 0x24, MOD_SHIFT), "LA: ? y /");
    check(is(LAYOUT_LA, '\n', 0x28, 0), "LA: salto de linea = Enter");
    check(isSp(LAYOUT_LA, SP_NTILDE, 0x33, 0) && isSp(LAYOUT_LA, SP_IQUEST, 0x2e, 0), "LA: n con tilde y apertura de ?");
    check(is(LAYOUT_ES, '@', 0x1f, MOD_ALTGR), "ES: tabla del core enlazada (@ = AltGr+2)");
    check(is(LAYOUT_US, '@', 0x1f, MOD_SHIFT), "US: tabla del core enlazada (@ = Shift+2)");
    uint8_t k, m;
    check(!planSpecial(LAYOUT_US, SP_NTILDE, &k, &m), "US: sin n con tilde");
    check(!plan(LAYOUT_LA, (char)200, &k, &m), "no ASCII rechazado");
    LOG_I("SELFTEST teclado: %d OK / %d fallos", s_r.passed, s_r.failed);
    return s_r;
}

} /* namespace selftest */
