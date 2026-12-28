#include "screen.h"
#include <Arduino.h>
#include "../core/log.h"

namespace ui {

static Screen* s_cur = nullptr;

void go(Screen* s) {
    if (!s) return;
    s_cur = s;
    LOG_I("Pantalla: %s", s->name());
    s->enter();
}

Screen* current() { return s_cur; }

void tick() {
    if (!s_cur) return;
    if (s_cur->wantsTouchEvents()) {
        touch::Event e;
        if (touch::poll(e)) s_cur->onTouch(e);
    }
    /* s_cur puede haber cambiado dentro de onTouch(): se lee de nuevo. */
    s_cur->tick(millis());
}

} /* namespace ui */
