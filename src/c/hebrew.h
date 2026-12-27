#pragma once
// Calendrier hebraique, textes, paracha, noms et police dessinee.

#include <stdbool.h>
#include <stddef.h>
#include "common.h"

typedef struct {
  int year;   // annee hebraique (ex. 5787)
  int month;  // Nisan = 1 ... Elloul = 6, Tichri = 7 ... Adar = 12, Adar II = 13
  int day;
} HDate;

// "Rata Die" : jour 1 = 1er janvier de l'an 1 (calendrier gregorien).
int greg_to_rd(int year, int month, int day);
int rd_weekday(int rd);  // 0 = dimanche ... 6 = samedi
void rd_to_greg(int rd, int *year, int *month, int *day);
bool heb_is_leap(int year);

typedef struct { int day, hour, min, parts; } Molad;
Molad heb_molad(int year, int month);
int heb_to_rd(int year, int month, int day);
int heb_next_month(int year, int month);
int heb_days_in_month(int year, int month);
HDate heb_from_rd(int rd);
const char *heb_month_name(int year, int month);
bool heb_is_yomtov(int rd, bool israel);

typedef enum {
  H_NONE = 0,
  H_ROSH_HASHANA, H_TZOM_GEDALIA, H_YOM_KIPPUR, H_SUKKOT, H_SUKKOT_II, H_CHOL_HAMOED,
  H_HOSHANA_RABA, H_SHEMINI_ATZERET, H_SIMCHAT_TORAH,
  H_CHANUKAH, H_ASARA_BETEVET, H_TU_BISHVAT,
  H_PESACH, H_PESACH_II, H_PESACH_VII, H_PESACH_VIII, H_LAG_BAOMER,
  H_SHAVUOT, H_SHAVUOT_II, H_TZOM_TAMUZ, H_TISHA_BEAV,
  H_PURIM, H_SHUSHAN_PURIM, H_TAANIT_ESTHER,
  H_ROSH_CHODESH, H_OMER
} HolidayId;

HolidayId heb_holiday(int rd, bool israel, int *num);

void heb_visual(const char *logical_utf8, char *out, size_t n);
void heb_gematria(int n, char *out, size_t sz);
void heb_date_string(HDate d, bool he, char *out, size_t sz);
const char *heb_month_text(int year, int month, bool he);
char *put_int(char *o, int v);
char *put_str(char *o, const char *s);
void heb_holiday_text(HolidayId id, int num, int year, bool he, char *out, size_t sz);
const char *zman_text(int id, bool he);

enum { NM_PHE = 0, NM_PEN = 54, NM_HOL_EN = 108, NM_HOL_HE = 135, NM_COUNT = 162 };
#define NM_LEN 48
size_t nm_get(int idx, char *buf, size_t n);

#ifndef PBL_PLATFORM_APLITE
bool parasha_text(int sat_rd, bool il, bool he, char *out, size_t n);
bool parasha_week(int sat_rd, bool il, bool he, char *main_out, char *chag_para,
                  char *bottom, size_t n);
#endif

#ifdef PBL_PLATFORM_APLITE
typedef unsigned char HebRow;
#else
typedef unsigned short HebRow;
#endif
typedef struct {
  unsigned char h, base, n;
  const unsigned short *cp;
  const unsigned char *w;
  const HebRow *rows;
} HebFont;
extern const HebFont HEBF14, HEBF16;
extern const unsigned char HEBF14_HI[14];
