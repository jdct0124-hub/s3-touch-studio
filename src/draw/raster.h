/*
 * raster.h — Pincel redondo sobre un búfer RGB565 en memoria (sin Arduino).
 *
 * Se pinta en el lienzo sombra (PSRAM) y luego se copia a la TFT solo el
 * rectángulo tocado. Pintar en memoria en vez de directamente en la TFT:
 *   - un trazo grueso son muchos discos solapados; en memoria cuestan
 *     ciclos de CPU, por SPI costarían una transacción cada uno;
 *   - cerrar un menú o deshacer repone el lienzo sin releer la pantalla
 *     (la lectura por MISO del ILI9341 resultó no fiable en esta placa).
 *
 * El pincel es un disco de DIÁMETRO = grosor, estampado en cada paso de
 * Bresenham entre dos puntos: el trazo sale con extremos redondos y el
 * mismo grosor en cualquier dirección.
 */
#ifndef S3TS_RASTER_H
#define S3TS_RASTER_H

#include <stdint.h>

namespace draw {

static const int MAX_BRUSH = 16;        /* grosor máximo en px */

struct Rect {
    int16_t x0, y0, x1, y1;             /* inclusivo; vacío si x1 < x0 */
    void reset() { x0 = y0 = 32767; x1 = y1 = -32768; }
    bool empty() const { return x1 < x0 || y1 < y0; }
    void add(int ax0, int ay0, int ax1, int ay1);
};

struct Surface {
    uint16_t* px;                       /* fila a fila, w*h píxeles */
    int16_t   w, h;
};

void fill(Surface& s, uint16_t color);
/* Disco de diámetro 'width' centrado en (x, y), recortado al búfer. */
void dot(Surface& s, int x, int y, int width, uint16_t color, Rect* dirty);
/* Segmento con pincel redondo. No repinta el disco de (x0, y0): ya lo
 * pintó el segmento anterior (o dot() al empezar el trazo). */
void segment(Surface& s, int x0, int y0, int x1, int y1, int width,
             uint16_t color, Rect* dirty);
/* Píxeles que ocupa un disco de ese grosor (para el self-test). */
int  discArea(int width);

} /* namespace draw */

#endif /* S3TS_RASTER_H */
