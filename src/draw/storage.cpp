/*
 * storage.cpp — Guardado del dibujo en la partición FAT (FFat, 9 MB).
 *
 * Archivo /drawing.s3d = cabecera + operaciones visibles + sus puntos.
 * Lo que solo "rehacer" podía recuperar no se guarda.
 *
 * Seguridad ante cortes de luz: se escribe /drawing.tmp completo y solo
 * entonces sustituye al bueno; un CRC32 detecta un archivo dañado, que se
 * ignora (se arranca con el lienzo vacío) en vez de cargar basura.
 */
#include "engine.h"
#include "engine_priv.h"
#include <Arduino.h>
#include <FFat.h>
#include <esp_rom_crc.h>
#include <esp_task_wdt.h>
#include "../core/log.h"

namespace draw {

static const char* PATH = "/drawing.s3d";
static const char* TMP  = "/drawing.tmp";
static const uint32_t MAGIC = 0x31443353;      /* "S3D1" en little-endian */
static const uint8_t  VERSION = 1;

struct Header {
    uint32_t magic;
    uint8_t  version, reserved;
    uint16_t nOps;
    uint32_t nPts;
    int16_t  w, h;
    uint32_t crc;                               /* de operaciones + puntos */
};

static bool s_fsOk = false;

/* Montaje perezoso: la primera vez formatea si la partición nunca se usó
 * (la calculadora no usaba FFat). Formatear 9 MB tarda unos segundos, por
 * eso se hace en setup(), antes de activar el watchdog del loop. */
static bool mount() {
    if (s_fsOk) return true;
    if (FFat.begin(false)) { s_fsOk = true; return true; }
    LOG_W("FFat sin formato: formateando la particion (solo la primera vez)");
    uint32_t t0 = millis();
    s_fsOk = FFat.begin(true);
    if (s_fsOk) LOG_I("FFat formateada en %lu ms, %u KB libres", (unsigned long)(millis() - t0),
                      (unsigned)((FFat.totalBytes() - FFat.usedBytes()) / 1024));
    else LOG_E("FFat no disponible: el dibujo no se guardara");
    return s_fsOk;
}

/* Escribe en trozos de 4 KB alimentando el watchdog: un dibujo grande son
 * cientos de KB y la flash escribe a ~100-300 KB/s [Supuesto, medir]. */
/* Solo si esta tarea está suscrita al WDT: la carga inicial ocurre en
 * setup(), antes de enableLoopWDT(), y alimentar un WDT no suscrito da
 * "task_wdt: task not found" (visto en el arranque de F3). */
static void feedWdt() {
    if (esp_task_wdt_status(nullptr) == ESP_OK) feedLoopWDT();
}

static bool writeAll(File& f, const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    while (len) {
        size_t n = len > 4096 ? 4096 : len;
        if (f.write(p, n) != n) return false;
        p += n;
        len -= n;
        feedWdt();
    }
    return true;
}

static bool readAll(File& f, void* data, size_t len) {
    uint8_t* p = (uint8_t*)data;
    while (len) {
        size_t n = len > 4096 ? 4096 : len;
        if (f.read(p, n) != n) return false;
        p += n;
        len -= n;
        feedWdt();
    }
    return true;
}

/* Número de puntos que usan las operaciones visibles: los puntos se
 * guardan en orden, así que es el final del último trazo visible. */
static uint32_t visiblePoints(const StrokeLog& lg) {
    for (int i = lg.visible() - 1; i >= 0; i--) {
        const Op& o = lg.op((uint16_t)i);
        if (o.kind == OP_STROKE) return o.first + o.count;
    }
    return 0;
}

bool save() {
    if (!ready() || drawing() || !dirtySinceSave()) return true;
    if (!mount()) return false;
    const StrokeLog& lg = strokes();
    Header h = {};
    h.magic = MAGIC;
    h.version = VERSION;
    h.nOps = lg.visible();
    h.nPts = visiblePoints(lg);
    h.w = CANVAS_W;
    h.h = CANVAS_H;
    const size_t opBytes = (size_t)h.nOps * sizeof(Op), ptBytes = (size_t)h.nPts * sizeof(Point);
    h.crc = esp_rom_crc32_le(0, (const uint8_t*)priv::opBuf(), opBytes);
    h.crc = esp_rom_crc32_le(h.crc, (const uint8_t*)priv::pointBuf(), ptBytes);

    uint32_t t0 = millis();
    File f = FFat.open(TMP, FILE_WRITE);
    if (!f) { LOG_E("Guardar: no se pudo crear %s", TMP); return false; }
    bool ok = writeAll(f, &h, sizeof(h)) && writeAll(f, priv::opBuf(), opBytes) &&
              writeAll(f, priv::pointBuf(), ptBytes);
    f.close();
    if (ok) {
        FFat.remove(PATH);
        ok = FFat.rename(TMP, PATH);
    }
    if (!ok) { LOG_E("Guardar: escritura fallida (sin espacio?)"); FFat.remove(TMP); return false; }
    priv::markSaved();
    LOG_I("Dibujo guardado: %u operaciones, %lu puntos, %u B en %lu ms", h.nOps,
          (unsigned long)h.nPts, (unsigned)(sizeof(h) + opBytes + ptBytes),
          (unsigned long)(millis() - t0));
    return true;
}

bool load() {
    if (!ready() || !mount()) return false;
    if (!FFat.exists(PATH)) return false;
    File f = FFat.open(PATH, FILE_READ);
    if (!f) return false;
    Header h = {};
    StrokeLog& lg = priv::logMut();
    bool ok = readAll(f, &h, sizeof(h)) && h.magic == MAGIC && h.version == VERSION &&
              h.w == CANVAS_W && h.h == CANVAS_H &&
              h.nOps <= lg.opCapacity() && h.nPts <= lg.pointCapacity();
    const size_t opBytes = (size_t)h.nOps * sizeof(Op), ptBytes = (size_t)h.nPts * sizeof(Point);
    ok = ok && f.size() == sizeof(h) + opBytes + ptBytes &&
         readAll(f, priv::opBuf(), opBytes) && readAll(f, priv::pointBuf(), ptBytes);
    f.close();
    if (ok) {
        uint32_t crc = esp_rom_crc32_le(0, (const uint8_t*)priv::opBuf(), opBytes);
        crc = esp_rom_crc32_le(crc, (const uint8_t*)priv::pointBuf(), ptBytes);
        ok = crc == h.crc && lg.adopt(h.nOps, h.nPts);
    }
    if (!ok) {
        LOG_W("Dibujo guardado ilegible o de otra version: se empieza en blanco");
        lg.reset();
        priv::rerender();
        return false;
    }
    priv::rerender();
    priv::markSaved();
    LOG_I("Dibujo cargado: %u operaciones, %lu puntos", h.nOps, (unsigned long)h.nPts);
    return true;
}

} /* namespace draw */
