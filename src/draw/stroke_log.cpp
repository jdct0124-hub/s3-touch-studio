#include "stroke_log.h"

namespace draw {

void StrokeLog::init(Point* pts, uint32_t ptCap, Op* ops, uint16_t opCap) {
    pts_ = pts;
    ptCap_ = pts ? ptCap : 0;
    ops_ = ops;
    opCap_ = ops ? opCap : 0;
    reset();
}

void StrokeLog::reset() {
    ptUsed_ = 0;
    visible_ = total_ = 0;
    open_ = false;
    /* nextId_ NO vuelve a 1: la web distingue trazos de antes y después. */
}

/* Descarta lo que "rehacer" podía recuperar y libera sus puntos: los puntos
 * se guardan en orden, así que basta con retroceder hasta el final del
 * último trazo visible. */
void StrokeLog::dropRedo() {
    total_ = visible_;
    ptUsed_ = 0;
    for (int i = visible_ - 1; i >= 0; i--) {
        if (ops_[i].kind == OP_STROKE) { ptUsed_ = ops_[i].first + ops_[i].count; break; }
    }
}

bool StrokeLog::beginStroke(uint8_t tool, uint8_t width, uint32_t rgb) {
    if (open_ || !ops_) return false;
    dropRedo();
    if (total_ >= opCap_ || ptUsed_ >= ptCap_) return false;
    Op& o = ops_[total_];
    o.first = ptUsed_;
    o.count = 0;
    o.id = nextId_++;
    o.rgb = rgb & 0xFFFFFFu;
    o.kind = OP_STROKE;
    o.tool = tool;
    o.width = width;
    o.reserved = 0;
    total_++;
    visible_ = total_;
    open_ = true;
    return true;
}

bool StrokeLog::addPoint(int16_t x, int16_t y) {
    if (!open_) return false;
    Op& o = ops_[total_ - 1];
    if (o.count > 0) {
        const Point& p = pts_[o.first + o.count - 1];
        if (p.x == x && p.y == y) return true;      /* repetido: nada que hacer */
    }
    if (ptUsed_ >= ptCap_ || o.count == 0xFFFF) return false;
    pts_[ptUsed_].x = x;
    pts_[ptUsed_].y = y;
    ptUsed_++;
    o.count++;
    return true;
}

void StrokeLog::endStroke() {
    if (!open_) return;
    open_ = false;
    /* Un trazo sin puntos (sin sitio desde el primero) no existe. */
    if (ops_[total_ - 1].count == 0) { total_--; visible_ = total_; }
}

bool StrokeLog::clear() {
    if (open_ || empty()) return false;
    dropRedo();
    if (total_ >= opCap_) return false;
    Op& o = ops_[total_];
    o.first = ptUsed_;
    o.count = 0;
    o.id = nextId_++;
    o.rgb = 0;
    o.kind = OP_CLEAR;
    o.tool = 0;
    o.width = 0;
    o.reserved = 0;
    total_++;
    visible_ = total_;
    return true;
}

bool StrokeLog::undo() {
    if (!canUndo()) return false;
    visible_--;
    return true;
}

bool StrokeLog::redo() {
    if (!canRedo()) return false;
    visible_++;
    return true;
}

uint16_t StrokeLog::firstToRender() const {
    for (int i = visible_ - 1; i >= 0; i--)
        if (ops_[i].kind == OP_CLEAR) return (uint16_t)(i + 1);
    return 0;
}

bool StrokeLog::adopt(uint16_t nOps, uint32_t nPts) {
    reset();
    if (nOps > opCap_ || nPts > ptCap_) return false;
    /* Cada trazo debe empezar donde acabó el anterior y caber en nPts:
     * así un archivo corrupto no puede apuntar fuera del búfer. */
    uint32_t next = 0;
    uint16_t maxId = 0;
    for (uint16_t i = 0; i < nOps; i++) {
        const Op& o = ops_[i];
        if (o.kind == OP_STROKE) {
            if (o.first != next || o.count == 0 || o.first + o.count > nPts) return false;
            if (o.width == 0 || o.tool > TOOL_ERASER) return false;
            next += o.count;
        } else if (o.kind != OP_CLEAR) {
            return false;
        }
        if (o.id > maxId) maxId = o.id;
    }
    if (next != nPts) return false;
    ptUsed_ = nPts;
    visible_ = total_ = nOps;
    nextId_ = (uint16_t)(maxId + 1);
    return true;
}

} /* namespace draw */
