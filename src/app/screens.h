/*
 * screens.h — Pantallas de la aplicación (objetos estáticos, sin heap).
 *
 * F1: calibración de 9 puntos, verificación y diagnóstico del táctil.
 * F2: inicio y modo DIBUJO (libreta). F4: TABLETA PC (puntero USB absoluto).
 * MOUSE (touchpad + dibujo anclado) y TECLADO (F5) por HID.
 * F6: CONEXION PC (USB / Bluetooth LE), emparejamiento con código y TELE
 *     (control remoto por teclado HID).
 */
#ifndef S3TS_SCREENS_H
#define S3TS_SCREENS_H

#include "../ui/screen.h"
#include "../hal/touchcal.h"

namespace app {

/* Modo activo, tal como viaja en events::MODE_CHANGE (campo tool). */
enum Mode : uint8_t { MODE_HOME = 0, MODE_DRAW, MODE_MOUSE, MODE_KEYBOARD, MODE_SETTINGS, MODE_TABLET, MODE_TV };

/* Acción del modo Mouse, tal como viaja en events::MOUSE_ACTION. */
enum MouseAction : uint8_t {
    MA_CLICK = 1, MA_DOUBLE, MA_RIGHT, MA_DRAG, MA_SCROLL_UP, MA_SCROLL_DOWN,
    MA_ANCHOR, MA_MOVE_MODE, MA_UNDO, MA_REDO, MA_RELEASED,
};

ui::Screen* homeScreen();
ui::Screen* drawScreen();
ui::Screen* tabletScreen();
ui::Screen* mouseScreen();
ui::Screen* keyboardScreen();
ui::Screen* settingsScreen();
ui::Screen* linkScreen();
ui::Screen* tvScreen();
/* Inicio, o la pantalla que pidió un reinicio (p. ej. Tele tras cambiar el
 * tipo USB). Se consume: solo vale para el arranque siguiente. */
ui::Screen* startScreen();
ui::Screen* calibrateScreen();
ui::Screen* verifyScreen();
ui::Screen* diagScreen();

/* Calidad de la última calibración hecha en esta sesión (para la
 * verificación y el comando 'info'). valid=false si no se ha calibrado. */
struct CalReport {
    bool valid;
    uint8_t order;
    touchcal::Quality q;            /* del modelo elegido          */
    float cvMeanAffine, cvMeanQuad; /* LOOCV medio de cada candidato */
};
const CalReport& lastCalReport();

/* Si la PC pide emparejar por Bluetooth, muestra el código encima de la
 * pantalla actual (y vuelve a ella al terminar). En cada vuelta del loop. */
void watchPairing();

} /* namespace app */

#endif /* S3TS_SCREENS_H */
