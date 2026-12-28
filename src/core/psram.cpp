/* Copiado de Calculadora_S3/src/core (v22.72-S3); F6: umbral y heapMin. */
#include "psram.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include <string.h>
#include "log.h"
#include "../config.h"

namespace psram {

static bool   s_ok   = false;
static size_t s_size = 0;
static size_t s_threshold = XMEM_CORE;

static size_t loadThreshold() {
    Preferences p;
    uint16_t v = 0;
    if (p.begin(NVS_NAMESPACE, true)) { v = p.getUShort("xmem", 0); p.end(); }
    return (v >= XMEM_MIN && v <= XMEM_CORE) ? v : XMEM_DEFAULT;
}

void begin() {
    s_size = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    s_ok   = (s_size > 0);
    if (s_ok) {
        LOG_I("PSRAM: %u KB totales, %u KB libres",
              (unsigned)(s_size / 1024),
              (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        s_threshold = loadThreshold();
        if (s_threshold != XMEM_CORE) {
            heap_caps_malloc_extmem_enable(s_threshold);
            LOG_I("PSRAM: malloc() de %u B o mas va a la PSRAM", (unsigned)s_threshold);
        }
    } else {
        /* No es un error fatal: el firmware funciona con los límites del
         * ESP32 clásico. Pero conviene que se vea, porque el síntoma de
         * elegir mal el tipo de PSRAM en el IDE (QSPI en vez de OPI para un
         * módulo R8) es justo este: no aparece y no hay ningún otro aviso. */
        LOG_W("Sin PSRAM: revise Tools > PSRAM > OPI PSRAM (modulo N16R8)");
    }
}

bool   available()  { return s_ok; }
size_t size()       { return s_size; }
size_t freeBytes()  { return s_ok ? heap_caps_get_free_size(MALLOC_CAP_SPIRAM) : 0; }

size_t heapFree()    { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
size_t heapLargest() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
size_t heapMin()     { return heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

size_t mallocThreshold() { return s_threshold; }

bool setMallocThreshold(size_t bytes) {
    if (bytes == 0) bytes = XMEM_DEFAULT;
    if (!s_ok || bytes < XMEM_MIN || bytes > XMEM_CORE) return false;
    s_threshold = bytes;
    heap_caps_malloc_extmem_enable(bytes);
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) { p.putUShort("xmem", (uint16_t)bytes); p.end(); }
    return true;
}

void* alloc(size_t bytes) {
    if (bytes == 0) return nullptr;
    if (s_ok) {
        void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
        if (p) return p;
        /* PSRAM llena: se intenta en la interna antes de rendirse. */
        LOG_W("PSRAM llena (%u B pedidos): se usa heap interno", (unsigned)bytes);
    }
    void* p = malloc(bytes);
    /* Un fallo aquí es MUDO y devastador: los pools (CAS, matrices) se
     * quedan sin reservar y decenas de funciones fallan sin decir por qué.
     * Con el mayor bloque contiguo al lado se distingue de un vistazo
     * "no queda heap" de "queda, pero fragmentado". */
    if (!p) LOG_W("Sin memoria: %u B pedidos (libre %u, mayor bloque %u)",
                  (unsigned)bytes, (unsigned)heapFree(), (unsigned)heapLargest());
    return p;
}

void* calloc(size_t count, size_t bytes) {
    size_t n = count * bytes;
    void* p = alloc(n);
    if (p) memset(p, 0, n);
    return p;
}

void release(void* p) { if (p) free(p); }

} /* namespace psram */
