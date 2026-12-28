#include "engine.h"
#include "engine_priv.h"
#include <Arduino.h>
#include <string.h>
#include <freertos/semphr.h>
#include "../core/log.h"
#include "../core/psram.h"
#include "../hal/display.h"
#include "../ui/theme.h"

namespace draw {

static uint16_t*  s_canvas = nullptr;
static Point*     s_pts = nullptr;
static Op*        s_ops = nullptr;
static StrokeLog  s_log;
static ToolState  s_tools;
static Rect       s_dirty;
static bool       s_ready = false, s_drawing = false, s_full = false;
static bool       s_unsaved = false;
static uint32_t   s_changeMs = 0;
static int16_t    s_lastX = 0, s_lastY = 0;
static uint8_t    s_strokeW = 2;
static uint16_t   s_strokeC = 0xFFFF;
static uint32_t   s_rev = 0;
static SemaphoreHandle_t s_mutex = nullptr;
static StaticSemaphore_t s_mutexBuf;

/* El registro lo escribe solo la tarea de UI, pero la tarea de red lo lee
 * para sincronizar a un cliente nuevo: cada modificación + su evento van
 * dentro del cerrojo, así la copia y el flujo de eventos casan sin huecos. */
struct Guard {
    Guard()  { if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY); }
    ~Guard() { if (s_mutex) xSemaphoreGive(s_mutex); }
};

static Surface surface() { return Surface{ s_canvas, CANVAS_W, CANVAS_H }; }

static uint16_t colorOf(const Op& o) {
    return o.tool == TOOL_ERASER ? theme::CANVAS : theme::rgb24(o.rgb);
}

static void changed() {
    s_unsaved = true;
    s_changeMs = millis();
    s_rev++;
}

static void emit(events::Type t, uint16_t id = 0, int16_t x = 0, int16_t y = 0,
                 uint8_t tool = 0, uint8_t width = 0, uint32_t rgb = 0) {
    events::Event e = { t, tool, width, id, x, y, rgb };
    events::publish(e);
}

bool begin() {
    s_mutex = xSemaphoreCreateMutexStatic(&s_mutexBuf);
    s_dirty.reset();
    s_canvas = (uint16_t*)psram::alloc((size_t)CANVAS_W * CANVAS_H * sizeof(uint16_t));
    s_pts = (Point*)psram::alloc(MAX_POINTS * sizeof(Point));
    s_ops = (Op*)psram::alloc(MAX_OPS * sizeof(Op));
    if (!s_canvas || !s_pts || !s_ops) {
        LOG_E("Dibujo: sin memoria para el lienzo (%u KB PSRAM libres)",
              (unsigned)(psram::freeBytes() / 1024));
        psram::release(s_canvas); psram::release(s_pts); psram::release(s_ops);
        s_canvas = nullptr; s_pts = nullptr; s_ops = nullptr;
        return false;
    }
    s_log.init(s_pts, MAX_POINTS, s_ops, MAX_OPS);
    s_ready = true;
    if (!load()) priv::rerender();
    LOG_I("Dibujo: lienzo %dx%d, capacidad %lu puntos / %u operaciones, %u operaciones cargadas",
          CANVAS_W, CANVAS_H, (unsigned long)MAX_POINTS, MAX_OPS, s_log.visible());
    return true;
}

bool ready() { return s_ready; }
const ToolState& tools() { return s_tools; }
uint32_t revision() { return s_rev; }

static void toolChanged() {
    s_rev++;
    const bool er = s_tools.tool == TOOL_ERASER;
    emit(events::TOOL_CHANGE, 0, 0, 0, s_tools.tool, er ? s_tools.eraserWidth : s_tools.width,
         er ? theme::CANVAS_RGB : s_tools.rgb);
}

static bool validWidth(uint8_t w) {
    for (int i = 0; i < WIDTH_COUNT; i++) if (WIDTHS[i] == w) return true;
    return false;
}

void setTool(uint8_t tool) {
    if (tool > TOOL_ERASER) return;
    Guard g;
    s_tools.tool = tool;
    toolChanged();
}

bool setWidth(uint8_t w) {
    if (!validWidth(w)) return false;
    Guard g;
    if (s_tools.tool == TOOL_ERASER) s_tools.eraserWidth = w;
    else s_tools.width = w;
    toolChanged();
    return true;
}

void setColor(uint32_t rgb) {
    Guard g;
    s_tools.rgb = rgb & 0xFFFFFFu;
    s_tools.tool = TOOL_PEN;                  /* elegir color = volver a escribir */
    toolChanged();
}

bool snapshot(Snapshot& out, Op* ops, Point* pts, void (*inLock)(void*), void* arg) {
    if (!s_ready || !ops || !pts) return false;
    Guard g;
    out.total = s_log.total();
    out.visible = s_log.visible();
    out.nPts = s_log.pointsUsed();
    out.tools = s_tools;
    out.ops = ops;
    out.pts = pts;
    memcpy(ops, s_ops, (size_t)out.total * sizeof(Op));
    memcpy(pts, s_pts, (size_t)out.nPts * sizeof(Point));
    if (inLock) inLock(arg);
    return true;
}
const StrokeLog& strokes() { return s_log; }
bool drawing() { return s_drawing; }
bool full() { return s_full; }

static void renderOp(Surface& s, const Op& o) {
    if (o.kind != OP_STROKE || o.count == 0) return;
    const Point* p = s_log.points(o);
    uint16_t c = colorOf(o);
    dot(s, p[0].x, p[0].y, o.width, c, nullptr);
    for (uint16_t i = 1; i < o.count; i++)
        segment(s, p[i - 1].x, p[i - 1].y, p[i].x, p[i].y, o.width, c, nullptr);
}

namespace priv {

StrokeLog& logMut() { return s_log; }
Point* pointBuf() { return s_pts; }
Op* opBuf() { return s_ops; }
void markSaved() { s_unsaved = false; }

void rerender() {
    if (!s_ready) return;
    Surface s = surface();
    fill(s, theme::CANVAS);
    for (uint16_t i = s_log.firstToRender(); i < s_log.visible(); i++) renderOp(s, s_log.op(i));
    s_dirty.add(0, 0, CANVAS_W - 1, CANVAS_H - 1);
}

} /* namespace priv */

static int16_t clampX(int x) { return (int16_t)(x < 0 ? 0 : x >= CANVAS_W ? CANVAS_W - 1 : x); }
static int16_t clampY(int y) { return (int16_t)(y < 0 ? 0 : y >= CANVAS_H ? CANVAS_H - 1 : y); }

bool penDown(int x, int y) {
    if (!s_ready || s_drawing) return false;
    Guard g;
    const bool eraser = s_tools.tool == TOOL_ERASER;
    s_strokeW = eraser ? s_tools.eraserWidth : s_tools.width;
    const uint32_t rgb = eraser ? theme::CANVAS_RGB : s_tools.rgb;
    s_strokeC = eraser ? theme::CANVAS : theme::rgb24(rgb);
    s_full = false;
    if (!s_log.beginStroke(s_tools.tool, s_strokeW, rgb)) { s_full = true; return false; }
    int16_t cx = clampX(x), cy = clampY(y);
    s_log.addPoint(cx, cy);
    Surface s = surface();
    dot(s, cx, cy, s_strokeW, s_strokeC, &s_dirty);
    s_drawing = true;
    s_lastX = cx; s_lastY = cy;
    const Op& o = s_log.op(s_log.total() - 1);
    emit(events::DRAW_START, o.id, cx, cy, o.tool, o.width, o.rgb);
    return true;
}

void penMove(int x, int y) {
    if (!s_drawing || s_full) return;
    int16_t cx = clampX(x), cy = clampY(y);
    if (cx == s_lastX && cy == s_lastY) return;
    Guard g;
    if (!s_log.addPoint(cx, cy)) { s_full = true; LOG_W("Dibujo: memoria de trazos llena"); return; }
    Surface s = surface();
    segment(s, s_lastX, s_lastY, cx, cy, s_strokeW, s_strokeC, &s_dirty);
    s_lastX = cx; s_lastY = cy;
    emit(events::DRAW_MOVE, s_log.op(s_log.total() - 1).id, cx, cy);
}

void penUp() {
    if (!s_drawing) return;
    Guard g;
    s_drawing = false;
    uint16_t id = s_log.op(s_log.total() - 1).id;
    s_log.endStroke();
    emit(events::DRAW_END, id);
    changed();
}

bool undo() {
    if (s_drawing) return false;
    Guard g;
    if (!s_log.undo()) return false;
    priv::rerender();
    emit(events::DRAW_UNDO);
    changed();
    return true;
}

bool redo() {
    if (s_drawing) return false;
    Guard g;
    if (!s_log.redo()) return false;
    priv::rerender();
    emit(events::DRAW_REDO);
    changed();
    return true;
}

bool clear() {
    if (s_drawing) return false;
    Guard g;
    if (!s_log.clear()) return false;
    priv::rerender();
    emit(events::DRAW_CLEAR, s_log.op(s_log.total() - 1).id);
    changed();
    return true;
}

Rect takeDirty() {
    Rect r = s_dirty;
    s_dirty.reset();
    return r;
}

/* La HAL de SPI del core lee el búfer en palabras de 32 bits
 * (spiWritePixelsNL), así que cada fila debe empezar alineada a 4 bytes y
 * medir un múltiplo de 4: se amplía el rectángulo a x y ancho PARES. Con
 * CANVAS_W par, ampliar nunca se sale del lienzo. */
void blit(const Rect& r0, int ox, int oy) {
    if (!s_ready || r0.empty()) return;
    int x0 = r0.x0 < 0 ? 0 : r0.x0, y0 = r0.y0 < 0 ? 0 : r0.y0;
    int x1 = r0.x1 >= CANVAS_W ? CANVAS_W - 1 : r0.x1;
    int y1 = r0.y1 >= CANVAS_H ? CANVAS_H - 1 : r0.y1;
    if (x1 < x0 || y1 < y0) return;
    x0 &= ~1;
    if (((x1 - x0 + 1) & 1) != 0) x1++;
    const int w = x1 - x0 + 1, h = y1 - y0 + 1;
    Adafruit_ILI9341& g = display::gfx();
    g.startWrite();
    g.setAddrWindow(ox + x0, oy + y0, w, h);
    for (int y = y0; y <= y1; y++) g.writePixels(s_canvas + y * CANVAS_W + x0, w);
    g.endWrite();
}

void blitAll(int ox, int oy) {
    Rect r;
    r.x0 = 0; r.y0 = 0; r.x1 = CANVAS_W - 1; r.y1 = CANVAS_H - 1;
    blit(r, ox, oy);
}

bool dirtySinceSave() { return s_unsaved; }
uint32_t lastChangeMs() { return s_changeMs; }

void replay(events::Listener fn) {
    if (!fn) return;
    events::Event e = { events::DRAW_INFO, 0, 0, 0, CANVAS_W, CANVAS_H, 0 };
    fn(e);
    for (uint16_t i = s_log.firstToRender(); i < s_log.visible(); i++) {
        const Op& o = s_log.op(i);
        if (o.kind != OP_STROKE) continue;
        const Point* p = s_log.points(o);
        e = { events::DRAW_START, o.tool, o.width, o.id, p[0].x, p[0].y, o.rgb };
        fn(e);
        for (uint16_t k = 1; k < o.count; k++) {
            e = { events::DRAW_MOVE, 0, 0, o.id, p[k].x, p[k].y, 0 };
            fn(e);
        }
        e = { events::DRAW_END, 0, 0, o.id, 0, 0, 0 };
        fn(e);
    }
}

} /* namespace draw */
