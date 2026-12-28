/*
 * console.h — Consola de diagnóstico por el serial (UART0 → CH343 → COM15).
 *
 * Línea a línea, sin bloquear. Sirve para probar y dejar evidencia sin
 * depender de la pantalla: 'help' lista los comandos.
 */
#ifndef S3TS_CONSOLE_H
#define S3TS_CONSOLE_H

namespace console {

void begin();
void tick();
void printInfo();
void printHid();                /* ruta, USB y Bluetooth ('ble') */

} /* namespace console */

#endif /* S3TS_CONSOLE_H */
