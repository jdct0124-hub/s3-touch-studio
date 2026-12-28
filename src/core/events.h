/*
 * events.h — Bus de eventos de la aplicación (protocolo lógico).
 *
 * Los modos publican aquí QUÉ pasó; los transportes (consola serie ahora,
 * WebSocket en F3, HID en F4/F5) se suscriben y deciden CÓMO enviarlo.
 * Así el dibujo no sabe nada de Wi-Fi y la web no depende de la pantalla.
 *
 * Coordenadas de dibujo: píxeles del LIENZO (0..canvasW-1, 0..canvasH-1),
 * no de la pantalla; la web escala conservando la proporción (DRAW_INFO).
 *
 * En el cable (WebSocket) cada tipo viaja con un nombre corto definido en
 * docs/PROTOCOLO.md, compartido con web/app.js.
 */
#ifndef S3TS_EVENTS_H
#define S3TS_EVENTS_H

#include <stdint.h>

namespace events {

enum Type : uint8_t {
    DRAW_START = 1,     /* stroke, tool, width, rgb, x, y           */
    DRAW_MOVE,          /* stroke, x, y                             */
    DRAW_END,           /* stroke                                   */
    DRAW_CLEAR,         /* stroke = id de la operación de limpiar   */
    DRAW_UNDO,          /* -                                        */
    DRAW_REDO,          /* -                                        */
    DRAW_INFO,          /* x = ancho del lienzo, y = alto            */
    MODE_CHANGE,        /* tool = modo (app::Mode)                  */
    TOOL_CHANGE,        /* tool, width, rgb (la goma lleva el fondo) */
    KEY_PRESS,          /* tool = 0 ASCII / 1 kb::Special / 2 tecla HID; x = código; y = mods */
    MOUSE_ACTION,       /* tool = acción (app::MouseAction)          */
};

struct Event {
    Type     type;
    uint8_t  tool;
    uint8_t  width;
    uint16_t stroke;
    int16_t  x, y;
    uint32_t rgb;
};

typedef void (*Listener)(const Event& e);

/* Hasta MAX_LISTENERS suscriptores; false si no cabe o ya estaba. */
static const int MAX_LISTENERS = 4;
bool subscribe(Listener fn);
void unsubscribe(Listener fn);
/* Síncrono, en la tarea que publica (la de UI): los suscriptores deben ser
 * rápidos y no bloquear (encolar, no transmitir esperando). */
void publish(const Event& e);

const char* typeName(Type t);

} /* namespace events */

#endif /* S3TS_EVENTS_H */
