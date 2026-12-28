/*
 * selftest_draw.cpp — Pruebas del registro de trazos y del pincel (F2).
 * Búferes pequeños y estáticos en RAM interna: no tocan el lienzo real.
 */
#include "selftest.h"
#include <Arduino.h>
#include "log.h"
#include "../draw/stroke_log.h"
#include "../draw/raster.h"

namespace selftest {

static Result s_r;

static void check(bool ok, const char* name) {
    if (ok) s_r.passed++;
    else { s_r.failed++; LOG_E("SELFTEST [FALLO] %s", name); }
}

static void testLog() {
    static draw::Point pts[16];
    static draw::Op ops[4];
    draw::StrokeLog lg;
    lg.init(pts, 16, ops, 4);

    check(!lg.clear(), "log: limpiar vacio no apila");
    check(lg.beginStroke(draw::TOOL_PEN, 2, 0xFF0000), "log: abre trazo");
    lg.addPoint(1, 1); lg.addPoint(1, 1); lg.addPoint(2, 3); lg.addPoint(4, 5);
    lg.endStroke();
    check(lg.visible() == 1 && lg.pointsUsed() == 3, "log: 3 puntos, repetido ignorado");

    check(lg.undo() && lg.visible() == 0 && lg.canRedo() && !lg.canUndo(), "log: deshacer");
    check(lg.redo() && lg.visible() == 1 && !lg.canRedo(), "log: rehacer");

    lg.undo();
    lg.beginStroke(draw::TOOL_PEN, 1, 0); lg.addPoint(7, 7); lg.addPoint(8, 8); lg.endStroke();
    check(lg.total() == 1 && !lg.canRedo() && lg.pointsUsed() == 2, "log: trazo nuevo descarta rehacer y libera puntos");

    check(lg.clear() && lg.empty() && lg.firstToRender() == 2, "log: limpiar oculta lo anterior");
    check(!lg.clear(), "log: segundo limpiar no apila");
    check(lg.undo() && !lg.empty() && lg.firstToRender() == 0, "log: deshacer limpiar recupera");

    lg.beginStroke(draw::TOOL_PEN, 1, 0); lg.endStroke();
    check(lg.total() == 1, "log: trazo sin puntos no queda");

    /* Capacidad de operaciones: 4. Ya hay 1 trazo (el limpiar se descartó). */
    lg.beginStroke(0, 1, 0); lg.addPoint(0, 0); lg.endStroke();
    lg.beginStroke(0, 1, 0); lg.addPoint(0, 1); lg.endStroke();
    lg.beginStroke(0, 1, 0); lg.addPoint(0, 2); lg.endStroke();
    check(!lg.beginStroke(0, 1, 0), "log: sin operaciones libres rechaza");

    /* Capacidad de puntos: 16. */
    lg.reset();
    lg.beginStroke(0, 1, 0);
    int ok = 0;
    for (int i = 0; i < 20; i++) ok += lg.addPoint((int16_t)i, 0);
    lg.endStroke();
    check(ok == 16 && lg.pointsUsed() == 16, "log: sin puntos libres corta el trazo");

    /* adopt: estado coherente sí; trazo que no empieza donde acabó el otro, no. */
    lg.reset();
    ops[0] = { 0, 2, 5, 0x00FF00, draw::OP_STROKE, draw::TOOL_PEN, 3, 0 };
    ops[1] = { 2, 0, 6, 0, draw::OP_CLEAR, 0, 0, 0 };
    ops[2] = { 2, 1, 9, 0, draw::OP_STROKE, draw::TOOL_ERASER, 7, 0 };
    check(lg.adopt(3, 3) && lg.visible() == 3 && lg.nextId() == 10, "log: adopt valido");
    ops[2].first = 1;
    check(!lg.adopt(3, 3) && lg.visible() == 0, "log: adopt corrupto rechazado");
}

static void testRaster() {
    check(draw::discArea(1) == 1 && draw::discArea(2) == 4 && draw::discArea(3) == 9 &&
          draw::discArea(4) == 12, "raster: area de discos 1..4");
    check(draw::discArea(11) > 80 && draw::discArea(11) < 121, "raster: disco 11 redondo");

    static uint16_t buf[16 * 16];
    draw::Surface s = { buf, 16, 16 };
    draw::fill(s, 0);
    draw::Rect d; d.reset();
    draw::dot(s, 0, 0, 1, 1, &d);
    draw::segment(s, 0, 0, 9, 0, 1, 1, &d);
    int n = 0;
    for (int i = 0; i < 16 * 16; i++) n += buf[i] == 1;
    check(n == 10, "raster: segmento de 10 px exactos");
    check(d.x0 == 0 && d.y0 == 0 && d.x1 == 9 && d.y1 == 0, "raster: rectangulo sucio exacto");

    draw::fill(s, 0);
    d.reset();
    draw::dot(s, 15, 15, 11, 2, &d);       /* recortado en la esquina */
    check(d.x1 == 15 && d.y1 == 15 && d.x0 == 10 && d.y0 == 10, "raster: recorte en el borde");
    draw::segment(s, -5, -5, 20, 20, 3, 3, nullptr);   /* fuera del búfer: sin fallo */
    check(buf[5 * 16 + 5] == 3, "raster: diagonal recortada pinta dentro");
}

Result runDraw() {
    s_r = Result{0, 0};
    testLog();
    testRaster();
    LOG_I("SELFTEST dibujo: %d OK / %d fallos", s_r.passed, s_r.failed);
    return s_r;
}

} /* namespace selftest */
