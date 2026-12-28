/*
 * icons.h — Iconografía vectorial de la pantalla del equipo.
 *
 * Todos los iconos se dibujan con primitivas GFX en una caja de 20x20 px
 * centrada en (cx, cy), trazo de 2 px y esquinas redondeadas: misma
 * familia visual en toda la interfaz y cero bytes de mapas de bits.
 * 'bg' es el color de fondo, para los cortes en negativo.
 */
#ifndef S3TS_ICONS_H
#define S3TS_ICONS_H

#include <stdint.h>

namespace ui {

enum Icon : uint8_t {
    ICON_HOME = 0, ICON_PEN, ICON_ERASER, ICON_UNDO, ICON_REDO, ICON_TRASH,
    ICON_MOUSE, ICON_KEYBOARD, ICON_SLIDERS, ICON_TABLET, ICON_RCLICK, ICON_EYE, ICON_POINTER, ICON_LCLICK, ICON_TV,
};

void icon(Icon i, int cx, int cy, uint16_t fg, uint16_t bg);

} /* namespace ui */

#endif /* S3TS_ICONS_H */
