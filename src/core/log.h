/* Copiado de Calculadora_S3/src/core (v22.72-S3) sin cambios de lógica. */
/*
 * log.h — Logging por niveles y assertions (FASE 12).
 * Los logs van por Serial con prefijo de nivel y milisegundos.
 * S3TS_ASSERT no reinicia el equipo: registra y continúa (fail-soft,
 * apropiado para un producto de consumo).
 */
#ifndef S3TS_LOG_H
#define S3TS_LOG_H

#include <Arduino.h>
#include "../config.h"

#define LOG_PRINTF(tag, fmt, ...) \
    Serial.printf("[%8lu] %s " fmt "\r\n", (unsigned long)millis(), tag, ##__VA_ARGS__)

#if S3TS_LOG_LEVEL >= S3TS_LOG_ERROR
#define LOG_E(fmt, ...) LOG_PRINTF("E:", fmt, ##__VA_ARGS__)
#else
#define LOG_E(fmt, ...)
#endif

#if S3TS_LOG_LEVEL >= S3TS_LOG_WARN
#define LOG_W(fmt, ...) LOG_PRINTF("W:", fmt, ##__VA_ARGS__)
#else
#define LOG_W(fmt, ...)
#endif

#if S3TS_LOG_LEVEL >= S3TS_LOG_INFO
#define LOG_I(fmt, ...) LOG_PRINTF("I:", fmt, ##__VA_ARGS__)
#else
#define LOG_I(fmt, ...)
#endif

#if S3TS_LOG_LEVEL >= S3TS_LOG_DEBUG
#define LOG_D(fmt, ...) LOG_PRINTF("D:", fmt, ##__VA_ARGS__)
#else
#define LOG_D(fmt, ...)
#endif

#define S3TS_ASSERT(cond) \
    do { if (!(cond)) LOG_E("ASSERT %s:%d: %s", __FILE__, __LINE__, #cond); } while (0)

#endif /* S3TS_LOG_H */
