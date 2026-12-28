/*
 * engine_priv.h — Acceso interno al estado del motor, solo para storage.cpp.
 * No incluir desde fuera de src/draw/.
 */
#ifndef S3TS_DRAW_ENGINE_PRIV_H
#define S3TS_DRAW_ENGINE_PRIV_H

#include "stroke_log.h"

namespace draw {
namespace priv {

StrokeLog& logMut();
Point*     pointBuf();
Op*        opBuf();
void       rerender();          /* repinta el lienzo entero desde el registro */
void       markSaved();

} /* namespace priv */
} /* namespace draw */

#endif /* S3TS_DRAW_ENGINE_PRIV_H */
