/*
 * stroke_log.h — Registro vectorial del dibujo con deshacer/rehacer (sin Arduino).
 *
 * El dibujo es una lista de OPERACIONES (trazo o limpiar) más un cursor:
 *   - las operaciones [0, visible) son el dibujo actual;
 *   - las de [visible, total) son lo que "rehacer" puede recuperar;
 *   - una operación nueva descarta la parte de rehacer.
 * Limpiar es una operación más, así que también se puede deshacer.
 *
 * Esta misma lista es el formato del archivo guardado y lo que se replica en
 * la interfaz web (F3): ambos lados aplican las mismas reglas de cursor, así
 * que basta con transmitir los cambios, nunca la imagen.
 *
 * Los búferes los reserva quien llama (PSRAM): aquí no hay malloc, y la
 * lógica se prueba con datos sintéticos en el self-test.
 */
#ifndef S3TS_STROKE_LOG_H
#define S3TS_STROKE_LOG_H

#include <stdint.h>

namespace draw {

enum OpKind : uint8_t { OP_STROKE = 1, OP_CLEAR = 2 };
enum Tool : uint8_t { TOOL_PEN = 0, TOOL_ERASER = 1 };

struct Point { int16_t x, y; };

struct Op {
    uint32_t first;     /* índice del primer punto (solo OP_STROKE) */
    uint16_t count;     /* número de puntos                         */
    uint16_t id;        /* identificador creciente, para la web     */
    uint32_t rgb;       /* 0xRRGGBB (la goma se pinta con el fondo) */
    uint8_t  kind;      /* OpKind                                   */
    uint8_t  tool;      /* Tool                                     */
    uint8_t  width;     /* grosor en px                             */
    uint8_t  reserved;
};

class StrokeLog {
public:
    void init(Point* pts, uint32_t ptCap, Op* ops, uint16_t opCap);
    void reset();

    /* Abre un trazo. false si no queda sitio (operaciones o puntos). */
    bool beginStroke(uint8_t tool, uint8_t width, uint32_t rgb);
    /* Añade un punto al trazo abierto; ignora repetidos consecutivos.
     * false si no queda sitio: el trazo se queda como esté. */
    bool addPoint(int16_t x, int16_t y);
    void endStroke();
    bool strokeOpen() const { return open_; }

    /* Añade una operación de limpiar; false si el lienzo ya está vacío. */
    bool clear();
    bool undo();
    bool redo();
    bool canUndo() const { return !open_ && visible_ > 0; }
    bool canRedo() const { return !open_ && visible_ < total_; }

    uint16_t visible() const { return visible_; }
    uint16_t total() const { return total_; }
    const Op& op(uint16_t i) const { return ops_[i]; }
    const Point* points(const Op& o) const { return pts_ + o.first; }
    /* Primera operación que hay que pintar: la siguiente al último limpiar
     * visible (lo anterior queda tapado). */
    uint16_t firstToRender() const;
    /* ¿Hay algo dibujado? (para no apilar limpiezas vacías) */
    bool empty() const { return firstToRender() >= visible_; }

    uint32_t pointsUsed() const { return ptUsed_; }
    uint32_t pointCapacity() const { return ptCap_; }
    uint16_t opCapacity() const { return opCap_; }
    uint16_t nextId() const { return nextId_; }

    /* Restaura un estado completo (carga de archivo): las operaciones y los
     * puntos ya están copiados en los búferes. Valida coherencia. */
    bool adopt(uint16_t nOps, uint32_t nPts);

private:
    Point*   pts_ = nullptr;
    Op*      ops_ = nullptr;
    uint32_t ptCap_ = 0, ptUsed_ = 0;
    uint16_t opCap_ = 0, visible_ = 0, total_ = 0;
    uint16_t nextId_ = 1;
    bool     open_ = false;

    void dropRedo();
};

} /* namespace draw */

#endif /* S3TS_STROKE_LOG_H */
