/*
 * theme.h — Tokens de color de la identidad visual (RGB565).
 *
 * Una sola paleta oscura por ahora (F1). Los modos claro y personalizado
 * llegan en F6 sustituyendo estos tokens por una paleta activa, igual que
 * hizo la calculadora (COL_* → theme::pal), sin tocar los usos.
 * Los mismos valores hex se usan en la interfaz web (web/css).
 */
#ifndef S3TS_THEME_H
#define S3TS_THEME_H

#include <stdint.h>

namespace theme {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

constexpr uint16_t BG       = rgb(0x0F, 0x11, 0x15);  /* fondo            */
constexpr uint16_t SURFACE  = rgb(0x1A, 0x1D, 0x24);  /* barras, tarjetas */
constexpr uint16_t SURFACE2 = rgb(0x25, 0x2A, 0x33);  /* botón en reposo  */
constexpr uint16_t BORDER   = rgb(0x2E, 0x34, 0x40);
constexpr uint16_t TEXT     = rgb(0xE8, 0xEA, 0xED);
constexpr uint16_t TEXT_DIM = rgb(0x8A, 0x93, 0xA3);
constexpr uint16_t ACCENT   = rgb(0x4F, 0x8C, 0xFF);  /* azul de marca    */
constexpr uint16_t ACCENT_D = rgb(0x2B, 0x4F, 0x99);  /* acento pulsado   */
constexpr uint16_t OK       = rgb(0x3D, 0xDC, 0x97);
constexpr uint16_t WARN     = rgb(0xFF, 0xB5, 0x47);
constexpr uint16_t ERR      = rgb(0xFF, 0x5C, 0x6C);
constexpr uint16_t INK      = rgb(0xFF, 0xFF, 0xFF);  /* tinta por defecto */

/* Convierte 0xRRGGBB (formato del registro de trazos y de la web). */
constexpr uint16_t rgb24(uint32_t c) {
    return rgb((uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
}

/* Lienzo de dibujo: el fondo es también el color de la goma. */
constexpr uint32_t CANVAS_RGB = 0x0F1115;
constexpr uint16_t CANVAS     = rgb24(CANVAS_RGB);

/* Tintas: elegidas para leerse sobre el lienzo oscuro (contraste ≥ 3:1
 * salvo el gris, que es deliberadamente tenue para guías). */
constexpr int INK_COUNT = 10;
constexpr uint32_t INKS[INK_COUNT] = {
    0xFFFFFF, 0x8A93A3, 0x4F8CFF, 0x3DD6F5, 0x3DDC97,
    0xFFD447, 0xFF8A3D, 0xFF5C6C, 0xB57BFF, 0xFF7AC6,
};

/* Geometría común: barra superior y radio de esquinas. */
constexpr int HEADER_H = 28;
constexpr int RADIUS   = 8;

} /* namespace theme */

#endif /* S3TS_THEME_H */
