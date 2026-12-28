/* Copiado de Calculadora_S3/src/core (v22.72-S3); F6 añade el umbral de
 * malloc() a PSRAM y heapMin(). */
/*
 * psram.h — Reserva en la PSRAM externa del ESP32-S3 (v22-S3).
 *
 * El módulo N16R8 lleva 8 MB de PSRAM. Es la diferencia práctica con el
 * ESP32 clásico, donde el segmento de datos estáticos estaba a 24 bytes de
 * desbordar y cada función nueva había que diseñarla ya en el heap.
 *
 * ── Lo que hay que tener claro para usarla bien ──
 * La PSRAM va por bus OCTAL a 80 MHz, no es SRAM interna: la latencia es
 * bastante mayor y sirve para datos GRANDES de acceso secuencial —búferes de
 * pantalla, matrices, tablas—, no para el arreglo pequeño de un bucle
 * numérico cerrado, que debe seguir en la SRAM interna.
 *
 * Regla práctica del proyecto:
 *    grande y de recorrido secuencial   → psram::alloc()
 *    pequeño y de acceso intenso        → malloc/heap normal o estático
 *
 * ── Degradación ──
 * Si la PSRAM no está (variante sin R8, o mal configurada en el IDE),
 * alloc() cae a malloc() normal y todo sigue funcionando con los límites de
 * antes. Nunca devuelve un puntero inválido por ese motivo, así que el
 * firmware arranca igual y solo se nota en la capacidad.
 */
#ifndef S3TS_PSRAM_H
#define S3TS_PSRAM_H

#include <stddef.h>
#include <stdint.h>

namespace psram {

/* Detecta la PSRAM y deja el resultado listo para available()/size().
 * Se llama al principio de setup(), antes que nada que pueda reservar. */
void begin();

bool     available();
size_t   size();        /* bytes totales    */
size_t   freeBytes();   /* bytes libres     */

/* ── Estado del heap INTERNO ──
 * Hacen falta para decidir si merece la pena pedir un búfer grande cuando NO
 * hay PSRAM: entonces alloc() cae al heap interno, que es el mismo que usan
 * todas las demás apps, y un búfer de 122 KB las dejaría sin sitio. Con
 * heapLargest() se puede pedir solo si sobra de verdad.
 * Sirven además para diagnosticar: en el simulador de Wokwi la PSRAM no está
 * emulada, así que estos números explican de golpe un "sin memoria". */
size_t   heapFree();     /* heap interno libre                */
size_t   heapLargest();  /* mayor bloque interno CONTIGUO     */
size_t   heapMin();      /* mínimo histórico desde el arranque */

/* ── Umbral de malloc() genérico (F6) ──
 * El core deja en la SRAM interna toda reserva de menos de 4096 B
 * (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL), incluidos los búferes TCP de lwIP.
 * Con Wi-Fi + Bluetooth LE la interna queda justa: bajar el umbral manda a
 * la PSRAM las reservas medianas. Las que piden memoria interna o DMA de
 * forma explícita (Wi-Fi, BLE, pilas de tareas) no se ven afectadas.
 * Se guarda en la NVS ("xmem") y se aplica en begin().
 * Medido 2026-11-03 con 4 clientes web + BLE: con 4096 el mínimo del heap
 * interno bajó a 180 B; con 1024, a 22,9 KB. Por eso 1024 por defecto. */
static const size_t XMEM_MIN = 64, XMEM_CORE = 4096, XMEM_DEFAULT = 1024;
size_t   mallocThreshold();
bool     setMallocThreshold(size_t bytes);  /* 0 = defecto, o 64..4096 */

/* Reserva en PSRAM; si no hay, cae a malloc() normal. Devuelve nullptr solo
 * si tampoco queda heap interno. */
void* alloc(size_t bytes);

/* Reserva y pone a cero. */
void* calloc(size_t count, size_t bytes);

void  release(void* p);

} /* namespace psram */

#endif /* S3TS_PSRAM_H */
