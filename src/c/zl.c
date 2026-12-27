#include <pebble.h>
#include "zl.h"

/* constantes entieres (generees) : Q16 = degres/minutes x 65536 ; Q28 = radians x 2^28 ; Q30 = siecles x 2^30 */
#define ZC_L0_0 (18380650LL)
#define ZC_L0_1 (2359346452LL)
#define ZC_L0_2 (20LL)
#define ZC_M0 (23431028LL)
#define ZC_M1 (2359233760LL)
#define ZC_M2 (10LL)
#define ZC_E0_30 (17940759LL)
#define ZC_E1_30 (45137LL)
#define ZC_E2_30 (136LL)
#define ZC_A1_0 (125475LL)
#define ZC_A1_1 (316LL)
#define ZC_A1_2 (1LL)
#define ZC_A2_0 (1310LL)
#define ZC_A2_1 (7LL)
#define ZC_A3 (19LL)
#define ZC_OM0 (8194621LL)
#define ZC_OM1 (126755537LL)
#define ZC_LAM0 (373LL)
#define ZC_LAM1 (313LL)
#define ZC_EPS_A (1405616LL)
#define ZC_EPS_B (3068068LL)
#define ZC_EPS_C (39LL)
#define ZC_EPS_D (119LL)
#define ZC_EPS_Y (168LL)
#define ZC_EPS23 (1507328LL)
#define ZC_EPS26 (1703936LL)
#define ZC_DEG2RAD28 (4685083LL)
#define ZC_RAD2DEG16 (3754936LL)
#define ZC_K4 (15019745LL)
#define ZC_PI28 (843314857LL)
#define ZC_HALFPI28 (421657428LL)
#define ZC_TWOPI28 (1686629713LL)
#define ZC_SQRT3_28 (464943848LL)
#define ZC_TAN15_28 (71927064LL)
#define ZC_SIN_C3 (44739243LL)
#define ZC_SIN_C5 (2236962LL)
#define ZC_SIN_C7 (53261LL)
#define ZC_SIN_C9 (740LL)
#define ZC_SIN_C11 (7LL)
#define ZC_AT_K3 (-89478485LL)
#define ZC_AT_K5 (53687091LL)
#define ZC_AT_K7 (-38347922LL)
#define ZC_AT_K9 (29826162LL)
#define ZC_AT_K11 (-24403223LL)
#define ZC_AT_K13 (20648881LL)
#define ZC_AT_K15 (-17895697LL)
#define ZC_ALOT_ZMAN (78643LL)
#define ZC_TZEIT_ZMAN (14746LL)
#define ZC_MISH_ZMAN (72090LL)
#define ZC_ALT_ZEN (5952831LL)
#define ZC_ALT_ZEN4 (6953370LL)
#define ZC_TZEIT_ZEN (6455296LL)

typedef int64_t i64;
typedef uint64_t u64;

// produit de deux nombres en virgule fixe, resultat decale de s bits
static inline i64 mq(i64 a, i64 b, int s) { return (a * b) >> s; }

// racine entiere d'un 64 bits
static u64 isqrt64(u64 n) {
  u64 res = 0, bit = (u64)1 << 62;
  while (bit > n) bit >>= 2;
  while (bit) {
    if (n >= res + bit) { n -= res + bit; res = (res >> 1) + bit; }
    else res >>= 1;
    bit >>= 2;
  }
  return res;
}

// sinus, angle en radians Q28 (quelconque) -> Q28
static i64 sin28(i64 x) {
  while (x > ZC_PI28) x -= ZC_TWOPI28;
  while (x < -ZC_PI28) x += ZC_TWOPI28;
  if (x > ZC_HALFPI28) x = ZC_PI28 - x;
  else if (x < -ZC_HALFPI28) x = -ZC_PI28 - x;
  i64 x2 = mq(x, x, 28);
  i64 t = ZC_SIN_C11;
  t = ZC_SIN_C9 - mq(x2, t, 28);
  t = ZC_SIN_C7 - mq(x2, t, 28);
  t = ZC_SIN_C5 - mq(x2, t, 28);
  t = ZC_SIN_C3 - mq(x2, t, 28);
  t = (1LL << 28) - mq(x2, t, 28);
  return mq(x, t, 28);
}
static i64 cos28(i64 x) { return sin28(x + ZC_HALFPI28); }

// arctangente, Q28 -> Q28 (radians)
static i64 atan28(i64 t) {
  const i64 ONE = 1LL << 28;
  bool neg = t < 0;
  if (neg) t = -t;
  bool inv = t > ONE;
  if (inv) t = (ONE * ONE) / t;
  i64 off = 0;
  if (t > ZC_TAN15_28) {
    t = (((mq(t, ZC_SQRT3_28, 28) - ONE) * ONE) / (t + ZC_SQRT3_28));
    off = ZC_PI28 / 6;
  }
  i64 x2 = mq(t, t, 28);
  i64 u = ZC_AT_K15;
  u = ZC_AT_K13 + mq(x2, u, 28);
  u = ZC_AT_K11 + mq(x2, u, 28);
  u = ZC_AT_K9 + mq(x2, u, 28);
  u = ZC_AT_K7 + mq(x2, u, 28);
  u = ZC_AT_K5 + mq(x2, u, 28);
  u = ZC_AT_K3 + mq(x2, u, 28);
  u = ONE + mq(x2, u, 28);
  i64 r = mq(t, u, 28) + off;
  if (inv) r = ZC_HALFPI28 - r;
  return neg ? -r : r;
}

// arcsinus, Q28 -> Q28 (radians)
static i64 asin28(i64 x) {
  const i64 ONE = 1LL << 28;
  if (x >= ONE) return ZC_HALFPI28;
  if (x <= -ONE) return -ZC_HALFPI28;
  i64 s = (i64)isqrt64((u64)(ONE - mq(x, x, 28)) << 28);
  if (s == 0) return x < 0 ? -ZC_HALFPI28 : ZC_HALFPI28;
  return atan28((x * (1LL << 28)) / s);
}
static i64 acos28(i64 c) { return ZC_HALFPI28 - asin28(c); }

static inline i64 deg2rad28(i64 d16) { return (d16 * ZC_DEG2RAD28) >> 16; }
static inline i64 rad28_to_min16(i64 r28) { return (r28 * ZC_K4) >> 28; }   // radians -> minutes Q16 (4 min / degre)

static i64 mod360_16(i64 a) {
  const i64 FULL = 360LL << 16;
  a %= FULL;
  return a < 0 ? a + FULL : a;
}

// Declinaison (Q28 rad) et equation du temps (minutes Q16) pour T = siecles julien depuis J2000 (Q30)
static void sun_params(i64 T, i64 *decl, i64 *eqt16) {
  i64 l0 = mod360_16(ZC_L0_0 + mq(T, ZC_L0_1 + mq(T, ZC_L0_2, 30), 30));
  i64 m16 = mod360_16(ZC_M0 + mq(T, ZC_M1 - mq(T, ZC_M2, 30), 30));
  i64 e30 = ZC_E0_30 - mq(T, ZC_E1_30 + mq(T, ZC_E2_30, 30), 30);
  i64 e = e30 >> 2;                                   // Q28
  i64 mr = deg2rad28(m16);
  i64 a1 = ZC_A1_0 - mq(T, ZC_A1_1 + mq(T, ZC_A1_2, 30), 30);
  i64 a2 = ZC_A2_0 - mq(T, ZC_A2_1, 30);
  i64 c16 = mq(sin28(mr), a1, 28) + mq(sin28(2 * mr), a2, 28) + mq(sin28(3 * mr), ZC_A3, 28);
  i64 true16 = l0 + c16;
  i64 om16 = mod360_16(ZC_OM0 - mq(T, ZC_OM1, 30));
  i64 omr = deg2rad28(om16);
  i64 lam16 = mod360_16(true16 - ZC_LAM0 - mq(sin28(omr), ZC_LAM1, 28));
  // obliquite : inner en secondes d'arc
  i64 inner = ZC_EPS_A - mq(T, ZC_EPS_B + mq(T, ZC_EPS_C - mq(T, ZC_EPS_D, 30), 30), 30);
  i64 eps0 = ZC_EPS23 + ((ZC_EPS26 + inner / 60) / 60);
  i64 eps16 = eps0 + mq(cos28(omr), ZC_EPS_Y, 28);
  i64 epsr = deg2rad28(eps16);
  *decl = asin28(mq(sin28(epsr), sin28(deg2rad28(lam16)), 28));
  // y = tan^2(eps/2)
  i64 hr = deg2rad28(eps16 / 2);
  i64 tn = (sin28(hr) * (1LL << 28)) / cos28(hr);
  i64 y = mq(tn, tn, 28);
  i64 l0r = deg2rad28(l0);
  i64 y2 = mq(y, y, 28);
  i64 e2 = mq(e, e, 28);
  i64 A = mq(sin28(mr), cos28(2 * l0r), 28);
  i64 eq = mq(y, sin28(2 * l0r), 28) - 2 * mq(e, sin28(mr), 28) + 4 * mq(mq(e, y, 28), A, 28)
           - mq(y2, sin28(4 * l0r), 28) / 2 - (mq(e2, sin28(2 * mr), 28) * 5) / 4;
  *eqt16 = rad28_to_min16(eq);
}

// instant (minutes Q16 UTC depuis 0h UTC) ou le soleil atteint le zenith ; ZL_NAN si absent
static int32_t event_min(i64 N, i64 lat16, i64 lon16, i64 zen16, bool morning) {
  i64 t16 = 720LL * 65536 - 4 * lon16;
  for (int i = 0; i < 3; i++) {
    i64 tq30 = (t16 * (1LL << 14)) / 1440;                    // minutes -> jours, Q30
    i64 V = ((N - 2453070) << 30) + (1LL << 29) + tq30;   // jours depuis J2000, Q30
    i64 T = V / 36525;                                // siecles, Q30
    i64 decl, eqt16;
    sun_params(T, &decl, &eqt16);
    i64 noon16 = 720LL * 65536 - 4 * lon16 - eqt16;
    i64 cz = cos28(deg2rad28(zen16));
    i64 sl = sin28(deg2rad28(lat16)), cl = cos28(deg2rad28(lat16));
    i64 sd = sin28(decl), cd = cos28(decl);
    i64 num = cz - mq(sl, sd, 28);
    i64 den = mq(cl, cd, 28);
    if (den == 0) return ZL_NAN;
    i64 c = (num * (1LL << 28)) / den;
    if (c > (1LL << 28) || c < -(1LL << 28)) return ZL_NAN;
    i64 hmin = rad28_to_min16(acos28(c));
    t16 = morning ? noon16 - hmin : noon16 + hmin;
  }
  return (int32_t)t16;
}

void zl_compute(int year, int month, int day, int32_t lat16, int32_t lon16, int32_t off16,
                const ZmOpts *o, ZmLite *z) {
  // jour julien 0h = X - 1524.5 : X entier comme dans zmanim.c
  int y = year, m = month;
  if (m <= 2) { y -= 1; m += 12; }
  int a = y / 100;
  int b = 2 - a + a / 4;
  i64 N = ((i64)1461 * (y + 4716)) / 4 + (306001LL * (m + 1)) / 10000 + day + b;

  int32_t sr = event_min(N, lat16, lon16, ZC_ALT_ZEN, true);
  int32_t ss = event_min(N, lat16, lon16, ZC_ALT_ZEN, false);
  z->netz = ZL_VALID(sr) ? (int32_t)(sr + off16) : ZL_NAN;
  z->shkia = ZL_VALID(ss) ? (int32_t)(ss + off16) : ZL_NAN;
  if (!ZL_VALID(sr) || !ZL_VALID(ss)) {
    z->alot = z->tzeit = z->misheyakir = z->shma_mga = z->shma_gra = z->tefila_mga =
      z->tefila_gra = z->chatzot = z->mincha_gedola = z->plag = z->shaah = ZL_NAN;
    z->shma_sel = z->tefila_sel = ZL_NAN;
    return;
  }
  i64 netz = z->netz, shkia = z->shkia;
  i64 sha = (shkia - netz) / 12;
  z->shaah = (int32_t)sha;
  i64 alot;
  switch (o->alot) {
    case 1: alot = netz - 72LL * 65536; break;
    case 2: alot = netz - 90LL * 65536; break;
    case 3: alot = netz - (3 * sha) / 2; break;
    case 4: { int32_t v = event_min(N, lat16, lon16, ZC_ALT_ZEN4, true);
              alot = ZL_VALID(v) ? v + off16 : ZL_NAN; break; }
    default: alot = netz - mq(sha, ZC_ALOT_ZMAN, 16); break;
  }
  i64 tzeit;
  switch (o->tzeit) {
    case 1: { int32_t v = event_min(N, lat16, lon16, ZC_TZEIT_ZEN, false);
              tzeit = ZL_VALID(v) ? v + off16 : ZL_NAN; break; }
    case 2: tzeit = shkia + 18LL * 65536; break;
    case 3: tzeit = shkia + 24LL * 65536; break;
    case 4: tzeit = shkia + 40LL * 65536; break;
    case 5: tzeit = shkia + 72LL * 65536; break;
    case 6: tzeit = shkia + (6 * sha) / 5; break;
    default: tzeit = shkia + mq(sha, ZC_TZEIT_ZMAN, 16); break;
  }
  z->alot = (int32_t)alot;
  z->tzeit = (int32_t)tzeit;
  z->misheyakir = (int32_t)(netz - mq(sha, ZC_MISH_ZMAN, 16));
  z->shma_gra = (int32_t)(netz + 3 * sha);
  z->tefila_gra = (int32_t)(netz + 4 * sha);
  if (ZL_VALID(z->alot) && ZL_VALID(z->tzeit)) {
    i64 end = shkia + (netz - alot);
    i64 shm = (end - alot) / 12;
    z->shma_mga = (int32_t)(alot + 3 * shm);
    z->tefila_mga = (int32_t)(alot + 4 * shm);
  } else {
    z->shma_mga = z->tefila_mga = ZL_NAN;
  }
  z->shma_sel = (o->base == 1 && ZL_VALID(z->shma_mga)) ? z->shma_mga : z->shma_gra;
  z->tefila_sel = (o->base == 1 && ZL_VALID(z->tefila_mga)) ? z->tefila_mga : z->tefila_gra;
  i64 chatzot = (netz + shkia) / 2;
  z->chatzot = (int32_t)chatzot;
  i64 mg = sha / 2;
  if (o->lehumra && mg < 30LL * 65536) mg = 30LL * 65536;
  z->mincha_gedola = (int32_t)(chatzot + mg);
  i64 base_plag = (o->tzeit == 0 ? (i64)z->tzeit : shkia);
  z->plag = (int32_t)(base_plag - sha - sha / 4);
}

#ifndef PBL_PLATFORM_APLITE
double moon_phase(double jd) {
  const double syn = 29.530588853;
  return l_fmod_pos(jd - 2451550.1, syn) / syn;
}
#endif
