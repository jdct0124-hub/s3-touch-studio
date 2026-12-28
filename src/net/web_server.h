/*
 * web_server.h — Servidor HTTP + WebSocket (esp_http_server de ESP-IDF).
 *
 * Se usa el servidor que ya trae el core (CONFIG_HTTPD_WS_SUPPORT=y) en
 * vez de una librería asíncrona externa: cero dependencias nuevas, tarea
 * propia en el núcleo 0 y control de sockets y tiempos de espera.
 *
 *   GET /, /app.css, /app.js   → interfaz web (gzip, embebida en la flash)
 *   GET /ws                    → WebSocket del protocolo (docs/PROTOCOLO.md)
 *   cualquier otra ruta        → redirección a /
 *
 * Hasta MAX_CLIENTS pestañas a la vez. Lo que llega por el WebSocket se
 * entrega a bridge::onMessage() en la tarea del servidor.
 */
#ifndef S3TS_WEB_SERVER_H
#define S3TS_WEB_SERVER_H

#include <stddef.h>
#include <stdint.h>

namespace web {

static const int MAX_CLIENTS = 4;

bool begin();
int  clientCount();

/* Lista de clientes WebSocket para la tarea de red. */
struct ClientInfo { int fd; bool needsSync; };
int  clients(ClientInfo* out, int max);
void markSynced(int fd);
void requestSync(int fd);       /* fd < 0: todos */

/* Envío síncrono de un marco de texto (desde la tarea de red). Si falla,
 * se cierra ese cliente. */
bool send(int fd, const char* data, size_t len);

} /* namespace web */

#endif /* S3TS_WEB_SERVER_H */
