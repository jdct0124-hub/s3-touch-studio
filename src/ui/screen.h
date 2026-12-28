/*
 * screen.h — Marco mínimo de pantallas (UIManager).
 *
 * Cada pantalla es una máquina de estados NO bloqueante: nada espera al
 * lápiz dentro de un bucle. Así el loop sigue vivo (watchdog, consola serie
 * y, desde F3, la comunicación) mientras el usuario piensa.
 * Las pantallas son objetos estáticos: cambiar de pantalla no reserva heap.
 */
#ifndef S3TS_SCREEN_H
#define S3TS_SCREEN_H

#include <stdint.h>
#include "../hal/touch.h"

namespace ui {

class Screen {
public:
    virtual ~Screen() {}
    virtual const char* name() const = 0;
    virtual void enter() = 0;
    /* false mientras la pantalla lee el panel en crudo (calibración): el
     * gestor no llama a touch::poll() para no robarle muestras. */
    virtual bool wantsTouchEvents() const { return true; }
    virtual void onTouch(const touch::Event& e) { (void)e; }
    virtual void tick(uint32_t now) { (void)now; }
};

void    go(Screen* s);
Screen* current();
void    tick();             /* llamar en cada vuelta del loop de UI */

} /* namespace ui */

#endif /* S3TS_SCREEN_H */
