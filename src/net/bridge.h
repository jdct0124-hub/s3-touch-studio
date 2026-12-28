/*
 * bridge.h — Puente entre el bus de eventos y los clientes WebSocket.
 *
 * Salida (equipo → web), en una tarea propia del núcleo 0:
 *   la UI publica eventos → se codifican a JSON y se dejan en un búfer de
 *   mensajes SIN esperar → la tarea de red los agrupa en marcos (cada marco
 *   es un array JSON) cada ≤ 15 ms y los envía a todos los clientes.
 *   Un cliente nuevo recibe primero una copia completa del dibujo (sync).
 *   Si el búfer se llena (cliente lento), se descarta lo pendiente y se
 *   resincroniza a todos: nunca se bloquea la UI ni se queda la web mal.
 *
 * Entrada (web → equipo), en la tarea del servidor HTTP:
 *   ping se contesta allí mismo (mide la latencia real de la red); el resto
 *   se valida y se encola como Command para que la UI lo aplique en su
 *   tarea (remote.cpp), que es la única que toca el dibujo y la pantalla.
 */
#ifndef S3TS_BRIDGE_H
#define S3TS_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

struct httpd_req;

namespace bridge {

enum CmdType : uint8_t {
    CMD_UNDO = 1, CMD_REDO, CMD_CLEAR, CMD_TOOL, CMD_SAVE, CMD_WIFI, CMD_WIFI_FORGET, CMD_ROUTE,
};

struct Command {
    CmdType  type;
    int16_t  tool;              /* CMD_TOOL: -1 = sin cambio; CMD_ROUTE: hid::Route */
    int16_t  width;             /* CMD_TOOL: -1 = sin cambio */
    int32_t  rgb;               /* CMD_TOOL: -1 = sin cambio */
    char     ssid[33];          /* CMD_WIFI */
    char     pass[65];
};

bool begin();                   /* tras draw::begin() y web::begin() */
bool nextCommand(Command& c);   /* desde la tarea de UI */

/* Llamado por web_server.cpp en la tarea del servidor. */
void onMessage(httpd_req* req, int fd, const char* json, size_t len);

struct Stats { uint32_t framesSent, bytesSent, dropped, resyncs; };
Stats stats();

} /* namespace bridge */

#endif /* S3TS_BRIDGE_H */
