#pragma once

// Types et constantes partages par les deux applications et le moteur des zmanim.
typedef struct {
  unsigned char alot;     // 0: 72 min zmaniyot, 1: 72 fixes, 2: 90 fixes, 3: 90 zmaniyot, 4: 16,1 deg
  unsigned char tzeit;    // 0: 13,5 zmaniyot, 1: 8,5 deg, 2: 18 fixes, 3: 24, 4: 40, 5: 72 fixes, 6: 72 zmaniyot
  unsigned char base;     // 0 = heures de Chema/Tefila selon le Gra, 1 = Maguen Avraham
  unsigned char lehumra;  // 1 = Mincha Gedola au moins 30 min fixes apres Chatzot
} ZmOpts;

#define NO_ZONE (-1000)

enum {
  Z_ALOT, Z_NETZ, Z_SHMA_MGA, Z_SHMA_GRA, Z_CHATZOT, Z_MINCHA, Z_PLAG,
  Z_CANDLES, Z_SHKIA, Z_TZEIT, Z_HAVDALAH, Z_TEFILA, Z_COUNT
};
