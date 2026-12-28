/*
 * selftest.h — Pruebas de la lógica pura, ejecutadas EN LA PLACA al arrancar.
 *
 * En esta máquina no hay compilador de PC (g++/cmake), así que la lógica
 * portable se prueba con la toolchain real sobre el hardware real. Son
 * casos sintéticos y deterministas: no dependen de tocar la pantalla.
 * Resultado por el serial:  "SELFTEST <modulo>: N OK / M fallos".
 */
#ifndef S3TS_SELFTEST_H
#define S3TS_SELFTEST_H

namespace selftest {

struct Result { int passed; int failed; };

Result runTouchCal();
Result runDraw();            /* selftest_draw.cpp */
Result runKb();              /* selftest_kb.cpp */
Result runHid();             /* selftest_hid.cpp */
Result runAll();

} /* namespace selftest */

#endif /* S3TS_SELFTEST_H */
