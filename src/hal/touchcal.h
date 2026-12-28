/*
 * touchcal.h — Matemática de calibración del táctil resistivo (sin Arduino).
 *
 * Evoluciona la de Calculadora_S3 v22.64 (afín de 5 puntos + 1 de
 * verificación). Lo que cambia y por qué:
 *
 *  1. NUEVE puntos en rejilla 3x3 (esquinas, centros de borde y centro).
 *     El panel resistivo es menos lineal cerca de los bordes, justo donde
 *     cinco puntos dejaban huecos (los centros de borde no se medían).
 *
 *  2. DOS modelos candidatos por mínimos cuadrados:
 *       AFIN       x = k0 + k1·u + k2·v                     (6 coeficientes)
 *       CUADRATICO x = k0 + k1·u + k2·v + k3·u² + k4·uv + k5·v²   (12)
 *     con u, v = crudo normalizado a [-1, 1] para que el sistema esté bien
 *     condicionado. El cuadrático absorbe el "abombado" de las capas
 *     resistivas; el afín ya absorbe escala, giro, inclinación e inversión.
 *
 *  3. Se ELIGE el modelo con validación cruzada "deja uno fuera" (LOOCV):
 *     cada punto se predice con un ajuste hecho SIN él. Es un error fuera de
 *     muestra honesto —un modelo más flexible no puede hacer trampa
 *     ajustándose al ruido— y además señala QUÉ punto salió mal, así que se
 *     puede repetir solo ese en vez de los nueve.
 */
#ifndef S3TS_TOUCHCAL_H
#define S3TS_TOUCHCAL_H

#include <stdint.h>

namespace touchcal {

enum Order : uint8_t { AFFINE = 1, QUADRATIC = 2 };

static const int MAX_POINTS = 16;
static const int MAX_TERMS  = 6;

struct Model {
    uint8_t order;              /* AFFINE o QUADRATIC                 */
    float   kx[MAX_TERMS];      /* coeficientes de x de pantalla      */
    float   ky[MAX_TERMS];      /* coeficientes de y de pantalla      */
};

struct Quality {
    float fitMax, fitMean;      /* residuo del ajuste con todos (px)  */
    float cvMax,  cvMean;       /* error LOOCV (px): el que importa   */
    int   cvWorst;              /* índice del punto con peor LOOCV    */
};

int  terms(uint8_t order);

/* Ajusta un modelo del orden pedido con n puntos. skip >= 0 excluye ese
 * índice (lo usa la LOOCV). false si el sistema es degenerado. */
bool fit(const int* rx, const int* ry, const int* sx, const int* sy, int n,
         uint8_t order, Model& out, int skip = -1);

/* Ajuste con todos + LOOCV. Necesita n >= terms(order) + 2. */
bool evaluate(const int* rx, const int* ry, const int* sx, const int* sy, int n,
              uint8_t order, Model& out, Quality& q);

/* Prueba AFIN y CUADRATICO y se queda con el de menor LOOCV. El cuadrático
 * solo gana si mejora claramente (< 85 % del error afín): ante empate, el
 * modelo más simple extrapola mejor hacia los bordes. */
bool solveBest(const int* rx, const int* ry, const int* sx, const int* sy, int n,
               Model& out, Quality& q);

void apply(const Model& m, int rx, int ry, float* sx, float* sy);

/* ¿Modelo creíble para un ADC de 12 bits y pantalla w×h? Coeficientes
 * finitos y jacobiano (píxeles por cuenta) con escala razonable y el mismo
 * signo en las 9 posiciones de la rejilla cruda (un modelo que se "dobla"
 * sobre sí mismo invertiría el movimiento en una zona del panel). */
bool plausible(const Model& m, int w, int h);

/* Convierte una afín clásica x = a·rx + b·ry + c, y = d·rx + e·ry + f
 * (la que guarda la calculadora en NVS) a este modelo. */
Model fromAffine(float a, float b, float c, float d, float e, float f);

} /* namespace touchcal */

#endif /* S3TS_TOUCHCAL_H */
