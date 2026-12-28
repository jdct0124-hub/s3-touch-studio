/*
 * engine.h — DrawingEngine: lienzo, herramientas, deshacer y eventos.
 *
 * Dueño de:
 *   - el lienzo sombra RGB565 (PSRAM) del que sale todo lo que se ve;
 *   - el registro de operaciones (stroke_log.h), también en PSRAM;
 *   - la herramienta activa (lápiz/goma, color, grosor).
 * Cada cambio se publica en el bus (events.h) para la web y la consola.
 *
 * La TFT solo se toca en blit(): copia el rectángulo pedido desde el lienzo.
 * Quien lo usa (screen_draw) decide dónde está el lienzo en pantalla y
 * cuándo hay algo encima (menús) que no se debe pisar.
 *
 * Capacidad: 65 536 puntos (256 KB) y 2048 operaciones. A 100 Hz eso son
 * ~11 min de trazo continuo; al llenarse, el trazo se corta y la pantalla
 * lo avisa (limpiar o deshacer libera sitio).
 */
#ifndef S3TS_DRAW_ENGINE_H
#define S3TS_DRAW_ENGINE_H

#include <stdint.h>
#include "stroke_log.h"
#include "raster.h"
#include "../core/events.h"

namespace draw {

static const int16_t  CANVAS_W  = 320;
static const int16_t  CANVAS_H  = 172;
static const uint32_t MAX_POINTS = 65536;
static const uint16_t MAX_OPS    = 2048;

/* Grosores ofrecidos en la interfaz (px). */
static const int WIDTH_COUNT = 5;
static const uint8_t WIDTHS[WIDTH_COUNT] = { 1, 2, 4, 7, 11 };

struct ToolState {
    uint8_t  tool  = TOOL_PEN;
    uint8_t  width = 2;
    uint8_t  eraserWidth = 11;
    uint32_t rgb   = 0xFFFFFF;
};

bool begin();                       /* reserva búferes y carga el guardado */
bool ready();

const ToolState& tools();
/* Cambios de herramienta: validan, publican TOOL_CHANGE y cuentan como
 * revisión (la pantalla se repinta si el cambio vino de la web). */
void setTool(uint8_t tool);
bool setWidth(uint8_t w);           /* del lápiz o de la goma, según la activa */
void setColor(uint32_t rgb);        /* además vuelve al lápiz */
/* Contador que sube con cada cambio del dibujo o de la herramienta. */
uint32_t revision();
const StrokeLog& strokes();

/* Trazo en coordenadas de LIENZO. penDown devuelve false si no hay sitio. */
bool penDown(int x, int y);
void penMove(int x, int y);
void penUp();
bool drawing();
bool full();                        /* el último trazo se cortó por espacio */

bool undo();
bool redo();
bool clear();

/* Copia a la TFT el rectángulo del lienzo r (coordenadas de lienzo), con
 * el lienzo colocado en (ox, oy) de la pantalla. */
void blit(const Rect& r, int ox, int oy);
void blitAll(int ox, int oy);
/* Rectángulo modificado desde la última vez (y lo vacía). */
Rect takeDirty();

/* Persistencia (storage.cpp). */
bool save();                        /* solo si hay cambios sin guardar */
bool load();
bool dirtySinceSave();
uint32_t lastChangeMs();

/* Copia coherente de TODO el registro (incluido lo de rehacer) para
 * sincronizar un cliente nuevo; segura desde otra tarea. Los búferes deben
 * admitir MAX_OPS operaciones y MAX_POINTS puntos. */
struct Snapshot {
    const Op* ops;
    const Point* pts;
    uint16_t visible, total;
    uint32_t nPts;
    ToolState tools;
};
/* 'inLock' (opcional) se ejecuta con el cerrojo aún tomado, justo tras la
 * copia: la tarea de red vacía ahí su cola para separar lo anterior a la
 * copia (ya incluido en ella) de lo posterior. */
bool snapshot(Snapshot& out, Op* ops, Point* pts, void (*inLock)(void*) = nullptr, void* arg = nullptr);

/* Envía a 'fn' (solo a él) DRAW_INFO y el dibujo visible completo como
 * eventos: lo usa un cliente que se acaba de conectar para ponerse al día. */
void replay(events::Listener fn);

} /* namespace draw */

#endif /* S3TS_DRAW_ENGINE_H */
