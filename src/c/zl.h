#pragma once
// Calcul des zmanim en ENTIERS (virgule fixe), pour Aplite : pas de routine double ni flottante.
// Toutes les valeurs horaires sont en minutes Q16 (minutes x 65536), relatives a minuit local.
#include <stdint.h>
#include <stdbool.h>
#include "common.h"

#define ZL_NAN INT32_MIN
#define ZL_VALID(x) ((x) != ZL_NAN)

typedef struct {
  int32_t alot, netz, shma_mga, shma_gra, tefila_gra, misheyakir, tefila_mga, chatzot,
          mincha_gedola, plag, shkia, tzeit, shma_sel, tefila_sel, shaah;
} ZmLite;

// lat, lon : degres x 65536 ; utc_offset : minutes x 65536
void zl_compute(int year, int month, int day, int32_t lat16, int32_t lon16, int32_t off16,
                const ZmOpts *o, ZmLite *z);

// Degres x 10000 (valeur envoyee par le telephone) -> degres x 65536, arrondi.
static inline int32_t zl_deg4(int32_t v) {
  int64_t x = (int64_t)v * 65536;
  return (int32_t)((x + (x >= 0 ? 5000 : -5000)) / 10000);
}

#ifndef PBL_PLATFORM_APLITE
// Petites fonctions flottantes pour le dessin de la lune sur les plateformes couleur.
#define L_PI    3.14159265358979323846
#define L_HALFPI 1.57079632679489661923

static inline double l_floor(double x) {
  long i = (long)x;
  return (double)((double)i > x ? i - 1 : i);
}

static inline double l_fmod_pos(double x, double y) {
  return x - y * l_floor(x / y);
}

static inline double l_sin(double x) {
  x -= 2.0 * L_PI * l_floor(x / (2.0 * L_PI) + 0.5);
  if (x > L_HALFPI) x = L_PI - x;
  else if (x < -L_HALFPI) x = -L_PI - x;
  double x2 = x * x;
  return x * (1.0 + x2 * (-1.0 / 6 + x2 * (1.0 / 120 + x2 * (-1.0 / 5040 + x2 * (1.0 / 362880
         + x2 * (-1.0 / 39916800 + x2 * (1.0 / 6227020800.0 + x2 * (-1.0 / 1307674368000.0))))))));
}
static inline double l_cos(double x) { return l_sin(x + L_HALFPI); }

static inline double l_sqrt(double x) {
  if (x <= 0.0) return 0.0;
  double s = 1.0;
  while (x < 0.25) { x *= 4.0; s *= 0.5; }
  while (x > 4.0) { x *= 0.25; s *= 2.0; }
  double g = (x + 1.0) * 0.5;
  for (int i = 0; i < 6; i++) g = 0.5 * (g + x / g);
  return g * s;
}

double moon_phase(double jd);
#endif
