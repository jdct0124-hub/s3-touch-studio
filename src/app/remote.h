/*
 * remote.h — Aplica en la tarea de UI los comandos que llegan de la web.
 * La pantalla de dibujo detecta el cambio por draw::revision() y se repinta.
 */
#ifndef S3TS_REMOTE_H
#define S3TS_REMOTE_H

namespace remote {

void tick();                    /* desde loop() */

} /* namespace remote */

#endif /* S3TS_REMOTE_H */
