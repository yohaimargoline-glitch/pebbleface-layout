// Zmanim Color LITE - version allegee pour Pebble Aplite (noir et blanc, 24 Ko de memoire).
// Page 1 : date hebraique, date civile, heure, prochain horaire + compte a rebours, batterie, Bluetooth.
// Page 2 (secouer la montre) : liste complete des zmanim du jour.
// Hebreu : lettres DESSINEES (aucun fichier de police). Aucune fonction de la bibliotheque math,
// ni snprintf : tout est ecrit a la main pour tenir dans la memoire de l'Aplite.
//
// COMMENT ALLEGER SI LA COMPILATION ECHOUE ("will not fit in region APP") :
// dans la liste OPTIONS ci-dessous, mettez 0 a la place du 1 sur une ou plusieurs lignes.
// Chaque option a 0 retire une fonction et libere de la place.

#include <pebble.h>
#ifdef PBL_PLATFORM_APLITE
#include <string.h>
#include "common.h"
#include "hebrew.h"
#include "zl.h"       // calcul des zmanim en entiers (Q16)

// ---------- OPTIONS : mettre 0 pour retirer une fonction et gagner de la place ----------
#define OPT_PAGE_LISTE   1   // OPTION-A : page 2 (secouer la montre). 0 = la retirer
#define OPT_TABLEAU      1   // OPTION-E : page 2 en tableau a deux colonnes (comme la version simplifiee). 0 = ancienne liste
#define OPT_MOLAD        1   // OPTION-F : lignes molad + Rosh Hodesh en bas de la page 2 (+2,7 Ko). 1 = les activer
#define OPT_FETE         0   // OPTION-G : ligne "prochaine fete" en bas de la page 2 (+2,5 Ko). 1 = l activer
#define OPT_GRANDS       1   // OPTION-B : grands chiffres (reglage "Times layout"). 0 = retirer
#define OPT_ANGLAIS      0   // OPTION-C : choix de l'anglais dans les reglages. 0 = hebreu seulement
#define OPT_METEO        1   // OPTION-H : meteo en toutes lettres (ex. "Rain 8") entre batterie et Bluetooth. 0 = la retirer
#define OPT_BOUGIES      1   // OPTION-D : horaire des bougies le vendredi / veille de fete. 0 = retirer
#define OPT_LIGNES       1   // OPTION-I : aspect par ligne (normal / blanc / damier), page 1. ~300 octets. 0 = retirer

// ---------- Cles de stockage persistant ----------
#define PK_HAVE_LOC 1
#define PK_LAT      2
#define PK_LON      3
#define PK_CANDLE   4
#define PK_ISRAEL   5
#define PK_LANG     6
#define PK_CITY     7
#define PK_BIGZ     13
#define PK_TZ       9
#define PK_WTIME    10   // heure de reception de la meteo
#define PK_ZTZ      22   // decalage de la ville choisie (minutes)
#define PK_FMT      15
#define PK_OPTS     14
#define PK_WX       17
#define PK_LBL      18   // position des 3 lettres (grands chiffres) : 0 cote, 1 au-dessus, 2 en dessous

static GColor s_bgc, s_fgc;       // fond / ecriture (noir et blanc, ou inverse)
#define C_BG   s_bgc
#define C_TEXT s_fgc

typedef struct { short mins; signed char zid; } Ev;   // 4 octets au lieu de 8
#define MAX_EV 12
typedef struct { ZmLite z; int rd; int wd; Ev ev[MAX_EV]; int n; } Day;

static Window *s_win;
static Layer *s_layer;
static AppTimer *s_page_timer;
static int s_page = 0;
static int s_dkey = -1;   // jour (+ fuseau) des horaires deja calcules ; -1 = a recalculer
static int s_battery = 100;
#if OPT_METEO
static int s_temp = 0, s_wcat = -1, s_wtime = 0;   // meteo : temperature, categorie (-1 = inconnue), heure de reception
#endif
static bool s_charging = false;
static bool s_bt = true;
static int32_t s_lat = 2118386, s_lon = 2284323;   // Netanya par defaut (degres x 65536)
static int s_candle_opt = 0, s_israel_opt = 0;
static ZmOpts s_zo;
static int s_fclock = 0, s_flz = 0, s_fdate = 0;
#if OPT_METEO
static int s_ftemp = 0;   // temperature : 0 = suivre la montre, 1 = C, 2 = F
#endif
static int s_tz = 0;              // decalage horaire donne par le telephone (minutes)
static int s_ztz = NO_ZONE;       // decalage de la ville choisie (minutes), envoye par le telephone : toute l'heure suit la ville
static bool s_ztzset = false;
static int eff_off(time_t now);
static struct tm eff_tm(time_t now);
static bool s_tzset = false;
#if OPT_LIGNES
static unsigned short s_rm;       // 2 bits par ligne : 0 normal, 1 blanc, 2 damier (noir d'abord), 3 damier (blanc d'abord)
#define LBLSAVE (s_lbl | (s_rm << 2))
#else
#define LBLSAVE s_lbl
#endif
static bool s_inv = false;        // true = fond blanc, ecriture noire
static int s_round = 0;
#if OPT_ANGLAIS
static bool s_he = true;
#else
#define s_he 1          // hebreu seulement : le code anglais disparait
#endif
// Tampons partages : la page 1 et la page 2 ne sont jamais dessinees dans la meme trame, et dans chaque page
// les textes qui partagent un tampon ne sont jamais utilises en meme temps.
static char s_mbuf[40];          // molad / Rosh Hodesh (valeur) ; aussi tampon de la page 1 (texte de date)
// page 2 : libelle de ligne ; avec la fete ou la liste en tableau : nom de fete (32 + 48) et texte de liste (12 + 40)
static char s_p2[(OPT_FETE || !OPT_TABLEAU) ? 80 : 40];
static char s_city[28] = "";       // nom de la ville recu du telephone (vide = Netanya)
static GColor s_fg;
static int s_lbl = 0;            // position du nom de 3 lettres
static bool s_bigz = false;       // horaires en grands chiffres               // couleur du texte en cours (blanc, ou noir sur le bandeau)

// ---------- Lettres hebraiques dessinees ----------
static unsigned hf_next(const char **p) {
  const unsigned char *s = (const unsigned char *)*p;
  unsigned cp;
  if (s[0] < 0x80) { cp = s[0]; *p += 1; }
  else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F); *p += 2; }
  else { cp = '?'; *p += 1; }
  return cp;
}
static int hf_find(unsigned cp) {
  for (int i = 0; i < HEBF14.n; i++) if (HEBF14.cp[i] == cp) return i;
  return -1;
}
static int hf_width(const char *vis) {
  int w = 0;
  while (*vis) { int i = hf_find(hf_next(&vis)); w += (i >= 0 ? HEBF14.w[i] : 3) + 1; }
  return w > 0 ? w - 1 : 0;
}
static void hf_draw(GContext *ctx, const char *vis, int x, int y, int maxx) {
  while (*vis) {
    int i = hf_find(hf_next(&vis));
    if (i < 0) { x += 4; continue; }
    const int gw = HEBF14.w[i];
    if (x + gw > maxx) break;
    unsigned char rb[14];   // lignes du glyphe, lues dans la ressource
    resource_load_byte_range(resource_get_handle(RESOURCE_ID_HEBF14), i * 14, rb, 14);
    for (int r = 0; r < HEBF14.h; r++) {
      unsigned m = rb[r];
      if (gw > 8) m |= (unsigned)HEBF14_HI[r] << 8;
      int c = 0;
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

// Texte hebreu dessine (ordre logique en entree), aligne dans le cadre r.
static void heb_text(GContext *ctx, const char *logical, GRect r, GTextAlignment al) {
  static char vis[64];
  heb_visual(logical, vis, sizeof vis);
  int w = hf_width(vis), x;
  if (w >= r.size.w || al == GTextAlignmentLeft) x = r.origin.x;
  else if (al == GTextAlignmentRight) x = r.origin.x + r.size.w - w;
  else x = r.origin.x + (r.size.w - w) / 2;
  graphics_context_set_fill_color(ctx, s_fg);
  hf_draw(ctx, vis, x, r.origin.y + (r.size.h - HEBF14.h) / 2, r.origin.x + r.size.w);
}

// Texte latin (police du systeme).
static void lat_text(GContext *ctx, const char *s, const char *font, GRect r, GTextAlignment al) {
  graphics_context_set_text_color(ctx, s_fg);
  graphics_draw_text(ctx, s, fonts_get_system_font(font), r, GTextOverflowModeTrailingEllipsis, al, NULL);
}

// Texte localise : hebreu dessine ou anglais.
static void loc_text(GContext *ctx, const char *s, const char *font, GRect r, GTextAlignment al) {
  if (s_he) { r.origin.y += 1; heb_text(ctx, s, r, al); }
  else lat_text(ctx, s, font, r, al);
}

// ---------- Utilitaires ----------
static int utc_offset_min(time_t now) {
  static struct tm l, g;
  l = *localtime(&now);
  g = *gmtime(&now);
  int d = (l.tm_hour - g.tm_hour) * 60 + (l.tm_min - g.tm_min);
  while (d > 840) d -= 1440;
  while (d <= -720) d += 1440;
  return d;
}
// Heure et decalage utilises partout (horloge, horaires, jour) : ceux de la ville choisie, sinon ceux de la montre.
static int eff_off(time_t now) { return s_ztzset ? s_ztz : utc_offset_min(now); }
static struct tm eff_tm(time_t now) {
  struct tm r;
  if (s_ztzset) { time_t sh = now + (time_t)s_ztz * 60; r = *gmtime(&sh); }
  else r = *localtime(&now);
  return r;
}
static bool is_jerusalem(void) {   // |lat - 31,78| < 0,3 et |lon - 35,22| < 0,3 (en Q16)
  int32_t dl = s_lat - 2082734, dn = s_lon - 2308178;
  return (dl < 0 ? -dl : dl) < 19661 && (dn < 0 ? -dn : dn) < 19661;
}
static int candle_min(void) {
  if (s_candle_opt > 0) return s_candle_opt;
  return is_jerusalem() ? 40 : 20;
}
static bool is_israel(void) {
  if (s_israel_opt == 1) return true;
  if (s_israel_opt == 2) return false;
  return s_lat > 1920204 && s_lat < 2195456 && s_lon > 2241331 && s_lon < 2356020;
}
static bool locale_us(void) {
  const char *l = i18n_get_system_locale();
  return l && l[0] == 'e' && l[1] == 'n' && l[2] == '_' && l[3] == 'U' && l[4] == 'S';
}
static bool use24(void) { return s_fclock == 1 ? true : s_fclock == 2 ? false : clock_is_24h_style(); }
static bool month_first(void) { return s_fdate == 2 ? true : s_fdate == 1 ? false : locale_us(); }

static char *put2(char *o, int v) { *o++ = (char)('0' + v / 10); *o++ = (char)('0' + v % 10); *o = 0; return o; }

// Heure 24 h ou 12 h, avec ou sans zero initial.
static void fmt_clock(char *b, int h, int mi) {
  bool is24 = use24();
  int hh = is24 ? h : (h % 12 == 0 ? 12 : h % 12);
  bool zero = s_flz == 1 || (s_flz == 0 && is24);
  char *o = b;
  if (zero) o = put2(o, hh); else o = put_int(o, hh);
  *o++ = ':';
  put2(o, mi);
}
static void fmt_hm(char *b, int m) {
  m = ((m % 1440) + 1440) % 1440;
  fmt_clock(b, m / 60, m % 60);
}

// ---------- Construction de la journee ----------
static int zm_rnd(int32_t v, int mode) {
  if (s_round == 1) mode = 1;
  else if (s_round == 2) mode = 2;
  else if (s_round == 3) mode = 0;
  // v en Q16 : plancher, plafond ou arrondi (moitie vers le haut) a la minute
  return mode == 1 ? (v >> 16) : mode == 2 ? ((v + 65535) >> 16) : ((v + 32768) >> 16);
}
static void add_ev(Day *d, int zid, int32_t val, int mode) {
  if (!ZL_VALID(val) || d->n >= MAX_EV) return;
  d->ev[d->n].zid = zid;
  d->ev[d->n].mins = zm_rnd(val, mode);
  d->n++;
}
static void build_day(Day *d, int y, int m, int dd, int off) {
  d->n = 0;
  d->rd = greg_to_rd(y, m, dd);
  d->wd = rd_weekday(d->rd);
  zl_compute(y, m, dd, s_lat, s_lon, (int32_t)off * 65536, &s_zo, &d->z);
  ZmLite *z = &d->z;
  bool il = is_israel();
#if OPT_BOUGIES
  bool candle_day = (d->wd == 5) || (d->wd != 6 && !heb_is_yomtov(d->rd, il) && heb_is_yomtov(d->rd + 1, il));
#endif
  bool havdalah_day = (d->wd == 6) || (d->wd != 5 && heb_is_yomtov(d->rd, il) && !heb_is_yomtov(d->rd + 1, il));
  add_ev(d, Z_ALOT, z->alot, 1);
  add_ev(d, Z_NETZ, z->netz, 1);
  add_ev(d, Z_SHMA_MGA, z->shma_mga, 1);
  add_ev(d, Z_SHMA_GRA, z->shma_sel, 1);
  add_ev(d, Z_TEFILA, z->tefila_sel, 1);
  add_ev(d, Z_CHATZOT, z->chatzot, 1);
  add_ev(d, Z_MINCHA, z->mincha_gedola, 1);
  add_ev(d, Z_PLAG, z->plag, 1);
#if OPT_BOUGIES
  if (candle_day && ZL_VALID(z->shkia)) add_ev(d, Z_CANDLES, z->shkia - candle_min() * 65536, 1);
#endif
  add_ev(d, Z_SHKIA, z->shkia, 2);
  add_ev(d, havdalah_day ? Z_HAVDALAH : Z_TZEIT, z->tzeit, 2);
  for (int i = 1; i < d->n; i++) {            // tri par insertion
    Ev k = d->ev[i];
    int j = i - 1;
    while (j >= 0 && d->ev[j].mins > k.mins) { d->ev[j + 1] = d->ev[j]; j--; }
    d->ev[j + 1] = k;
  }
}

// ---------- Dessin ----------
static void draw_battery(GContext *ctx, int x, int y) {
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_rect(ctx, GRect(x, y, 18, 9));
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(x + 18, y + 3, 2, 3), 0, GCornerNone);
  int w = (s_battery * 14) / 100;
  if (w < 1) w = 1;
  graphics_fill_rect(ctx, GRect(x + 2, y + 2, w, 5), 0, GCornerNone);
  if (s_charging) {                      // en charge : petit eclair a droite de la batterie
    static const unsigned char B[5][2] = {{2, 1}, {1, 2}, {0, 3}, {0, 2}, {0, 1}};   // debut, largeur
    for (int i = 0; i < 5; i++) graphics_fill_rect(ctx, GRect(x + 22 + B[i][0], y + 2 + i, B[i][1], 1), 0, GCornerNone);
  }
}

// Case du quadrillage : cadre ; inv = case "prochain horaire" en couleurs inversees.
static void cell(GContext *ctx, int x, int y, int w, int h, bool inv) {
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_context_set_fill_color(ctx, C_TEXT);
  if (inv) graphics_fill_rect(ctx, GRect(x, y, w + 1, h + 1), 0, GCornerNone);
  else graphics_draw_rect(ctx, GRect(x, y, w + 1, h + 1));
  s_fg = inv ? C_BG : C_TEXT;
}

static void __attribute__((noinline)) bar(GContext *ctx, int x, int y, int w, int h) {
  graphics_fill_rect(ctx, GRect(x, y, w, h), 0, GCornerNone);
}
static void draw_sun_icon(GContext *ctx, int x, int y, bool rising) {
  // rayons (x,y,w,h) : horizon, haut, 2 diagonales de chaque cote, 2 horizontaux
  static const unsigned char R[8][4] = {{0, 11, 14, 1}, {6, 0, 1, 3}, {1, 2, 1, 1}, {2, 3, 1, 1},
                                        {11, 2, 1, 1}, {10, 3, 1, 1}, {0, 8, 2, 1}, {11, 8, 2, 1}};
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_circle(ctx, GPoint(x + 6, y + 8), 4);
  graphics_context_set_fill_color(ctx, C_BG);
  bar(ctx, x, y + 11, 14, 4);                          // cache la moitie basse
  graphics_context_set_fill_color(ctx, C_TEXT);
  for (int i = 0; i < 8; i++) bar(ctx, x + R[i][0], y + R[i][1], R[i][2], R[i][3]);
  // fleche : pointe en haut (lever) ou en bas (coucher)
  const int t = rising ? 0 : 6;
  bar(ctx, x + 16, y + 1 + t, 1, 1);
  bar(ctx, x + 15, y + 2 + (rising ? 0 : 3), 3, 1);
  bar(ctx, x + 14, y + 3 + (rising ? 0 : 1), 5, 1);
  bar(ctx, x + 16, y + (rising ? 4 : 1), 1, 4);
}

// Texte localise centre : hebreu dessine (ordre logique) ou latin.
static void ctext(GContext *ctx, const char *he, const char *en, int x, int y, int w, int h) {
  if (s_he) heb_text(ctx, he, GRect(x, y + (h - 14) / 2 + 1, w, 14), GTextAlignmentCenter);
  else lat_text(ctx, en, FONT_KEY_GOTHIC_14_BOLD, GRect(x, y + (h - 14) / 2 - 3, w, 18), GTextAlignmentCenter);
}

#if OPT_GRANDS
// Chiffres hauts dessines avec des rectangles (segments), couleur = s_fg.
// Version compacte : chaque segment = indices dans X[] (0,th,dw-th,dw) et Y[] (0,th,mid,mid+th,h-th,h).
static void __attribute__((noinline)) tall_time(GContext *ctx, const char *s, int x, int y,
                                                int dw, int h, int th) {
  static const unsigned char SEG[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
  // segments a b c d e f g : (x0<<6|x1<<4|y0<<2... ) -> deux octets : XX = x0*4+x1, YY = y0*8+y1
  static const unsigned char SX[7] = {3, 11, 11, 3, 1, 1, 3};
  static const unsigned char SY[7] = {1, 3, 21, 37, 21, 3, 19};
  const int mid = (h - th) / 2;
  const int X[4] = {0, th, dw - th, dw};
  const int Y[6] = {0, th, mid, mid + th, h - th, h};
  graphics_context_set_fill_color(ctx, s_fg);
  for (; *s; s++) {
    if (*s == ':') {
      bar(ctx, x, y + h / 3 - 1, th, th);
      bar(ctx, x, y + 2 * h / 3 - 1, th, th);
      x += th + 2;
      continue;
    }
    if (*s == '1') {
      bar(ctx, x + (dw - th) / 2, y, th, h);
      bar(ctx, x + (dw - th) / 2 - th + 1, y + th - 1, th - 1, th);
      bar(ctx, x, y + h - th, dw, th);
    } else {
      int m = (*s >= '0' && *s <= '9') ? SEG[*s - '0'] : 64;
      for (int i = 0; i < 7; i++) if (m & (1 << i)) {
        int x0 = X[SX[i] >> 2], x1 = X[SX[i] & 3], y0 = Y[SY[i] >> 3], y1 = Y[SY[i] & 7];
        bar(ctx, x + x0, y + y0, x1 - x0, y1 - y0);
      }
    }
    x += dw + 1;
  }
}
#endif

// Case "horaire" : titre en haut, heure en bas (police normale ou grands chiffres).
static void zcell(GContext *ctx, int x, int y, int w, int h, const char *he, const char *en,
                  int m, bool inv, const char *l3) {
  static char tb[8];
  cell(ctx, x, y, w, h, false);
  // Nom de 3 lettres (hebreu) : 0 = cote (en colonne), 1 = au-dessus de l'heure, 2 = en dessous.
  const bool lb = l3 && s_he;
  const int pos = lb ? s_lbl : 1;
  if (lb) he = l3;
  if (pos == 1) ctext(ctx, he, en, x, y, w, 16);
  // prochain horaire : petite ligne sous l'heure
  if (inv) graphics_fill_rect(ctx, GRect(x + 8, y + h - 2, w - 15, 1), 0, GCornerNone);
  if (m < 0) put_str(tb, "--:--"); else fmt_hm(tb, m);
  const bool wide = w >= 40;
  const int aw = pos == 0 ? w - 12 : w;                // largeur disponible pour l'heure
#if OPT_GRANDS
  if (s_bigz) {
    const int ty = pos == 1 ? 18 : 2;                  // haut de l'heure
    const int th = (wide && pos != 0) ? 3 : 2, dw = (wide && pos != 0) ? 8 : 6;
    int tw = -1;
    for (const char *c = tb; *c; c++) tw += (*c == ':') ? th + 2 : dw + 1;
    tall_time(ctx, tb, x + (aw - tw + 1) / 2, y + ty, dw, pos == 0 ? h - 5 : h - 21, th);
  } else
#endif
  lat_text(ctx, tb, wide ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14_BOLD,
           GRect(x, y + (pos == 1 ? (wide ? 15 : 17) : pos == 0 ? 8 : 0), aw, 22), GTextAlignmentCenter);
  if (pos == 2) ctext(ctx, he, en, x, y + h - 17, w, 14);
  if (pos == 0) {
    for (int i = 0; i < 3; i++) {                       // lettres en colonne a droite
      char ch[3] = { l3[2 * i], l3[2 * i + 1], 0 };     // une lettre hebraique = 2 octets UTF-8
      heb_text(ctx, ch, GRect(x + w - 12, y + (h - 33) / 2 + i * 11 + 1, 12, 11), GTextAlignmentCenter);
    }
  }
}

static int zmin(int32_t v, int mode) { return ZL_VALID(v) ? zm_rnd(v, mode) : -1; }

// Heure du lever / coucher : chiffres hauts (ou texte si les grands chiffres sont retires).
static void sun_time(GContext *ctx, int x, int y, int w, int h, int m) {
  static char tb[8];
  if (m < 0) put_str(tb, "--:--"); else fmt_hm(tb, m);
#if OPT_GRANDS
  int tw = -1;
  for (const char *c = tb; *c; c++) tw += (*c == ':') ? 4 : 6;
  s_fg = C_TEXT;
  tall_time(ctx, tb, x + (w - tw + 1) / 2, y, 5, h, 2);
#else
  lat_text(ctx, tb, FONT_KEY_GOTHIC_14_BOLD, GRect(x, y - 3, w, 18), GTextAlignmentCenter);
#endif
}

// Logo Bluetooth (rune), barre d'un trait quand la montre est deconnectee.
static void draw_bt(GContext *ctx, int cx, int y, bool on) {
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_line(ctx, GPoint(cx, y), GPoint(cx, y + 10));
  graphics_draw_line(ctx, GPoint(cx - 3, y + 3), GPoint(cx + 3, y + 7));
  graphics_draw_line(ctx, GPoint(cx - 3, y + 7), GPoint(cx + 3, y + 3));
  graphics_draw_line(ctx, GPoint(cx, y), GPoint(cx + 3, y + 3));
  graphics_draw_line(ctx, GPoint(cx, y + 10), GPoint(cx + 3, y + 7));
  if (!on) {
    graphics_draw_line(ctx, GPoint(cx - 6, y + 11), GPoint(cx + 6, y - 1));
    graphics_draw_line(ctx, GPoint(cx - 5, y + 11), GPoint(cx + 7, y - 1));
  }
}

#if OPT_METEO
// Categories : 0 soleil, 1 ciel degage (nuit), 2 nuageux, 3 brouillard, 4 pluie, 5 neige, 6 orage.
static int wx_cat(int code, bool day) {
  if (code <= 1) return day ? 0 : 1;
  if (code == 45 || code == 48) return 3;
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return 4;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 5;
  if (code >= 95) return 6;
  return 2;
}
// Meteo en toutes lettres, centree dans la case du milieu de la ligne du bas : "Rain 8°" / "גשם 8°".
static void draw_wx(GContext *ctx, time_t now, int y) {
  static const char *const WX_HE[7] = {"שמש", "בהיר", "מעונן", "ערפל", "גשם", "שלג", "סערה"};
#if OPT_ANGLAIS
  static const char *const WX_EN[7] = {"Sun", "Clear", "Cloud", "Fog", "Rain", "Snow", "Storm"};
#endif
  if (s_wcat < 0 || (int)now - s_wtime > 3 * 3600) return;
  char tb[8];
  int tv = s_temp;                                                // recue en Celsius
  if (s_ftemp == 2 || (s_ftemp == 0 && locale_us())) tv = (tv * 9 + (tv < 0 ? -2 : 2)) / 5 + 32;
  char *o = put_int(tb, tv);
  o[0] = (char)0xC2; o[1] = (char)0xB0; o[2] = 0;                 // signe degre (UTF-8)
  const char *font = FONT_KEY_GOTHIC_14_BOLD;
  const int bx = 35, bw = 142 - 68;                              // case du milieu
  int tw = graphics_text_layout_get_content_size(tb, fonts_get_system_font(font), GRect(0, 0, 100, 20),
                                                 GTextOverflowModeWordWrap, GTextAlignmentLeft).w;
  s_fg = C_TEXT;
  if (s_he) {
    char vis[24];
    heb_visual(WX_HE[s_wcat], vis, sizeof vis);
    int ww = hf_width(vis);
    int x = bx + (bw - (tw + 4 + ww)) / 2;                       // hebreu : mot a droite, temperature a sa gauche
    lat_text(ctx, tb, font, GRect(x, y - 3, tw + 2, 18), GTextAlignmentLeft);
    heb_text(ctx, WX_HE[s_wcat], GRect(x + tw + 4, y, ww + 1, 13), GTextAlignmentLeft);
  }
#if OPT_ANGLAIS
  else {
    int ww = graphics_text_layout_get_content_size(WX_EN[s_wcat], fonts_get_system_font(font), GRect(0, 0, 100, 20),
                                                   GTextOverflowModeWordWrap, GTextAlignmentLeft).w;
    int x = bx + (bw - (ww + 4 + tw)) / 2;
    lat_text(ctx, WX_EN[s_wcat], font, GRect(x, y - 3, ww + 2, 18), GTextAlignmentLeft);
    lat_text(ctx, tb, font, GRect(x + ww + 4, y - 3, tw + 2, 18), GTextAlignmentLeft);
  }
#endif
}
#endif


#if OPT_LIGNES
// Aspect par ligne (page 1) : on dessine normalement, puis on inverse les pixels des cases choisies.
static void invert_rows(GContext *ctx) {
  static const unsigned char RY[5] = {18, 32, 76, 116, 154}, RH[5] = {14, 44, 40, 38, 14};
  static const unsigned char RX[5][5] = {{0, 48, 96, 144, 144}, {0, 34, 110, 144, 144}, {0, 36, 72, 108, 144},
                                         {0, 48, 96, 144, 144}, {0, 34, 110, 144, 144}};
  if (!s_rm) return;
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  if (!fb) return;
  uint8_t *d = gbitmap_get_data(fb);
  const int bpr = gbitmap_get_bytes_per_row(fb);
  for (int r = 0; r < 5; r++) {
    const int m = (s_rm >> (2 * r)) & 3;
    if (!m) continue;
    for (int c = 0; RX[r][c] < 144; c++) {
      if (m > 1 && (c & 1) == (m & 1)) continue;
      for (int y = RY[r]; y < RY[r] + RH[r]; y++)
        for (int x = RX[r][c]; x < RX[r][c + 1]; x++) d[y * bpr + x / 8] ^= (uint8_t)(1 << (x % 8));
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}
#endif

static void draw_page_main(GContext *ctx, const Day *today, time_t now, int nowm) {
  char *buf = s_mbuf;
  static struct tm lt;
  lt = eff_tm(now);
  const int W = 144;
  const ZmLite *z = &today->z;
  s_fg = C_TEXT;

  // 1. Bandeau : date hebraique (change a la sortie des etoiles), couleurs inversees
  bool night = ZL_VALID(z->tzeit) && nowm >= zm_rnd(z->tzeit, 2);
  int eff_rd = today->rd + (night ? 1 : 0);
  int eff_wd = rd_weekday(eff_rd);
  HDate hd = heb_from_rd(eff_rd);
  heb_date_string(hd, s_he, buf, 40);
  cell(ctx, 0, 0, W - 1, 17, true);
  loc_text(ctx, buf, FONT_KEY_GOTHIC_14_BOLD, GRect(0, 1, W, 16), GTextAlignmentCenter);
  s_fg = C_TEXT;

  // 2. Jour | date | jour hebreu
  static const char *const DN[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  const int w3 = W / 3;
  cell(ctx, 0, 18, w3, 14, false);
  cell(ctx, w3, 18, w3, 14, false);
  cell(ctx, 2 * w3, 18, W - 2 * w3 - 1, 14, false);
  lat_text(ctx, DN[lt.tm_wday % 7], FONT_KEY_GOTHIC_14_BOLD, GRect(0, 15, w3, 18), GTextAlignmentCenter);
  char *o = buf;
  if (month_first()) { o = put_int(o, lt.tm_mon + 1); *o++ = '.'; o = put_int(o, lt.tm_mday); }
  else { o = put_int(o, lt.tm_mday); *o++ = '.'; o = put_int(o, lt.tm_mon + 1); }
  *o = 0;
  lat_text(ctx, buf, FONT_KEY_GOTHIC_14_BOLD, GRect(w3, 15, w3, 18), GTextAlignmentCenter);
  if (s_he) {
    if (eff_wd == 6) put_str(buf, "שבת");
    else heb_gematria(eff_wd + 1, buf, 40);
    heb_text(ctx, buf, GRect(2 * w3, 19, W - 2 * w3, 14), GTextAlignmentCenter);
  } else {
    put_int(buf, eff_wd + 1);
    lat_text(ctx, buf, FONT_KEY_GOTHIC_14_BOLD, GRect(2 * w3, 14, W - 2 * w3, 18), GTextAlignmentCenter);
  }

  // 3. Lever | heure | coucher
  const int sw = 34, y3 = 32, h3 = 44;
  cell(ctx, 0, y3, sw, h3, false);
  cell(ctx, sw, y3, W - 2 * sw, h3, false);
  cell(ctx, W - sw, y3, sw - 1, h3, false);
  draw_sun_icon(ctx, (sw - 19) / 2, y3 + 4, true);
  draw_sun_icon(ctx, W - sw + (sw - 19) / 2, y3 + 4, false);
  sun_time(ctx, 0, y3 + 21, sw, 18, zmin(z->netz, 1));
  sun_time(ctx, W - sw, y3 + 21, sw, 18, zmin(z->shkia, 2));
  fmt_clock(buf, lt.tm_hour, lt.tm_min);
  lat_text(ctx, buf, FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM, GRect(sw, y3 - 2, W - 2 * sw, 32), GTextAlignmentCenter);
  // ville sous l'heure, dans la meme case
  const char *city = s_city[0] ? s_city : (s_he ? "נתניה" : "Netanya");
  if (s_he && (unsigned char)city[0] >= 0x80) heb_text(ctx, city, GRect(sw, y3 + 29, W - 2 * sw, 14), GTextAlignmentCenter);
  else lat_text(ctx, city, FONT_KEY_GOTHIC_14, GRect(sw, y3 + 25, W - 2 * sw, 18), GTextAlignmentCenter);

  // 4. Les 7 horaires : le prochain est en couleurs inversees
  const int m[7] = {zmin(z->tefila_sel, 1), zmin(z->shma_sel, 1), zmin(z->misheyakir, 2), zmin(z->alot, 1),
                    zmin(z->tzeit, 2), zmin(z->plag, 1), zmin(z->mincha_gedola, 1)};
  int nx = -1;
  for (int i = 0; i < 7; i++) if (m[i] > nowm && (nx < 0 || m[i] < m[nx])) nx = i;
  const int y4 = 76, h4 = 40, cw = W / 4, y5 = 116, h5 = 38, c3 = W / 3;
  zcell(ctx, 0, y4, cw, h4, "ס״ת", "end T", m[0], nx == 0, NULL);
  zcell(ctx, cw, y4, cw, h4, "ס״ש", "end S", m[1], nx == 1, NULL);
  zcell(ctx, 2 * cw, y4, cw, h4, "יקיר", "Tefil", m[2], nx == 2, NULL);
  zcell(ctx, 3 * cw, y4, W - 3 * cw - 1, h4, "ע״ש", "Alot", m[3], nx == 3, NULL);
  zcell(ctx, 0, y5, c3, h5, "צאת", "Tzeit", m[4], nx == 4, "צאת");
  zcell(ctx, c3, y5, c3, h5, "פלג", "Plag", m[5], nx == 5, "פלג");
  zcell(ctx, 2 * c3, y5, W - 2 * c3 - 1, h5, "מנחה", "Mincha", m[6], nx == 6, "מ״ג");
  s_fg = C_TEXT;

  // 5. Batterie | ville | Bluetooth
  const int y7 = 154, h7 = 13;
  cell(ctx, 0, y7, 34, h7, false);
  cell(ctx, 34, y7, W - 68, h7, false);
  cell(ctx, W - 34, y7, 33, h7, false);
  draw_battery(ctx, 7, y7 + 2);
  draw_bt(ctx, W - 17, y7 + 1, s_bt);
#if OPT_METEO
  draw_wx(ctx, now, y7 + 1);
#endif
#if OPT_LIGNES
  invert_rows(ctx);
#endif
}

#if OPT_PAGE_LISTE && !OPT_TABLEAU
static void draw_page_list(GContext *ctx, const Day *today, int nowm) {
  const int W = 144, LM = 4;
  int n = today->n;
  if (n == 0) {
    loc_text(ctx, s_he ? "אין זריחה / שקיעה" : "No sunrise / sunset", FONT_KEY_GOTHIC_14, GRect(LM, 70, W - 2 * LM, 24), GTextAlignmentCenter);
    return;
  }
  int row_h = 164 / n;
  if (row_h > 24) row_h = 24;
  if (row_h < 14) row_h = 14;
  const char *lf = row_h >= 22 ? FONT_KEY_GOTHIC_24_BOLD : row_h >= 16 ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;
  int fo = row_h >= 22 ? 28 : row_h >= 16 ? 22 : 18;
  int next_i = -1;
  for (int i = 0; i < n; i++) if (today->ev[i].mins > nowm) { next_i = i; break; }
  char *buf = s_p2;
  for (int i = 0; i < n; i++) {
    int y = 2 + i * row_h;
    bool cur = (i == next_i);
    if (cur) {   // prochain horaire : bande blanche, texte noir
      graphics_context_set_fill_color(ctx, C_TEXT);
      graphics_fill_rect(ctx, GRect(0, y, W, row_h), 0, GCornerNone);
    }
    GColor tc = cur ? C_BG : C_TEXT;
    graphics_context_set_text_color(ctx, tc);
    graphics_context_set_fill_color(ctx, tc);
    if (s_he) {
      char *vis = s_p2 + 12;
      heb_visual(zman_text(today->ev[i].zid, true), vis, 40);
      hf_draw(ctx, vis, LM, y + (row_h - HEBF14.h) / 2 + 1, W / 2 + 10);
    } else {
      graphics_draw_text(ctx, zman_text(today->ev[i].zid, false), fonts_get_system_font(lf),
                         GRect(LM, y + (row_h - fo) / 2 - 3, W - 2 * LM, fo + 4),
                         GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
    }
    fmt_hm(buf, today->ev[i].mins);
    graphics_draw_text(ctx, buf, fonts_get_system_font(lf),
                       GRect(LM, y + (row_h - fo) / 2 - 3, W - 2 * LM, fo + 4),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);
  }
}
#endif

// Dernier dimanche d'un mois (jour absolu).
static int last_sunday(int y, int m) {
  int rd = greg_to_rd(y, m, 31);
  return rd - rd_weekday(rd);
}
// Decalage horaire deduit de la position quand la montre et le telephone n'en donnent pas :
// Israel = UTC+2, +3 en heure d'ete (du vendredi avant le dernier dimanche de mars
// au dernier dimanche d'octobre) ; ailleurs, fuseau theorique d'apres la longitude.
static int fallback_off(int y, int m, int d) {
  if (s_lat > 1920204 && s_lat < 2195456 && s_lon > 2241331 && s_lon < 2356020) {
    int rd = greg_to_rd(y, m, d);
    bool dst = rd >= last_sunday(y, 3) - 2 && rd < last_sunday(y, 10);
    return dst ? 180 : 120;
  }
  // heure la plus proche de lon/15 (moitie loin de zero), en minutes
  return ((s_lon + (s_lon >= 0 ? 491520 : -491520)) / 983040) * 60;
}


#if OPT_PAGE_LISTE && OPT_TABLEAU
// ---------- Page 2 : tableau a deux colonnes + molad / Rosh Hodesh / prochaine fete ----------
static int ev_min(const Day *d, int zid) {
  for (int i = 0; i < d->n; i++) if (d->ev[i].zid == zid) return d->ev[i].mins;
  return -1;
}
static char *put_dm(char *o, int d, int m) {
  if (month_first()) { o = put_int(o, m); *o++ = '/'; o = put_int(o, d); }
  else { o = put_int(o, d); *o++ = '/'; o = put_int(o, m); }
  *o = 0;
  return o;
}
// Texte localise dans une case : y,h = ligne ; police Gothic 14.
static void ltxt(GContext *ctx, const char *he, const char *en, bool bold, int x, int y, int w, int h,
                 GTextAlignment al) {
  if (s_he) heb_text(ctx, he, GRect(x, y + (h - 14) / 2 + 1, w, 14), al);
  else lat_text(ctx, en, bold ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_14, GRect(x, y + (h - 18) / 2 - 3, w, 18), al);
}
static void tcell2(GContext *ctx, int x, int y, int w, int h, const char *he, const char *en,
                   int m, int zid, int nzid) {
  static char tb[8];
  cell(ctx, x, y, w, h, false);
  ltxt(ctx, he, en, false, x + 3, y, w - 37, h, GTextAlignmentLeft);
  if (m < 0) put_str(tb, "--:--"); else fmt_hm(tb, m);
  lat_text(ctx, tb, FONT_KEY_GOTHIC_14_BOLD, GRect(x, y + (h - 18) / 2 - 3, w - 3, 18), GTextAlignmentRight);
  if (zid == nzid) graphics_fill_rect(ctx, GRect(x + 8, y + h - 2, w - 15, 1), 0, GCornerNone);
}
// Deux bougies rapprochees (entree de Chabbat / fete).
static void draw_candles_icon(GContext *ctx, int x, int y) {
  graphics_context_set_fill_color(ctx, C_TEXT);
  for (int k = 0; k < 2; k++) {
    graphics_fill_rect(ctx, GRect(x + k * 5, y + 4, 3, 8), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(x + k * 5 + 1, y + 1, 1, 2), 0, GCornerNone);
  }
}
// Bougie de Havdala tressee (sortie de Chabbat / fete).
static void draw_havdalah_icon(GContext *ctx, int x, int y) {
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(x, y + 4, 7, 9), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x, y + 1, 1, 3), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x + 3, y, 1, 4), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x + 6, y + 1, 1, 3), 0, GCornerNone);
  graphics_context_set_stroke_color(ctx, C_BG);
  graphics_draw_line(ctx, GPoint(x, y + 8), GPoint(x + 6, y + 5));
  graphics_draw_line(ctx, GPoint(x, y + 12), GPoint(x + 6, y + 9));
}

#if OPT_MOLAD
static void draw_crescent(GContext *ctx, int cx, int cy) {
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_circle(ctx, GPoint(cx, cy), 5);
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_circle(ctx, GPoint(cx + 3, cy), 5);
}
// Case "valeur" (a gauche) + case "libelle" (a droite) ; lbl_he/lbl_en = libelle, v = valeur.
static void info_row(GContext *ctx, int y, int h, int lw, const char *lbl_he, const char *lbl_en,
                     const char *month, bool moon, const char *v) {
  const int W = 144;
  cell(ctx, 0, y, W - lw, h, false);
  cell(ctx, W - lw, y, lw, h, false);
  lat_text(ctx, v, FONT_KEY_GOTHIC_14, GRect(2, y + (h - 18) / 2 - 3, W - lw - 4, 18), GTextAlignmentRight);
  if (s_he) {
    char *lh = s_p2;
    char *o = put_str(lh, lbl_he);
    *o++ = ' ';
    put_str(o, month);
    heb_text(ctx, lh, GRect(W - lw, y + (h - 14) / 2 + 1, lw, 14), GTextAlignmentCenter);
  } else if (moon) {
    draw_crescent(ctx, W - lw + 8, y + h / 2);
    lat_text(ctx, month, FONT_KEY_GOTHIC_14, GRect(W - lw + 15, y + (h - 18) / 2 - 3, lw - 16, 18), GTextAlignmentLeft);
  } else {
    char *le = s_p2;
    char *o = put_str(le, lbl_en);
    *o++ = ' ';
    put_str(o, month);
    lat_text(ctx, le, FONT_KEY_GOTHIC_14, GRect(W - lw, y + (h - 18) / 2 - 3, lw, 18), GTextAlignmentCenter);
  }
}

static void draw_molad_row(GContext *ctx, int y, int h, time_t now, int today_rd) {
  char *buf = s_mbuf;
  static const char *const DN[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    HDate cur = heb_from_rd(today_rd);
  int my = cur.year, mm = cur.month, mrd = 0;
  Molad ml = heb_molad(my, mm);
  for (int i = 0; i < 4; i++) {          // premier molad non encore passe (heure solaire de Jerusalem = UTC + 2h21)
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
  char *o = put_str(buf, DN[ml.day]);
  *o++ = ' ';
  o = put_dm(o, gd, gm);
  *o++ = ' ';
  o = put_int(o, ml.hour); *o++ = 'h'; o = put2(o, ml.min); *o++ = 'm'; o = put_int(o, ml.parts); put_str(o, "p");
  if (graphics_text_layout_get_content_size(buf, fonts_get_system_font(FONT_KEY_GOTHIC_14), GRect(0, 0, 400, 30),
        GTextOverflowModeWordWrap, GTextAlignmentLeft).w > 144 - 60 - 4) {   // trop large : sans le nom du jour
    o = put_dm(buf, gd, gm);
    *o++ = ' ';
    o = put_int(o, ml.hour); *o++ = 'h'; o = put2(o, ml.min); *o++ = 'm'; o = put_int(o, ml.parts); put_str(o, "p");
  }
  info_row(ctx, y, h, 60, "מולד", "Molad", s_he ? heb_month_text(my, mm, true) : heb_month_name(my, mm), true, buf);
}

static void draw_rc_row(GContext *ctx, int y, int h, int eff_rd) {
  char *buf = s_mbuf;
    HDate hd = heb_from_rd(eff_rd);
  int ty = hd.year, tm = hd.month;
  if (hd.day != 1 || hd.month == 7) {    // Rosh Hodesh en cours (30 ou 1er), sinon le prochain
    if (hd.month == 6) ty++;
    tm = heb_next_month(hd.year, hd.month);
  }
  int rd1 = heb_to_rd(ty, tm, 1);
  bool two = tm == 7 || heb_from_rd(rd1 - 1).day == 30;   // Rosh Hashana, ou mois plein : 2 jours
  int rda = (two && tm != 7) ? rd1 - 1 : rd1;
  int rdb = tm == 7 ? rd1 + 1 : rd1;                       // 2e jour
  int gy, em, ed, am, ad, bm, bd;
  rd_to_greg(rda - 1, &gy, &em, &ed);                      // soir (veille)
  rd_to_greg(rda, &gy, &am, &ad);
  rd_to_greg(rdb, &gy, &bm, &bd);
  char *o = put_dm(buf, ed, em);
  o = put_str(o, " eve,");
  if (am == em) o = put_int(o, ad); else o = put_dm(o, ad, am);
  if (two) { *o++ = ','; if (bm == am) o = put_int(o, bd); else o = put_dm(o, bd, bm); }
  *o = 0;
  const char *mon = tm == 7 ? "" : (s_he ? heb_month_text(ty, tm, true) : heb_month_name(ty, tm));
  if (tm == 7) info_row(ctx, y, h, 40, "ר״ה", "R.H.", "", false, buf);
  else info_row(ctx, y, h, 60, "ר״ח", "R.Ch.", mon, false, buf);
}
#endif  // OPT_MOLAD

#if OPT_FETE
// Famille de fetes : jours consecutifs d'une meme fete (pour la plage de dates).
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
static bool is_feast(HolidayId id) {
  return id == H_ROSH_HASHANA || id == H_YOM_KIPPUR || id == H_SUKKOT || id == H_SHEMINI_ATZERET ||
         id == H_CHANUKAH || id == H_TU_BISHVAT || id == H_PESACH || id == H_LAG_BAOMER ||
         id == H_SHAVUOT || id == H_PURIM ||
         id == H_TZOM_GEDALIA || id == H_ASARA_BETEVET || id == H_TZOM_TAMUZ ||
         id == H_TISHA_BEAV || id == H_TAANIT_ESTHER;
}
static int holiday_last(HolidayId id, int first_rd, bool il) {
  int fam = holiday_family(id, heb_from_rd(first_rd).month), last = first_rd, n;
  while (last - first_rd < 9 &&
         holiday_family(heb_holiday(last + 1, il, &n), heb_from_rd(last + 1).month) == fam) last++;
  return last;
}
static void draw_fete_row(GContext *ctx, int y, int h, int eff_rd, bool il) {
  char *nm = s_p2, *full = s_p2 + 32;
  cell(ctx, 0, y, 144, h, false);
  int n;
  HolidayId prev = heb_holiday(eff_rd - 10, il, &n), id = H_NONE;
  int frd = 0, last = 0;
  for (int r = eff_rd - 9; r <= eff_rd + 400; r++) {        // fete en cours, sinon la prochaine
    HolidayId c = heb_holiday(r, il, &n);
    if (c != prev && is_feast(c)) {
      int l = holiday_last(c, r, il);
      if (l >= eff_rd) { id = c; frd = r; last = l; break; }
    }
    prev = c;
  }
  if (id == H_NONE) return;
  const bool dawn = id == H_TZOM_GEDALIA || id == H_ASARA_BETEVET || id == H_TZOM_TAMUZ || id == H_TAANIT_ESTHER;
  int gy, m1, d1, m2, d2;
  rd_to_greg(dawn ? frd : frd - 1, &gy, &m1, &d1);
  rd_to_greg(last, &gy, &m2, &d2);
  heb_holiday_text(id, 0, heb_from_rd(frd).year, s_he, nm, 32);
  char *o = put_str(full, nm);
  *o++ = ' ';
  if (m1 == m2 && d1 == d2) o = put_dm(o, d1, m1);
  else if (m1 == m2) {
    if (month_first()) { o = put_int(o, m1); *o++ = '/'; o = put_int(o, d1); *o++ = '-'; o = put_int(o, d2); }
    else { o = put_int(o, d1); *o++ = '-'; o = put_int(o, d2); *o++ = '/'; o = put_int(o, m1); }
  } else { o = put_dm(o, d1, m1); *o++ = '-'; o = put_dm(o, d2, m2); }
  *o = 0;
  s_fg = C_TEXT;
  ltxt(ctx, full, full, false, 2, y, 140, h, GTextAlignmentCenter);
}
#endif  // OPT_FETE

static void draw_page_table(GContext *ctx, const Day *today, time_t now, int nowm) {
  const int W = 144, H = 168;
  const bool hav = ev_min(today, Z_HAVDALAH) >= 0, cdl = ev_min(today, Z_CANDLES) >= 0;
  const int rows = 5 + ((cdl || hav) ? 1 : 0);
  int info = 0;
#if OPT_MOLAD
  info += 2;
#endif
#if OPT_FETE
  info += 1;
#endif
  const int total = rows + info;
#define YR(i) ((i) * H / total)
  int nzid = -1;
  for (int i = 0; i < today->n; i++) if (today->ev[i].mins > nowm) { nzid = today->ev[i].zid; break; }
  if (nzid == Z_HAVDALAH) nzid = Z_TZEIT;
  const int tz = hav ? ev_min(today, Z_HAVDALAH) : ev_min(today, Z_TZEIT);
  const int hw = W / 2;
  int y, h;
  s_fg = C_TEXT;
  y = YR(0); h = YR(1) - y;
  tcell2(ctx, 0, y, hw, h, "עלות", "Alot", ev_min(today, Z_ALOT), Z_ALOT, nzid);
  tcell2(ctx, hw, y, W - hw, h, "נץ", "Netz", ev_min(today, Z_NETZ), Z_NETZ, nzid);
  y = YR(1); h = YR(2) - y;               // Chema : le mot une fois, puis MGA (מ) et GRA (ג)
  {
    const int w1 = W / 4, w2 = (W - w1) / 2;
    cell(ctx, 0, y, w1, h, false);
    ltxt(ctx, "שמע", "Shma", false, 2, y, w1 - 2, h, GTextAlignmentCenter);
    tcell2(ctx, w1, y, w2, h, "מ", "M", ev_min(today, Z_SHMA_MGA), Z_SHMA_MGA, nzid);
    tcell2(ctx, w1 + w2, y, W - w1 - w2, h, "ג", "G", ev_min(today, Z_SHMA_GRA), Z_SHMA_GRA, nzid);
  }
  y = YR(2); h = YR(3) - y;
  tcell2(ctx, 0, y, hw, h, "ס״ת", "end T", ev_min(today, Z_TEFILA), Z_TEFILA, nzid);
  tcell2(ctx, hw, y, W - hw, h, "חצות", "Chatz", ev_min(today, Z_CHATZOT), Z_CHATZOT, nzid);
  y = YR(3); h = YR(4) - y;
  tcell2(ctx, 0, y, hw, h, "מ״ג", "Min G", ev_min(today, Z_MINCHA), Z_MINCHA, nzid);
  tcell2(ctx, hw, y, W - hw, h, "פלג", "Plag", ev_min(today, Z_PLAG), Z_PLAG, nzid);
  y = YR(4); h = YR(5) - y;
  tcell2(ctx, 0, y, hw, h, "שק׳", "Shkia", ev_min(today, Z_SHKIA), Z_SHKIA, nzid);
  tcell2(ctx, hw, y, W - hw, h, "צאת", "Tzeit", tz, Z_TZEIT, nzid);
  if (cdl || hav) {   // bougies (entree) a gauche, bougie de Havdala tressee (sortie) a droite
    static char tb[8];
    y = YR(5); h = YR(6) - y;
    cell(ctx, 0, y, hw, h, false);
    cell(ctx, hw, y, W - hw, h, false);
    if (cdl) {
      draw_candles_icon(ctx, 8, y + (h - 12) / 2);
      fmt_hm(tb, ev_min(today, Z_CANDLES));
      lat_text(ctx, tb, FONT_KEY_GOTHIC_14_BOLD, GRect(0, y + (h - 18) / 2 - 3, hw - 3, 18), GTextAlignmentRight);
      if (nzid == Z_CANDLES) graphics_fill_rect(ctx, GRect(8, y + h - 2, hw - 15, 1), 0, GCornerNone);
    }
    if (hav) {
      draw_havdalah_icon(ctx, hw + 8, y + (h - 13) / 2);
      fmt_hm(tb, tz);
      lat_text(ctx, tb, FONT_KEY_GOTHIC_14_BOLD, GRect(hw, y + (h - 18) / 2 - 3, W - hw - 3, 18), GTextAlignmentRight);
    }
  }
  int k = rows; (void)k;
#if OPT_MOLAD
  { int y0 = YR(k), h0 = YR(k + 1) - y0; draw_molad_row(ctx, y0, h0, now, today->rd); k++; }
  { int y0 = YR(k), h0 = YR(k + 1) - y0; draw_rc_row(ctx, y0, h0, today->rd + ((ZL_VALID(today->z.tzeit) && nowm >= zm_rnd(today->z.tzeit, 2)) ? 1 : 0)); k++; }
#endif
#if OPT_FETE
  { int y0 = YR(k), h0 = YR(k + 1) - y0;
    draw_fete_row(ctx, y0, h0, today->rd + ((ZL_VALID(today->z.tzeit) && nowm >= zm_rnd(today->z.tzeit, 2)) ? 1 : 0), is_israel()); }
#endif
#undef YR
}
#endif  // OPT_PAGE_LISTE && OPT_TABLEAU

static void update_proc(Layer *layer, GContext *ctx) {
  s_fg = C_TEXT;
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, layer_get_bounds(layer), 0, GCornerNone);
  time_t now = time(NULL);
  static struct tm t;
  t = eff_tm(now);
  int off = eff_off(now);
  if (!s_ztzset && off == 0) {                           // emulateur : la montre ne connait pas son fuseau
    off = s_tzset ? s_tz : 0;                // 1) decalage envoye par le telephone
    if (off == 0) off = fallback_off(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);   // 2) deduit de la position
  }
  int nowm = t.tm_hour * 60 + t.tm_min;
  static Day today;
  const int dkey = (t.tm_year * 400 + t.tm_yday) * 2000 + off;   // calcul seulement si jour, fuseau ou reglages changent
  if (dkey != s_dkey) { s_dkey = dkey; build_day(&today, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, off); }
#if OPT_PAGE_LISTE && OPT_TABLEAU
  if (s_page == 1) { draw_page_table(ctx, &today, now, nowm); return; }
#elif OPT_PAGE_LISTE
  if (s_page == 1) { draw_page_list(ctx, &today, nowm); return; }
#endif
  draw_page_main(ctx, &today, now, nowm);
}

// ---------- Evenements ----------
static void mark_all(void) { if (s_layer) layer_mark_dirty(s_layer); }
// A chaque minute : relire l'etat Bluetooth (lecture legere) puis redessiner ;
// l'icone se met ainsi a jour meme si l'emulateur ou le telephone n'envoie pas l'evenement.
static void tick_handler(struct tm *t, TimeUnits u) { s_bt = connection_service_peek_pebble_app_connection(); mark_all(); }
static void battery_handler(BatteryChargeState st) { s_battery = st.charge_percent; s_charging = st.is_charging; mark_all(); }
static void bt_handler(bool connected) { s_bt = connected; mark_all(); }

#if OPT_PAGE_LISTE
static void back_to_main(void *data) { s_page_timer = NULL; s_page = 0; mark_all(); }
// Secouer la montre : ouvre la liste ; secouer a nouveau revient a la page principale.
static void tap_handler(AccelAxisType axis, int32_t direction) {
  static time_t last_s = 0;
  static uint16_t last_ms = 0;
  time_t now_s;
  uint16_t now_ms;
  time_ms(&now_s, &now_ms);
  long since = (long)(now_s - last_s) * 1000 + (int)now_ms - (int)last_ms;
  last_s = now_s;
  last_ms = now_ms;
  if (since >= 0 && since < 800) return;
  if (s_page_timer) { app_timer_cancel(s_page_timer); s_page_timer = NULL; }
  if (s_page == 0) { s_page = 1; s_page_timer = app_timer_register(10000, back_to_main, NULL); }
  else s_page = 0;
  mark_all();
}
#endif

static void apply_opts(int v) {
  s_zo.alot = v & 15;
  s_zo.tzeit = (v >> 4) & 15;
  s_zo.base = (v >> 8) & 15;
  s_zo.lehumra = (v >> 12) & 15;
  s_round = (v >> 16) & 15;
}
static void apply_fmt(int v) {
  s_fclock = v & 3;
  s_flz = (v >> 2) & 3;
  s_fdate = (v >> 4) & 3;
#if OPT_METEO
  s_ftemp = (v >> 6) & 3;
#endif
  s_inv = ((v >> 9) & 1) != 0;
  s_bgc = s_inv ? GColorWhite : GColorBlack;
  s_fgc = s_inv ? GColorBlack : GColorWhite;
  if (s_win) window_set_background_color(s_win, s_bgc);
}

static void inbox_handler(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_LAT))) {
    s_lat = zl_deg4(t->value->int32);
    persist_write_int(PK_LAT, t->value->int32);
    persist_write_bool(PK_HAVE_LOC, true);
  }
  if ((t = dict_find(it, MESSAGE_KEY_LON))) { s_lon = zl_deg4(t->value->int32); persist_write_int(PK_LON, t->value->int32); }
  if ((t = dict_find(it, MESSAGE_KEY_CANDLE))) { s_candle_opt = t->value->int32; persist_write_int(PK_CANDLE, s_candle_opt); }
  if ((t = dict_find(it, MESSAGE_KEY_ISRAEL))) { s_israel_opt = t->value->int32; persist_write_int(PK_ISRAEL, s_israel_opt); }
  if ((t = dict_find(it, MESSAGE_KEY_TZOFF))) { s_tz = t->value->int32; s_tzset = true; persist_write_int(PK_TZ, s_tz); }
  if ((t = dict_find(it, MESSAGE_KEY_ZTZ))) { s_ztz = t->value->int32; s_ztzset = s_ztz != NO_ZONE; persist_write_int(PK_ZTZ, s_ztz); }
  if ((t = dict_find(it, MESSAGE_KEY_CITYNAME))) {
    strncpy(s_city, t->value->cstring, sizeof s_city - 1);
    s_city[sizeof s_city - 1] = 0;
    persist_write_string(PK_CITY, s_city);
  }
#if OPT_LIGNES
  if ((t = dict_find(it, MESSAGE_KEY_CELLCOL)) && t->length >= 5) {
    s_rm = 0;
    const uint8_t *cd = (const uint8_t *)t->value;   // octets du tableau
    for (int i = 0; i < 5; i++) s_rm |= (cd[i] & 3) << (2 * i);
    persist_write_int(PK_LBL, LBLSAVE);
  }
#endif
  if ((t = dict_find(it, MESSAGE_KEY_LBLPOS))) { s_lbl = t->value->int32 >= 0 && t->value->int32 <= 2 ? t->value->int32 : 0; persist_write_int(PK_LBL, LBLSAVE); }
  if ((t = dict_find(it, MESSAGE_KEY_BIGZ))) { s_bigz = t->value->int32 == 1; persist_write_int(PK_BIGZ, t->value->int32); }
  if ((t = dict_find(it, MESSAGE_KEY_FMT))) { apply_fmt(t->value->int32); persist_write_int(PK_FMT, t->value->int32); }
  if ((t = dict_find(it, MESSAGE_KEY_OPTS))) { apply_opts(t->value->int32); persist_write_int(PK_OPTS, t->value->int32); }
#if OPT_ANGLAIS
  if ((t = dict_find(it, MESSAGE_KEY_LANG))) { s_he = t->value->int32 != 1; persist_write_int(PK_LANG, t->value->int32); }
#endif
#if OPT_METEO
  if ((t = dict_find(it, MESSAGE_KEY_TEMP))) {
    Tuple *c = dict_find(it, MESSAGE_KEY_WCODE), *d = dict_find(it, MESSAGE_KEY_WDAY);
    s_temp = t->value->int32;
    if (s_temp > 99) s_temp = 99;
    if (s_temp < -99) s_temp = -99;
    s_wcat = c ? wx_cat(c->value->int32, !d || d->value->int32 != 0) : 2;
    s_wtime = (int)time(NULL);
    persist_write_int(PK_WX, (s_temp + 100) | (s_wcat << 8));
    persist_write_int(PK_WTIME, s_wtime);
  }
#endif
  s_dkey = -1;
  mark_all();
}

static void load_settings(void) {
  if (persist_exists(PK_TZ)) { s_tz = persist_read_int(PK_TZ); s_tzset = true; }
  if (persist_exists(PK_ZTZ)) { s_ztz = persist_read_int(PK_ZTZ); s_ztzset = s_ztz != NO_ZONE; }
  if (persist_exists(PK_CITY)) persist_read_string(PK_CITY, s_city, sizeof s_city);
  apply_fmt(persist_exists(PK_FMT) ? persist_read_int(PK_FMT) : 0);
  if (persist_exists(PK_LBL)) {
    const int v = persist_read_int(PK_LBL);
    s_lbl = (v & 3) == 1 ? 1 : (v & 3) == 2 ? 2 : 0;
#if OPT_LIGNES
    s_rm = v >> 2;
#endif
  }
  if (persist_exists(PK_BIGZ)) s_bigz = persist_read_int(PK_BIGZ) == 1;
  if (persist_exists(PK_OPTS)) apply_opts(persist_read_int(PK_OPTS));
#if OPT_ANGLAIS
  if (persist_exists(PK_LANG)) s_he = persist_read_int(PK_LANG) != 1;
#endif
  if (persist_exists(PK_LAT) && persist_exists(PK_LON)) {
    s_lat = zl_deg4(persist_read_int(PK_LAT));
    s_lon = zl_deg4(persist_read_int(PK_LON));
  }
#if OPT_METEO
  if (persist_exists(PK_WX)) {
    int v = persist_read_int(PK_WX);
    s_temp = (v & 255) - 100;
    s_wcat = (v >> 8) & 7;
    s_wtime = persist_exists(PK_WTIME) ? persist_read_int(PK_WTIME) : 0;   // valable 3 h apres la reception
  }
#endif
  if (persist_exists(PK_CANDLE)) s_candle_opt = persist_read_int(PK_CANDLE);
  if (persist_exists(PK_ISRAEL)) s_israel_opt = persist_read_int(PK_ISRAEL);
}

static void window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_layer, update_proc);
  layer_add_child(root, s_layer);
}
static void window_unload(Window *w) { layer_destroy(s_layer); s_layer = NULL; }

// Type de montre envoye au telephone au demarrage (1 = Aplite, 0 = autre) : la page de reglages
// sait ainsi quels reglages afficher, meme si le telephone ne peut pas lire le modele.
static void send_platform(void) {
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) == APP_MSG_OK) {
    dict_write_uint8(it, MESSAGE_KEY_PLAT, 1);
    app_message_outbox_send();
  }
}

static void init(void) {
  load_settings();
  s_fg = C_TEXT;
  s_win = window_create();
  window_set_background_color(s_win, C_BG);
  window_set_window_handlers(s_win, (WindowHandlers){ .load = window_load, .unload = window_unload });
  window_stack_push(s_win, true);
  BatteryChargeState bs = battery_state_service_peek();
  s_battery = bs.charge_percent;
  s_charging = bs.is_charging;
  s_bt = connection_service_peek_pebble_app_connection();
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
  connection_service_subscribe((ConnectionHandlers){ .pebble_app_connection_handler = bt_handler });
#if OPT_PAGE_LISTE
  accel_tap_service_subscribe(tap_handler);
#endif
  app_message_register_inbox_received(inbox_handler);
  app_message_open(96, 16);
  send_platform();
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
  connection_service_unsubscribe();
#if OPT_PAGE_LISTE
  accel_tap_service_unsubscribe();
#endif
  if (s_page_timer) app_timer_cancel(s_page_timer);
  window_destroy(s_win);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
#endif  // PBL_PLATFORM_APLITE
