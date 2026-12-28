#include "hid_report.h"
#include <math.h>
#include <string.h>
#include "kb_layouts.h"

namespace hid {

int16_t normToAbs(float n) {
    if (!(n > 0)) n = 0;                /* también NaN */
    else if (n > 1) n = 1;
    return (int16_t)lroundf(n * ABS_MAX);
}

uint8_t letterKey(char c) {
    if (c >= 'a' && c <= 'z') return (uint8_t)(0x04 + (c - 'a'));
    if (c >= 'A' && c <= 'Z') return (uint8_t)(0x04 + (c - 'A'));
    return 0;
}

int relSteps(int32_t delta, int8_t* out, int max) {
    int n = 0;
    while (delta != 0 && n < max) {
        int32_t s = delta > 127 ? 127 : delta < -127 ? -127 : delta;
        out[n++] = (int8_t)s;
        delta -= s;
    }
    return n;
}

int keySequence(uint8_t mods, uint8_t key, KbdReport out[MAX_KEY_SEQ]) {
    static const uint8_t ORDER[] = { kb::MOD_CTRL, kb::MOD_SHIFT, kb::MOD_ALT, kb::MOD_ALTGR };
    int n = 0;
    uint8_t held = 0;
    memset(out, 0, sizeof(KbdReport) * MAX_KEY_SEQ);
    for (uint8_t m : ORDER) {
        if (!(mods & m)) continue;
        held |= m;
        out[n++].mods = held;
    }
    out[n].mods = held;
    out[n].keys[0] = key;
    n++;
    n++;                                /* suelta: informe todo a cero */
    return n;
}

} /* namespace hid */
