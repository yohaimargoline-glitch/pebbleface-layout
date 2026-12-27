#include "hebrew.h"
#include <pebble.h>
#include <stdio.h>
#include <string.h>

#define HEB_EPOCH (-1373427)

int greg_to_rd(int y, int m, int d) {
  int py = y - 1;
  int rd = 365 * py + py / 4 - py / 100 + py / 400;
  rd += (367 * m - 362) / 12;
  if (m > 2) {
    bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
    rd += leap ? -1 : -2;
  }
  return rd + d;
}

void rd_to_greg(int rd, int *y, int *m, int *d) {
  int z = rd - 719163 + 719468;           // jours depuis 0000-03-01
  int era = (z >= 0 ? z : z - 146096) / 146097;
  int doe = z - era * 146097;
  int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int mp = (5 * doy + 2) / 153;
  int mm = mp < 10 ? mp + 3 : mp - 9;
  *d = doy - (153 * mp + 2) / 5 + 1;
  *m = mm;
  *y = yoe + era * 400 + (mm <= 2);
}

int rd_weekday(int rd) {
  int w = rd % 7;
  return w < 0 ? w + 7 : w;
}

bool heb_is_leap(int year) { return ((7 * year + 1) % 19) < 7; }

static int elapsed_days(int year) {
  int months = (235 * year - 234) / 19;
  int parts = 12084 + 13753 * months;
  int day = 29 * months + parts / 25920;
  if (((3 * (day + 1)) % 7) < 3) day++;
  return day;
}

static int year_correction(int year) {
  int ny0 = elapsed_days(year - 1);
  int ny1 = elapsed_days(year);
  int ny2 = elapsed_days(year + 1);
  if (ny2 - ny1 == 356) return 2;
  if (ny1 - ny0 == 382) return 1;
  return 0;
}

static int new_year(int year) {
  return HEB_EPOCH + elapsed_days(year) + year_correction(year);
}

int heb_days_in_month(int year, int month) {
  static int cached_year = 0, cached_len = 0;
  if (cached_year != year) {
    cached_year = year;
    cached_len = new_year(year + 1) - new_year(year);
  }
  switch (month) {
    case 2: case 4: case 6: case 10: case 13: return 29;
    case 12: return heb_is_leap(year) ? 30 : 29;
    case 8: return (cached_len % 10 == 5) ? 30 : 29;   // Heshvan long
    case 9: return (cached_len % 10 == 3) ? 29 : 30;   // Kislev court
    default: return 30;
  }
}

static int heb_fixed(int year, int month, int day) {
  int last = heb_is_leap(year) ? 13 : 12;
  int s = new_year(year) + day - 1;
  if (month < 7) {
    for (int m = 7; m <= last; m++) s += heb_days_in_month(year, m);
    for (int m = 1; m < month; m++) s += heb_days_in_month(year, m);
  } else {
    for (int m = 7; m < month; m++) s += heb_days_in_month(year, m);
  }
  return s;
}

HDate heb_from_rd(int rd) {
  int approx = (rd - HEB_EPOCH) * 4 / 1461;   // entier : evite la division en double (sous-estime de 0 ou 1, la boucle corrige)
  int y = approx - 1;
  while (new_year(y + 1) <= rd) y++;
  int m = (rd < heb_fixed(y, 1, 1)) ? 7 : 1;
  while (rd > heb_fixed(y, m, heb_days_in_month(y, m))) m++;
  HDate h = { y, m, rd - heb_fixed(y, m, 1) + 1 };
  return h;
}

const char *heb_month_name(int year, int month) {
  static const char *const names[] = {
    "", "Nisan", "Iyar", "Sivan", "Tamuz", "Av", "Elul",
    "Tishri", "Heshvan", "Kislev", "Tevet", "Shevat", "Adar", "Adar II"
  };
  if (month == 12 && heb_is_leap(year)) return "Adar I";
  if (month < 1 || month > 13) return "";
  return names[month];
}

bool heb_is_yomtov(int rd, bool il) {
  HDate h = heb_from_rd(rd);
  int m = h.month, d = h.day;
  switch (m) {
    case 7:
      return d == 1 || d == 2 || d == 10 || d == 15 || d == 22 ||
             (!il && (d == 16 || d == 23));
    case 1:
      return d == 15 || d == 21 || (!il && (d == 16 || d == 22));
    case 3:
      return d == 6 || (!il && d == 7);
    default:
      return false;
  }
}

static int next_month(int year, int m) {
  bool leap = heb_is_leap(year);
  if (m == 6) return 7;
  if (m == 12) return leap ? 13 : 1;
  if (m == 13) return 1;
  return m + 1;
}

HolidayId heb_holiday(int rd, bool il, int *num) {
  HDate h = heb_from_rd(rd);
  int wd = rd_weekday(rd);
  int m = h.month, d = h.day;
  int adar = heb_is_leap(h.year) ? 13 : 12;
  HolidayId id = H_NONE;
  *num = 0;

  switch (m) {
    case 7:
      if (d == 1 || d == 2) id = H_ROSH_HASHANA;
      else if ((d == 3 && wd != 6) || (d == 4 && wd == 0)) id = H_TZOM_GEDALIA;
      else if (d == 10) id = H_YOM_KIPPUR;
      else if (d == 15) id = H_SUKKOT;
      else if (d == 16) id = il ? H_CHOL_HAMOED : H_SUKKOT_II;
      else if (d >= 17 && d <= 20) id = H_CHOL_HAMOED;
      else if (d == 21) id = H_HOSHANA_RABA;
      else if (d == 22) id = H_SHEMINI_ATZERET;
      else if (d == 23 && !il) id = H_SIMCHAT_TORAH;
      break;
    case 9:
      if (d >= 25) { id = H_CHANUKAH; *num = d - 24; }
      break;
    case 10: {
      int n_ch = (heb_days_in_month(h.year, 9) - 24) + d;
      if (n_ch <= 8) { id = H_CHANUKAH; *num = n_ch; }
      else if (d == 10) id = H_ASARA_BETEVET;
      break;
    }
    case 11:
      if (d == 15) id = H_TU_BISHVAT;
      break;
    case 1:
      if (d == 15) id = H_PESACH;
      else if (d == 16) id = il ? H_CHOL_HAMOED : H_PESACH_II;
      else if (d >= 17 && d <= 20) id = H_CHOL_HAMOED;
      else if (d == 21) id = H_PESACH_VII;
      else if (d == 22 && !il) id = H_PESACH_VIII;
      break;
    case 2:
      if (d == 18) id = H_LAG_BAOMER;
      break;
    case 3:
      if (d == 6) id = H_SHAVUOT;
      else if (d == 7 && !il) id = H_SHAVUOT_II;
      break;
    case 4:
      if ((d == 17 && wd != 6) || (d == 18 && wd == 0)) id = H_TZOM_TAMUZ;
      break;
    case 5:
      if ((d == 9 && wd != 6) || (d == 10 && wd == 0)) id = H_TISHA_BEAV;
      break;
    default:
      break;
  }

  if (id == H_NONE && m == adar) {
    if (d == 14) id = H_PURIM;
    else if (d == 15) id = H_SHUSHAN_PURIM;
    else if ((d == 13 && wd != 6) || (d == 11 && wd == 4)) id = H_TAANIT_ESTHER;
  }

  if (id == H_NONE) {
    if (d == 1 && m != 7) { id = H_ROSH_CHODESH; *num = m; }
    else if (d == 30) { id = H_ROSH_CHODESH; *num = next_month(h.year, m); }
  }

  if (id == H_NONE) {
    int omer = 0;
    if (m == 1 && d >= 16) omer = d - 15;
    else if (m == 2) omer = 15 + d;
    else if (m == 3 && d <= 5) omer = 44 + d;
    if (omer > 0) { id = H_OMER; *num = omer; }
  }
  return id;
}

int heb_to_rd(int year, int month, int day) { return heb_fixed(year, month, day); }
int heb_next_month(int year, int m) { return next_month(year, m); }

Molad heb_molad(int y, int m) {
  unsigned tm = (235u * (unsigned)y - 234u) / 19u;          // mois ecoules avant l'annee y
  tm += (m >= 7) ? (unsigned)(m - 7) : (unsigned)((heb_is_leap(y) ? 13 : 12) - 6 + (m - 1));
  // molad = BaHaRaD + tm lunaisons, en heure civile (BaHaRaD est compte depuis 18h), modulo une semaine
  unsigned wc = (25920u + 5u * 1080u + 204u - 6u * 1080u + (tm * 39673u) % 181440u) % 181440u;
  Molad r;
  r.day = (int)(wc / 25920u);
  unsigned rem = wc % 25920u;
  r.hour = (int)(rem / 1080u);
  unsigned rh = rem % 1080u;
  r.min = (int)(rh / 18u);
  r.parts = (int)(rh % 18u);
  return r;
}

// Genere depuis DejaVu Sans Condensed Bold (licence libre) : lettres hebraiques dessinees pixel par pixel.
static const unsigned short CP14[49] = {32,34,39,40,41,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,1488,1489,1490,1491,1492,1493,1494,1495,1496,1497,1498,1499,1500,1501,1502,1503,1504,1505,1506,1507,1508,1509,1510,1511,1512,1513,1514,1523,1524};
static const unsigned char W14[49] = {3,4,2,4,4,3,4,3,5,7,7,7,7,8,7,7,7,7,7,3,7,7,4,7,7,2,5,7,7,2,6,7,7,7,7,2,4,7,6,6,7,7,6,7,7,9,8,3,6};
// Taille 14 : les lignes des 49 glyphes sont dans la ressource HEBF14 (resources/data/hebf14.bin, 14 octets
// par glyphe), lues glyphe par glyphe (hf_draw). Le 9e pixel du chin est dans HEBF14_HI (glyphes de 9 pixels).
const unsigned char HEBF14_HI[14] = {0,0,0,1,1,1,1,1,1,1,0,0,0,0};
const HebFont HEBF14 = {14, 11, 49, CP14, W14, 0};
#ifndef PBL_PLATFORM_APLITE   // taille 16 : toutes les plateformes couleur et N&B (Aplite : pas de taille 16)
static const unsigned short CP16[49] = {32,34,39,40,41,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,1488,1489,1490,1491,1492,1493,1494,1495,1496,1497,1498,1499,1500,1501,1502,1503,1504,1505,1506,1507,1508,1509,1510,1511,1512,1513,1514,1523,1524};
static const unsigned char W16[49] = {4,5,2,4,4,3,4,3,5,8,7,8,8,8,8,8,8,8,8,2,8,7,5,7,7,2,4,7,7,2,6,6,7,7,7,2,4,7,7,7,7,7,7,8,6,9,8,3,6};
static const unsigned short R16[49][16] = {
  {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
  {25,27,27,27,25,0,0,0,0,0,0,0,0,0,0,0},
  {3,3,3,3,3,0,0,0,0,0,0,0,0,0,0,0},
  {3,7,6,6,14,14,14,14,14,14,6,7,7,3,0,0},
  {14,6,7,7,3,3,3,3,3,3,7,7,6,14,0,0},
  {0,0,0,0,0,0,0,0,0,7,7,7,6,6,0,0},
  {0,0,0,0,0,0,15,15,15,0,0,0,0,0,0,0},
  {0,0,0,0,0,0,0,0,0,7,7,7,0,0,0,0},
  {1,3,3,2,6,6,6,4,12,12,12,24,24,16,0,0},
  {60,126,231,231,231,227,227,231,231,231,126,60,0,0,0,0},
  {60,124,124,28,28,28,28,28,28,28,127,127,0,0,0,0},
  {124,254,207,7,7,14,30,60,120,240,255,255,0,0,0,0},
  {124,254,207,7,14,60,62,15,7,135,254,254,0,0,0,0},
  {14,30,62,62,110,110,206,206,255,255,14,14,0,0,0,0},
  {126,254,254,224,252,254,79,7,7,135,254,254,0,0,0,0},
  {30,127,112,224,252,254,247,231,227,231,127,62,0,0,0,0},
  {255,255,255,6,14,14,28,28,56,56,56,112,0,0,0,0},
  {60,126,231,231,231,126,126,231,231,231,255,126,0,0,0,0},
  {60,126,231,231,231,231,255,127,7,7,254,252,0,0,0,0},
  {0,0,0,3,3,3,0,0,0,3,3,3,0,0,0,0},
  {0,0,0,195,99,99,54,28,108,198,195,195,0,0,0,0},
  {0,0,0,124,126,6,6,6,6,6,127,127,0,0,0,0},
  {0,0,0,28,30,6,6,6,6,6,31,27,0,0,0,0},
  {0,0,0,127,127,6,6,6,6,6,6,6,0,0,0,0},
  {0,0,0,124,126,3,3,99,99,99,99,99,0,0,0,0},
  {0,0,0,3,3,3,3,3,3,3,3,3,0,0,0,0},
  {0,0,0,15,15,6,6,6,6,6,6,6,0,0,0,0},
  {0,0,0,124,126,99,99,99,99,99,99,99,0,0,0,0},
  {0,0,0,108,110,99,99,99,99,99,127,62,0,0,0,0},
  {0,0,0,3,3,3,3,3,3,0,0,0,0,0,0,0},
  {0,0,0,60,62,7,3,3,3,3,3,3,3,3,3,3},
  {0,0,0,60,62,7,3,3,3,7,63,60,0,0,0,0},
  {0,96,96,127,127,6,6,12,12,24,24,48,0,0,0,0},
  {0,0,0,124,126,99,99,99,99,99,127,127,0,0,0,0},
  {0,0,0,110,127,115,99,99,99,99,111,111,0,0,0,0},
  {0,0,0,3,3,3,3,3,3,3,3,3,3,3,3,3},
  {0,0,0,14,15,3,3,3,3,3,15,15,0,0,0,0},
  {0,0,0,124,126,99,99,99,99,99,127,62,0,0,0,0},
  {0,0,0,99,99,99,51,51,51,54,62,124,112,0,0,0},
  {0,0,0,124,126,102,115,51,3,3,3,3,3,3,3,3},
  {0,0,0,124,126,102,115,51,3,3,127,126,0,0,0,0},
  {0,0,0,99,51,51,27,30,24,24,24,24,24,24,24,24},
  {0,0,0,99,99,51,54,30,12,6,127,127,0,0,0,0},
  {0,0,0,254,255,6,70,198,204,204,216,216,192,192,192,192},
  {0,0,0,60,63,7,3,3,3,3,3,3,0,0,0,0},
  {0,0,0,411,411,411,435,499,387,390,510,504,0,0,0,0},
  {0,0,0,252,254,99,99,99,99,99,227,227,0,0,0,0},
  {0,0,0,3,6,4,0,0,0,0,0,0,0,0,0,0},
  {0,0,0,27,54,36,0,0,0,0,0,0,0,0,0,0},
};
const HebFont HEBF16 = {16, 12, 49, CP16, W16, (const HebRow *)R16};
#endif   // HEBF16

// Index : NM_COUNT adresses sur 2 octets (little-endian) au debut de la ressource,
// puis les textes UTF-8 termines par un zero. On ne lit que l'entree demandee.
size_t nm_get(int idx, char *buf, size_t n) {
  if (n == 0) return 0;
  buf[0] = 0;
  if (idx < 0 || idx >= NM_COUNT) return 0;
  ResHandle rh = resource_get_handle(RESOURCE_ID_NAMES);
  uint8_t o[2];
  if (resource_load_byte_range(rh, (uint32_t)idx * 2, o, 2) != 2) return 0;
  uint32_t start = (uint32_t)o[0] | ((uint32_t)o[1] << 8);
  size_t i = 0;
  while (i < n - 1) {
    uint8_t c = 0;
    if (resource_load_byte_range(rh, start + i, &c, 1) != 1 || c == 0) break;
    buf[i++] = (char)c;
  }
  buf[i] = 0;
  return i;
}

// ---------- UTF-8 <-> points de code (ASCII + 2 octets suffisent pour l'hebreu) ----------
static int decode(const char *s, unsigned short *cp, int max) {
  int n = 0;
  const unsigned char *p = (const unsigned char *)s;
  while (*p && n < max) {
    if (*p < 0x80) { cp[n++] = *p++; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) { cp[n++] = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
    else p++;  // octet inattendu : ignore
  }
  return n;
}

static size_t encode(const unsigned short *cp, int n, char *out, size_t sz) {
  size_t o = 0;
  for (int i = 0; i < n; i++) {
    if (cp[i] < 0x80) { if (o + 1 >= sz) break; out[o++] = (char)cp[i]; }
    else { if (o + 2 >= sz) break; out[o++] = (char)(0xC0 | (cp[i] >> 6)); out[o++] = (char)(0x80 | (cp[i] & 0x3F)); }
  }
  out[o] = 0;
  return o;
}

static bool digitish(unsigned short c) {
  return (c >= '0' && c <= '9') || c == '/' || c == ':' || c == '.';
}

void heb_visual(const char *logical, char *out, size_t n) {
  static unsigned short in[40], vis[40];
  int len = decode(logical, in, 40), o = 0;
  int i = len - 1;
  while (i >= 0) {
    if (digitish(in[i])) {                 // un nombre garde son sens de lecture
      int j = i;
      while (j > 0 && digitish(in[j - 1])) j--;
      for (int k = j; k <= i; k++) vis[o++] = in[k];
      i = j - 1;
    } else {
      vis[o++] = in[i--];
    }
  }
  encode(vis, o, out, n);
}

// ---------- Gematria ----------
void heb_gematria(int n, char *out, size_t sz) {
  static const unsigned short UNITS[10] = {0, 0x5D0, 0x5D1, 0x5D2, 0x5D3, 0x5D4, 0x5D5, 0x5D6, 0x5D7, 0x5D8};
  static const unsigned short TENS[10]  = {0, 0x5D9, 0x5DB, 0x5DC, 0x5DE, 0x5E0, 0x5E1, 0x5E2, 0x5E4, 0x5E6};
  static const unsigned short HUND[4]   = {0, 0x5E7, 0x5E8, 0x5E9};  // 100 200 300
  static unsigned short l[6];
  int k = 0;
  if (n < 0) n = 0;
  n %= 1000;                                                 // tolere les annees (5787 -> 787)
  while (n >= 400 && k < 2) { l[k++] = 0x5EA; n -= 400; }
  if (n >= 100) { l[k++] = HUND[n / 100]; n %= 100; }
  if (n == 15) { l[k++] = 0x5D8; l[k++] = 0x5D5; }          // ט״ו
  else if (n == 16) { l[k++] = 0x5D8; l[k++] = 0x5D6; }     // ט״ז
  else {
    if (n >= 10) { l[k++] = TENS[n / 10]; n %= 10; }
    if (n > 0) l[k++] = UNITS[n];
  }
  static unsigned short r[8];
  int o = 0;
  if (k == 1) { r[o++] = l[0]; r[o++] = 0x5F3; }            // א׳
  else {
    for (int i = 0; i < k - 1; i++) r[o++] = l[i];
    r[o++] = 0x5F4;                                        // ״
    r[o++] = l[k - 1];
  }
  encode(r, o, out, sz);
}

// ---------- Mois ----------
const char *heb_month_text(int year, int month, bool he) {
  static const char *const HE[] = {
    "", "ניסן", "אייר", "סיוון", "תמוז", "אב", "אלול",
    "תשרי", "חשוון", "כסלו", "טבת", "שבט", "אדר", "אדר ב"
  };
  if (!he) return heb_month_name(year, month);
  if (month == 12 && heb_is_leap(year)) return "אדר א";
  if (month < 1 || month > 13) return "";
  return HE[month];
}

// Ecrit un entier (sans printf : trop gros pour l'Aplite). Retourne la fin de la chaine.
char *put_int(char *o, int v) {
  char t[12]; int n = 0;
  if (v < 0) { *o++ = '-'; v = -v; }
  do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
  while (n) *o++ = t[--n];
  *o = 0;
  return o;
}
char *put_str(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }

void heb_date_string(HDate d, bool he, char *out, size_t sz) {
  (void)sz;
  char *o = out;
  if (!he) {
    o = put_int(o, d.day); o = put_str(o, " ");
    o = put_str(o, heb_month_name(d.year, d.month)); o = put_str(o, " ");
    put_int(o, d.year);
    return;
  }
  char day[16], yr[16];
  heb_gematria(d.day, day, sizeof day);
  heb_gematria(d.year % 1000, yr, sizeof yr);
  o = put_str(o, day); o = put_str(o, " ");
  o = put_str(o, heb_month_text(d.year, d.month, true)); o = put_str(o, " ");
  put_str(o, yr);
}

// ---------- Horaires ----------
const char *zman_text(int id, bool he) {
  static const char *const EN[Z_COUNT] = {
    "Alot", "Netz", "Shma MGA", "Shma GRA", "Chatzot", "Mincha G.", "Plag",
    "Candles", "Shkia", "Tzeit", "Havdalah", "Sof Tefila"
  };
  static const char *const HE[Z_COUNT] = {
    "עלות", "הנץ", "שמע מג״א", "שמע גר״א", "חצות", "מנחה ג׳", "פלג",
    "הדלקה", "שקיעה", "צאת", "הבדלה", "סוף תפילה"
  };
  if (id < 0 || id >= Z_COUNT) return "";
  return he ? HE[id] : EN[id];
}

// Noms des fetes : lus dans la ressource NAMES, pas en RAM.
// ---------- Fetes ----------
void heb_holiday_text(HolidayId id, int num, int year, bool he, char *out, size_t sz) {
  char base[NM_LEN];
  nm_get((he ? NM_HOL_HE : NM_HOL_EN) + (int)id, base, sizeof base);
  char t[56], *o = put_str(t, base);                 // sans snprintf : plus petit, et borne par sz plus bas
  switch (id) {
    case H_CHANUKAH:
      if (num > 0) {
        *o++ = ' ';
        if (he) { char g[8]; heb_gematria(num, g, sizeof g); put_str(o, g); }
        else put_int(o, num);
      }
      break;
    case H_ROSH_CHODESH:
      *o++ = ' ';
      put_str(o, heb_month_text(year, num, he));
      break;
    case H_OMER:
      *o++ = ' ';
      put_int(o, num);
      break;
    default:
      break;
  }
  if (sz == 0) return;
  size_t n = strlen(t);
  if (n >= sz) n = sz - 1;
  memcpy(out, t, n);
  out[n] = 0;
}

#ifndef PBL_PLATFORM_APLITE
// Genere a partir de la bibliotheque Hebcal (verifie sur les annees 5700 a 6400).
// Un octet par Chabbat : 0 = fete, n = parasha n-1, n+64 = parachiot n-1 et n jumelees.
typedef struct { unsigned short key; unsigned char w[56]; } Year;  // cle = jour de R.H. * 1000 + longueur
static const Year IL[] = {
  {1353, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {1355, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {1383, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {1385, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51}},
  {2354, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {2384, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51}},
  {4354, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {4355, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {4383, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,0,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51}},
  {4385, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,0,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,115}},
  {6353, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {6355, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {6383, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {6385, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
};
static const Year DIA[] = {
  {1353, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {1355, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,0,35,36,37,38,103,41,106,44,45,46,47,48,49,50,115}},
  {1383, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,0,35,36,37,38,103,41,106,44,45,46,47,48,49,50,115}},
  {1385, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,0,29,30,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {2354, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,0,35,36,37,38,103,41,106,44,45,46,47,48,49,50,115}},
  {2384, {52,53,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,0,29,30,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {4354, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {4355, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {4383, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,0,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51}},
  {4385, {53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,0,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,115}},
  {6353, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,51}},
  {6355, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,86,24,25,0,26,91,93,31,96,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {6383, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,35,36,37,38,39,40,41,106,44,45,46,47,48,49,50,115}},
  {6385, {0,53,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,0,29,30,31,32,33,34,0,35,36,37,38,103,41,106,44,45,46,47,48,49,50,115}},
};

// Les noms des paracha sont dans la ressource NAMES, lus a la demande.

// Remplit out avec la parasha du Chabbat sat_rd, ou le nom de la fete.
bool parasha_text(int sat_rd, bool il, bool he, char *out, size_t n) {
  HDate hd = heb_from_rd(sat_rd);
  int ny = heb_to_rd(hd.year, 7, 1), wd = rd_weekday(ny);
  int key = wd * 1000 + heb_to_rd(hd.year + 1, 7, 1) - ny;
  int week = (sat_rd - ny - (6 - wd + 7) % 7) / 7;
  const Year *t = il ? IL : DIA;
  int count = il ? (int)(sizeof IL / sizeof IL[0]) : (int)(sizeof DIA / sizeof DIA[0]);
  for (int i = 0; i < count; i++) {
    if (t[i].key != key) continue;
    int c = t[i].w[week];
    if (c == 0) break;                      // Chabbat de fete
    int p = (c & 63) - 1;
    char a[NM_LEN], b[NM_LEN];
    nm_get((he ? NM_PHE : NM_PEN) + p, a, sizeof a);
    if (c & 64) {
      nm_get((he ? NM_PHE : NM_PEN) + p + 1, b, sizeof b);
      snprintf(out, n, "%s-%s", (he && p == 28) ? "אחרי" : a, b);
    } else {
      snprintf(out, n, "%s", a);
    }
    return false;
  }
  const char *name;
  if (hd.month == 1) name = he ? "פסח" : "Pesach";
  else if (hd.month == 3) name = he ? "שבועות" : "Shavuot";
  else if (hd.day <= 2) name = he ? "ראש השנה" : "Rosh Hashana";
  else if (hd.day == 10) name = he ? "יום כיפור" : "Yom Kippur";
  else if (hd.day >= 22) name = he ? "שמיני עצרת" : "Shemini Atzeret";
  else name = he ? "סוכות" : "Sukkot";
  snprintf(out, n, "%s", name);
  return true;
}

// Chabbat de fete : paracha lue a Minha (Vezot HaBerakha a Souccot).
// sat_rd : le Chabbat de la semaine. bottom recoit la paracha suivante.
bool parasha_week(int sat_rd, bool il, bool he, char *main_out, char *chag_para,
                  char *bottom, size_t n) {
  bool chag = parasha_text(sat_rd, il, he, main_out, n);
  int s = sat_rd;
  chag_para[0] = 0;
  if (chag) {
    HDate hd = heb_from_rd(sat_rd);
    if (hd.month == 7 && hd.day >= 15) {
      char v[NM_LEN];
      nm_get((he ? NM_PHE : NM_PEN) + 53, v, sizeof v);
      snprintf(chag_para, n, "%s", v);
    } else {
      do { s += 7; } while (parasha_text(s, il, he, chag_para, n));
    }
  }
  do { s += 7; } while (parasha_text(s, il, he, bottom, n));
  return chag;
}
#endif
