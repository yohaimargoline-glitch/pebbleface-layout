#ifndef PBL_PLATFORM_APLITE
#include <pebble.h>
#include <string.h>
#include "common.h"
#include "zl.h"
#include "hebrew.h"

#define PK_HAVE_LOC 1
#define PK_LAT      2
#define PK_LON      3
#define PK_CANDLE   4
#define PK_ISRAEL   5
#define PK_ZTZ      22
#define PK_SLOTS    23
#define PK_CITY     7
#define PK_TEMP     8
#define PK_WCODE    9
#define PK_WTIME    10
#define PK_WDAY     11
#define PK_FC       20
#define PK_SLEEPG   21
#define PK_FMT      15
#define PK_OPTS     14

static int s_ztz = NO_ZONE;
static bool s_ztzset = false;
static int eff_off(time_t now);
static struct tm eff_tm(time_t now);

#define C_BG    PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack)
#define C_TEXT  GColorWhite
#define C_DIM   PBL_IF_COLOR_ELSE(GColorPictonBlue, GColorLightGray)
#define C_GOLD  PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite)
#define C_LBL   PBL_IF_COLOR_ELSE(GColorCeleste, GColorWhite)
#define C_RULE  PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorWhite)
#define C_LINE  PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite)

#define S(v) ((v) * b.size.h / 168)

typedef struct { int zid; int mins; GColor color; } Ev;
#define MAX_EV 14
typedef struct { ZmLite z; int rd; int wd; Ev ev[MAX_EV]; int n; } Day;

static Window *s_win;
static Layer *s_layer;
static Layer *s_sidel;
#if defined(PBL_ROUND)
#define s_side true
static int s_lw = 144;
#else
#define s_side false
#endif
static int s_dkey = -1;
static void mark_all(void) { layer_mark_dirty(s_layer); if (s_sidel) layer_mark_dirty(s_sidel); }
static AppTimer *s_page_timer;
static int s_page = 0;
static int s_battery = 100;
static bool s_charging = false;
static bool s_bt = true;

static int32_t s_lat = 2118386;
static int32_t s_lon = 2284323;
static char s_city[28] = "";
static int s_candle_opt = 0;
static int s_israel_opt = 0;
static ZmOpts s_zo;
static int s_fclock = 0, s_flz = 0, s_fdate = 0, s_ftemp = 0;
static int s_round = 0;
static bool s_he = true;
static GFont s_font_he14, s_font_he16;
#define HF_DY 0

static const HebFont *hf_for(GFont f) { return f == s_font_he16 ? &HEBF16 : &HEBF14; }
static int hf_find(const HebFont *hf, unsigned cp) { for (int i = 0; i < hf->n; i++) if (hf->cp[i] == cp) return i; return -1; }
static unsigned hf_next(const char **p) {
  const unsigned char *s = (const unsigned char *)*p; unsigned cp;
  if (s[0] < 0x80) { cp = s[0]; *p += 1; }
  else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F); *p += 2; }
  else { cp = '?'; *p += 1; }
  return cp;
}
static int hf_width(const HebFont *hf, const char *vis) {
  int w = 0;
  while (*vis) { int i = hf_find(hf, hf_next(&vis)); w += (i >= 0 ? hf->w[i] : 3) + 1; }
  return w > 0 ? w - 1 : 0;
}
static void hf_draw(GContext *ctx, const HebFont *hf, const char *vis, int x, int y, int maxx) {
  while (*vis) {
    int i = hf_find(hf, hf_next(&vis));
    if (i < 0) { x += 4; continue; }
    const int gw = hf->w[i];
    if (x + gw > maxx) break;
    unsigned rows[16];
    if (hf == &HEBF14) {
      unsigned char rb[14];
      resource_load_byte_range(resource_get_handle(RESOURCE_ID_HEBF14), i * 14, rb, 14);
      for (int r = 0; r < 14; r++) rows[r] = rb[r] | (gw > 8 ? (unsigned)HEBF14_HI[r] << 8 : 0);
    } else for (int r = 0; r < hf->h; r++) rows[r] = hf->rows[i * hf->h + r];
    for (int r = 0; r < hf->h; r++) {
      const unsigned m = rows[r]; int c = 0;
      while (c < gw) {
        if (m & (1u << (gw - 1 - c))) {
          int s = c;
          while (c < gw && (m & (1u << (gw - 1 - c)))) c++;
          graphics_fill_rect(ctx, GRect(x + s, y + r, c - s, 1), 0, GCornerNone);
        } else c++;
      }
    }
    x += gw + 1;
  }
}
static int str_width(const char *s, GFont hef, const char *latin_key) {
  if (s_he) { static char v[96]; heb_visual(s, v, sizeof v); return hf_width(hf_for(hef), v); }
  return graphics_text_layout_get_content_size(s, fonts_get_system_font(latin_key), GRect(0, 0, 400, 30),
    GTextOverflowModeWordWrap, GTextAlignmentLeft).w;
}
static int s_temp = 0, s_wcode = -1, s_wday = 1, s_wtime = 0;

static int utc_offset_min(time_t now) {
  static struct tm l, g;
  l = *localtime(&now); g = *gmtime(&now);
  int d = (l.tm_hour - g.tm_hour) * 60 + (l.tm_min - g.tm_min);
  while (d > 840) d -= 1440;
  while (d <= -720) d += 1440;
  return d;
}
static int eff_off(time_t now) { return s_ztzset ? s_ztz : utc_offset_min(now); }
static struct tm eff_tm(time_t now) {
  struct tm r;
  if (s_ztzset) { time_t sh = now + (time_t)s_ztz * 60; r = *gmtime(&sh); }
  else r = *localtime(&now);
  return r;
}
static bool is_jerusalem(void) { int32_t dl = s_lat - 2082734, dn = s_lon - 2308178;
  return (dl < 0 ? -dl : dl) < 19661 && (dn < 0 ? -dn : dn) < 19661; }
static int candle_min(void) { if (s_candle_opt > 0) return s_candle_opt; return is_jerusalem() ? 40 : 20; }
static bool is_israel(void) {
  if (s_israel_opt == 1) return true;
  if (s_israel_opt == 2) return false;
  return s_lat > 1920204 && s_lat < 2195456 && s_lon > 2241331 && s_lon < 2356020;
}
static bool locale_us(void) { const char *l = i18n_get_system_locale();
  return l && l[0] == 'e' && l[1] == 'n' && l[2] == '_' && l[3] == 'U' && l[4] == 'S'; }
static bool use24(void) { return s_fclock == 1 ? true : s_fclock == 2 ? false : clock_is_24h_style(); }
static bool use_fahrenheit(void) { return s_ftemp == 2 ? true : s_ftemp == 1 ? false : locale_us(); }
static void fmt_clock(char *b, size_t n, int h, int mi) {
  bool is24 = use24(); int hh = is24 ? h : (h % 12 == 0 ? 12 : h % 12);
  bool zero = s_flz == 1 || (s_flz == 0 && is24);
  snprintf(b, n, zero ? "%02d:%02d" : "%d:%02d", hh, mi);
}
static void fmt_hm(char *buf, size_t n, int m) { m = ((m % 1440) + 1440) % 1440; fmt_clock(buf, n, m / 60, m % 60); }

static int zm_rnd(int32_t v, int mode) {
  if (s_round == 1) mode = 1; else if (s_round == 2) mode = 2; else if (s_round == 3) mode = 0;
  return mode == 1 ? (v >> 16) : mode == 2 ? ((v + 65535) >> 16) : ((v + 32768) >> 16);
}
static void add_ev(Day *d, int zid, int32_t val, int mode, GColor color) {
  if (!ZL_VALID(val) || d->n >= MAX_EV) return;
  int m = zm_rnd(val, mode);
  d->ev[d->n].zid = zid; d->ev[d->n].mins = m; d->ev[d->n].color = color; d->n++;
}
static void build_day(Day *d, int y, int m, int dd, int off) {
  d->n = 0; d->rd = greg_to_rd(y, m, dd); d->wd = rd_weekday(d->rd);
  zl_compute(y, m, dd, s_lat, s_lon, (int32_t)off * 65536, &s_zo, &d->z);
  ZmLite *z = &d->z; bool il = is_israel();
  bool candle_day = (d->wd == 5) || (d->wd != 6 && !heb_is_yomtov(d->rd, il) && heb_is_yomtov(d->rd + 1, il));
  bool havdalah_day = (d->wd == 6) || (d->wd != 5 && heb_is_yomtov(d->rd, il) && !heb_is_yomtov(d->rd + 1, il));
  add_ev(d, Z_ALOT, z->alot, 1, PBL_IF_COLOR_ELSE(GColorVividViolet, GColorWhite));
  add_ev(d, Z_NETZ, z->netz, 1, PBL_IF_COLOR_ELSE(GColorOrange, GColorWhite));
  add_ev(d, Z_SHMA_MGA, z->shma_mga, 1, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite));
  add_ev(d, Z_SHMA_GRA, z->shma_sel, 1, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  add_ev(d, Z_TEFILA, z->tefila_sel, 1, PBL_IF_COLOR_ELSE(GColorMelon, GColorWhite));
  add_ev(d, Z_CHATZOT, z->chatzot, 1, PBL_IF_COLOR_ELSE(GColorSpringBud, GColorWhite));
  add_ev(d, Z_MINCHA, z->mincha_gedola, 1, PBL_IF_COLOR_ELSE(GColorMediumAquamarine, GColorWhite));
  add_ev(d, Z_PLAG, z->plag, 1, PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite));
  if (candle_day && ZL_VALID(z->shkia)) add_ev(d, Z_CANDLES, z->shkia - candle_min() * 65536, 1, PBL_IF_COLOR_ELSE(GColorRajah, GColorWhite));
  add_ev(d, Z_SHKIA, z->shkia, 2, PBL_IF_COLOR_ELSE(GColorSunsetOrange, GColorWhite));
  add_ev(d, havdalah_day ? Z_HAVDALAH : Z_TZEIT, z->tzeit, 2, PBL_IF_COLOR_ELSE(GColorLiberty, GColorWhite));
  for (int i = 1; i < d->n; i++) { Ev k = d->ev[i]; int j = i - 1;
    while (j >= 0 && d->ev[j].mins > k.mins) { d->ev[j + 1] = d->ev[j]; j--; }
    d->ev[j + 1] = k; }
}

static const char *smaller_font(const char *f, int *dy) {
  if (strcmp(f, FONT_KEY_GOTHIC_24_BOLD) == 0) { *dy = 3; return FONT_KEY_GOTHIC_18_BOLD; }
  if (strcmp(f, FONT_KEY_GOTHIC_18_BOLD) == 0) { *dy = 2; return FONT_KEY_GOTHIC_14_BOLD; }
  if (strcmp(f, FONT_KEY_GOTHIC_14_BOLD) == 0) { *dy = 0; return FONT_KEY_GOTHIC_14; }
  if (strcmp(f, FONT_KEY_GOTHIC_24) == 0) { *dy = 3; return FONT_KEY_GOTHIC_18; }
  if (strcmp(f, FONT_KEY_GOTHIC_18) == 0) { *dy = 2; return FONT_KEY_GOTHIC_14; }
  return NULL;
}
static void text(GContext *ctx, const char *s, const char *font, GRect r, GTextAlignment al, GColor c) {
  const char *f = font, *nf; int dy = 0, d = 0;
  while ((nf = smaller_font(f, &d)) != NULL) {
    if (graphics_text_layout_get_content_size(s, fonts_get_system_font(f), GRect(0, 0, 400, 40),
          GTextOverflowModeWordWrap, GTextAlignmentLeft).w <= r.size.w) break;
    f = nf; dy += d;
  }
  r.origin.y += dy;
  graphics_context_set_text_color(ctx, c);
  graphics_draw_text(ctx, s, fonts_get_system_font(f), r, GTextOverflowModeTrailingEllipsis, al, NULL);
}
static void text_l(GContext *ctx, const char *logical, const char *gothic_key, GFont he_font,
                   GRect r, GTextAlignment al, GColor c) {
  if (!s_he) { text(ctx, logical, gothic_key, r, al, c); return; }
  static char vis[96];
  heb_visual(logical, vis, sizeof vis);
  const HebFont *hf = hf_for(he_font);
  int w = hf_width(hf, vis), x;
  if (w > r.size.w) x = r.origin.x;
  else if (al == GTextAlignmentLeft) x = r.origin.x;
  else if (al == GTextAlignmentRight) x = r.origin.x + r.size.w - w;
  else x = r.origin.x + (r.size.w - w) / 2;
  graphics_context_set_fill_color(ctx, c);
  hf_draw(ctx, hf, vis, x, r.origin.y + (r.size.h - hf->h) / 2 + HF_DY, r.origin.x + r.size.w);
}

static void __attribute__((noinline)) tall_time(GContext *ctx, const char *s, int x, int y, int dw, int h, int th) {
  static const unsigned char SEG[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
  const int mid = (h - th) / 2;
#define BAR(bx, by, bw, bh) graphics_fill_rect(ctx, GRect(x + (bx), y + (by), (bw), (bh)), 0, GCornerNone)
  for (; *s; s++) {
    if (*s == ':') { BAR(0, h / 3 - 1, th, th); BAR(0, 2 * h / 3 - 1, th, th); x += th + 2; continue; }
    if (*s == '.') { BAR(0, h - th, th, th); x += th + 1; continue; }
    if (*s == '1') {
      const int fl = (th < 2 && dw >= 5) ? 2 : th;
      BAR(dw - th, 0, th, h); BAR(dw - th - fl, 0, fl, th);
    } else {
      int m = (*s >= '0' && *s <= '9') ? SEG[*s - '0'] : 64;
      if (m & 1) BAR(0, 0, dw, th);
      if (m & 2) BAR(dw - th, 0, th, mid + th);
      if (m & 4) BAR(dw - th, mid, th, h - mid);
      if (m & 8) BAR(0, h - th, dw, th);
      if (m & 16) BAR(0, mid, th, h - mid);
      if (m & 32) BAR(0, 0, th, mid + th);
      if (m & 64) BAR(0, mid, dw, th);
    }
    x += dw + 1;
  }
#undef BAR
}

enum { L_SAMEKH, L_TAV, L_SHIN, L_YOD, L_QOF, L_RESH, L_AYIN, L_GERSH,
       L_A, L_D, L_E, L_F, L_I, L_L, L_N, L_O, L_T, L_S, L_SP,
       L_ALEF, L_BET, L_GIMEL, L_DALET, L_HE, L_VAV, L_MEMF, L_MEM, L_LAMED, L_PE, L_TSADI, L_GERESH, L_M, L_U, L_W, L_H, L_R,
       L_ZAYIN, L_CHET, L_TET, L_KAF, L_KAFF, L_NUN, L_NUNF, L_PEF, L_TSADIF };
static const struct { unsigned char w, row[7]; } TINY[] = {
  {5, {30, 9, 17, 17, 17, 14, 0}}, {5, {31, 9, 9, 9, 9, 25, 0}}, {5, {21, 21, 21, 21, 21, 31, 0}},
  {2, {3, 1, 1, 0, 0, 0, 0}}, {5, {31, 1, 17, 18, 20, 20, 16}}, {5, {30, 1, 1, 1, 1, 1, 0}},
  {5, {17, 17, 17, 10, 6, 28, 0}}, {3, { 5,  5,  0,  0,  0,  0}},
  {3, { 0,  2,  5,  7,  5,  5}}, {3, { 0,  6,  5,  5,  5,  6}}, {3, { 0,  7,  4,  6,  4,  7}},
  {3, { 0,  7,  4,  6,  4,  4}}, {3, { 0,  7,  2,  2,  2,  7}}, {3, { 0,  4,  4,  4,  4,  7}},
  {3, { 0,  5,  7,  7,  5,  5}}, {3, { 0,  2,  5,  5,  5,  2}}, {3, { 0,  7,  2,  2,  2,  2}},
  {3, { 0,  3,  4,  2,  1,  6}}, {2, { 0,  0,  0,  0,  0,  0}},
  {5, {17, 18, 6, 12, 9, 17, 0}}, {5, {30, 2, 2, 2, 2, 31, 0}}, {4, {6, 1, 1, 3, 5, 9, 0}},
  {5, {31, 2, 2, 2, 2, 2, 0}}, {5, {31, 1, 17, 17, 17, 17, 0}}, {2, {3, 1, 1, 1, 1, 1, 0}},
  {5, {30, 17, 17, 17, 17, 31, 0}}, {5, {22, 9, 17, 17, 17, 23, 0}}, {4, {8, 15, 1, 3, 14, 8, 0}},
  {5, {30, 17, 25, 1, 1, 30, 0}}, {5, {17, 17, 10, 4, 2, 31, 0}}, {2, { 1,  1,  0,  0,  0,  0}},
  {5, { 0, 17, 27, 21, 17, 17}}, {3, { 0,  5,  5,  5,  5,  7}}, {5, { 0, 17, 17, 21, 27, 17}},
  {3, { 0,  5,  5,  7,  5,  5}}, {3, { 0,  6,  5,  6,  5,  5}},
  {3, {7, 2, 4, 2, 2, 2, 0}}, {5, {31, 17, 17, 17, 17, 17, 0}}, {5, {23, 17, 17, 17, 17, 31, 0}},
  {5, {31, 1, 1, 1, 1, 31, 0}}, {5, {30, 1, 1, 1, 1, 1, 1}}, {3, {6, 1, 1, 1, 1, 7, 0}},
  {1, {1, 1, 1, 1, 1, 1, 1}}, {5, {30, 17, 25, 1, 1, 1, 1}}, {5, {17, 9, 10, 12, 8, 8, 8}},
};
typedef struct { unsigned char n, g[8]; } TinyWord;
static const TinyWord W_ST = {3, {L_TAV, L_GERSH, L_SAMEKH}};
static const TinyWord W_SS = {3, {L_SHIN, L_GERSH, L_SAMEKH}};
static const TinyWord W_YAKIR = {4, {L_RESH, L_YOD, L_QOF, L_YOD}};
static const TinyWord W_AS = {3, {L_SHIN, L_GERSH, L_AYIN}};
static const TinyWord DV_TZ = {3, {L_TAV, L_ALEF, L_TSADI}};
static const TinyWord DV_PL = {3, {L_GIMEL, L_LAMED, L_PE}};
static const TinyWord DV_MG = {3, {L_GIMEL, L_GERSH, L_MEM}};
static const TinyWord DV_HAYOM = {4, {L_MEMF, L_VAV, L_YOD, L_HE}};
static const TinyWord DV_DAY[7] = {{2, {L_GERESH, L_ALEF}}, {2, {L_GERESH, L_BET}}, {2, {L_GERESH, L_GIMEL}},
  {2, {L_GERESH, L_DALET}}, {2, {L_GERESH, L_HE}}, {2, {L_GERESH, L_VAV}}, {3, {L_TAV, L_BET, L_SHIN}}};
static const char *const DOW3[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char *const MON3[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
static const TinyWord *const DV_ZW[7] = {&W_ST, &W_SS, &W_YAKIR, &W_AS, &DV_TZ, &DV_PL, &DV_MG};
static const unsigned char DV_ORD[7] = {4, 5, 6, 0, 1, 2, 3};

static const char *const FS_HE[27][2] = {
  {"", ""}, {"ר״ה", "ר״ה"}, {"גדליה", "צ״ג"}, {"כיפור", "יו״כ"}, {"סוכות", "סוכ׳"}, {"סוכות 2", "סוכ׳ 2"},
  {"חוה״מ", "חוה״מ"}, {"הו״ר", "הו״ר"}, {"עצרת 8", "ש״ע"}, {"שמח״ת", "ש״ת"}, {"חנוכה", "חנוכה"},
  {"10 טבת", "10 טבת"}, {"15 שבט", "ט״ו"}, {"פסח", "פסח"}, {"פסח 2", "פסח 2"}, {"פסח 7", "פסח 7"},
  {"פסח 8", "פסח 8"}, {"33 עומר", "ל״ג"}, {"שבועות", "שבו׳"}, {"שבועות 2", "שבו׳ 2"}, {"17 תמוז", "17 תמוז"},
  {"9 באב", "9 אב"}, {"פורים", "פורים"}, {"שושן", "שושן"}, {"אסתר", "אסתר"}, {"ר״ח", "ר״ח"}, {"עומר", "עומר"}};

static void __attribute__((noinline)) tiny_word(GContext *ctx, const TinyWord *t, int cx, int y, int k) {
  int w = -1;
  for (int i = 0; i < t->n; i++) w += TINY[t->g[i]].w + 1;
  int x = cx - w * k / 2;
  for (int i = 0; i < t->n; i++) {
    const int g = t->g[i], gw = TINY[g].w;
    for (int r = 0; r < 7; r++)
      for (int c = 0; c < gw; c++)
        if (TINY[g].row[r] & (1 << (gw - 1 - c)))
          graphics_fill_rect(ctx, GRect(x + c * k, y + r * k, k, k), 0, GCornerNone);
    x += (gw + 1) * k;
  }
}

static int dvw = 144, dvh = 168;
static char dvb[48];
#define DX(n) ((n) * dvw / 144)
#define DY(n) ((n) * dvh / 168)
#define DTH(n) ((((n) * dvw + 72) / 144) < 1 ? 1 : (((n) * dvw + 72) / 144))

static struct {
  int W, H, fh, hh, today_rd, nowm, off, eff_rd, eff_wd;
  bool big, il, chag;
  const ZmLite *z;
  const char *fn, *fb;
  GFont hef;
  time_t now;
  HDate hd;
} s_g;
static struct tm lt;
static char buf[64];
static char pn1[40], pnc[40], pnb[40];
static bool s_tinyd = false;
static int s_sleepg = 16;
static struct { int rd; signed char d[21]; } s_fc;

/* ---- Nouveaux helpers pour les slots ---- */
static int s_slot_font = 0;   /* override police 0=auto 1=14 2=14b 3=18 */
static const char *slot_latin_font(void) {
  if (s_slot_font == 0) return s_g.fn;
  if (s_slot_font == 1) return FONT_KEY_GOTHIC_14;
  if (s_slot_font == 2) return FONT_KEY_GOTHIC_14_BOLD;
  return FONT_KEY_GOTHIC_18;
}
static GFont slot_he_font(void) {
  if (s_slot_font == 0) return s_g.hef;
  if (s_slot_font == 1) return s_font_he14;
  return s_font_he16;
}
#if defined(PBL_COLOR)
static const GColor SLOT_PAL[12] = {
  GColorWhite, GColorChromeYellow, GColorOrange, GColorVividViolet,
  GColorVividCerulean, GColorMediumAquamarine, GColorSunsetOrange, GColorYellow,
  GColorMelon, GColorRajah, GColorSpringBud, GColorLiberty
};
static GColor slot_pal(int idx) { if (idx < 0 || idx >= 12) return C_TEXT; return SLOT_PAL[idx]; }
#else
static GColor slot_pal(int idx) {
  (void)idx; return GColorWhite;
}
#endif

static int dv_tw(const char *s, int dw, int th) {
  int w = -1; for (; *s; s++) w += (*s == ':') ? th + 2 : (*s == '.') ? th + 1 : dw + 1; return w;
}
static int dv_th(int sdh, int th) { int t = DTH(th); if (t * 3 + 2 > sdh) t = (sdh - 2) / 3; return t < 1 ? 1 : t; }
static int dv_numw(const char *s, int dw, int dh, int th) { return dv_tw(s, DX(dw), dv_th(DY(dh), th)); }
static void dv_num(GContext *ctx, const char *s, int x, int y, int dw, int dh, int th, GColor c, int al) {
  const int sdw = DX(dw), sdh = DY(dh), px = DX(x), sth = dv_th(sdh, th);
  const int w = dv_tw(s, sdw, sth);
  const int lead = *s == '1' ? sdw - sth - ((sth < 2 && sdw >= 5) ? 2 : sth) : 0;
  graphics_context_set_fill_color(ctx, c);
  tall_time(ctx, s, al == 1 ? px - (w + lead) / 2 : al == 2 ? px - w : px, DY(y), sdw, sdh, sth);
}
static void dv_tiny(GContext *ctx, const TinyWord *t, int x, int y, int w, GColor c, int al) {
  int tw = -1; for (int i = 0; i < t->n; i++) tw += TINY[t->g[i]].w + 1;
  const int px = DX(x), pw = DX(w);
  graphics_context_set_fill_color(ctx, c);
  tiny_word(ctx, t, al == 0 ? px + tw / 2 : al == 1 ? px + pw / 2 : px + pw - tw / 2, DY(y), 1);
}
static int dv_ts(GContext *ctx, const char *s, int x, int y, bool draw, GColor c) {
  static const signed char HL[27] = {L_ALEF, L_BET, L_GIMEL, L_DALET, L_HE, L_VAV, L_ZAYIN, L_CHET, L_TET, L_YOD, L_KAFF, L_KAF,
    L_LAMED, L_MEMF, L_MEM, L_NUNF, L_NUN, L_SAMEKH, L_AYIN, L_PEF, L_PE, L_TSADIF, L_TSADI, L_QOF, L_RESH, L_SHIN, L_TAV};
  static signed char g[40]; int n = 0, w = -1;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    int id = -1;
    if (*p == ' ') id = L_SP;
    else if (*p == 0xD7 && p[1] >= 0x90 && p[1] <= 0xAA) { id = HL[p[1] - 0x90]; p++; }
    else if (*p == 0xD7 && p[1] == 0xB3) { id = L_GERESH; p++; }
    else if (*p == 0xD7 && p[1] == 0xB4) { id = L_GERSH; p++; }
    if (id < 0 || n >= 40) return -1;
    g[n++] = (signed char)id; w += TINY[id].w + 1;
  }
  if (!draw) return w;
  graphics_context_set_fill_color(ctx, c);
  for (int i = n - 1; i >= 0; i--) {
    const int gw = TINY[g[i]].w;
    for (int r = 0; r < 7; r++) for (int k = 0; k < gw; k++)
      if (TINY[g[i]].row[r] & (1 << (gw - 1 - k))) graphics_fill_rect(ctx, GRect(x + k, y + r, 1, 1), 0, GCornerNone);
    x += gw + 1;
  }
  return w;
}
static void dv_lab(GContext *ctx, const char *s, int x, int y, int w, GTextAlignment al, GColor c) {
  const int hh = s_g.hh;
  text_l(ctx, s, slot_latin_font(), slot_he_font(), GRect(DX(x), DY(y) + (DY(12) - hh) / 2 - 2, DX(w), hh + 4), al, c);
}
static void dv_gauge(GContext *ctx, int x, int y, int w, int pct, GColor c, bool mk) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const int px = DX(x), py = DY(y), pw = DX(w), ph = DY(3) < 2 ? 2 : DY(3), f = pw * pct / 100;
  graphics_context_set_fill_color(ctx, C_RULE);
#if defined(PBL_COLOR)
  graphics_fill_rect(ctx, GRect(px, py, pw, ph), 0, GCornerNone);
#else
  graphics_fill_rect(ctx, GRect(px, py + ph / 2, pw, 1), 0, GCornerNone);
#endif
  graphics_context_set_fill_color(ctx, c);
  graphics_fill_rect(ctx, GRect(px, py, f, ph), 0, GCornerNone);
  if (mk) {
    graphics_context_set_fill_color(ctx, C_TEXT);
    graphics_fill_rect(ctx, GRect(px + (f > 1 ? f - 1 : 0), py - DY(2), 2, ph + DY(4)), 0, GCornerNone);
  }
}
static void dv_wpic(GContext *ctx, int px, int py, int cls) {
  static uint8_t row[16];
  const int idx = cls == 3 ? 2 : cls > 3 ? cls - 1 : cls;
  ResHandle rh = resource_get_handle(RESOURCE_ID_PICTO);
  for (int r = 0; r < 10; r++) {
    if (resource_load_byte_range(rh, idx * 160 + r * 16, row, 16) != 16) return;
    for (int x = 0; x < 16; x++) {
      if (!row[x]) continue;
      int e = x + 1; while (e < 16 && row[e] == row[x]) e++;
#if defined(PBL_COLOR)
      graphics_context_set_fill_color(ctx, (GColor){ .argb = row[x] });
#else
      graphics_context_set_fill_color(ctx, GColorWhite);
#endif
      graphics_fill_rect(ctx, GRect(px + x, py + r, e - x, 1), 0, GCornerNone);
      x = e - 1;
    }
  }
}
static void dv_pix1(GContext *ctx, int rx, int ry, const char *const *rows, int n, GColor c) {
  graphics_context_set_fill_color(ctx, c);
  for (int r = 0; r < n; r++)
    for (int i = 0; rows[r][i]; i++) {
      if (rows[r][i] != 'X') continue;
      int j = i; while (rows[r][j + 1] == 'X') j++;
      graphics_fill_rect(ctx, GRect(rx + i, ry + r, j - i + 1, 1), 0, GCornerNone);
      i = j;
    }
}
static int dv_deg(int c) { return use_fahrenheit() ? (c * 9 + (c < 0 ? -2 : 2)) / 5 + 32 : c; }
static void dv_pix_at(GContext *ctx, int rx, int ry, const char *const *rows, int n, GColor c) {
  graphics_context_set_fill_color(ctx, c);
  for (int r = 0; r < n; r++)
    for (int i = 0; rows[r][i]; i++) {
      if (rows[r][i] != 'X') continue;
      int j = i; while (rows[r][j + 1] == 'X') j++;
      const int x0 = rx + i * dvw / 144, x1 = rx + (j + 1) * dvw / 144, y0 = ry + r * dvh / 168, y1 = ry + (r + 1) * dvh / 168;
      graphics_fill_rect(ctx, GRect(x0, y0, x1 > x0 ? x1 - x0 : 1, y1 > y0 ? y1 - y0 : 1), 0, GCornerNone);
      i = j;
    }
}
#if defined(PBL_COLOR)
static void dv_pix(GContext *ctx, int x, int y, const char *const *rows, int n, GColor c) {
  dv_pix_at(ctx, DX(x), DY(y), rows, n, c);
}
static GColor dv_bfill(void) {
  return s_charging ? PBL_IF_COLOR_ELSE(GColorBlueMoon, GColorWhite)
       : s_battery > 30 ? PBL_IF_COLOR_ELSE(GColorDarkGreen, GColorWhite)
       : s_battery > 15 ? PBL_IF_COLOR_ELSE(GColorWindsorTan, GColorWhite)
       : PBL_IF_COLOR_ELSE(GColorDarkCandyAppleRed, GColorWhite);
}
static const char *const DV_BOLT[5] = {"..X", ".XX", "XXX", "XX.", "X.."};
#endif
static void dv_batt_h(GContext *ctx, int x, int y, int hh) {
  const int px = DX(x), py = DY(y), w = DX(20), h = DY(hh);
  snprintf(dvb, sizeof dvb, "%d", s_battery);
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_rect(ctx, GRect(px, py, w, h));
#if defined(PBL_COLOR)
  int fw = (w - 2) * s_battery / 100; if (fw < 1) fw = 1;
  graphics_context_set_fill_color(ctx, dv_bfill());
  graphics_fill_rect(ctx, GRect(px + 1, py + 1, fw, h - 2), 0, GCornerNone);
  const int cx = s_charging ? 13 : 10;
  if (s_charging) dv_pix(ctx, x + 3, y + (hh - 5) / 2, DV_BOLT, 5, C_TEXT);
  dv_num(ctx, dvb, x + cx, y + (hh - 6) / 2, 3, 6, 1, C_TEXT, 1);
#else
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(px + 1, py + h - 3, (w - 2) * s_battery / 100, 2), 0, GCornerNone);
  dv_num(ctx, dvb, x + 10, y + (hh - 8) / 2, 3, 5, 1, C_TEXT, 1);
#endif
}
static void dv_hdate(GContext *ctx, int x, int y, int w, GColor c) {
  static char g1[8], g2[8], yr[12], t[56];
  const HDate hd = s_g.hd; const int maxw = DX(w - 2);
  if (s_g.eff_wd == 6) snprintf(g1, sizeof g1, "שבת"); else heb_gematria(s_g.eff_wd + 1, g1, sizeof g1);
  heb_gematria(hd.day, g2, sizeof g2);
  heb_gematria(hd.year % 1000, yr, sizeof yr);
  const char *mo = heb_month_text(hd.year, hd.month, true);
  snprintf(t, sizeof t, "%s %s %s %s", g1, g2, mo, yr);
  if (s_tinyd || str_width(t, s_g.hef, s_g.fn) > maxw) {
    const int tw2 = dv_ts(ctx, t, 0, 0, false, c);
    if (tw2 >= 0 && tw2 <= maxw) { dv_ts(ctx, t, DX(x) + (DX(w) - tw2) / 2, DY(y + 4), true, c); return; }
  }
  if (str_width(t, s_g.hef, s_g.fn) > maxw && strncmp(yr, "תש", 4) == 0) snprintf(t, sizeof t, "%s %s %s %s", g1, g2, mo, yr + 4);
  if (str_width(t, s_g.hef, s_g.fn) > maxw) snprintf(t, sizeof t, "%s %s %s", g1, g2, mo);
  dv_lab(ctx, t, x, y, w, GTextAlignmentCenter, c);
}
static void dv_sun(GContext *ctx, int ix, int tx, int dw, int dh, int y1, int y2, bool wide) {
  const ZmLite *z = s_g.z;
  static const char *const UP[8] = {"...XXXX...", "..XX..XX..", ".XX....XX.", "XXXX..XXXX", "XXXX..XXXX", "XXXXXXXXXX", "..........", "XXXXXXXXXX"};
  static const char *const DN[8] = {"...XXXX...", "..XX..XX..", ".XXX..XXX.", "XXX....XXX", "XXXX..XXXX", "XXXXXXXXXX", "..........", "XXXXXXXXXX"};
  const int t[2] = {ZL_VALID(z->netz) ? zm_rnd(z->netz, 1) : -1, ZL_VALID(z->shkia) ? zm_rnd(z->shkia, 2) : -1};
  for (int i = 0; i < 2; i++) {
    const int y = i ? y2 : y1;
    if (!wide) dv_pix1(ctx, DX(ix), DY(y), i ? DN : UP, 8, C_GOLD);
    if (t[i] < 0) snprintf(dvb, sizeof dvb, "--:--");
    else { const int mm = (t[i] % 1440 + 1440) % 1440, hh = use24() ? mm / 60 : (mm / 60 % 12 == 0 ? 12 : mm / 60 % 12);
      snprintf(dvb, sizeof dvb, "%02d:%02d", hh, mm % 60); }
    dv_num(ctx, dvb, wide ? ix : tx, y, dw, dh, 2, C_TEXT, 0);
  }
}
static void dv_mid(GContext *ctx, int x, int y, int w) {
  int steps = -1, slp = -1;
#if defined(PBL_HEALTH)
  { const time_t t0 = time_start_of_today(), t1 = time(NULL);
    if (health_service_metric_accessible(HealthMetricStepCount, t0, t1) & HealthServiceAccessibilityMaskAvailable)
      steps = (int)health_service_sum_today(HealthMetricStepCount);
    if (health_service_metric_accessible(HealthMetricSleepSeconds, t0, t1) & HealthServiceAccessibilityMaskAvailable)
      slp = (int)(health_service_sum_today(HealthMetricSleepSeconds) / 60); }
#endif
  static const char *const SHOE[5] = {"X..X.....", "XXXXX....", "XXXXXX...", "XX.....XX", "XXXXX.XXX"};
  static const char *const ZBUB[10] = {"..XXXXX..", ".X.....X.", "X.XXXXX.X", "X....X..X", "X...X...X", "X..X....X", "X.XXXXX.X", ".X.....X.", "XXXXXXX..", "X........"};
  static const char *const KGL[7] = {"X...", "X..X", "X.X.", "XX..", "X.X.", "X..X", "X..X"};
  const int ix = DX(x + 2), bx = x + 14;
  const int dw = 5, dh = 8, th = 2, ys = y + 2, yz = y + 13;
  dv_pix1(ctx, ix, DY(y + 2) + (DY(8) - 5) / 2, SHOE, 5, C_LBL);
  dv_pix1(ctx, ix, DY(y + 13) + (DY(8) - 10) / 2, ZBUB, 10, C_LBL);
  bool k = false;
  if (steps < 0) snprintf(dvb, sizeof dvb, "--");
  else if (steps >= 10000) { snprintf(dvb, sizeof dvb, "%d", steps >= 99000 ? 99 : steps / 1000); k = true; }
  else snprintf(dvb, sizeof dvb, "%d", steps);
  dv_num(ctx, dvb, bx, ys, dvb[3] ? 4 : dw, dh, dvb[3] ? 1 : th, C_TEXT, 0);
  if (k) dv_pix1(ctx, DX(bx) + dv_numw(dvb, dw, dh, th) + 1, DY(ys) + (DY(dh) - 7) / 2, KGL, 7, C_TEXT);
  if (slp >= 0) {
    const int gm = s_sleepg * 30;
    snprintf(dvb, sizeof dvb, "%d:%02d", slp / 60, slp % 60);
    dv_num(ctx, dvb, bx, yz, dvb[4] ? 4 : dw, dh, dvb[4] ? 1 : th, C_TEXT, 0);
    dv_gauge(ctx, x + 4, y + 22, w - 8, slp * 100 / gm, slp >= gm ? C_GOLD : C_LBL, false);
  } else dv_num(ctx, "--", bx, yz, dw, dh, th, C_TEXT, 0);
}
static bool dv_fname(GContext *ctx, const char *nm, int x, int y, int w, GColor col) {
  static char word[24], num[8]; word[0] = num[0] = 0;
  const char *sp = strchr(nm, ' ');
  if (!sp || !sp[1]) return false;
  if (nm[0] >= '0' && nm[0] <= '9') { const int nl = (int)(sp - nm); if (nl >= (int)sizeof num) return false;
    memcpy(num, nm, nl); num[nl] = 0; snprintf(word, sizeof word, "%s", sp + 1); }
  else if (sp[1] >= '0' && sp[1] <= '9') { const int wl = (int)(sp - nm); if (wl >= (int)sizeof word) return false;
    memcpy(word, nm, wl); word[wl] = 0; snprintf(num, sizeof num, "%s", sp + 1); }
  else return false;
  { const int tws = dv_ts(ctx, word, 0, 0, false, col);
    if (tws >= 0) { const int ndw = DX(4), ndh = DY(7), nth = dv_th(ndh, 1), nw2 = dv_tw(num, ndw, nth), g2 = DX(4);
      if (tws + g2 + nw2 <= DX(w - 4)) { dv_ts(ctx, word, DX(x + 2), DY(y + 2), true, col);
        graphics_context_set_fill_color(ctx, col);
        tall_time(ctx, num, DX(x + 2) + tws + g2, DY(y + 2), ndw, ndh, nth); return true; } } }
  const int ww = str_width(word, s_g.hef, s_g.fn), gap = DX(3);
  int sdw = DX(4), sdh = DY(7), ny = y + 3, sth = dv_th(sdh, 2), nw = dv_tw(num, sdw, sth);
  if (nw + gap + ww > DX(w - 4)) { sdw = DX(3); sdh = DY(5); ny = y + 6; sth = dv_th(sdh, 1); nw = dv_tw(num, sdw, sth);
    if (nw + gap + ww > DX(w - 4)) return false; }
  const int x0 = DX(x + 2), xw = x0, xn = x0 + ww + gap, hh = s_g.hh;
  text_l(ctx, word, s_g.fn, s_g.hef, GRect(xw, DY(y + 1) + (DY(12) - hh) / 2 - 2, ww + 6, hh + 4), GTextAlignmentLeft, col);
  graphics_context_set_fill_color(ctx, col);
  tall_time(ctx, num, xn, DY(ny), sdw, sdh, sth);
  return true;
}
static bool is_feast(HolidayId id) {
  return id == H_ROSH_HASHANA || id == H_YOM_KIPPUR || id == H_SUKKOT || id == H_SHEMINI_ATZERET ||
         id == H_CHANUKAH || id == H_TU_BISHVAT || id == H_PESACH || id == H_LAG_BAOMER ||
         id == H_SHAVUOT || id == H_PURIM || id == H_TZOM_GEDALIA || id == H_ASARA_BETEVET ||
         id == H_TZOM_TAMUZ || id == H_TISHA_BEAV || id == H_TAANIT_ESTHER;
}
static int holiday_family(HolidayId id, int month) {
  switch (id) {
    case H_SUKKOT: case H_SUKKOT_II: case H_HOSHANA_RABA: return 1;
    case H_CHOL_HAMOED: return month == 7 ? 1 : 2;
    case H_PESACH: case H_PESACH_II: case H_PESACH_VII: case H_PESACH_VIII: return 2;
    case H_SHEMINI_ATZERET: case H_SIMCHAT_TORAH: return 3;
    case H_SHAVUOT: case H_SHAVUOT_II: return 4;
    default: return 10 + (int)id;
  }
}
static int holiday_last(HolidayId id, int first_rd, bool il) {
  int fam = holiday_family(id, heb_from_rd(first_rd).month), last = first_rd, n;
  while (last - first_rd < 9 && holiday_family(heb_holiday(last + 1, il, &n), heb_from_rd(last + 1).month) == fam) last++;
  return last;
}
typedef struct { HolidayId id; int rd; } NextHol;
static const NextHol *next_holiday(int from_rd, bool il) {
  static NextHol nh; static int cached_from = -1; static bool cached_il = false;
  if (cached_from != from_rd || cached_il != il) {
    cached_from = from_rd; cached_il = il; nh.id = H_NONE; nh.rd = 0;
    int n; HolidayId prev = heb_holiday(from_rd - 10, il, &n);
    for (int r = from_rd - 9; r <= from_rd + 400; r++) {
      HolidayId id = heb_holiday(r, il, &n);
      if (id != prev && is_feast(id) && holiday_last(id, r, il) >= from_rd) { nh.id = id; nh.rd = r; break; }
      prev = id;
    }
  }
  return &nh;
}
static void dv_fest(GContext *ctx, int x, int y, int w, bool with_gauge) {
  const NextHol *nh = next_holiday(s_g.eff_rd, s_g.il);
  if (nh->id == H_NONE) return;
  const int id = nh->id; int days = nh->rd - s_g.eff_rd; if (days < 0) days = 0;
  const char *nm = FS_HE[id][0]; const GColor col = C_GOLD;
  const int yn = y, wn = w;
  bool named = dv_fname(ctx, FS_HE[id][0], x, yn, wn, col) || dv_fname(ctx, FS_HE[id][1], x, yn, wn, col);
  for (int k = 0; !named && k < 2; k++) {
    const int tw3 = dv_ts(ctx, FS_HE[id][k], 0, 0, false, col);
    if (tw3 >= 0 && tw3 <= DX(wn - 4)) { dv_ts(ctx, FS_HE[id][k], DX(x + 2), DY(yn + 2), true, col); named = true; }
  }
  if (!named) {
    if (str_width(nm, s_g.hef, s_g.fn) > DX(w - 4)) nm = FS_HE[id][1];
    if (str_width(nm, s_g.hef, s_g.fn) > DX(w - 4)) { const char *sp = strchr(nm, ' '); if (sp) nm = (sp[1] >= '0' && sp[1] <= '9') ? nm : sp + 1; }
    dv_lab(ctx, nm, x + 2, yn + 1, w - 4, GTextAlignmentLeft, col);
  }
  if (days == 0) dv_ts(ctx, "היום", DX(x + 2), DY(y + 13), true, C_TEXT);
  else {
    snprintf(dvb, sizeof dvb, "%d", days);
    dv_num(ctx, dvb, x + 4, y + 10, 6, 10, 2, C_TEXT, 0);
    const int nx2 = DX(x + 4) + dv_numw(dvb, 6, 10, 2) + DX(3), tm = dv_ts(ctx, "ימים", 0, 0, false, C_LBL);
    if (nx2 + tm <= DX(x + w - 2)) dv_ts(ctx, "ימים", nx2, DY(y + 14), true, C_LBL);
  }
  if (with_gauge) dv_gauge(ctx, x + 4, y + 22, w - 8, 100 - 100 * (days > 30 ? 30 : days) / 30, col, false);
}
static void dv_fest_full(GContext *ctx, int x, int y, int w) {
  const NextHol *nh = next_holiday(s_g.eff_rd, s_g.il);
  if (nh->id == H_NONE) return;
  HDate fd = heb_from_rd(nh->rd);
  bool dawn = nh->id == H_TZOM_GEDALIA || nh->id == H_ASARA_BETEVET ||
              nh->id == H_TZOM_TAMUZ || nh->id == H_TAANIT_ESTHER;
  int last = holiday_last(nh->id, nh->rd, s_g.il);
  int gy, m1, d1, m2, d2;
  rd_to_greg(dawn ? nh->rd : nh->rd - 1, &gy, &m1, &d1);
  rd_to_greg(last, &gy, &m2, &d2);
  static char nm[32], rg[24], full[64], ra[10], rb[10];
  if (m1 == m2 && d1 == d2) { fmt_clock(ra, sizeof ra, m1, d1); snprintf(rg, sizeof rg, "%s", ra); }
  else snprintf(rg, sizeof rg, "%d/%d-%d/%d", d1, m1, d2, m2);
  heb_holiday_text(nh->id, 0, fd.year, s_he, nm, sizeof nm);
  snprintf(full, sizeof full, "%s %d %s %s", nm, fd.day, heb_month_text(fd.year, fd.month, s_he), rg);
  if (str_width(full, s_g.hef, s_g.fn) > DX(w - 4))
    snprintf(full, sizeof full, "%s %s", nm, rg);
  dv_lab(ctx, full, x + 2, y, w - 4, GTextAlignmentCenter, C_GOLD);
}
static int dv_wcls(int c) {
  if (c <= 1) return 0; if (c == 2) return 1; if (c == 3) return 2;
  if (c == 45 || c == 48) return 3; if (c >= 95) return 6;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return 5;
  return c >= 51 ? 4 : 2;
}
static const uint32_t DV_SCN[7] = {RESOURCE_ID_SCENE_0, RESOURCE_ID_SCENE_1, RESOURCE_ID_SCENE_2, RESOURCE_ID_SCENE_3,
  RESOURCE_ID_SCENE_4, RESOURCE_ID_SCENE_5, RESOURCE_ID_SCENE_6};
static const unsigned char DV_SEG[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
static bool dv_hit(char ch, int lx, int ly, int dw, int h, int th) {
  if (ch == '1') { const int fl = (th < 2 && dw >= 5) ? 2 : th;
    return lx >= dw - th || (ly < th && lx >= dw - th - fl); }
  const int m = (ch >= '0' && ch <= '9') ? DV_SEG[ch - '0'] : 64, mid = (h - th) / 2;
  return ((m & 1) && ly < th) || ((m & 2) && lx >= dw - th && ly < mid + th) || ((m & 4) && lx >= dw - th && ly >= mid) ||
         ((m & 8) && ly >= h - th) || ((m & 16) && lx < th && ly >= mid) || ((m & 32) && lx < th && ly < mid + th) ||
         ((m & 64) && ly >= mid && ly < mid + th);
}
static bool dv_hitx(const char *hs, int x, int y, int dw, int dh, int th) {
  const int lx = x % (dw + 1); return lx < dw && dv_hit(hs[x / (dw + 1)], lx, y, dw, dh, th);
}
#if !defined(PBL_COLOR)
static const uint8_t DV_BAY[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
#endif
static uint8_t dv_cpx(const uint8_t *row, const char *hs, int x, int y, int w, int dw, int dh, int th, int x0, int y0) {
#if defined(PBL_COLOR)
  (void)hs; (void)y; (void)dw; (void)dh; (void)th; (void)x0; (void)y0;
  return row[x * 67 / w];
#else
  const bool e = x == 0 || x == w - 1 || y == 0 || y == dh - 1 || !dv_hitx(hs, x - 1, y, dw, dh, th) ||
                 !dv_hitx(hs, x + 1, y, dw, dh, th) || !dv_hitx(hs, x, y - 1, dw, dh, th) || !dv_hitx(hs, x, y + 1, dw, dh, th);
  const uint8_t c = row[x * 67 / w];
  const int lum = ((c >> 4) & 3) * 30 + ((c >> 2) & 3) * 59 + (c & 3) * 11;
  return (e || lum * 16 > (2 * DV_BAY[((y0 + y) & 3) * 4 + ((x0 + x) & 3)] + 1) * 150) ? 0xFF : 0xC0;
#endif
}
static void __attribute__((noinline)) dv_bigclock(GContext *ctx, bool scene, int cls, int dwb, int dhb, int thb, int cx, int yb, int mdw, int mdh) {
  static char hs[8]; static uint8_t row[67];
  fmt_clock(buf, sizeof buf, lt.tm_hour, lt.tm_min);
  const char *mm = strchr(buf, ':');
  int nh = (int)(mm - buf); if (nh > 2) nh = 2;
  memcpy(hs, buf, nh); hs[nh] = 0;
  if (nh == 2 && hs[0] == '0') { hs[0] = hs[1]; hs[1] = 0; nh = 1; }
  mm++;
  const int dw = DX(dwb), dh = DY(dhb), th = dv_th(dh, thb), w = nh * dw + (nh - 1);
  const int x0 = DX(cx) - w / 2, y0 = DY(yb);
  const int msdw = DX(mdw), msdh = DY(mdh), mt = dv_th(msdh, 2), mw = dv_tw(mm, msdw, mt);
  const int my0 = y0 + dh - msdh;
  const int tot = w;
  ResHandle rh = resource_get_handle(DV_SCN[cls < 0 || cls > 6 ? 0 : cls]);
  if (scene) {
    int last = -1;
    for (int y = 0; y < dh; y++) {
      const int sy = y * 40 / dh;
      if (sy != last) { if (resource_load_byte_range(rh, sy * 67, row, 67) != 67) memset(row, 0xC0, sizeof row); last = sy; }
      int x = 0;
      while (x < w) {
        if (!dv_hitx(hs, x, y, dw, dh, th)) { x++; continue; }
        const uint8_t c = dv_cpx(row, hs, x, y, tot, dw, dh, th, x0, y0);
        int e = x + 1;
        while (e < w && dv_hitx(hs, e, y, dw, dh, th) && dv_cpx(row, hs, e, y, tot, dw, dh, th, x0, y0) == c) e++;
        graphics_context_set_fill_color(ctx, (GColor){ .argb = c });
        graphics_fill_rect(ctx, GRect(x0 + x, y0 + y, e - x, 1), 0, GCornerNone);
        x = e;
      }
    }
  } else {
    graphics_context_set_fill_color(ctx, C_TEXT);
    tall_time(ctx, hs, x0, y0, dw, dh, th);
  }
  const int mxl = x0 + w - mw, myt = my0;
  graphics_context_set_fill_color(ctx, C_BG);
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++)
    if (dx || dy) tall_time(ctx, mm, mxl + dx, myt + dy, msdw, msdh, mt);
  graphics_context_set_fill_color(ctx, C_TEXT);
  tall_time(ctx, mm, mxl, myt, msdw, msdh, mt);
}
static int dv_coord(GContext *ctx, const char *s, int part, int x, int y, bool draw) {
  static char t[10]; const char *sl = strchr(s, '/');
  if (part) snprintf(t, sizeof t, "%s", sl + 1); else snprintf(t, sizeof t, "%.*s", (int)(sl - s), s);
  const int dw = DX(3), th = 1, w = dv_tw(t, dw, th);
  if (draw) { graphics_context_set_fill_color(ctx, C_LBL); tall_time(ctx, t, x, y, dw, DY(7), th); }
  return w;
}
static bool dv_city(GContext *ctx, const char *city, int x, int y, int w) {
  const int maxw = DX(w - 2); static char a[28], b[28];
  if (strchr(city, '/')) {
    for (int k = 0; k < 2; k++) {
      const int ww = dv_coord(ctx, city, k, 0, 0, false);
      const int cxp = DX(x) + DX(w) - 1 - ww;
      dv_coord(ctx, city, k, cxp < DX(x) ? DX(x) : cxp, DY(y + (k ? 8 : 0)), true);
    }
    return true;
  }
  int ww = dv_ts(ctx, city, 0, 0, false, C_LBL);
  if (ww < 0) { dv_lab(ctx, city, x, y, w, GTextAlignmentLeft, C_LBL); return false; }
  snprintf(a, sizeof a, "%s", city); b[0] = 0;
  char *sp = strchr(a, ' ');
  if (ww > maxw && sp) { *sp = 0; snprintf(b, sizeof b, "%s", sp + 1); }
  for (int k = 0; k < (b[0] ? 2 : 1); k++) {
    char *t = k ? b : a; int n = strlen(t);
    while ((ww = dv_ts(ctx, t, 0, 0, false, C_LBL)) > maxw && n > 4) {
      n -= (t[n - 2] == (char)0xD7 && t[n - 1] == (char)0xB3) ? 4 : 2;
      snprintf(t + n, 3, "\xD7\xB3"); n += 2;
    }
    dv_ts(ctx, t, DX(x) + DX(w) - 1 - ww, DY(y + (b[0] ? (k ? 8 : 0) : 2)), true, C_LBL);
  }
  return b[0] != 0;
}

/* ---------- Slots : catalogue, variantes, rendu ---------- */
#define MAX_SLOTS 32
typedef enum {
  SLOT_NONE=0, SLOT_HDATE=1, SLOT_GDATE=2, SLOT_CLOCK=3, SLOT_SUN=4, SLOT_MID=5, SLOT_FETE=6,
  SLOT_BATTERY=7, SLOT_CITY=8, SLOT_TEMP=9, SLOT_PARACHA=10, SLOT_HORAIRES=11, SLOT_FORECAST7=12,
  SLOT_MOLAD=13, SLOT_ROSH=14, SLOT_BT=15
} SlotItem;
typedef struct { uint8_t item; int8_t x; int8_t y; uint16_t style; } SlotCfg;
static SlotCfg s_slots[MAX_SLOTS];
static int s_nslots = 0;

#define ST_VAR(st)   ((st) & 0x0F)
#define ST_FONT(st)  (((st) >> 4) & 0x03)
#define ST_COL(st)   (((st) >> 6) & 0x0F)
#define ST_ALIGN(st) (((st) >> 10) & 0x03)

static int slot_natural_h(SlotItem item, int style) {
  int var = ST_VAR(style);
  switch (item) {
    case SLOT_HDATE: return 24;
    case SLOT_GDATE: if (var == 1) return 20; if (var == 2) return 28; return var == 3 ? 24 : 48;
    case SLOT_CLOCK: return 48;
    case SLOT_SUN: return var == 0 ? 24 : 14;
    case SLOT_MID: return var == 0 ? 28 : (var == 1 ? 14 : 20);
    case SLOT_FETE: return var == 0 ? 26 : (var == 1 ? 22 : 14);
    case SLOT_BATTERY: return 14;
    case SLOT_CITY: return 20;
    case SLOT_TEMP: return 15;
    case SLOT_PARACHA: return 20;
    case SLOT_HORAIRES: return var == 0 ? 30 : 30;
    case SLOT_FORECAST7: return var == 0 ? 52 : (var == 3 ? 16 : (var == 4 ? 16 : 16));
    case SLOT_MOLAD: return 16;
    case SLOT_ROSH: return 16;
    case SLOT_BT: return 10;
    default: return 20;
  }
}
static int slot_natural_w(SlotItem item, int style) {
  int var = ST_VAR(style);
  switch (item) {
    case SLOT_HDATE: if (var == 1) return 40; if (var == 2) return 70; if (var == 3) return 55; if (var == 4) return 45; return 144;
    case SLOT_GDATE: return 36;
    case SLOT_CLOCK: return 144;
    case SLOT_SUN: return 52;
    case SLOT_MID: return 44;
    case SLOT_FETE: if (var == 2) return 144; return 48;
    case SLOT_BATTERY: return var == 1 ? 16 : 20;
    case SLOT_CITY: return 34;
    case SLOT_TEMP: if (var == 2) return 44; if (var == 1 || var == 3) return 20; return 25;
    case SLOT_PARACHA: return 42;
    case SLOT_HORAIRES: return var == 0 ? 140 : 40;
    case SLOT_FORECAST7: return 144;
    case SLOT_MOLAD: return 144;
    case SLOT_ROSH: return var == 1 ? 100 : 144;
    case SLOT_BT: return 10;
    default: return 40;
  }
}
static SlotItem slot_item_from_code(const char *s) {
  if (!strcmp(s, "HDATE")) return SLOT_HDATE;
  if (!strcmp(s, "GDATE")) return SLOT_GDATE;
  if (!strcmp(s, "CLOCK")) return SLOT_CLOCK;
  if (!strcmp(s, "SUN")) return SLOT_SUN;
  if (!strcmp(s, "MID")) return SLOT_MID;
  if (!strcmp(s, "FETE")) return SLOT_FETE;
  if (!strcmp(s, "BATTERY")) return SLOT_BATTERY;
  if (!strcmp(s, "CITY")) return SLOT_CITY;
  if (!strcmp(s, "TEMP")) return SLOT_TEMP;
  if (!strcmp(s, "PARACHA")) return SLOT_PARACHA;
  if (!strcmp(s, "HORAIRES")) return SLOT_HORAIRES;
  if (!strcmp(s, "FORECAST7")) return SLOT_FORECAST7;
  if (!strcmp(s, "MOLAD")) return SLOT_MOLAD;
  if (!strcmp(s, "ROSH")) return SLOT_ROSH;
  if (!strcmp(s, "BT")) return SLOT_BT;
  return SLOT_NONE;
}
static void parse_slots(const char *str) {
  if (!str || !str[0]) return;
  static char sbuf[768];
  strncpy(sbuf, str, sizeof sbuf - 1); sbuf[sizeof sbuf - 1] = 0;
  int n = 0; char *p = sbuf;
  while (p && *p && n < MAX_SLOTS) {
    char *comma = strchr(p, ','); if (comma) *comma = 0;
    char *c1 = strchr(p, ':');
    if (c1) {
      *c1 = 0;
      char *c2 = strchr(c1 + 1, ':');
      char *c3 = c2 ? strchr(c2 + 1, ':') : NULL;
      int sx = atoi(c1 + 1), sy = c2 ? atoi(c2 + 1) : 0, st = c3 ? atoi(c3 + 1) : 0;
      SlotItem it = slot_item_from_code(p);
      if (it != SLOT_NONE) {
        int w = slot_natural_w(it, st), h = slot_natural_h(it, st);
        if (sx + w > 144) sx = 144 - w;
        if (sx < 0) sx = 0;
        if (sy + h > 168) sy = 168 - h;
        if (sy < 0) sy = 0;
        s_slots[n].item = (uint8_t)it; s_slots[n].x = (int8_t)sx; s_slots[n].y = (int8_t)sy;
        s_slots[n].style = (uint16_t)(st & 0xFFFF); n++;
      }
    }
    p = comma ? comma + 1 : NULL;
  }
  if (n > 0) s_nslots = n;
}

/* persistance binaire : 1 o count + n × 5 o (item, x, y, style lo/hi) */
static void slots_save(void) {
  static uint8_t blob[1 + MAX_SLOTS * 5];
  blob[0] = (uint8_t)s_nslots;
  int p = 1;
  for (int i = 0; i < s_nslots && i < MAX_SLOTS; i++) {
    blob[p++] = s_slots[i].item;
    blob[p++] = (uint8_t)s_slots[i].x;
    blob[p++] = (uint8_t)s_slots[i].y;
    blob[p++] = (uint8_t)(s_slots[i].style & 0xFF);
    blob[p++] = (uint8_t)((s_slots[i].style >> 8) & 0xFF);
  }
  persist_write_data(PK_SLOTS, blob, p);
}
static bool slots_load(void) {
  static uint8_t blob[1 + MAX_SLOTS * 5];
  int len = persist_read_data(PK_SLOTS, blob, sizeof blob);
  if (len < 1) return false;
  int n = blob[0];
  if (n < 0 || n > MAX_SLOTS || 1 + n * 5 > len) return false;
  int p = 1;
  for (int i = 0; i < n; i++) {
    s_slots[i].item = blob[p++];
    s_slots[i].x = (int8_t)blob[p++];
    s_slots[i].y = (int8_t)blob[p++];
    s_slots[i].style = (uint16_t)blob[p++] | ((uint16_t)blob[p++] << 8);
  }
  s_nslots = n;
  return n > 0;
}

/* ---- Rendu : une fonction par variante ---- */
static void draw_hdate_v(GContext *ctx, int var, int x, int y, int w, GColor c) {
  const HDate hd = s_g.hd; static char t[56], g1[8], g2[8], yr[12];
  if (var == 0) { dv_hdate(ctx, x, y, w, c); return; }
  if (var == 1) { heb_gematria(hd.day, g2, sizeof g2); dv_lab(ctx, g2, x, y, w, GTextAlignmentCenter, c); return; }
  if (var == 2) { dv_lab(ctx, heb_month_text(hd.year, hd.month, true), x, y, w, GTextAlignmentCenter, c); return; }
  if (var == 3) { heb_gematria(hd.year % 1000, yr, sizeof yr); dv_lab(ctx, yr, x, y, w, GTextAlignmentCenter, c); return; }
  if (s_g.eff_wd == 6) snprintf(g1, sizeof g1, "שבת"); else heb_gematria(s_g.eff_wd + 1, g1, sizeof g1);
  dv_lab(ctx, g1, x, y, w, GTextAlignmentCenter, c);
  (void)t;
}
static void draw_gdate_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  static char b[8];
  if (var == 0) {
    text(ctx, DOW3[lt.tm_wday % 7], s_g.fb, GRect(DX(x), DY(y), DX(w), DY(14)), GTextAlignmentCenter, C_LBL);
    snprintf(b, sizeof b, "%d", lt.tm_mday);
    dv_num(ctx, b, x + w / 2, y + 15, 9, 17, 3, c, 1);
    text(ctx, MON3[lt.tm_mon % 12], s_g.fb, GRect(DX(x), DY(y + 32), DX(w), DY(14)), GTextAlignmentCenter, C_DIM);
    return;
  }
  if (var == 1) { text(ctx, DOW3[lt.tm_wday % 7], s_g.fb, GRect(DX(x), DY(y), DX(w), DY(h)), GTextAlignmentCenter, c); return; }
  if (var == 2) { snprintf(b, sizeof b, "%d", lt.tm_mday); dv_num(ctx, b, x + w / 2, y + 2, 9, 17, 3, c, 1); return; }
  text(ctx, MON3[lt.tm_mon % 12], s_g.fb, GRect(DX(x), DY(y), DX(w), DY(h)), GTextAlignmentCenter, c);
}
static void draw_clock_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  static char b[8];
  fmt_clock(b, sizeof b, lt.tm_hour, lt.tm_min);
  if (var == 1) {
    text(ctx, b, FONT_KEY_LECO_36_BOLD_NUMBERS, GRect(DX(x), DY(y), DX(w), DY(h)), GTextAlignmentCenter, c);
    return;
  }
  if (var == 2) {
    /* pochoir sans scene : chiffres pleins */
    graphics_context_set_fill_color(ctx, c);
    tall_time(ctx, b, DX(x + 2), DY(y + 2), DX(33), DY(40), dv_th(DY(40), 10));
    return;
  }
  const bool wok = s_wcode >= 0 && (int)s_g.now - s_wtime < 3 * 3600;
  const int cx = x + w / 2, yb = y + 2;
  dv_bigclock(ctx, wok, dv_wcls(s_wcode), 33, 40, 10, cx, yb, 6, 10);
}
static void draw_sun_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  const ZmLite *z = s_g.z;
  static const char *const UP[8] = {"...XXXX...", "..XX..XX..", ".XX....XX.", "XXXX..XXXX", "XXXX..XXXX", "XXXXXXXXXX", "..........", "XXXXXXXXXX"};
  static const char *const DN[8] = {"...XXXX...", "..XX..XX..", ".XXX..XXX.", "XXX....XXX", "XXXX..XXXX", "XXXXXXXXXX", "..........", "XXXXXXXXXX"};
  int rows = (var == 0) ? 2 : 1;
  for (int i = 0; i < rows; i++) {
    int idx = (var == 0) ? i : (var == 1 ? 0 : 1);
    int32_t v = idx == 0 ? z->netz : z->shkia;
    int md = idx == 0 ? 1 : 2;
    int yy = y + (var == 0 ? (i ? 13 : 1) : 2);
    dv_pix1(ctx, DX(x + 1), DY(yy), idx == 0 ? UP : DN, 8, C_GOLD);
    if (ZL_VALID(v)) fmt_hm(dvb, sizeof dvb, zm_rnd(v, md)); else snprintf(dvb, sizeof dvb, "--:--");
    dv_num(ctx, dvb, x + 11, yy, 8, 9, 2, c, 0);
  }
  (void)h;
}
static void draw_mid_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)w; (void)h; (void)c;
  if (var == 0) { dv_mid(ctx, x, y, w); return; }
  /* variantes simplifiees : reutilisent dv_mid mais avec seule ligne */
  int steps = -1, slp = -1;
#if defined(PBL_HEALTH)
  { const time_t t0 = time_start_of_today(), t1 = time(NULL);
    if (health_service_metric_accessible(HealthMetricStepCount, t0, t1) & HealthServiceAccessibilityMaskAvailable)
      steps = (int)health_service_sum_today(HealthMetricStepCount);
    if (health_service_metric_accessible(HealthMetricSleepSeconds, t0, t1) & HealthServiceAccessibilityMaskAvailable)
      slp = (int)(health_service_sum_today(HealthMetricSleepSeconds) / 60); }
#endif
  if (var == 1) {
    if (steps < 0) snprintf(dvb, sizeof dvb, "--");
    else if (steps >= 10000) snprintf(dvb, sizeof dvb, "%dk", steps / 1000);
    else snprintf(dvb, sizeof dvb, "%d", steps);
    dv_num(ctx, dvb, x + 4, y + 2, 6, 10, 2, C_TEXT, 0);
  } else {
    if (slp >= 0) snprintf(dvb, sizeof dvb, "%d:%02d", slp / 60, slp % 60);
    else snprintf(dvb, sizeof dvb, "--");
    dv_num(ctx, dvb, x + 4, y + 2, 6, 10, 2, C_TEXT, 0);
  }
}
static void draw_fete_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)h; (void)c;
  if (var == 2) { dv_fest_full(ctx, x, y, w); return; }
  dv_fest(ctx, x, y, w, var == 0);
}
static void draw_battery_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)w; (void)h;
  if (var == 0) { dv_batt_h(ctx, x, y + (h - 10) / 2, 10); return; }
  if (var == 1) {
    snprintf(dvb, sizeof dvb, "%d", s_battery);
    dv_num(ctx, dvb, x + 2, y + (h - 10) / 2, 5, 10, 2, c, 1);
    return;
  }
  /* v2 : eclair (charge) */
#if defined(PBL_COLOR)
  if (s_charging) dv_pix(ctx, x + 2, y + 2, DV_BOLT, 5, C_GOLD);
  else { snprintf(dvb, sizeof dvb, "%d", s_battery); dv_num(ctx, dvb, x + 4, y + 2, 4, 10, 2, c, 1); }
#else
  snprintf(dvb, sizeof dvb, "%d", s_battery);
  dv_num(ctx, dvb, x + 4, y + 2, 4, 10, 2, c, 1);
#endif
}
static void draw_temp_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)h;
  const bool wok = s_wcode >= 0 && (int)s_g.now - s_wtime < 3 * 3600;
  static const char *const DEG[3] = {"XXX", "X.X", "XXX"};
  if (var == 0) {
    if (wok) snprintf(dvb, sizeof dvb, "%d", dv_deg(s_temp)); else snprintf(dvb, sizeof dvb, "--");
    dv_num(ctx, dvb, x + 2, y + 2, 7, 12, 2, c, 0);
    dv_pix_at(ctx, DX(x + 2) + dv_numw(dvb, 7, 12, 2) + DX(2), DY(y + 2), DEG, 3, c);
    return;
  }
  if (var == 1) {
    if (wok) snprintf(dvb, sizeof dvb, "%d", dv_deg(s_temp)); else snprintf(dvb, sizeof dvb, "--");
    dv_num(ctx, dvb, x + 2, y + 2, 7, 12, 2, c, 0);
    return;
  }
  if (var == 2) {
    if (wok) dv_wpic(ctx, DX(x) + 2, DY(y + 2), dv_wcls(s_wcode));
    if (wok) snprintf(dvb, sizeof dvb, "%d", dv_deg(s_temp)); else snprintf(dvb, sizeof dvb, "--");
    dv_num(ctx, dvb, x + 22, y + 2, 7, 12, 2, c, 0);
    return;
  }
  /* var 3 : icone seule */
  if (wok) dv_wpic(ctx, DX(x) + (DX(w) - 16) / 2, DY(y) + (DY(h) - 10) / 2, dv_wcls(s_wcode));
}
static void draw_paracha_v(GContext *ctx, int var, int x, int y, int w, GColor c) {
  const char *s = var == 0 ? pn1 : var == 1 ? pnb : pnc;
  dv_lab(ctx, s, x, y, w, GTextAlignmentCenter, c);
}
static void draw_horaires_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  const ZmLite *z = s_g.z;
  if (var == 0) {
    int m[7], nx = -1;
    const int32_t v[7] = {z->tefila_sel, z->shma_sel, z->misheyakir, z->alot, z->tzeit, z->plag, z->mincha_gedola};
    static const unsigned char MD[7] = {1, 1, 2, 1, 2, 1, 1};
    for (int i = 0; i < 7; i++) { m[i] = ZL_VALID(v[i]) ? zm_rnd(v[i], MD[i]) : -1;
      if (m[i] > s_g.nowm && (nx < 0 || m[i] < m[nx])) nx = i; }
    const int cw = w / 7;
    for (int c = 0; c < 7; c++) {
      const int i = DV_ORD[c], cx = x + c * cw + cw / 2;
      const bool hot = i == nx;
      dv_tiny(ctx, DV_ZW[i], cx - cw / 2, y + 1, cw, hot ? C_GOLD : C_LBL, 1);
      if (m[i] < 0) continue;
      const int mm = ((m[i] % 1440) + 1440) % 1440, hh2 = use24() ? mm / 60 : (mm / 60 % 12 == 0 ? 12 : mm / 60 % 12);
      static char b2[4];
      snprintf(b2, sizeof b2, "%02d", hh2); dv_num(ctx, b2, cx, y + 10, 8, 9, 2, C_TEXT, 1);
      snprintf(b2, sizeof b2, "%02d", mm % 60); dv_num(ctx, b2, cx, y + 20, 8, 9, 2, C_TEXT, 1);
    }
    (void)c;
    return;
  }
  /* un seul zman : var 1..13 */
  static const char *NMS[13] = {"עלות","הנץ","ס״ש מ״א","ס״ש גר״א","תפילה","חצות","מנחה","פלג","שקיעה","צאת","נרות","הבדלה","תפילין"};
  static const char *NME[13] = {"Alot","Netz","Shma MGA","Shma GRA","Tefila","Chatzot","Mincha","Plag","Shkia","Tzeit","Candles","Havdalah","Tefilin"};
  int idx = var - 1;
  if (idx < 0 || idx >= 13) return;
  int32_t v = 0; int md = 1;
  switch (idx) {
    case 0: v = z->alot; break;
    case 1: v = z->netz; break;
    case 2: v = z->shma_mga; break;
    case 3: v = z->shma_sel; break;
    case 4: v = z->tefila_sel; break;
    case 5: v = z->chatzot; break;
    case 6: v = z->mincha_gedola; break;
    case 7: v = z->plag; break;
    case 8: v = z->shkia; md = 2; break;
    case 9: v = z->tzeit; md = 2; break;
    case 10: v = ZL_VALID(z->shkia) ? z->shkia - candle_min() * 65536 : 0; break;
    case 11: v = z->tzeit; md = 2; break;
    case 12: v = z->misheyakir; md = 2; break;
  }
  if (ZL_VALID(v)) fmt_hm(dvb, sizeof dvb, zm_rnd(v, md)); else snprintf(dvb, sizeof dvb, "--:--");
  dv_lab(ctx, s_he ? NMS[idx] : NME[idx], x, y, w, GTextAlignmentCenter, C_DIM);
  dv_num(ctx, dvb, x + w / 2, y + h / 2, 6, 12, 2, c, 1);
}
static void draw_forecast_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  const int cw = w / 7;
  const int off = s_fc.rd > 0 ? s_g.today_rd - s_fc.rd : 99;
  for (int col = 0; col < 7; col++) {
    const int cx = x + col * cw + cw / 2, dd = 6 - col, idx = off + dd;
    if (var == 0) {
      dv_tiny(ctx, dd == 0 ? &DV_HAYOM : &DV_DAY[rd_weekday(s_g.today_rd + dd)],
              cx - cw / 2, y + 1, cw, dd == 0 ? C_GOLD : C_LBL, 1);
      if (idx >= 0 && idx < 7) {
        dv_wpic(ctx, DX(cx) - 8, DY(y + 11), dv_wcls(s_fc.d[idx * 3]));
        static char b3[4];
        snprintf(b3, sizeof b3, "%d", dv_deg(s_fc.d[idx * 3 + 1]));
        dv_num(ctx, b3, cx, y + 22, 8, 9, 2, c, 1);
        snprintf(b3, sizeof b3, "%d", dv_deg(s_fc.d[idx * 3 + 2]));
        dv_num(ctx, b3, cx, y + 32, 8, 9, 2, C_DIM, 1);
      } else {
        static char b3[4];
        snprintf(b3, sizeof b3, "--");
        dv_num(ctx, b3, cx, y + 23, 8, 9, 2, C_DIM, 1);
      }
    } else if (var == 3) {
      if (idx >= 0 && idx < 7) dv_wpic(ctx, DX(cx) - 8, DY(y + (h - 10) / 2), dv_wcls(s_fc.d[idx * 3]));
    } else if (var == 4) {
      dv_tiny(ctx, dd == 0 ? &DV_HAYOM : &DV_DAY[rd_weekday(s_g.today_rd + dd)],
              cx - cw / 2, y + (h - 14) / 2, cw, dd == 0 ? C_GOLD : C_LBL, 1);
    } else if (var == 1 || var == 2) {
      static char b3[4];
      if (idx >= 0 && idx < 7) {
        int ci = var == 1 ? 1 : 2;
        snprintf(b3, sizeof b3, "%d", dv_deg(s_fc.d[idx * 3 + ci]));
        dv_num(ctx, b3, cx, y + (h - 10) / 2, 8, 10, 2, var == 1 ? c : C_DIM, 1);
      }
    }
  }
}
static void draw_molad_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)var; (void)h;
  static char lh[40], le[40], val[48], dmb[12];
  HDate cur = heb_from_rd(s_g.eff_rd);
  int my = cur.year, mm = cur.month, mrd = 0;
  Molad ml = heb_molad(my, mm);
  time_t now = s_g.now;
  for (int i = 0; i < 4; i++) {
    ml = heb_molad(my, mm);
    mrd = heb_to_rd(my, mm, 1) + 1;
    while (rd_weekday(mrd) != ml.day) mrd--;
    long utc_min = (long)(mrd - 719163) * 1440 + ml.hour * 60 + ml.min - 141;
    if (utc_min > (long)(now / 60)) break;
    if (mm == 6) my++;
    mm = heb_next_month(heb_is_leap(my) && mm == 6 ? my - 1 : my, mm);
  }
  int gy, gm, gd;
  rd_to_greg(mrd, &gy, &gm, &gd);
  fmt_clock(dmb, sizeof dmb, gm, gd);
  snprintf(lh, sizeof lh, "מולד %s", heb_month_text(my, mm, true));
  snprintf(le, sizeof le, "Molad %s", heb_month_name(my, mm));
  snprintf(val, sizeof val, "%s %s %dh%02dm%dp", DOW3[ml.day % 7], dmb, ml.hour, ml.min, ml.parts);
  const int half = w * 66 / 144;
  dv_lab(ctx, s_he ? lh : le, x, y, half, GTextAlignmentLeft, C_DIM);
  dv_lab(ctx, val, x + half, y, w - half, GTextAlignmentRight, c);
}
static void draw_rosh_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)h;
  static char lh[40], le[40], val[48], d1[12], d2[12], de[12];
  const HDate hd = s_g.hd;
  int ty = hd.year, tm = hd.month;
  if (hd.day != 1 || hd.month == 7) {
    if (hd.month == 6) ty++;
    tm = heb_next_month(hd.year, hd.month);
  }
  if (tm == 7) { snprintf(lh, sizeof lh, "ר״ה"); snprintf(le, sizeof le, "R.H."); }
  else {
    snprintf(lh, sizeof lh, "ר״ח %s", heb_month_text(ty, tm, true));
    snprintf(le, sizeof le, "R.Ch. %s", heb_month_name(ty, tm));
  }
  int rd1 = heb_to_rd(ty, tm, 1);
  bool two = tm == 7 || heb_from_rd(rd1 - 1).day == 30;
  int rda = (two && tm != 7) ? rd1 - 1 : rd1;
  int rdb = tm == 7 ? rd1 + 1 : rd1;
  int em, ed, am, ad, bm, bd, gy;
  rd_to_greg(rda - 1, &gy, &em, &ed);
  rd_to_greg(rda, &gy, &am, &ad);
  rd_to_greg(rdb, &gy, &bm, &bd);
  fmt_clock(d1, sizeof d1, am, ad);
  if (two) {
    if (bm == am) snprintf(d2, sizeof d2, "%d", bd);
    else fmt_clock(d2, sizeof d2, bm, bd);
  }
  fmt_clock(de, sizeof de, em, ed);
  if (two) snprintf(val, sizeof val, "%s eve, %s, %s", de, d1, d2);
  else snprintf(val, sizeof val, "%s eve, %s", de, d1);
  if (var == 1) { dv_lab(ctx, val, x, y, w, GTextAlignmentCenter, c); return; }
  const int half = w * 55 / 144;
  dv_lab(ctx, s_he ? lh : le, x, y, half, GTextAlignmentLeft, PBL_IF_COLOR_ELSE(GColorRajah, C_TEXT));
  dv_lab(ctx, val, x + half, y, w - half, GTextAlignmentRight, c);
}
static void draw_bt_v(GContext *ctx, int var, int x, int y, int w, int h, GColor c) {
  (void)var; (void)w; (void)h; (void)c;
  graphics_context_set_fill_color(ctx, s_bt ? PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite)
                                            : PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
  graphics_fill_circle(ctx, GPoint(DX(x) + DX(5), DY(y) + DY(5)), DX(3));
}

static void draw_slot_item(GContext *ctx, SlotItem item, int style, int x, int y, int w, int h) {
  const int var = ST_VAR(style);
  const int fnt = ST_FONT(style);
  const int colidx = ST_COL(style);
  const int aln = ST_ALIGN(style);
  GColor tc = C_TEXT;
  if (colidx >= 1 && colidx <= 12) tc = slot_pal(colidx - 1);
  int save_font = s_slot_font;
  s_slot_font = fnt;
  (void)aln;
  switch (item) {
    case SLOT_HDATE: draw_hdate_v(ctx, var, x, y, w, tc); break;
    case SLOT_GDATE: draw_gdate_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_CLOCK: draw_clock_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_SUN: draw_sun_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_MID: draw_mid_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_FETE: draw_fete_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_BATTERY: draw_battery_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_CITY: { const char *city = s_city[0] ? s_city : "נתניה"; dv_city(ctx, city, x, y, w); break; }
    case SLOT_TEMP: draw_temp_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_PARACHA: draw_paracha_v(ctx, var, x, y, w, tc); break;
    case SLOT_HORAIRES: draw_horaires_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_FORECAST7: draw_forecast_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_MOLAD: draw_molad_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_ROSH: draw_rosh_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_BT: draw_bt_v(ctx, var, x, y, w, h, tc); break;
    default: break;
  }
  s_slot_font = save_font;
}

static void __attribute__((noinline)) draw_slots_test(GContext *ctx) {
  dvw = s_g.W; dvh = s_g.H;
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, GRect(0, 0, s_g.W, s_g.H), 0, GCornerNone);
  for (int i = 0; i < s_nslots; i++) {
    SlotItem it = (SlotItem)s_slots[i].item;
    int w = slot_natural_w(it, s_slots[i].style);
    int h = slot_natural_h(it, s_slots[i].style);
    if (s_slots[i].x + w > 144 || s_slots[i].y + h > 168) continue;
    draw_slot_item(ctx, it, s_slots[i].style, s_slots[i].x, s_slots[i].y, w, h);
  }
  s_slot_font = 0;
}

static void __attribute__((noinline)) prepare(Layer *layer, const Day *today, time_t now, int nowm, int off) {
  GRect b = layer_get_bounds(layer);
  s_g.W = b.size.w; s_g.H = b.size.h;
  const bool big = s_g.big = b.size.h >= 200;
  const bool il = s_g.il = is_israel();
  const ZmLite *z = s_g.z = &today->z;
  s_g.fn = big ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14;
  s_g.fb = big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;
  s_g.hef = big ? s_font_he16 : s_font_he14;
  s_g.fh = big ? 18 : 14; s_g.hh = big ? 20 : 17;
  s_g.today_rd = today->rd; s_g.now = now; s_g.nowm = nowm; s_g.off = off;
  lt = eff_tm(now);
  bool night = ZL_VALID(z->tzeit) && nowm >= zm_rnd(z->tzeit, 2);
  int eff_rd = s_g.today_rd + (night ? 1 : 0);
  int eff_wd = rd_weekday(eff_rd);
  HDate hd = heb_from_rd(eff_rd);
  s_g.eff_rd = eff_rd; s_g.eff_wd = eff_wd; s_g.hd = hd;
  static int pkey = -1;
  if (pkey != eff_rd * 4 + il * 2 + s_he) {
    pkey = eff_rd * 4 + il * 2 + s_he;
    s_g.chag = parasha_week(eff_rd + (6 - eff_wd), il, s_he, pn1, pnc, pnb, sizeof pn1);
  }
}

static void draw_page_list(Layer *layer, GContext *ctx, const Day *today, int nowm) {
  GRect b = layer_get_bounds(layer);
  const bool rect = b.size.w <= 144;
  const int LM = rect ? 4 : PBL_IF_ROUND_ELSE(34, 4);
  const int W = b.size.w - 2 * LM;
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  int n = today->n;
  if (n == 0) {
    text_l(ctx, "אין זריחה / שקיעה", FONT_KEY_GOTHIC_14, s_font_he14,
           GRect(LM, b.size.h / 2 - 10, W, 40), GTextAlignmentCenter, C_TEXT);
    return;
  }
  int top = rect ? 2 : PBL_IF_ROUND_ELSE(S(12), 2);
  int row_h = (b.size.h - top - (rect ? 2 : PBL_IF_ROUND_ELSE(14, 2))) / n;
  if (row_h > 26) row_h = 26;
  bool bigf = row_h >= 16;
  const char *lf = row_h >= 22 ? FONT_KEY_GOTHIC_24_BOLD : bigf ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;
  int fo = row_h >= 22 ? 28 : bigf ? 22 : 18;
  int next_i = -1;
  for (int i = 0; i < n; i++) if (today->ev[i].mins > nowm) { next_i = i; break; }
  static char lb[16];
  for (int i = 0; i < n; i++) {
    int y = top + i * row_h;
    if (i == next_i) { graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorDukeBlue, GColorDarkGray));
      graphics_fill_rect(ctx, GRect(LM - 4, y, W + 8, row_h), 4, GCornersAll); }
    bool past = today->ev[i].mins <= nowm;
    GColor tc = past ? C_DIM : C_TEXT;
    graphics_context_set_fill_color(ctx, today->ev[i].color);
    graphics_fill_circle(ctx, GPoint(LM + 3, y + row_h / 2), 3);
    text_l(ctx, zman_text(today->ev[i].zid, s_he), lf, bigf ? s_font_he16 : s_font_he14,
           GRect(LM + 9, y + (row_h - fo) / 2 - 3, W - 9, fo + 4), GTextAlignmentLeft, tc);
    fmt_hm(lb, sizeof lb, today->ev[i].mins);
    text(ctx, lb, lf, GRect(LM, y + (row_h - fo) / 2 - 3, W, fo + 4), GTextAlignmentRight, tc);
  }
}

#if defined(PBL_ROUND)
static void side_update_proc(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  int cy = b.size.h / 2;
  const int mc = (b.size.w - s_lw) / 4;
  const bool wide = s_lw > 144;
  graphics_context_set_fill_color(ctx, s_bt ? PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite)
                                            : PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
  graphics_fill_circle(ctx, GPoint(mc, cy + (wide ? 14 : 10)), wide ? 4 : 3);
  const int bw = wide ? 16 : 12, bh = wide ? 32 : 24;
  const int bx = b.size.w - mc - bw / 2, by = cy - bh / 2;
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_rect(ctx, GRect(bx, by, bw, bh));
  int fh = (bh - 2) * s_battery / 100; if (fh < 1) fh = 1;
  graphics_context_set_fill_color(ctx, dv_bfill());
  graphics_fill_rect(ctx, GRect(bx + 1, by + bh - 1 - fh, bw - 2, fh), 0, GCornerNone);
  dvw = 144; dvh = 168;
  snprintf(dvb, sizeof dvb, "%d", s_battery > 99 ? 99 : s_battery);
  dv_num(ctx, dvb, bx + bw / 2, by + (bh - (wide ? 7 : 5)) / 2, wide ? 4 : 3, wide ? 7 : 5, 1, C_TEXT, 1);
}
#endif

static void update_proc(Layer *layer, GContext *ctx) {
  time_t now = time(NULL);
  lt = eff_tm(now);
  int off = eff_off(now);
  int nowm = lt.tm_hour * 60 + lt.tm_min;
  static Day today;
  const int dkey = (lt.tm_year * 400 + lt.tm_yday) * 2000 + off;
  if (dkey != s_dkey) { s_dkey = dkey; build_day(&today, lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, off); }
  if (s_page == 0) { prepare(layer, &today, now, nowm, off); draw_slots_test(ctx); }
  else draw_page_list(layer, ctx, &today, nowm);
}

static void tick_handler(struct tm *t, TimeUnits u) { (void)t; (void)u; mark_all(); }
static void battery_handler(BatteryChargeState st) { s_battery = st.charge_percent; s_charging = st.is_charging; mark_all(); }
static void bt_handler(bool connected) { s_bt = connected; mark_all(); }
static void back_to_main(void *data) { (void)data; s_page_timer = NULL; s_page = 0; mark_all(); }
static void tap_handler(AccelAxisType axis, int32_t direction) {
  (void)axis; (void)direction;
  static time_t last_s = 0; static uint16_t last_ms = 0;
  time_t now_s; uint16_t now_ms; time_ms(&now_s, &now_ms);
  long since = (long)(now_s - last_s) * 1000 + (int)now_ms - (int)last_ms;
  last_s = now_s; last_ms = now_ms;
  if (since >= 0 && since < 800) return;
  if (s_page_timer) { app_timer_cancel(s_page_timer); s_page_timer = NULL; }
  if (s_page == 0) { s_page = 1; s_page_timer = app_timer_register(10000, back_to_main, NULL); }
  else s_page = 0;
  mark_all();
}

static void apply_opts(int v) {
  s_zo.alot = v & 15; s_zo.tzeit = (v >> 4) & 15; s_zo.base = (v >> 8) & 15;
  s_zo.lehumra = (v >> 12) & 15; s_round = (v >> 16) & 15;
}
static void apply_fmt(int v) {
  s_fclock = v & 3; s_flz = (v >> 2) & 3; s_fdate = (v >> 4) & 3; s_ftemp = (v >> 6) & 3;
}
static void inbox_handler(DictionaryIterator *it, void *ctx) {
  (void)ctx;
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_LAT))) { s_lat = zl_deg4(t->value->int32); persist_write_int(PK_LAT, t->value->int32); persist_write_bool(PK_HAVE_LOC, true); }
  if ((t = dict_find(it, MESSAGE_KEY_LON))) { s_lon = zl_deg4(t->value->int32); persist_write_int(PK_LON, t->value->int32); }
  if ((t = dict_find(it, MESSAGE_KEY_CANDLE))) { s_candle_opt = t->value->int32; persist_write_int(PK_CANDLE, s_candle_opt); }
  if ((t = dict_find(it, MESSAGE_KEY_ISRAEL))) { s_israel_opt = t->value->int32; persist_write_int(PK_ISRAEL, s_israel_opt); }
  if ((t = dict_find(it, MESSAGE_KEY_CITYNAME))) { strncpy(s_city, t->value->cstring, sizeof s_city - 1); s_city[sizeof s_city - 1] = 0; persist_write_string(PK_CITY, s_city); }
  if ((t = dict_find(it, MESSAGE_KEY_TEMP))) { s_temp = t->value->int32; s_wtime = (int)time(NULL); persist_write_int(PK_TEMP, s_temp); persist_write_int(PK_WTIME, s_wtime); }
  if ((t = dict_find(it, MESSAGE_KEY_WCODE))) { s_wcode = t->value->int32; persist_write_int(PK_WCODE, s_wcode); }
  if ((t = dict_find(it, MESSAGE_KEY_WDAY))) { s_wday = t->value->int32; persist_write_int(PK_WDAY, s_wday); }
  if ((t = dict_find(it, MESSAGE_KEY_ZTZ))) { s_ztz = t->value->int32; s_ztzset = s_ztz != NO_ZONE; persist_write_int(PK_ZTZ, s_ztz); }
  if ((t = dict_find(it, MESSAGE_KEY_FC)) && t->length >= 21) {
    time_t n = time(NULL); struct tm lcl = eff_tm(n); struct tm *l = &lcl;
    s_fc.rd = greg_to_rd(l->tm_year + 1900, l->tm_mon + 1, l->tm_mday);
    const uint8_t *src = t->value->data;
    for (int i = 0; i < 21; i++) s_fc.d[i] = (signed char)((int)src[i] - 50);
    persist_write_data(PK_FC, &s_fc, sizeof s_fc);
  }
  if ((t = dict_find(it, MESSAGE_KEY_SLEEPG))) { s_sleepg = t->value->int32 >= 12 && t->value->int32 <= 20 ? t->value->int32 : 16; persist_write_int(PK_SLEEPG, s_sleepg); }
  if ((t = dict_find(it, MESSAGE_KEY_SLOTS))) {
    parse_slots(t->value->cstring);
    slots_save();
  }
  if ((t = dict_find(it, MESSAGE_KEY_FMT))) { apply_fmt(t->value->int32); persist_write_int(PK_FMT, t->value->int32); }
  if ((t = dict_find(it, MESSAGE_KEY_OPTS))) { apply_opts(t->value->int32); persist_write_int(PK_OPTS, t->value->int32); }
  s_dkey = -1; mark_all();
}

static void load_settings(void) {
  if (persist_exists(PK_FMT)) apply_fmt(persist_read_int(PK_FMT));
  if (persist_exists(PK_OPTS)) apply_opts(persist_read_int(PK_OPTS));
  if (persist_exists(PK_SLEEPG)) s_sleepg = persist_read_int(PK_SLEEPG);
  if (persist_exists(PK_ZTZ)) { s_ztz = persist_read_int(PK_ZTZ); s_ztzset = s_ztz != NO_ZONE; }
  if (persist_exists(PK_FC)) persist_read_data(PK_FC, &s_fc, sizeof s_fc);
  if (persist_exists(PK_SLOTS)) slots_load();
  if (persist_exists(PK_CITY)) persist_read_string(PK_CITY, s_city, sizeof s_city);
  if (persist_exists(PK_WTIME)) {
    s_wtime = persist_read_int(PK_WTIME);
    s_temp = persist_read_int(PK_TEMP);
    s_wcode = persist_read_int(PK_WCODE);
    s_wday = persist_read_int(PK_WDAY);
  }
  if (persist_exists(PK_LAT) && persist_exists(PK_LON)) { s_lat = zl_deg4(persist_read_int(PK_LAT)); s_lon = zl_deg4(persist_read_int(PK_LON)); }
  if (persist_exists(PK_CANDLE)) s_candle_opt = persist_read_int(PK_CANDLE);
  if (persist_exists(PK_ISRAEL)) s_israel_opt = persist_read_int(PK_ISRAEL);
  if (!s_nslots) {
    static const SlotCfg def[] = {
      { SLOT_HDATE,      0,   0, 0 },
      { SLOT_CLOCK,      0,  24, 0 },
      { SLOT_SUN,        0,  74, 0 },
      { SLOT_MID,       52,  74, 0 },
      { SLOT_FETE,      96,  74, 0 },
      { SLOT_BATTERY,    0, 100, 0 },
      { SLOT_FORECAST7,  0, 116, 0 }
    };
    s_nslots = (int)(sizeof def / sizeof def[0]);
    for (int i = 0; i < s_nslots; i++) s_slots[i] = def[i];
  }
}

static void window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect rb = layer_get_bounds(root);
#if defined(PBL_ROUND)
  if (rb.size.w >= 180 && rb.size.w == rb.size.h) {
    const bool wide = rb.size.w >= 240;
    s_lw = wide ? 200 : 144;
    const int lh = wide ? 228 : 168;
    s_sidel = layer_create(rb);
    layer_set_update_proc(s_sidel, side_update_proc);
    layer_add_child(root, s_sidel);
    rb = GRect((rb.size.w - s_lw) / 2, (rb.size.h - lh) / 2, s_lw, lh);
  }
#endif
  s_layer = layer_create(rb);
  layer_set_update_proc(s_layer, update_proc);
  layer_add_child(root, s_layer);
}
static void window_unload(Window *w) { (void)w; layer_destroy(s_layer); if (s_sidel) { layer_destroy(s_sidel); s_sidel = NULL; } }

static void send_platform(void) {
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) == APP_MSG_OK) {
    dict_write_uint8(it, MESSAGE_KEY_PLAT, 0);
    app_message_outbox_send();
  }
}

static void init(void) {
  load_settings();
  s_font_he14 = (GFont)1;
  s_font_he16 = (GFont)2;
  s_win = window_create();
  window_set_background_color(s_win, C_BG);
  window_set_window_handlers(s_win, (WindowHandlers){ .load = window_load, .unload = window_unload });
  window_stack_push(s_win, true);
  BatteryChargeState bs = battery_state_service_peek();
  s_battery = bs.charge_percent; s_charging = bs.is_charging;
  s_bt = connection_service_peek_pebble_app_connection();
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
  connection_service_subscribe((ConnectionHandlers){ .pebble_app_connection_handler = bt_handler });
  accel_tap_service_subscribe(tap_handler);
  app_message_register_inbox_received(inbox_handler);
  app_message_open(1024, 16);
  send_platform();
}
static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
  connection_service_unsubscribe();
  accel_tap_service_unsubscribe();
  if (s_page_timer) app_timer_cancel(s_page_timer);
  window_destroy(s_win);
}
int main(void) { init(); app_event_loop(); deinit(); return 0; }
#endif