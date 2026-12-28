/*
 * kb_layouts.h — Traducción carácter → tecla HID según la distribución de
 * teclado que tenga configurada la PC (sin Arduino; probado en self-test).
 *
 * El USB HID envía POSICIONES de tecla, no caracteres: la PC las interpreta
 * con su distribución. Si no coinciden, '@', '{', '<' o '¿' salen cambiados.
 * La PC del usuario usa "Latinoamericano" (Windows 0x080A, comprobado en
 * el registro el 2026-11-03), que el core no trae: la tabla LA es propia.
 *
 * Formato de tabla igual que el del core (KeyboardLayout.h): código HID
 * | SHIFT (0x80) o | ALT_GR (0x40); 0x32 representa la tecla ISO 0x64.
 */
#ifndef S3TS_KB_LAYOUTS_H
#define S3TS_KB_LAYOUTS_H

#include <stdint.h>

namespace kb {

enum Layout : uint8_t { LAYOUT_LA = 0, LAYOUT_ES, LAYOUT_US, LAYOUT_COUNT };

/* Caracteres que no son ASCII (o que son teclas muertas). */
enum Special : uint8_t {
    SP_NTILDE = 1, SP_NTILDE_UP, SP_IQUEST, SP_IEXCL, SP_DEGREE,
    SP_DEAD_ACUTE, SP_DEAD_DIAERESIS,
};

static const uint8_t MOD_SHIFT = 0x02, MOD_ALTGR = 0x40, MOD_CTRL = 0x01, MOD_ALT = 0x04;

/* Teclas de control (códigos de uso HID). */
static const uint8_t K_ENTER = 0x28, K_ESC = 0x29, K_BACKSPACE = 0x2A, K_TAB = 0x2B,
                     K_DELETE = 0x4C, K_RIGHT = 0x4F, K_LEFT = 0x50, K_DOWN = 0x51, K_UP = 0x52;

const char* layoutName(Layout l);

/* Plan para escribir un carácter ASCII: tecla + modificadores (MOD_*).
 * false si esa distribución no puede producirlo directamente. */
bool plan(Layout l, char c, uint8_t* key, uint8_t* mods);
bool planSpecial(Layout l, Special s, uint8_t* key, uint8_t* mods);

} /* namespace kb */

#endif /* S3TS_KB_LAYOUTS_H */
