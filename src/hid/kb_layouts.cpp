#include "kb_layouts.h"

/* Tablas del core (definidas en libraries/USB/src/keyboardLayout/). En el
 * build de host del self-test no existen, pero el self-test corre en la
 * placa, así que siempre se enlazan. */
extern const uint8_t KeyboardLayout_en_US[128];
extern const uint8_t KeyboardLayout_es_ES[128];

namespace kb {

static const uint8_t SH = 0x80, AG = 0x40;

/* Latinoamericano (Windows 0x080A), teclado ISO. [Conocimiento: posiciones
 * estándar de la distribución; verificado por el usuario escribiendo.] */
static const uint8_t LAYOUT_LA_MAP[128] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0x2a, 0x2b, 0x28, 0, 0, 0, 0, 0,    /* 0x00: BS TAB LF */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0x2c,          /* ' ' */  0x1e | SH,     /* !  */  0x1f | SH,     /* "  */  0x20 | SH,     /* #  */
    0x21 | SH,     /* $   */  0x22 | SH,     /* %  */  0x23 | SH,     /* &  */  0x2d,          /* '  */
    0x25 | SH,     /* (   */  0x26 | SH,     /* )  */  0x30 | SH,     /* *  */  0x30,          /* +  */
    0x36,          /* ,   */  0x38,          /* -  */  0x37,          /* .  */  0x24 | SH,     /* /  */
    0x27, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,                  /* 0..9 */
    0x37 | SH,     /* :   */  0x36 | SH,     /* ;  */  0x32,          /* <  */  0x27 | SH,     /* =  */
    0x32 | SH,     /* >   */  0x2d | SH,     /* ?  */  0x14 | AG,     /* @ = AltGr+Q */
    0x04 | SH, 0x05 | SH, 0x06 | SH, 0x07 | SH, 0x08 | SH, 0x09 | SH, 0x0a | SH, 0x0b | SH, /* A..H */
    0x0c | SH, 0x0d | SH, 0x0e | SH, 0x0f | SH, 0x10 | SH, 0x11 | SH, 0x12 | SH, 0x13 | SH, /* I..P */
    0x14 | SH, 0x15 | SH, 0x16 | SH, 0x17 | SH, 0x18 | SH, 0x19 | SH, 0x1a | SH, 0x1b | SH, /* Q..X */
    0x1c | SH, 0x1d | SH,                                                         /* Y Z */
    0x34 | SH,     /* [   */  0x2d | AG,     /* \  */  0x31 | SH,     /* ]  */  0x34 | AG,     /* ^  */
    0x38 | SH,     /* _   */  0x31 | AG,     /* `  */
    0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, /* a..m */
    0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, /* n..z */
    0x34,          /* {   */  0x35,          /* |  */  0x31,          /* }  */  0x30 | AG,     /* ~  */
    0,             /* DEL */
};

static_assert(sizeof(LAYOUT_LA_MAP) == 128, "la tabla debe cubrir los 128 ASCII");

static const uint8_t* table(Layout l) {
    switch (l) {
        case LAYOUT_ES: return KeyboardLayout_es_ES;
        case LAYOUT_US: return KeyboardLayout_en_US;
        default:        return LAYOUT_LA_MAP;
    }
}

const char* layoutName(Layout l) {
    switch (l) {
        case LAYOUT_ES: return "ES";
        case LAYOUT_US: return "US";
        default:        return "LA";
    }
}

/* Decodificación idéntica a USBHIDKeyboard::press() del core. */
static bool decode(uint8_t e, uint8_t* key, uint8_t* mods) {
    if (!e) return false;
    uint8_t m = 0;
    if (e & SH) { m |= MOD_SHIFT; e &= (uint8_t)~SH; }
    if (e & AG) { m |= MOD_ALTGR; e &= (uint8_t)~AG; }
    if (e == 0x32) e = 0x64;                  /* tecla ISO junto a Shift izquierdo */
    *key = e;
    *mods = m;
    return true;
}

bool plan(Layout l, char c, uint8_t* key, uint8_t* mods) {
    uint8_t u = (uint8_t)c;
    if (u >= 128 || l >= LAYOUT_COUNT) return false;
    return decode(table(l)[u], key, mods);
}

bool planSpecial(Layout l, Special s, uint8_t* key, uint8_t* mods) {
    /* {LA, ES}; US no tiene ninguno de estos caracteres. */
    struct P { uint8_t k, m; };
    static const P LA[] = { {0x33, 0}, {0x33, MOD_SHIFT}, {0x2e, 0}, {0x2e, MOD_SHIFT},
                            {0x35, MOD_SHIFT}, {0x2f, 0}, {0x2f, MOD_SHIFT} };
    static const P ES[] = { {0x33, 0}, {0x33, MOD_SHIFT}, {0x2e, MOD_SHIFT}, {0x2e, 0},
                            {0x35, MOD_SHIFT}, {0x34, 0}, {0x34, MOD_SHIFT} };
    if (s < SP_NTILDE || s > SP_DEAD_DIAERESIS || l == LAYOUT_US) return false;
    const P& p = (l == LAYOUT_ES ? ES : LA)[s - SP_NTILDE];
    *key = p.k;
    *mods = p.m;
    return true;
}

} /* namespace kb */
