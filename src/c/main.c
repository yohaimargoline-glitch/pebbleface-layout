#ifndef PBL_PLATFORM_APLITE   // Aplite : voir lite_main.c
// Zmanim Color - cadran Pebble d'horaires juifs, 100 % hors-ligne.
// Page 1 : date hebraique, heure, barre du jour (12 heures temporelles),
//          prochain horaire + compte a rebours, lune, batterie, Bluetooth.
// Page 2 (secouer / taper la montre) : liste complete des zmanim du jour.

#include <pebble.h>
#include <string.h>
#include "common.h"
#include "zl.h"       // calcul des zmanim en entiers (Q16), meme moteur sur toutes les plateformes
#include "hebrew.h"

// ---------- Cles de stockage persistant ----------
#define PK_HAVE_LOC 1
#define PK_LAT      2   // degres * 10000
#define PK_LON      3
#define PK_CANDLE   4   // 0 = auto
#define PK_ISRAEL   5   // 0 auto, 1 Israel, 2 diaspora
#define PK_CITY     7   // nom de la ville (chaine)
#define PK_TEMP     8   // meteo (recue du telephone)
#define PK_WCODE    9
#define PK_WTIME    10
#define PK_ZTZ      22   // decalage de la ville choisie (minutes)
#define PK_SLOTS    23   // disposition personnalisable (chaine "CODE:X:Y:W:H:STYLE,...", 220 car. max)
static int s_ztz = NO_ZONE;       // decalage de la ville choisie (minutes), envoye par le telephone : toute l'heure suit la ville
static bool s_ztzset = false;
static int eff_off(time_t now);
static struct tm eff_tm(time_t now);
#define PK_WDAY     11
#define PK_STYLE    12  // 0 quadrillage, 1 fonds colores
#define PK_BIGZ     13  // 0 titres au-dessus, 1 filigrane et grands chiffres
#define PK_PAT      17  // fonds colores : 0 photo, 1 automatique, 2 choisies
#define PK_CELLCOL  19  // couleur de fond de chaque case (mode fonds colores) : 40 octets, 0 = defaut
#define PK_LBL      18  // position des 3 lettres (mode simplifie + grands chiffres) : 0 cote, 1 au-dessus, 2 en dessous
#define PK_SLEEPG   21  // objectif de sommeil (demi-heures)
#define PK_FC       20  // previsions 7 jours (jour de reception + 7 x code/max/min)
#define PK_SIMPLE   16  // 0 mise en page complete, 1 simplifiee (sans molad / Rosh Hodesh / prochaine fete)
#define PK_FMT      15  // formats : horloge | zero<<2 | date<<4 | temperature<<6
#define PK_OPTS     14  // opinions packees : alot | tzeit<<4 | base<<8 | lehumra<<12 | arrondi<<16
#define PK_LANG     6   // 0 hebreu, 1 anglais

// ---------- Palette ----------
#define C_BG        PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack)
#define C_TEXT      GColorWhite
static bool s_w2 = false;   // page 2 : les caracteres habituellement bleus sont blancs
#define C_DIM       (s_w2 ? GColorWhite : PBL_IF_COLOR_ELSE(GColorPictonBlue, GColorLightGray))
#define C_BAND      PBL_IF_COLOR_ELSE(GColorBlueMoon, GColorWhite)
#define C_GOLD      PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite)
#define C_FAST      PBL_IF_COLOR_ELSE(GColorFolly, GColorWhite)
#define C_FEAST     PBL_IF_COLOR_ELSE(GColorVividViolet, GColorWhite)
#define C_RCHODESH  PBL_IF_COLOR_ELSE(GColorMediumAquamarine, GColorWhite)

// Interrupteur de diagnostic : mettre 0 pour desactiver la "prochaine fete".
#define ENABLE_NEXT_HOLIDAY 1

#define S(v) ((v) * b.size.h / 168)

// ---------- Etat ----------
typedef struct {
  int zid;       // Z_ALOT, Z_NETZ... (voir common.h)
  int mins;      // minutes depuis minuit
  GColor color;
} Ev;

#define MAX_EV 14

typedef struct {
  ZmLite z;
  int rd;
  int wd;
  Ev ev[MAX_EV];
  int n;
} Day;

static Window *s_win;
static Layer *s_layer;
static Layer *s_sidel;            // petit ecran rond (chalk) : lune, batterie, Bluetooth sur les cotes
// montres rondes (chalk, gabbro) : constante a la compilation, le code de l'autre forme n'est pas compile
#if defined(PBL_ROUND)
#define s_side true
static int s_lw = 144;            // largeur de la zone de dessin (144 chalk, 200 gabbro)
#else
#define s_side false
#endif
static int s_dkey = -1;           // jour (+ fuseau) des horaires deja calcules ; -1 = a recalculer
static void mark_all(void) {
  layer_mark_dirty(s_layer);
  if (s_sidel) layer_mark_dirty(s_sidel);
}
static AppTimer *s_page_timer;
static int s_page = 0;
static int s_battery = 100;
static bool s_charging = false;
static bool s_bt = true;

static int32_t s_lat = 2118386;   // Netanya par defaut (32.324 N), degres x 65536
static int32_t s_lon = 2284323;   // 34.856 E
static char s_city[28] = "";    // nom de la ville recu du telephone (vide = Netanya)
static int s_candle_opt = 0;
static int s_israel_opt = 0;
static int s_style = 0, s_cn = 0;
static int s_pat = 0;   // fonds colores : 0 motif de la photo, 1 automatique, 2 couleurs choisies
static ZmOpts s_zo;               // opinions halakhiques (0 = Rav Ovadia)
static int s_fclock = 0, s_flz = 0, s_fdate = 0, s_ftemp = 0;  // formats (0 = suivre la montre)
static int s_round = 0;           // arrondi : 0 selon l'horaire, 1 toujours inferieur, 2 toujours superieur, 3 au plus proche
static bool s_simple = false;     // mise en page simplifiee
static bool s_data = false;       // simplifiee, variante "data" (inspiree de DATALOAD), 144x168 seulement
static bool s_slot_test = false;  // prototype : disposition personnalisable (desactive par defaut, aucun impact)
static int s_lblpos = 0;          // position des 3 lettres : 0 cote, 1 au-dessus de l'heure, 2 en dessous
static bool s_bigz = false;       // horaires en grands chiffres, titres en filigrane
static GColor s_cellbg, s_force;
static bool s_forcing = false;
static unsigned char s_cc[40], s_row, s_rc;
#ifndef PBL_COLOR
static GRect s_wr[24];
static unsigned char s_nwr;
#endif   // couleur choisie par case : s_cc[ligne*4 + colonne]
#define ROW(n) (s_row = (n), s_rc = 0)
static bool s_he = true;          // affichage en hebreu (sinon anglais)
// Hebreu : toujours dessine pixel par pixel (hebglyph.c), sans fichier de police.
// s_font_he14 / s_font_he16 ne sont plus des polices : ce sont deux valeurs distinctes qui
// choisissent la taille du dessin (14 ou 16 pixels). Voir init().
static GFont s_font_he14, s_font_he16;
#define HF_DY 0                   // reglage fin de la hauteur des lettres dessinees (pixels)

// ---- Lettres dessinees : un petit bitmap par lettre, trace avec des rectangles.
static const HebFont *hf_for(GFont f) { return f == s_font_he16 ? &HEBF16 : &HEBF14; }

static int hf_find(const HebFont *hf, unsigned cp) {
  for (int i = 0; i < hf->n; i++) if (hf->cp[i] == cp) return i;
  return -1;
}

// Prochain caractere UTF-8 (hebreu = 2 octets, ASCII = 1 octet).
static unsigned hf_next(const char **p) {
  const unsigned char *s = (const unsigned char *)*p;
  unsigned cp;
  if (s[0] < 0x80) { cp = s[0]; *p += 1; }
  else if ((s[0] & 0xE0) == 0xC0 && s[1]) { cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F); *p += 2; }
  else { cp = '?'; *p += 1; }
  return cp;
}

// Largeur d'une chaine deja dans l'ordre visuel (de gauche a droite).
static int hf_width(const HebFont *hf, const char *vis) {
  int w = 0;
  while (*vis) {
    int i = hf_find(hf, hf_next(&vis));
    w += (i >= 0 ? hf->w[i] : 3) + 1;
  }
  return w > 0 ? w - 1 : 0;
}

static void hf_draw(GContext *ctx, const HebFont *hf, const char *vis, int x, int y, int maxx) {
  while (*vis) {
    int i = hf_find(hf, hf_next(&vis));
    if (i < 0) { x += 4; continue; }
    const int gw = hf->w[i];
    if (x + gw > maxx) break;
    unsigned rows[16];        // lignes du glyphe (14 ou 16 pixels)
    if (hf == &HEBF14) {      // taille 14 : lignes lues dans la ressource HEBF14
      unsigned char rb[14];
      resource_load_byte_range(resource_get_handle(RESOURCE_ID_HEBF14), i * 14, rb, 14);
      for (int r = 0; r < 14; r++) rows[r] = rb[r] | (gw > 8 ? (unsigned)HEBF14_HI[r] << 8 : 0);
    } else {
      for (int r = 0; r < hf->h; r++) rows[r] = hf->rows[i * hf->h + r];
    }
    for (int r = 0; r < hf->h; r++) {
      const unsigned m = rows[r];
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

// Largeur d'un texte, en hebreu (police ou lettres dessinees) ou en latin (Gothic).
static int str_width(const char *s, GFont hef, const char *latin_key) {
  if (s_he) {
    static char v[96];
    heb_visual(s, v, sizeof v);
    return hf_width(hf_for(hef), v);
  }
  return graphics_text_layout_get_content_size(s, fonts_get_system_font(latin_key), GRect(0, 0, 400, 30),
           GTextOverflowModeWordWrap, GTextAlignmentLeft).w;
}
static int s_temp = 0, s_wcode = -1, s_wday = 1, s_wtime = 0;   // meteo : derniere valeur recue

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

static bool is_jerusalem(void) {
  int32_t dl = s_lat - 2082734, dn = s_lon - 2308178;
  return (dl < 0 ? -dl : dl) < 19661 && (dn < 0 ? -dn : dn) < 19661;
}

static int candle_min(void) {
  if (s_candle_opt > 0) return s_candle_opt;
  return is_jerusalem() ? 40 : 20;   // Rav Ovadia : 40 a Jerusalem, 20 ailleurs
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
static bool use_fahrenheit(void) { return s_ftemp == 2 ? true : s_ftemp == 1 ? false : locale_us(); }

// Jour et mois dans l'ordre choisi (jour/mois ou mois/jour).
static void fmt_dm(char *b, size_t n, int d, int mo, char sep) {
  if (month_first()) snprintf(b, n, "%d%c%d", mo, sep, d);
  else snprintf(b, n, "%d%c%d", d, sep, mo);
}

// Heure : 24 h ou 12 h, avec ou sans zero initial.
static void fmt_clock(char *b, size_t n, int h, int mi) {
  bool is24 = use24();
  int hh = is24 ? h : (h % 12 == 0 ? 12 : h % 12);
  bool zero = s_flz == 1 || (s_flz == 0 && is24);
  snprintf(b, n, zero ? "%02d:%02d" : "%d:%02d", hh, mi);
}

static void fmt_hm(char *buf, size_t n, int m) {
  m = ((m % 1440) + 1440) % 1440;
  fmt_clock(buf, n, m / 60, m % 60);
}

// ---------- Construction de la journee ----------
static int zm_rnd(int32_t v, int mode) {
  if (s_round == 1) mode = 1;
  else if (s_round == 2) mode = 2;
  else if (s_round == 3) mode = 0;
  return mode == 1 ? (v >> 16) : mode == 2 ? ((v + 65535) >> 16) : ((v + 32768) >> 16);
}

static void add_ev(Day *d, int zid, int32_t val, int mode, GColor color) {
  if (!ZL_VALID(val) || d->n >= MAX_EV) return;
  int m = zm_rnd(val, mode);
  d->ev[d->n].zid = zid;
  d->ev[d->n].mins = m;
  d->ev[d->n].color = color;
  d->n++;
}

static void build_day(Day *d, int y, int m, int dd, int off) {
  d->n = 0;
  d->rd = greg_to_rd(y, m, dd);
  d->wd = rd_weekday(d->rd);
  zl_compute(y, m, dd, s_lat, s_lon, (int32_t)off * 65536, &s_zo, &d->z);
  ZmLite *z = &d->z;
  bool il = is_israel();

  // Bougies : vendredi, ou veille de fete (sauf samedi : on allume apres la sortie de Chabbat).
  // Havdala : samedi, ou fin de fete (sauf vendredi : la fete se prolonge en Chabbat).
  bool candle_day = (d->wd == 5) ||
                    (d->wd != 6 && !heb_is_yomtov(d->rd, il) && heb_is_yomtov(d->rd + 1, il));
  bool havdalah_day = (d->wd == 6) ||
                      (d->wd != 5 && heb_is_yomtov(d->rd, il) && !heb_is_yomtov(d->rd + 1, il));

  add_ev(d, Z_ALOT,     z->alot,          1, PBL_IF_COLOR_ELSE(GColorVividViolet, GColorWhite));
  add_ev(d, Z_NETZ,     z->netz,          1, PBL_IF_COLOR_ELSE(GColorOrange, GColorWhite));
  add_ev(d, Z_SHMA_MGA, z->shma_mga,      1, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite));
  add_ev(d, Z_SHMA_GRA, z->shma_sel,      1, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  add_ev(d, Z_TEFILA,   z->tefila_sel,    1, PBL_IF_COLOR_ELSE(GColorMelon, GColorWhite));
  add_ev(d, Z_CHATZOT,  z->chatzot,       1, PBL_IF_COLOR_ELSE(GColorSpringBud, GColorWhite));
  add_ev(d, Z_MINCHA,   z->mincha_gedola, 1, PBL_IF_COLOR_ELSE(GColorMediumAquamarine, GColorWhite));
  add_ev(d, Z_PLAG,     z->plag,          1, PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite));
  if (candle_day && ZL_VALID(z->shkia)) {
    add_ev(d, Z_CANDLES, z->shkia - candle_min() * 65536, 1, PBL_IF_COLOR_ELSE(GColorRajah, GColorWhite));
  }
  add_ev(d, Z_SHKIA,    z->shkia,         2, PBL_IF_COLOR_ELSE(GColorSunsetOrange, GColorWhite));
  add_ev(d, havdalah_day ? Z_HAVDALAH : Z_TZEIT, z->tzeit, 2,
         PBL_IF_COLOR_ELSE(GColorLiberty, GColorWhite));

  // tri par insertion (les bougies passent avant le coucher)
  for (int i = 1; i < d->n; i++) {
    Ev k = d->ev[i];
    int j = i - 1;
    while (j >= 0 && d->ev[j].mins > k.mins) { d->ev[j + 1] = d->ev[j]; j--; }
    d->ev[j + 1] = k;
  }
}

// ---------- Dessin ----------
// Police plus petite de la meme famille (NULL = deja la plus petite) ; dy = descente du texte.
static const char *smaller_font(const char *f, int *dy) {
  if (strcmp(f, FONT_KEY_GOTHIC_24_BOLD) == 0) { *dy = 3; return FONT_KEY_GOTHIC_18_BOLD; }
  if (strcmp(f, FONT_KEY_GOTHIC_18_BOLD) == 0) { *dy = 2; return FONT_KEY_GOTHIC_14_BOLD; }
  if (strcmp(f, FONT_KEY_GOTHIC_14_BOLD) == 0) { *dy = 0; return FONT_KEY_GOTHIC_14; }
  if (strcmp(f, FONT_KEY_GOTHIC_24) == 0) { *dy = 3; return FONT_KEY_GOTHIC_18; }
  if (strcmp(f, FONT_KEY_GOTHIC_18) == 0) { *dy = 2; return FONT_KEY_GOTHIC_14; }
  return NULL;
}

// Texte latin : si le texte est trop large pour son cadre, on passe a la police plus petite.
static void text(GContext *ctx, const char *s, const char *font, GRect r,
                 GTextAlignment al, GColor c) {
  const char *f = font, *nf;
  int dy = 0, d = 0;
  while ((nf = smaller_font(f, &d)) != NULL) {
    if (graphics_text_layout_get_content_size(s, fonts_get_system_font(f), GRect(0, 0, 400, 40),
          GTextOverflowModeWordWrap, GTextAlignmentLeft).w <= r.size.w) break;
    f = nf;
    dy += d;
  }
  r.origin.y += dy;
  graphics_context_set_text_color(ctx, c);
  graphics_draw_text(ctx, s, fonts_get_system_font(f), r,
                     GTextOverflowModeTrailingEllipsis, al, NULL);
}

// Texte localise : en hebreu (lettres dessinees), sinon police Gothic.
// Les firmwares recents rangent le texte RTL contre le bord droit quel que soit
// l'alignement demande ; on mesure donc la largeur reelle et on place nous-memes
// un cadre ajuste au texte, pour que le placement soit identique partout.
static void text_l(GContext *ctx, const char *logical, const char *gothic_key, GFont he_font,
                   GRect r, GTextAlignment al, GColor c) {
  if (!s_he) { text(ctx, logical, gothic_key, r, al, c); return; }
  static char vis[96];   // statique : evite de charger la pile (limitee sur Pebble Time)
  // Lettres dessinees : toujours dans l'ordre visuel, quel que soit le firmware.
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

static void draw_moon(GContext *ctx, int cx, int cy, int r, double phase) {
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_fill_circle(ctx, GPoint(cx, cy), r);
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorIcterine, GColorWhite));
  double c = l_cos(phase * 2.0 * 3.14159265358979);
  for (int y = -r; y <= r; y++) {
    double w = l_sqrt((double)(r * r - y * y));
    int xl, xr;
    if (phase < 0.5) { xl = (int)l_floor(w * c + 0.5); xr = (int)l_floor(w + 0.5); }   // croissante : eclairee a droite
    else             { xl = -(int)l_floor(w + 0.5);    xr = (int)l_floor(-w * c + 0.5); } // decroissante : a gauche
    if (xr >= xl) graphics_draw_line(ctx, GPoint(cx + xl, cy + y), GPoint(cx + xr, cy + y));
  }
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite));
  graphics_draw_circle(ctx, GPoint(cx, cy), r);
}

static void draw_battery(GContext *ctx, int x, int y) {
  GColor col = s_charging ? PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite)
             : s_battery > 30 ? PBL_IF_COLOR_ELSE(GColorMalachite, GColorWhite)
             : s_battery > 15 ? PBL_IF_COLOR_ELSE(GColorOrange, GColorWhite)
             : PBL_IF_COLOR_ELSE(GColorRed, GColorWhite);
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_rect(ctx, GRect(x, y, 18, 9));
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(x + 18, y + 2, 2, 5), 0, GCornerNone);
  int w = (s_battery * 14) / 100;
  if (w < 1) w = 1;
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_rect(ctx, GRect(x + 2, y + 2, w, 5), 0, GCornerNone);
}

typedef enum { DAY_NORMAL, DAY_SHABBAT, DAY_FAST, DAY_FEAST, DAY_RCHODESH } DayKind;

static DayKind classify(HolidayId id, int wd, bool yomtov) {
  if (id == H_TZOM_GEDALIA || id == H_ASARA_BETEVET || id == H_TZOM_TAMUZ ||
      id == H_TISHA_BEAV || id == H_TAANIT_ESTHER || id == H_YOM_KIPPUR) return DAY_FAST;
  if (wd == 6 || yomtov) return DAY_SHABBAT;
  if (id == H_ROSH_CHODESH) return DAY_RCHODESH;
  if (id == H_NONE || id == H_OMER) return DAY_NORMAL;
  return DAY_FEAST;
}

// ---------- Prochaine fete ----------
// Famille de fetes : jours consecutifs d'une meme fete (pour afficher la plage de dates).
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

typedef struct { HolidayId id; int rd; } NextHol;

static bool is_feast(HolidayId id) {
  return id == H_ROSH_HASHANA || id == H_YOM_KIPPUR || id == H_SUKKOT || id == H_SHEMINI_ATZERET ||
         id == H_CHANUKAH || id == H_TU_BISHVAT || id == H_PESACH || id == H_LAG_BAOMER ||
         id == H_SHAVUOT || id == H_PURIM ||
         id == H_TZOM_GEDALIA || id == H_ASARA_BETEVET || id == H_TZOM_TAMUZ ||
         id == H_TISHA_BEAV || id == H_TAANIT_ESTHER;      // jeunes inclus
}

// Dernier jour de la fete qui commence a first_rd.
static int holiday_last(HolidayId id, int first_rd, bool il) {
  int fam = holiday_family(id, heb_from_rd(first_rd).month), last = first_rd, n;
  while (last - first_rd < 9 &&
         holiday_family(heb_holiday(last + 1, il, &n), heb_from_rd(last + 1).month) == fam) last++;
  return last;
}

// Fete en cours, sinon la prochaine (premier jour seulement). Resultat mis en cache.
static const NextHol *next_holiday(int from_rd, bool il) {
  static NextHol nh;
  static int cached_from = -1;
  static bool cached_il = false;
  if (cached_from != from_rd || cached_il != il) {
    cached_from = from_rd;
    cached_il = il;
    nh.id = H_NONE;
    nh.rd = 0;
    int n;
    HolidayId prev = heb_holiday(from_rd - 10, il, &n);
    for (int r = from_rd - 9; r <= from_rd + 400; r++) {
      HolidayId id = heb_holiday(r, il, &n);
      if (id != prev && is_feast(id) && holiday_last(id, r, il) >= from_rd) { nh.id = id; nh.rd = r; break; }
      prev = id;
    }
  }
  return &nh;
}

// ---------- Icones soleil (18x12) : lever = fleche vers le haut, coucher = vers le bas ----------
static void draw_sun_icon(GContext *ctx, int x, int y, bool rising, GColor bg) {
  GColor col = PBL_IF_COLOR_ELSE(rising ? GColorChromeYellow : GColorSunsetOrange, GColorWhite);
  graphics_context_set_stroke_color(ctx, C_DIM);
  graphics_draw_line(ctx, GPoint(x, y + 9), GPoint(x + 12, y + 9));          // horizon
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_circle(ctx, GPoint(x + 6, y + 9), 4);
  graphics_context_set_fill_color(ctx, s_cellbg);
  graphics_fill_rect(ctx, GRect(x, y + 10, 13, 4), 0, GCornerNone);          // moitie sous l'horizon
  graphics_context_set_stroke_color(ctx, col);
  graphics_draw_line(ctx, GPoint(x + 6, y + 1), GPoint(x + 6, y + 3));       // rayons
  graphics_draw_line(ctx, GPoint(x + 1, y + 3), GPoint(x + 2, y + 4));
  graphics_draw_line(ctx, GPoint(x + 11, y + 3), GPoint(x + 10, y + 4));
  int ax = x + 16;                                                            // fleche
  if (rising) {
    graphics_draw_line(ctx, GPoint(ax, y + 10), GPoint(ax, y + 2));
    graphics_draw_line(ctx, GPoint(ax - 2, y + 4), GPoint(ax, y + 2));
    graphics_draw_line(ctx, GPoint(ax + 2, y + 4), GPoint(ax, y + 2));
  } else {
    graphics_draw_line(ctx, GPoint(ax, y + 2), GPoint(ax, y + 10));
    graphics_draw_line(ctx, GPoint(ax - 2, y + 8), GPoint(ax, y + 10));
    graphics_draw_line(ctx, GPoint(ax + 2, y + 8), GPoint(ax, y + 10));
  }
}

static void time_or_dash(char *buf, size_t n, int32_t v, int mode) {
  if (!ZL_VALID(v)) { snprintf(buf, n, "--:--"); return; }
  fmt_hm(buf, n, zm_rnd(v, mode));
}

// ---------- Grille du croquis (9 lignes de cellules) ----------
#define C_LINE PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite)

#ifdef PBL_COLOR
#define NB_MAX 32
#define RESET_NB() (s_nbn = 0)
static const GColor PAL[12] = { GColorOxfordBlue, GColorDarkGreen, GColorImperialPurple, GColorBulgarianRose,
                                GColorCobaltBlue, GColorDukeBlue, GColorMidnightGreen, GColorIndigo,
                                GColorDarkCandyAppleRed, GColorArmyGreen, GColorDarkGray, GColorBlack };
// motif de la photo : ligne*4 + colonne -> numero de couleur (1 a 12), 0 = rien
static const unsigned char IMG[40] = { 0, 0, 0, 0,  3, 2, 3, 0,  2, 6, 2, 0,  5, 4, 5, 0,  2, 1, 0, 0,
                                       1, 3, 0, 0,  4, 2, 6, 4,  9, 5, 9, 0,  4, 0, 0, 0,  1, 2, 3, 0 };
// niveaux R, G, B (0 a 2) de chaque couleur de PAL
static const unsigned char LVL[12][3] = { {0,0,1}, {0,1,0}, {1,0,1}, {1,0,0}, {0,1,2}, {0,0,2},
                                          {0,1,1}, {1,0,2}, {2,0,0}, {1,1,0}, {1,1,1}, {0,0,0} };
static GRect s_nbr[NB_MAX];
static unsigned char s_nbk[NB_MAX];
static int s_nbn = 0;

static bool rect_touch(GRect a, GRect b) {   // partage un bord (pas seulement un coin)
  const int ax2 = a.origin.x + a.size.w, ay2 = a.origin.y + a.size.h;
  const int bx2 = b.origin.x + b.size.w, by2 = b.origin.y + b.size.h;
  const int hx = (ax2 < bx2 ? ax2 : bx2) - (a.origin.x > b.origin.x ? a.origin.x : b.origin.x);
  const int vy = (ay2 < by2 ? ay2 : by2) - (a.origin.y > b.origin.y ? a.origin.y : b.origin.y);
  return (vy > 0 && (ax2 == b.origin.x || bx2 == a.origin.x)) ||
         (hx > 0 && (ay2 == b.origin.y || by2 == a.origin.y));
}
static bool col_near(int a, int b) {   // une seule marche d'ecart sur un canal : quasi identique
  int s = 0;
  for (int i = 0; i < 3; i++) { const int d = LVL[a][i] - LVL[b][i]; s += d * d; }
  return s <= 1;
}
static int pal_index(GColor c) {
  for (int k = 0; k < 12; k++) if (gcolor_equal(c, PAL[k])) return k;
  return 0;
}
// automatique : la premiere couleur qui ne touche par un bord aucune case voisine deja dessinee
// (ni la meme couleur, ni une couleur quasi identique). Une case dessinee plus tard se verifie elle-meme.
static int auto_pick(GRect r) {
  for (int k = 0; k < 12; k++) {
    bool ok = true;
    for (int i = 0; i < s_nbn && ok; i++) {
      if (!rect_touch(r, s_nbr[i])) continue;
      if (s_nbk[i] == k || col_near(k, s_nbk[i])) ok = false;
    }
    if (ok) return k;
  }
  return 0;
}
static void note_cell(GRect r, GColor c) {
  if (s_nbn < NB_MAX) { s_nbr[s_nbn] = r; s_nbk[s_nbn] = (unsigned char)pal_index(c); s_nbn++; }
}
#else
#define RESET_NB() ((void)0)
#endif

static void cell(GContext *ctx, int x, int y, int w, int h, GColor bg) {
  static const GColor TONE[4] = {
    PBL_IF_COLOR_ELSE(GColorOxfordBlue, GColorBlack), PBL_IF_COLOR_ELSE(GColorDarkGreen, GColorBlack),
    PBL_IF_COLOR_ELSE(GColorImperialPurple, GColorBlack), PBL_IF_COLOR_ELSE(GColorBulgarianRose, GColorBlack)
  };
  if (s_style == 1 && gcolor_equal(bg, C_BG)) {
    GColor tn = TONE[s_cn++ & 3]; bg = s_forcing ? s_force : tn;
    const unsigned char c = s_row < 10 ? s_cc[s_row * 4 + (s_rc++ & 3)] : 0;   // seulement la page 1
#ifdef PBL_COLOR
    const GRect r = GRect(x, y, w, h);
    const int ii = s_row < 10 ? s_row * 4 + ((s_rc - 1) & 3) : -1;   // meme case que la couleur choisie
    if (c >= 1 && c <= 12) bg = PAL[c - 1];                                        // couleur choisie
    else if (!s_forcing && s_pat == 0 && ii >= 0 && IMG[ii]) bg = PAL[IMG[ii] - 1]; // motif de la photo
    else if (!s_forcing && s_pat == 1) bg = PAL[auto_pick(r)];                     // automatique
    if (s_pat == 1) note_cell(r, bg);
#else
    if (c == 2 && s_nwr < 24) s_wr[s_nwr++] = GRect(x, y, w, h);   // case blanche : inversion a la fin de la page
#endif
  }
  s_cellbg = bg;
  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, GRect(x, y, w, h), 0, GCornerNone);
  if (s_style == 1) return;
  graphics_context_set_stroke_color(ctx, C_LINE);
  graphics_draw_rect(ctx, GRect(x, y, w + 1, h + 1));
}

// ---------- Icone meteo (boite ~19x13), dessinee avec des primitives ----------
static void wx_cloud(GContext *ctx, int x, int y) {
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_circle(ctx, GPoint(x + 5, y + 8), 3);
  graphics_fill_circle(ctx, GPoint(x + 9, y + 6), 4);
  graphics_fill_circle(ctx, GPoint(x + 14, y + 8), 3);
  graphics_fill_rect(ctx, GRect(x + 5, y + 8, 10, 3), 0, GCornerNone);
}

static void draw_wx(GContext *ctx, int x, int y, int code, bool day) {
  GColor sun = day ? PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite)
                   : PBL_IF_COLOR_ELSE(GColorPictonBlue, GColorWhite);
  GColor blue = PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite);
  if (code <= 2) {                                   // ciel clair / peu nuageux
    int sx = code == 0 ? x + 9 : x + 6, sy = code == 0 ? y + 6 : y + 4;
    graphics_context_set_fill_color(ctx, sun);
    graphics_fill_circle(ctx, GPoint(sx, sy), 4);
    if (code == 0 && day) {
      graphics_context_set_stroke_color(ctx, sun);
      graphics_draw_line(ctx, GPoint(sx, sy - 6), GPoint(sx, sy - 5));
      graphics_draw_line(ctx, GPoint(sx, sy + 5), GPoint(sx, sy + 6));
      graphics_draw_line(ctx, GPoint(sx - 6, sy), GPoint(sx - 5, sy));
      graphics_draw_line(ctx, GPoint(sx + 5, sy), GPoint(sx + 6, sy));
    }
    if (code != 0) wx_cloud(ctx, x + 3, y + 2);
    return;
  }
  wx_cloud(ctx, x, y);
  graphics_context_set_stroke_color(ctx, blue);
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {          // pluie
    graphics_draw_line(ctx, GPoint(x + 6, y + 11), GPoint(x + 5, y + 13));
    graphics_draw_line(ctx, GPoint(x + 10, y + 11), GPoint(x + 9, y + 13));
    graphics_draw_line(ctx, GPoint(x + 14, y + 11), GPoint(x + 13, y + 13));
  } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {    // neige
    graphics_draw_pixel(ctx, GPoint(x + 6, y + 12));
    graphics_draw_pixel(ctx, GPoint(x + 10, y + 13));
    graphics_draw_pixel(ctx, GPoint(x + 14, y + 12));
  } else if (code >= 95) {                                                 // orage
    graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite));
    graphics_draw_line(ctx, GPoint(x + 10, y + 10), GPoint(x + 8, y + 12));
    graphics_draw_line(ctx, GPoint(x + 8, y + 12), GPoint(x + 11, y + 12));
    graphics_draw_line(ctx, GPoint(x + 11, y + 12), GPoint(x + 9, y + 14));
  }
}

// Chiffres hauts et etroits, dessines avec des rectangles (aucune police a charger).
static void __attribute__((noinline)) tall_time(GContext *ctx, const char *s, int x, int y,
                                                int dw, int h, int th) {
  // segments : 1 haut, 2 haut-droit, 4 bas-droit, 8 bas, 16 bas-gauche, 32 haut-gauche, 64 milieu
  static const unsigned char SEG[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
  const int mid = (h - th) / 2;
#define BAR(bx, by, bw, bh) graphics_fill_rect(ctx, GRect(x + (bx), y + (by), (bw), (bh)), 0, GCornerNone)
  for (; *s; s++) {
    if (*s == ':') {
      BAR(0, h / 3 - 1, th, th);
      BAR(0, 2 * h / 3 - 1, th, th);
      x += th + 2;
      continue;
    }
    if (*s == '.') { BAR(0, h - th, th, th); x += th + 1; continue; }   // coordonnees GPS
    if (*s == '1') {                       // le 1 suit la regle des autres chiffres : montant colle a droite, drapeau en haut a gauche, pas de pied
      const int fl = (th < 2 && dw >= 5) ? 2 : th;
      BAR(dw - th, 0, th, h);
      BAR(dw - th - fl, 0, fl, th);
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

// Titres miniatures (5 x 6 pixels), dessines point par point. Chaque mot est donne dans
// l'ordre visuel (de gauche a droite).
// Lettres hebraiques miniatures : certaines (ב ג ז י ך ם מ ן נ ס ף פ ץ צ ק) reprennent les dessins de la police
// libre "Matrix Sans" (Copyright 2026 The Matrix Sans Project Authors, https://github.com/FriedOrange/MatrixSans,
// licence SIL Open Font License 1.1, https://scripts.sil.org/OFL), adaptes en 5 x 6 / 7 pixels.
enum { L_SAMEKH, L_TAV, L_SHIN, L_YOD, L_QOF, L_RESH, L_AYIN, L_GERSH,
       L_A, L_D, L_E, L_F, L_I, L_L, L_N, L_O, L_T, L_S, L_SP,
       L_ALEF, L_BET, L_GIMEL, L_DALET, L_HE, L_VAV, L_MEMF, L_MEM, L_LAMED, L_PE, L_TSADI, L_GERESH, L_M, L_U, L_W, L_H, L_R,
       L_ZAYIN, L_CHET, L_TET, L_KAF, L_KAFF, L_NUN, L_NUNF, L_PEF, L_TSADIF };
static const struct { unsigned char w, row[7]; } TINY[] = {
  {5, {30, 9, 17, 17, 17, 14, 0}},   // samekh
  {5, {31, 9, 9, 9, 9, 25, 0}},   // tav
  {5, {21, 21, 21, 21, 21, 31, 0}},   // shin
  {2, {3, 1, 1, 0, 0, 0, 0}},   // yod
  {5, {31, 1, 17, 18, 20, 20, 16}},   // qof
  {5, {30, 1, 1, 1, 1, 1, 0}},   // resh
  {5, {17, 17, 17, 10, 6, 28, 0}},   // ayin
  {3, { 5,  5,  0,  0,  0,  0}},     // gershayim
  {3, { 0,  2,  5,  7,  5,  5}},     // A
  {3, { 0,  6,  5,  5,  5,  6}},     // D
  {3, { 0,  7,  4,  6,  4,  7}},     // E
  {3, { 0,  7,  4,  6,  4,  4}},     // F
  {3, { 0,  7,  2,  2,  2,  7}},     // I
  {3, { 0,  4,  4,  4,  4,  7}},     // L
  {3, { 0,  5,  7,  7,  5,  5}},     // N
  {3, { 0,  2,  5,  5,  5,  2}},     // O
  {3, { 0,  7,  2,  2,  2,  2}},     // T
  {3, { 0,  3,  4,  2,  1,  6}},     // S
  {2, { 0,  0,  0,  0,  0,  0}},     // espace
  {5, {17, 18, 6, 12, 9, 17, 0}},   // alef
  {5, {30, 2, 2, 2, 2, 31, 0}},   // bet
  {4, {6, 1, 1, 3, 5, 9, 0}},   // gimel
  {5, {31, 2, 2, 2, 2, 2, 0}},   // dalet
  {5, {31, 1, 17, 17, 17, 17, 0}},   // he
  {2, {3, 1, 1, 1, 1, 1, 0}},   // vav
  {5, {30, 17, 17, 17, 17, 31, 0}},   // mem finale
  {5, {22, 9, 17, 17, 17, 23, 0}},   // mem
  {4, {8, 15, 1, 3, 14, 8, 0}},   // lamed
  {5, {30, 17, 25, 1, 1, 30, 0}},   // pe
  {5, {17, 17, 10, 4, 2, 31, 0}},   // tsadi
  {2, { 1,  1,  0,  0,  0,  0}},     // geresh
  {5, { 0, 17, 27, 21, 17, 17}},     // M
  {3, { 0,  5,  5,  5,  5,  7}},     // U
  {5, { 0, 17, 17, 21, 27, 17}},     // W
  {3, { 0,  5,  5,  7,  5,  5}},     // H
  {3, { 0,  6,  5,  6,  5,  5}},     // R
  {3, {7, 2, 4, 2, 2, 2, 0}},   // zayin
  {5, {31, 17, 17, 17, 17, 17, 0}},   // chet
  {5, {23, 17, 17, 17, 17, 31, 0}},   // tet
  {5, {31, 1, 1, 1, 1, 31, 0}},   // kaf
  {5, {30, 1, 1, 1, 1, 1, 1}},   // kaf finale
  {3, {6, 1, 1, 1, 1, 7, 0}},   // nun
  {1, {1, 1, 1, 1, 1, 1, 1}},   // nun finale
  {5, {30, 17, 25, 1, 1, 1, 1}},   // pe finale
  {5, {17, 9, 10, 12, 8, 8, 8}},   // tsadi finale
};

typedef struct { unsigned char n, g[8]; } TinyWord;
static const TinyWord W_ST    = {3, {L_TAV, L_GERSH, L_SAMEKH}};             // ס״ת
static const TinyWord W_SS    = {3, {L_SHIN, L_GERSH, L_SAMEKH}};            // ס״ש
static const TinyWord W_YAKIR = {4, {L_RESH, L_YOD, L_QOF, L_YOD}};          // יקיר
static const TinyWord W_AS    = {3, {L_SHIN, L_GERSH, L_AYIN}};              // ע״ש

static const TinyWord W_ENDT    = {5, {L_E, L_N, L_D, L_SP, L_T}};              // end T
static const TinyWord W_ENDS    = {5, {L_E, L_N, L_D, L_SP, L_S}};              // end S
static const TinyWord W_TEFILIN = {7, {L_T, L_E, L_F, L_I, L_L, L_I, L_N}};     // TEFILIN
static const TinyWord W_ALOT    = {4, {L_A, L_L, L_O, L_T}};                    // ALOT

static void __attribute__((noinline)) tiny_word(GContext *ctx, const TinyWord *t,
                                                int cx, int y, int k) {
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

// Cellule "grands chiffres" : heure haute en haut, titre miniature dessous.
static void bcell(GContext *ctx, int x, int y, int w, int h, const TinyWord *t, const char *tb, int k) {
  cell(ctx, x, y, w, h, C_BG);
  const bool large = w >= 46;                // Emery / Gabbro
  const int th = large ? 3 : 2, dw = large ? 9 : 6;   // k : echelle des titres, commune aux 4 cases
  // heure en haut, titre miniature colle au bas de la cellule
  const int ty = y + 2, wy = y + h - 1 - 6 * k, dh = wy - 1 - ty;
  graphics_context_set_fill_color(ctx, C_DIM);
  tiny_word(ctx, t, x + w / 2, wy, k);
  int tw = -1;
  for (const char *c = tb; *c; c++) tw += (*c == ':') ? th + 2 : dw + 1;
  graphics_context_set_fill_color(ctx, C_TEXT);
  tall_time(ctx, tb, x + (w - tw + 1) / 2, ty, dw, dh, th);
}

// Cellule a deux lignes : nom de l'horaire en haut, heure en bas.
static void zcell(GContext *ctx, int x, int y, int w, int h, const char *he, const char *en,
                  int32_t v, int mode, const char *fn, GFont hef, int fh, int hh) {
  static char tb[8];
  time_or_dash(tb, sizeof tb, v, mode);
  cell(ctx, x, y, w, h, C_BG);
  if (s_he) text_l(ctx, he, fn, hef, GRect(x, y - 4, w, hh + 4), GTextAlignmentCenter, C_DIM);
  else text(ctx, en, fn, GRect(x, y - 3, w, fh + 4), GTextAlignmentCenter, C_DIM);
  text(ctx, tb, fn, GRect(x, y + h / 2 - 2, w, fh + 4), GTextAlignmentCenter, C_TEXT);
}

// Cellule "etiquette" (hebreu ou anglais).
static void lcell(GContext *ctx, int x, int y, int w, int h, const char *he, const char *en,
                  const char *fn, GFont hef, int fh, int hh, GColor c) {
  cell(ctx, x, y, w, h, C_BG);
  if (s_he) text_l(ctx, he, fn, hef, GRect(x, y + (h - hh) / 2 - 2, w, hh + 4), GTextAlignmentCenter, c);
  else text(ctx, en, fn, GRect(x, y + (h - fh) / 2 - 2, w, fh + 4), GTextAlignmentCenter, c);
}

// Cellule de valeur (texte latin / chiffres).
static void vcell(GContext *ctx, int x, int y, int w, int h, const char *s, const char *fn,
                  int fh, GTextAlignment al, GColor c) {
  cell(ctx, x, y, w, h, C_BG);
  text(ctx, s, fn, GRect(x + 2, y + (h - fh) / 2 - 2, w - 4, fh + 4), al, c);
}

// Cellule d'une ligne : heure + lettre (hebreu : heure a gauche, lettre a droite).
static void tcell(GContext *ctx, int x, int y, int w, int h, const char *he, const char *en,
                  int32_t v, int mode, const char *fn, GFont hef, int fh, int hh) {
  static char tb[8];
  const int lw = 12;
  cell(ctx, x, y, w, h, C_BG);
  time_or_dash(tb, sizeof tb, v, mode);
  if (s_he) {
    text(ctx, tb, fn, GRect(x, y + (h - fh) / 2 - 2, w - lw, fh + 4), GTextAlignmentRight, C_TEXT);
    text_l(ctx, he, fn, hef, GRect(x + w - lw, y + (h - hh) / 2 - 2, lw, hh + 4), GTextAlignmentCenter, C_DIM);
  } else {
    text(ctx, en, fn, GRect(x, y + (h - fh) / 2 - 2, lw, fh + 4), GTextAlignmentCenter, C_DIM);
    text(ctx, tb, fn, GRect(x + lw, y + (h - fh) / 2 - 2, w - lw, fh + 4), GTextAlignmentLeft, C_TEXT);
  }
}

// Ligne 5 : prochain molad. Ligne 6 : Rosh 'Hodech.
// Croissant de lune (ouvert a droite), dans la couleur du fond de la cellule.
static void draw_crescent(GContext *ctx, int cx, int cy, int r, GColor col) {
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_circle(ctx, GPoint(cx, cy), r);
  graphics_context_set_fill_color(ctx, s_cellbg);
  graphics_fill_circle(ctx, GPoint(cx + r / 2 + 1, cy - 1), r - 1);
}

static void __attribute__((noinline)) draw_molad(GContext *ctx, const int *ry, int W, time_t now,
    int today_rd, const char *fn, const char *fb, GFont hef, int fh, int hh) {
  static char buf[64];
    static const char *const FR[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    int y = ry[4], h = ry[5] - y, lw = W * 60 / 144;

    // premier molad non encore passe (heure solaire de Jerusalem = UTC + 2h21)
    HDate cur = heb_from_rd(today_rd);
    int my = cur.year, mm = cur.month, mrd = 0;
    Molad ml = heb_molad(my, mm);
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
    static char lh[40], le[40];
    snprintf(lh, sizeof lh, "מולד %s", heb_month_text(my, mm, true));
    snprintf(le, sizeof le, "Molad %s", heb_month_name(my, mm));
    s_forcing = true; s_force = PBL_IF_COLOR_ELSE(GColorDarkGreen, GColorBlack);
    if (s_he) {
      lcell(ctx, W - lw, y, lw, h, lh, le, fb, hef, fh, hh, C_DIM);
    } else {   // anglais : croissant de lune a la place du mot Molad
      cell(ctx, W - lw, y, lw, h, C_BG);
      draw_crescent(ctx, W - lw + 8, y + h / 2, 5, PBL_IF_COLOR_ELSE(GColorIcterine, GColorWhite));
      text(ctx, heb_month_name(my, mm), fb, GRect(W - lw + 15, y + (h - fh) / 2 - 2, lw - 16, fh + 4),
           GTextAlignmentLeft, C_DIM);
    }
    static char dmb[12];
    fmt_dm(dmb, sizeof dmb, gd, gm, '/');
    snprintf(buf, sizeof buf, "%s %s %dh%02dm%dp", FR[ml.day], dmb, ml.hour, ml.min, ml.parts);
    const char *vf = fn;
    if (graphics_text_layout_get_content_size(buf, fonts_get_system_font(vf), GRect(0, 0, 400, 30),
          GTextOverflowModeWordWrap, GTextAlignmentLeft).w > W - lw - 4) vf = FONT_KEY_GOTHIC_14;
    if (graphics_text_layout_get_content_size(buf, fonts_get_system_font(vf), GRect(0, 0, 400, 30),
          GTextOverflowModeWordWrap, GTextAlignmentLeft).w > W - lw - 4)
      snprintf(buf, sizeof buf, "%s %dh%02dm%dp", dmb, ml.hour, ml.min, ml.parts);
    vcell(ctx, 0, y, W - lw, h, buf, vf, fh, GTextAlignmentRight, C_TEXT);
}

static void __attribute__((noinline)) draw_rosh_chodesh(GContext *ctx, const int *ry, int W,
    HDate hd, const char *fn, const char *fb, GFont hef, int fh, int hh) {
  static char buf[64], lh[40], le[40];
  const char *vf;
  int y, h, gy, lw = W * 60 / 144;

    // Rosh 'Hodech : en cours (30 ou 1er), sinon le prochain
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
    s_force = PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack);
    y = ry[5]; h = ry[6] - y;
    int rd1 = heb_to_rd(ty, tm, 1);
    bool two = tm == 7 || heb_from_rd(rd1 - 1).day == 30;   // Rosh Hashana, ou mois plein : 2 jours
    int rda = (two && tm != 7) ? rd1 - 1 : rd1;
    int rdb = tm == 7 ? rd1 + 1 : rd1;                      // 2e jour
    int em, ed, am, ad, bm, bd;
    rd_to_greg(rda - 1, &gy, &em, &ed);                     // soir (veille)
    rd_to_greg(rda, &gy, &am, &ad);
    rd_to_greg(rdb, &gy, &bm, &bd);
    static char d1[12], d2[12], de[12];
    if (am == em) snprintf(d1, sizeof d1, "%d", ad);
    else fmt_dm(d1, sizeof d1, ad, am, '/');
    if (bm == am) snprintf(d2, sizeof d2, "%d", bd);
    else fmt_dm(d2, sizeof d2, bd, bm, '/');
    fmt_dm(de, sizeof de, ed, em, '/');
    if (two) snprintf(buf, sizeof buf, "%s eve,%s,%s", de, d1, d2);
    else snprintf(buf, sizeof buf, "%s eve,%s", de, d1);
    // Le libelle (R.Ch. + mois) prend la place dont il a besoin, tant qu'il en reste pour la valeur.
    {
      const int lbw = str_width(s_he ? lh : le, hef, fb) + 6;
      const int vw = graphics_text_layout_get_content_size(buf, fonts_get_system_font(fn),
          GRect(0, 0, 400, 30), GTextOverflowModeWordWrap, GTextAlignmentLeft).w + 4;
      if (lbw > lw) lw = (W - lbw >= vw) ? lbw : (W - vw > lw ? W - vw : lw);
    }
    lcell(ctx, W - lw, y, lw, h, lh, le, fb, hef, fh, hh, PBL_IF_COLOR_ELSE(GColorRajah, GColorWhite));
    vf = fn;
    if (graphics_text_layout_get_content_size(buf, fonts_get_system_font(vf), GRect(0, 0, 400, 30),
          GTextOverflowModeWordWrap, GTextAlignmentLeft).w > W - lw - 4) vf = FONT_KEY_GOTHIC_14;
    vcell(ctx, 0, y, W - lw, h, buf, vf, fh, GTextAlignmentRight, C_TEXT);
}

// Valeurs communes aux sections. Chaque ligne du cadran est dessinee par sa propre
// fonction : la pile (tres limitee sur Pebble Time) ne porte qu'une section a la fois.
static struct {
  int W, H, fh, hh, today_rd, nowm, off, eff_rd, eff_wd, ry[11];
  bool big, il, chag;
  const ZmLite *z;
  const char *fn, *fb;
  GFont hef;
  time_t now;
  HDate hd;
  GColor band, band_txt;
} s_g;
static struct tm lt;
static char buf[64];
static char pn1[40], pnc[40], pnb[40];

static void __attribute__((noinline)) prepare(Layer *layer, const Day *today,
                                              time_t now, int nowm, int off) {
  GRect b = layer_get_bounds(layer);
  s_g.W = b.size.w;
  s_g.H = b.size.h;
  const bool big = s_g.big = b.size.h >= 200;
  const bool il = s_g.il = is_israel();
  const ZmLite *z = s_g.z = &today->z;
  s_g.fn = big ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14;
  s_g.fb = big ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;
  s_g.hef = big ? s_font_he16 : s_font_he14;
  s_g.fh = big ? 18 : 14;
  s_g.hh = big ? 20 : 17;
  s_g.today_rd = today->rd;
  s_g.now = now;
  s_g.nowm = nowm;
  s_g.off = off;
  lt = eff_tm(now);

  // La date hebraique change a la sortie des etoiles.
  bool night = ZL_VALID(z->tzeit) && nowm >= zm_rnd(z->tzeit, 2);
  int eff_rd = s_g.today_rd + (night ? 1 : 0);
  int eff_wd = rd_weekday(eff_rd);
  HDate hd = heb_from_rd(eff_rd);
  int hol_num = 0;
  HolidayId hol_id = heb_holiday(eff_rd, il, &hol_num);
  DayKind kind = classify(hol_id, eff_wd, heb_is_yomtov(eff_rd, il));
  GColor band = kind == DAY_SHABBAT ? C_GOLD : kind == DAY_FAST ? C_FAST :
                kind == DAY_FEAST ? C_FEAST : kind == DAY_RCHODESH ? C_RCHODESH : C_BAND;
  GColor band_txt = (kind == DAY_SHABBAT || kind == DAY_RCHODESH)
                      ? GColorBlack : PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack);

  s_g.eff_rd = eff_rd;
  s_g.eff_wd = eff_wd;
  s_g.hd = hd;
  s_g.band = band;
  s_g.band_txt = band_txt;
  // hauteurs des 9 lignes (base 168 px)
  // grands chiffres : 1 pixel repris a chacun des deux bandeaux du haut, 2 a la ligne de l'heure
  // (heure collee au cadre, parasha resserree), rendus a la ligne צ פ מ
  static const unsigned char RHT_STD[10] = {13, 13, 40, 14, 12, 12, 24, 13, 14, 13};
  static const unsigned char RHT_BIG[10] = {12, 12, 38, 14, 12, 12, 26, 15, 14, 13};
  const unsigned char *RHT = s_bigz ? RHT_BIG : RHT_STD;
  unsigned char rh[10];
  for (int i = 0; i < 10; i++) rh[i] = RHT[i];
  if (s_simple) {   // simplifiee : molad, Rosh Hodesh et prochaine fete disparaissent, leur place va aux cases d'horaires
    const int fr = rh[4] + rh[5] + rh[8];
    rh[4] = rh[5] = rh[8] = 0;
    const int tot = rh[6] + rh[7] + fr;   // 4 cases des horaires un peu plus basses, 3 cases de la ligne suivante un peu plus hautes
    rh[6] = tot / 2;
    rh[7] = tot - tot / 2;
  }
  if (s_side) { rh[0] += 2; rh[1] -= 2; }   // ecrans ronds : 1re ligne plus haute, 2e plus basse
  s_g.ry[0] = 0;
  for (int i = 0; i < 10; i++) s_g.ry[i + 1] = s_g.ry[i] + rh[i] * s_g.H / 168;
  s_g.ry[10] = s_g.H;
  // Paracha de la semaine (petit ecran : un Chabbat de fete, la paracha passe en bas)
  static int pkey = -1;   // parasha : recalculee seulement si le jour, le pays ou la langue changent
  if (pkey != eff_rd * 4 + il * 2 + s_he) {
    pkey = eff_rd * 4 + il * 2 + s_he;
    s_g.chag = parasha_week(eff_rd + (6 - eff_wd), il, s_he, pn1, pnc, pnb, sizeof pn1);
  }
}

static void __attribute__((noinline)) sec_date_hebraique(GContext *ctx) {
  const GColor band = s_g.band, band_txt = s_g.band_txt;
  const int W = s_g.W;
  const char *fb = s_g.fb;
  GFont hef = s_g.hef;
  const int hh = s_g.hh;
  const HDate hd = s_g.hd;
  const int *ry = s_g.ry;
  // 1. bandeau : date hebraique
  // Petit ecran rond (chalk) : cette ligne est la 2e (plus large dans le cercle) ; la ligne
  // jour/date, plus courte, passe en haut.
  const int ya = s_side ? ry[1] : ry[0], yb = s_side ? ry[2] : ry[1];
  cell(ctx, 0, ya, W, yb - ya, band);
  heb_date_string(hd, s_he, buf, sizeof buf);
  if (s_side) {
    // Dans le cercle, la ligne n'a que ~110 pixels en haut : si le texte est trop large
    // (mois long, annee, anglais), on retire l'annee.
    if (str_width(buf, hef, fb) > W * 108 / 144) {
      static char gd[16], gy[8];
      if (s_he) {
        heb_gematria(hd.day, gd, sizeof gd);
        heb_gematria(hd.year % 10, gy, sizeof gy);   // repli : juste le chiffre des unites de l'annee (ex. ז), pas l'annee en entier
        snprintf(buf, sizeof buf, "%s %s %s", gd, heb_month_text(hd.year, hd.month, true), gy);
      } else {
        snprintf(buf, sizeof buf, "%d %s", hd.day, heb_month_name(hd.year, hd.month));
      }
    }
  }
  text_l(ctx, buf, fb, hef, GRect(0, ya + (yb - ya - hh) / 2 - 2, W, hh + 4),
         GTextAlignmentCenter, band_txt);
}

static void __attribute__((noinline)) sec_jour(GContext *ctx) {
  const int W = s_g.W;
  const char *fb = s_g.fb;
  GFont hef = s_g.hef;
  const int fh = s_g.fh;
  const int hh = s_g.hh;
  const int eff_wd = s_g.eff_wd;
  const int *ry = s_g.ry;
  ROW(1);
  // 2. jour (3 lettres) | date | jour hebreu
  {
    static const char *const DOW3[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    int y = s_side ? ry[0] : ry[1], h = (s_side ? ry[1] : ry[2]) - y, w3 = W / 3;
    // chalk : trois cases resserrees au centre, pour rester dans le cercle
    const int xa = s_side ? W * 26 / 144 : 0, xb = s_side ? W * 54 / 144 : w3,
              xc = s_side ? W * 92 / 144 : 2 * w3, xd = s_side ? W * 118 / 144 : W;
    vcell(ctx, xa, y, xb - xa, h, DOW3[lt.tm_wday % 7], fb, fh, GTextAlignmentCenter, C_TEXT);
    fmt_dm(buf, sizeof buf, lt.tm_mday, lt.tm_mon + 1, '.');
    vcell(ctx, xb, y, xc - xb, h, buf, fb, fh, GTextAlignmentCenter, C_TEXT);
    if (s_he) {
      static char g[8];
      if (eff_wd == 6) snprintf(buf, sizeof buf, "שבת");
      else { heb_gematria(eff_wd + 1, g, sizeof g); snprintf(buf, sizeof buf, "%s", g); }
    } else {
      snprintf(buf, sizeof buf, "%d", eff_wd + 1);
    }
    cell(ctx, xc, y, xd - xc, h, C_BG);
    text_l(ctx, buf, fb, hef, GRect(xc, y + (h - hh) / 2 - 2, xd - xc, hh + 4),
           GTextAlignmentCenter, eff_wd >= 5 ? PBL_IF_COLOR_ELSE(GColorRajah, GColorWhite) : C_DIM);
  }
}

// Chiffres hauts a l'interieur d'une cellule (memes chiffres que la ligne des zmanim).
static void __attribute__((noinline)) tall_in(GContext *ctx, const char *tb, int cx, int ty, int dh) {
  const bool large = s_g.W >= 180;           // Emery / Gabbro
  const int th = large ? 3 : 2, dw = large ? 9 : 6;
  int tw = -1;
  for (const char *c = tb; *c; c++) tw += (*c == ':') ? th + 2 : dw + 1;
  graphics_context_set_fill_color(ctx, C_TEXT);
  tall_time(ctx, tb, cx - tw / 2, ty, dw, dh, th);
}

// Ligne צ | פ | מ en grands chiffres : heure haute a gauche, lettre a droite.
// he3 (mode simplifie, hebreu) : nom de 3 caracteres ecrit en colonne si la case est assez haute.
static void __attribute__((noinline)) tbcell(GContext *ctx, int x, int y, int w, int h,
                                             const char *he, const char *en, int32_t v, int mode,
                                             const char *he3) {
  static char tb[8];
  const int lw = 12, hh = s_g.hh;
  cell(ctx, x, y, w, h, C_BG);
  time_or_dash(tb, sizeof tb, v, mode);
  // Nom de 3 lettres (simplifie + hebreu) : au-dessus ou en dessous de l'heure (reglage), si la case est assez haute.
  if (he3 && s_he && s_lblpos != 0 && h >= 28) {
    const int lh = 12;                                         // hauteur de la ligne du nom
    const bool above = s_lblpos == 1;
    tall_in(ctx, tb, x + w / 2, above ? y + lh + 1 : y + 2, h - lh - 3);
    const int cy = above ? y + lh / 2 + 1 : y + h - lh / 2 - 1;
    text_l(ctx, he3, s_g.fn, s_g.hef, GRect(x, cy - hh / 2 - 2, w, hh + 4), GTextAlignmentCenter, C_DIM);
    return;
  }
  tall_in(ctx, tb, x + (w - lw) / 2, y + 2, h - 3);
  if (he3 && s_he && h >= 30) {                                // sur le cote : trois lettres en colonne
    int step = (h - 2) / 3;
    if (step > 14) step = 14;
    const int y0 = y + (h - 3 * step) / 2;
    for (int i = 0; i < 3; i++) {
      char ch[3] = { he3[2 * i], he3[2 * i + 1], 0 };          // une lettre hebraique = 2 octets UTF-8
      const int yc = y0 + i * step + step / 2;                 // centre de la lettre
      text_l(ctx, ch, s_g.fn, s_g.hef, GRect(x + w - lw, yc - hh / 2 - 2, lw, hh + 4),
             GTextAlignmentCenter, C_DIM);
    }
    return;
  }
  text_l(ctx, s_he ? he : en, s_g.fn, s_g.hef, GRect(x + w - lw, y + (h - hh) / 2 - 2, lw, hh + 4),
         GTextAlignmentCenter, C_DIM);
}

static void __attribute__((noinline)) sec_heure(GContext *ctx) {
  const int W = s_g.W;
  const bool big = s_g.big;
  const ZmLite *z = s_g.z;
  const char *fn = s_g.fn;
  GFont hef = s_g.hef;
  const int fh = s_g.fh;
  const int hh = s_g.hh;
  const bool chag = s_g.chag;
  const int *ry = s_g.ry;
  const bool bz = s_bigz;
  ROW(2);
  // 3. lever | heure | coucher
  {
    int y = ry[2], h = ry[3] - y, sw = W * 34 / 144, bh = big ? 36 : 28;
    cell(ctx, 0, y, sw, h, C_BG);
    draw_sun_icon(ctx, (sw - 19) / 2, y + 2, true, C_BG);
    time_or_dash(buf, sizeof buf, z->netz, 1);
    if (bz) tall_in(ctx, buf, sw / 2, y + 16, h - 19);
    else text(ctx, buf, fn, GRect(0, y + (big ? 22 : 14), sw, fh + 4), GTextAlignmentCenter, C_TEXT);

    cell(ctx, sw, y, W - 2 * sw, h, C_BG);
    fmt_clock(buf, sizeof buf, lt.tm_hour, lt.tm_min);
    // Chabbat de fete sur grand ecran : heure plus petite, puis fete et paracha
    bool two = chag && big;
    const char *tf = two || !big ? FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM : FONT_KEY_LECO_36_BOLD_NUMBERS;
    text(ctx, buf, tf, GRect(sw, y - (big ? 6 : 5) - (bz ? 1 : 0), W - 2 * sw, bh + 6), GTextAlignmentCenter, C_TEXT);
    GColor pc = PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite);
    if (two) {
      text_l(ctx, pn1, FONT_KEY_GOTHIC_14, s_font_he14, GRect(sw - 4, y + h - 31, W - 2 * sw + 8, 18),
             GTextAlignmentCenter, pc);
      text_l(ctx, pnc, FONT_KEY_GOTHIC_14, s_font_he14, GRect(sw - 4, y + h - 17, W - 2 * sw + 8, 18),
             GTextAlignmentCenter, pc);
    } else {
      text_l(ctx, pn1, fn, hef, GRect(sw - 4, y + h - hh - 3, W - 2 * sw + 8, hh + 4),
             GTextAlignmentCenter, pc);
    }

    cell(ctx, W - sw, y, sw, h, C_BG);
    draw_sun_icon(ctx, W - sw + (sw - 19) / 2, y + 2, false, C_BG);
    time_or_dash(buf, sizeof buf, z->shkia, 2);
    if (bz) tall_in(ctx, buf, W - sw / 2, y + 16, h - 19);
    else text(ctx, buf, fn, GRect(W - sw, y + (big ? 22 : 14), sw, fh + 4), GTextAlignmentCenter, C_TEXT);
  }
}

static void __attribute__((noinline)) sec_meteo(GContext *ctx) {
  const int W = s_g.W;
  const char *fn = s_g.fn;
  const char *fb = s_g.fb;
  GFont hef = s_g.hef;
  const int fh = s_g.fh;
  const int hh = s_g.hh;
  const time_t now = s_g.now;
  const int *ry = s_g.ry;
  ROW(3);
  // 4. meteo | ville | temperature
  {
    int y = ry[3], h = ry[4] - y, sw = W * 34 / 144;
    bool wok = s_wcode >= 0 && (int)now - s_wtime < 3 * 3600;
    cell(ctx, 0, y, sw, h, C_BG);
    cell(ctx, sw, y, W - 2 * sw, h, C_BG);
    cell(ctx, W - sw, y, sw, h, C_BG);
    if (wok) {
      draw_wx(ctx, (sw - 19) / 2, y + (h - 13) / 2, s_wcode, s_wday != 0);
      snprintf(buf, sizeof buf, "%d°", use_fahrenheit() ? (s_temp * 9 + (s_temp < 0 ? -2 : 2)) / 5 + 32 : s_temp);
    } else {
      snprintf(buf, sizeof buf, "--");
    }
    text(ctx, buf, fb, GRect(W - sw, y + (h - fh) / 2 - 2, sw, fh + 4), GTextAlignmentCenter, C_TEXT);
    const char *city = s_city[0] ? s_city : (s_he ? "נתניה" : "Netanya");
    GRect cr = GRect(sw, y + (h - hh) / 2 - 2, W - 2 * sw, hh + 4);
    if (s_he && (unsigned char)city[0] >= 0x80) text_l(ctx, city, fn, hef, cr, GTextAlignmentCenter, C_DIM);
    else text(ctx, city, fn, GRect(sw, y + (h - fh) / 2 - 2, W - 2 * sw, fh + 4), GTextAlignmentCenter, C_DIM);
  }
}

static void __attribute__((noinline)) sec_molad(GContext *ctx) {
  const int W = s_g.W;
  const char *fn = s_g.fn;
  const char *fb = s_g.fb;
  GFont hef = s_g.hef;
  const int fh = s_g.fh;
  const int hh = s_g.hh;
  const int today_rd = s_g.today_rd;
  const time_t now = s_g.now;
  const HDate hd = s_g.hd;
  const int *ry = s_g.ry;
  // 5-6. molad et Rosh 'Hodech (fonctions a part pour menager la pile)
  ROW(4);
  draw_molad(ctx, ry, W, now, today_rd, fn, fb, hef, fh, hh);
  ROW(5);
  draw_rosh_chodesh(ctx, ry, W, hd, fn, fb, hef, fh, hh);
}

static void __attribute__((noinline)) sec_zmanim(GContext *ctx) {
  const int W = s_g.W;
  const ZmLite *z = s_g.z;
  const char *fn = s_g.fn;
  GFont hef = s_g.hef;
  const int fh = s_g.fh;
  const int hh = s_g.hh;
  const int *ry = s_g.ry;
  ROW(6);
  // 7. ס״ת | ס״ש | תפילין | ע״ש   (de gauche a droite)
  {
    int y = ry[6], h = ry[7] - y, cw = W / 4;
    if (s_bigz) {
      const int32_t v[4] = {z->tefila_sel, z->shma_sel, z->misheyakir, z->alot};
      static const TinyWord *const TH[4] = {&W_ST, &W_SS, &W_YAKIR, &W_AS};
      static const TinyWord *const TE[4] = {&W_ENDT, &W_ENDS, &W_TEFILIN, &W_ALOT};
      const TinyWord *const *t = s_he ? TH : TE;
      // echelle des titres : la meme pour les 4 cases (sinon les chiffres n'ont pas la meme hauteur)
      int k = cw >= 46 ? 2 : 1;
      for (int i = 0; i < 4; i++) {
        int ww = -1;
        for (int j = 0; j < t[i]->n; j++) ww += TINY[t[i]->g[j]].w + 1;
        if (ww * k > cw - 2) k = 1;
      }
      static char tb[8];
      for (int i = 0; i < 4; i++) {
        time_or_dash(tb, sizeof tb, v[i], i == 2 ? 2 : 1);
        bcell(ctx, i * cw, y, i == 3 ? W - 3 * cw : cw, h, t[i], tb, k);
      }
      return;
    }
    zcell(ctx, 0, y, cw, h, "ס״ת", "end T", z->tefila_sel, 1, fn, hef, fh, hh);
    zcell(ctx, cw, y, cw, h, "ס״ש", "end S", z->shma_sel, 1, fn, hef, fh, hh);
    zcell(ctx, 2 * cw, y, cw, h, "יקיר", "Tefilin", z->misheyakir, 2, fn, hef, fh, hh);
    zcell(ctx, 3 * cw, y, W - 3 * cw, h, "ע״ש", "Alot", z->alot, 1, fn, hef, fh, hh);
  }
}

// Mode simplifie, chiffres normaux : nom en hebreu au-dessus (1), en dessous (2) ou sur le cote (0) de l'heure,
// selon le reglage. En anglais, ou si la case est trop basse : nom complet au-dessus, comme avant.
static void __attribute__((noinline)) zlabel(GContext *ctx, int x, int y, int w, int h, const char *he, const char *en,
                                             int32_t v, int mode, const char *fn, GFont hef, int fh, int hh) {
  if (!s_he || h < 30 || s_lblpos == 1) { zcell(ctx, x, y, w, h, he, en, v, mode, fn, hef, fh, hh); return; }
  static char tb[8];
  const int lw = 12;
  time_or_dash(tb, sizeof tb, v, mode);
  cell(ctx, x, y, w, h, C_BG);
  if (s_lblpos == 2) {   // nom en dessous de l'heure
    text(ctx, tb, fn, GRect(x, y - 3, w, fh + 4), GTextAlignmentCenter, C_TEXT);
    text_l(ctx, he, fn, hef, GRect(x, y + h - hh - 2, w, hh + 4), GTextAlignmentCenter, C_DIM);
    return;
  }
  // nom sur le cote : trois lettres en colonne a droite de l'heure
  int step = (h - 2) / 3;
  if (step > 14) step = 14;
  const int y0 = y + (h - 3 * step) / 2;
  text(ctx, tb, fn, GRect(x, y + (h - fh) / 2 - 2, w - lw, fh + 4), GTextAlignmentCenter, C_TEXT);
  for (int i = 0; i < 3; i++) {
    char ch[3] = { he[2 * i], he[2 * i + 1], 0 };   // une lettre hebraique = 2 octets UTF-8
    const int yc = y0 + i * step + step / 2;
    text_l(ctx, ch, fn, hef, GRect(x + w - lw, yc - hh / 2 - 2, lw, hh + 4), GTextAlignmentCenter, C_DIM);
  }
}

static void __attribute__((noinline)) sec_zmanim_soir(GContext *ctx) {
  const int W = s_g.W;
  const ZmLite *z = s_g.z;
  const char *fn = s_g.fn;
  GFont hef = s_g.hef;
  const int fh = s_g.fh;
  const int hh = s_g.hh;
  const int *ry = s_g.ry;
  ROW(7);
  // 8. צ | פ | מ : une seule ligne (heure + lettre)
  {
    int y = ry[7], h = ry[8] - y, cw = W / 3;
    s_forcing = true; s_force = GColorBlack;
    if (s_bigz) {
      tbcell(ctx, 0, y, cw, h, "צ", "T", z->tzeit, 2, s_simple ? "צאת" : NULL);
      tbcell(ctx, cw, y, cw, h, "פ", "P", z->plag, 1, s_simple ? "פלג" : NULL);
      tbcell(ctx, 2 * cw, y, W - 2 * cw, h, "מ", "M", z->mincha_gedola, 1, s_simple ? "מ״ג" : NULL);
      return;
    }
    if (s_simple) {   // simplifiee : cases hautes, nom de l'horaire selon le reglage (3 lettres en hebreu)
      zlabel(ctx, 0, y, cw, h, "צאת", "Tzeit", z->tzeit, 2, fn, hef, fh, hh);
      zlabel(ctx, cw, y, cw, h, "פלג", "Plag", z->plag, 1, fn, hef, fh, hh);
      zlabel(ctx, 2 * cw, y, W - 2 * cw, h, "מ״ג", "Mincha", z->mincha_gedola, 1, fn, hef, fh, hh);
      return;
    }
    tcell(ctx, 0, y, cw, h, "צ", "T", z->tzeit, 2, fn, hef, fh, hh);
    tcell(ctx, cw, y, cw, h, "פ", "P", z->plag, 1, fn, hef, fh, hh);
    tcell(ctx, 2 * cw, y, W - 2 * cw, h, "מ", "M", z->mincha_gedola, 1, fn, hef, fh, hh);
  }
}

static void __attribute__((noinline)) sec_fete(GContext *ctx) {
  const int W = s_g.W;
  const bool il = s_g.il;
  const char *fn = s_g.fn;
  GFont hef = s_g.hef;
  const int hh = s_g.hh;
  const int eff_rd = s_g.eff_rd;
  const int *ry = s_g.ry;
  ROW(8);
  // 9. prochaine fete (ou jeune), texte complet : nom, jour hebraique, mois, date gregorienne
  {
    int y = ry[8], h = ry[9] - y;
    cell(ctx, 0, y, W, h, C_BG);
#if ENABLE_NEXT_HOLIDAY
    const NextHol *nh = next_holiday(eff_rd, il);
    if (nh->id != H_NONE) {
      HDate fd = heb_from_rd(nh->rd);
      bool dawn = nh->id == H_TZOM_GEDALIA || nh->id == H_ASARA_BETEVET ||
                  nh->id == H_TZOM_TAMUZ || nh->id == H_TAANIT_ESTHER;
      // plage : de la veille au soir (jeune mineur : a l'aube) jusqu'au dernier jour de la fete
      int last = holiday_last(nh->id, nh->rd, il);
      int gy, m1, d1, m2, d2;
      rd_to_greg(dawn ? nh->rd : nh->rd - 1, &gy, &m1, &d1);
      rd_to_greg(last, &gy, &m2, &d2);
      static char nm[32], rg[24], full[64];
      {
        static char ra[10], rb[10];
        fmt_dm(ra, sizeof ra, d1, m1, '/');
        fmt_dm(rb, sizeof rb, d2, m2, '/');
        if (m1 == m2 && d1 == d2) snprintf(rg, sizeof rg, "%s", ra);
        else if (m1 == m2) {
          if (month_first()) snprintf(rg, sizeof rg, "%d/%d-%d", m1, d1, d2);
          else snprintf(rg, sizeof rg, "%d-%d/%d", d1, d2, m1);
        } else snprintf(rg, sizeof rg, "%s-%s", ra, rb);
      }
      heb_holiday_text(nh->id, 0, fd.year, s_he, nm, sizeof nm);
      snprintf(full, sizeof full, "%s %d %s %s", nm, fd.day, heb_month_text(fd.year, fd.month, s_he), rg);
      if (str_width(full, hef, fn) > W - 4)
        snprintf(full, sizeof full, "%s %s", nm, rg);
      text_l(ctx, full, fn, hef, GRect(2, y + (h - hh) / 2 - 2, W - 4, hh + 4),
             GTextAlignmentCenter, PBL_IF_COLOR_ELSE(GColorRajah, GColorWhite));
    }
#endif
  }
}

static void __attribute__((noinline)) sec_bas(GContext *ctx) {
  const int W = s_g.W;
  const bool big = s_g.big;
  const char *fn = s_g.fn;
  GFont hef = s_g.hef;
  const int hh = s_g.hh;
  const int nowm = s_g.nowm;
  const int off = s_g.off;
  const bool chag = s_g.chag;
  const int *ry = s_g.ry;
  ROW(9);
  // 10. lune | parasha du prochain Chabbat | batterie + Bluetooth
  {
    int y = ry[9], h = ry[10] - y, mw = W * 20 / 144, bw = W * 34 / 144;
    if (s_side) { mw = 0; bw = 0; }   // lune, batterie et Bluetooth sont sur les cotes de l'ecran
    cell(ctx, 0, y, mw, h, C_BG);
    cell(ctx, mw, y, W - mw - bw, h, C_BG);
    cell(ctx, W - bw, y, bw, h, C_BG);
    double jd = greg_to_rd(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday) + 1721424.5
                + (nowm - off) / 1440.0;
    if (!s_side) {
      draw_moon(ctx, mw / 2, y + h / 2, big ? 8 : 6, moon_phase(jd));
      draw_battery(ctx, W - bw + 3, y + (h - 9) / 2);
      graphics_context_set_fill_color(ctx, s_bt ? PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite)
                                                : PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
      graphics_fill_circle(ctx, GPoint(W - 7, y + h / 2), 3);
    }
    text_l(ctx, chag && !big ? pnc : pnb, fn, hef, GRect(mw + 2, y + (h - hh) / 2 - 2, W - mw - bw - 4, hh + 4),
           GTextAlignmentCenter, PBL_IF_COLOR_ELSE(GColorChromeYellow, GColorWhite));
  }
}

// Petit trait "prochain horaire" (1 pixel) sur le cadre de la case x,y,w,h.
static void nx_line(GContext *ctx, int x, int y, int w, int h) {
#if defined(PBL_COLOR)
  // couleur : trait dore pose sur le cadre
  graphics_context_set_fill_color(ctx, C_GOLD);
  graphics_fill_rect(ctx, GRect(x + 3, y + h, w - 5, 1), 0, GCornerNone);
#else
  // noir et blanc : un trait blanc sur le cadre blanc ne se verrait pas. On efface le cadre sous
  // le trait (petit vide noir) et on dessine le trait juste au-dessus.
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, GRect(x + 3, y + h, w - 5, 1), 0, GCornerNone);
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(x + 3, y + h - 1, w - 5, 1), 0, GCornerNone);
#endif
}

// Trait sur le cadre, sous l'heure du prochain horaire parmi les 7 cases (sans rien deplacer).
static void __attribute__((noinline)) mark_next_zman(GContext *ctx) {
  const ZmLite *z = s_g.z;
  const int W = s_g.W, nowm = s_g.nowm, *ry = s_g.ry;
  const int m[7] = {zm_rnd(z->tefila_sel, 1), zm_rnd(z->shma_sel, 1), zm_rnd(z->misheyakir, 2),
                    zm_rnd(z->alot, 1), zm_rnd(z->tzeit, 2), zm_rnd(z->plag, 1), zm_rnd(z->mincha_gedola, 1)};
  const int32_t v[7] = {z->tefila_sel, z->shma_sel, z->misheyakir, z->alot, z->tzeit, z->plag, z->mincha_gedola};
  int nx = -1;
  for (int i = 0; i < 7; i++) if (ZL_VALID(v[i]) && m[i] > nowm && (nx < 0 || m[i] < m[nx])) nx = i;
  if (nx < 0) return;
  int x, y, w, h;
  if (nx < 4) {
    const int cw = W / 4;
    x = nx * cw; w = nx == 3 ? W - 3 * cw : cw; y = ry[6]; h = ry[7] - ry[6];
  } else {
    const int cw = W / 3;
    x = (nx - 4) * cw; w = nx == 6 ? W - 2 * cw : cw; y = ry[7]; h = ry[8] - ry[7];
  }
  nx_line(ctx, x, y, w, h);
}

#ifndef PBL_COLOR
// Montres noir et blanc : les cases choisies "blanches" sont dessinees noires puis inversees (fond blanc, texte noir).
static void invert_white_cells(GContext *ctx) {
  if (!s_nwr) return;
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  if (!fb) return;
  uint8_t *d = gbitmap_get_data(fb);
  const int bpr = gbitmap_get_bytes_per_row(fb);
  const GRect fr = gbitmap_get_bounds(fb);
  for (int i = 0; i < s_nwr; i++) {
    const GRect r = s_wr[i];
    for (int y = r.origin.y; y < r.origin.y + r.size.h && y < fr.size.h; y++)
      for (int x = r.origin.x; x < r.origin.x + r.size.w && x < fr.size.w; x++)
        d[y * bpr + x / 8] ^= (uint8_t)(1 << (x % 8));
  }
  graphics_release_frame_buffer(ctx, fb);
}
#endif

// ---------- Layout "data" : mode simplifie, inspire de la watchface DATALOAD ----------
// Toutes les montres sauf aplite. Coordonnees de base 144x168, mises a l'echelle (DX, DY) pour emery / gabbro.
// Rectangulaires : barre du haut, 2 bandes de 3 colonnes, heure, horaires, meteo 7 jours.
// Rondes (chalk, gabbro) : heure et rangees du bas remontees, le reste autour (marges, bas du cercle).
// Chiffres : tall_time. Titres : lettres miniatures. Aucune police ajoutee.
#define C_LBL  PBL_IF_COLOR_ELSE(GColorCeleste, GColorWhite)
#define C_RULE PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorWhite)
static struct { int rd; signed char d[21]; } s_fc;   // previsions : par jour code, max, min
static int s_sleepg = 16;                            // objectif de sommeil, en demi-heures (16 = 8 h)
static int dvw = 144, dvh = 168;
static char dvb[48];
#define DX(n) ((n) * dvw / 144)
#define DY(n) ((n) * dvh / 168)
#define DTH(n) ((((n) * dvw + 72) / 144) < 1 ? 1 : (((n) * dvw + 72) / 144))

static const TinyWord DV_TZ = {3, {L_TAV, L_ALEF, L_TSADI}};                   // צאת
static const TinyWord DV_PL = {3, {L_GIMEL, L_LAMED, L_PE}};                   // פלג
static const TinyWord DV_MG = {3, {L_GIMEL, L_GERSH, L_MEM}};                  // מ״ג
static const TinyWord DV_HASH = {5, {L_AYIN, L_VAV, L_BET, L_SHIN, L_HE}};     // השבוע
static const TinyWord DV_HABA = {4, {L_HE, L_ALEF, L_BET, L_HE}};              // הבאה
static const TinyWord DV_HAYOM = {4, {L_MEMF, L_VAV, L_YOD, L_HE}};            // היום
static const TinyWord DV_DAY[7] = {{2, {L_GERESH, L_ALEF}}, {2, {L_GERESH, L_BET}}, {2, {L_GERESH, L_GIMEL}},
  {2, {L_GERESH, L_DALET}}, {2, {L_GERESH, L_HE}}, {2, {L_GERESH, L_VAV}}, {3, {L_TAV, L_BET, L_SHIN}}};
static const char *const DOW3[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char *const MON3[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
// horaires dans l'ordre du tableau z[] : ס״ת, ס״ש, יקיר, ע״ש, צאת, פלג, מ״ג
static const TinyWord *const DV_ZW[7] = {&W_ST, &W_SS, &W_YAKIR, &W_AS, &DV_TZ, &DV_PL, &DV_MG};
static const unsigned char DV_ORD[7] = {4, 5, 6, 0, 1, 2, 3};   // colonnes, de gauche a droite (lecture de droite a gauche : le plus tot a droite)


// Noms courts des fetes, en hebreu (2 variantes : la 2e si la 1re est trop large). Un mot qui veut dire un nombre est ecrit en chiffres.
static const char *const FS_HE[27][2] = {
  {"", ""}, {"ר״ה", "ר״ה"}, {"גדליה", "צ״ג"}, {"כיפור", "יו״כ"}, {"סוכות", "סוכ׳"}, {"סוכות 2", "סוכ׳ 2"},
  {"חוה״מ", "חוה״מ"}, {"הו״ר", "הו״ר"}, {"עצרת 8", "ש״ע"}, {"שמח״ת", "ש״ת"}, {"חנוכה", "חנוכה"},
  {"10 טבת", "10 טבת"}, {"15 שבט", "ט״ו"}, {"פסח", "פסח"}, {"פסח 2", "פסח 2"}, {"פסח 7", "פסח 7"},
  {"פסח 8", "פסח 8"}, {"33 עומר", "ל״ג"}, {"שבועות", "שבו׳"}, {"שבועות 2", "שבו׳ 2"}, {"17 תמוז", "17 תמוז"},
  {"9 באב", "9 אב"}, {"פורים", "פורים"}, {"שושן", "שושן"}, {"אסתר", "אסתר"}, {"ר״ח", "ר״ח"}, {"עומר", "עומר"}};
static int dv_tw(const char *s, int dw, int th) {
  int w = -1;
  for (; *s; s++) w += (*s == ':') ? th + 2 : (*s == '.') ? th + 1 : dw + 1;
  return w;
}
// al : 0 x = bord gauche, 1 x = centre, 2 x = bord droit (coordonnees de base)
// epaisseur de trait reelle : 3 barres + 2 vides doivent tenir dans la hauteur, sinon les chiffres deviennent des blocs
static int dv_th(int sdh, int th) {
  int t = DTH(th);
  if (t * 3 + 2 > sdh) t = (sdh - 2) / 3;
  return t < 1 ? 1 : t;
}
// largeur reelle (en pixels) d'un nombre dessine par dv_num
static int dv_numw(const char *s, int dw, int dh, int th) { return dv_tw(s, DX(dw), dv_th(DY(dh), th)); }
static void dv_num(GContext *ctx, const char *s, int x, int y, int dw, int dh, int th, GColor c, int al) {
  const int sdw = DX(dw), sdh = DY(dh), px = DX(x), sth = dv_th(sdh, th);
  const int w = dv_tw(s, sdw, sth);
  const int lead = *s == '1' ? sdw - sth - ((sth < 2 && sdw >= 5) ? 2 : sth) : 0;   // vide a gauche d'un 1 initial
  graphics_context_set_fill_color(ctx, c);
  tall_time(ctx, s, al == 1 ? px - (w + lead) / 2 : al == 2 ? px - w : px, DY(y), sdw, sdh, sth);
}
static void dv_tiny(GContext *ctx, const TinyWord *t, int x, int y, int w, GColor c, int al) {
  int tw = -1;
  for (int i = 0; i < t->n; i++) tw += TINY[t->g[i]].w + 1;
  const int px = DX(x), pw = DX(w);
  graphics_context_set_fill_color(ctx, c);
  tiny_word(ctx, t, al == 0 ? px + tw / 2 : al == 1 ? px + pw / 2 : px + pw - tw / 2, DY(y), 1);
}
// texte hebreu en petites lettres (5 x 6) : mesure (draw faux) ou dessine a partir du bord gauche x (pixels reels).
// Renvoie la largeur, ou -1 si une lettre n'existe pas dans le petit alphabet (chiffres, lettres latines...).
static int dv_ts(GContext *ctx, const char *s, int x, int y, bool draw, GColor c) {
  static const signed char HL[27] = {L_ALEF, L_BET, L_GIMEL, L_DALET, L_HE, L_VAV, L_ZAYIN, L_CHET, L_TET, L_YOD, L_KAFF, L_KAF,
                                     L_LAMED, L_MEMF, L_MEM, L_NUNF, L_NUN, L_SAMEKH, L_AYIN, L_PEF, L_PE, L_TSADIF, L_TSADI,
                                     L_QOF, L_RESH, L_SHIN, L_TAV};
  static signed char g[40];
  int n = 0, w = -1;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    int id = -1;
    if (*p == ' ') id = L_SP;
    else if (*p == 0xD7 && p[1] >= 0x90 && p[1] <= 0xAA) { id = HL[p[1] - 0x90]; p++; }
    else if (*p == 0xD7 && p[1] == 0xB3) { id = L_GERESH; p++; }
    else if (*p == 0xD7 && p[1] == 0xB4) { id = L_GERSH; p++; }
    if (id < 0 || n >= 40) return -1;
    g[n++] = (signed char)id;
    w += TINY[id].w + 1;
  }
  if (!draw) return w;
  graphics_context_set_fill_color(ctx, c);
  for (int i = n - 1; i >= 0; i--) {   // l'hebreu se lit de droite a gauche : on dessine de la fin vers le debut
    const int gw = TINY[g[i]].w;
    for (int r = 0; r < 7; r++)
      for (int k = 0; k < gw; k++)
        if (TINY[g[i]].row[r] & (1 << (gw - 1 - k))) graphics_fill_rect(ctx, GRect(x + k, y + r, 1, 1), 0, GCornerNone);
    x += gw + 1;
  }
  return w;
}
// texte (police 14 / 16) dans une zone de 12 pixels de haut (base)
static void dv_lab(GContext *ctx, const char *s, int x, int y, int w, GTextAlignment al, GColor c) {
  const int hh = s_g.hh;
  text_l(ctx, s, s_g.fn, s_g.hef, GRect(DX(x), DY(y) + (DY(12) - hh) / 2 - 2, DX(w), hh + 4), al, c);
}
static void dv_rect(GContext *ctx, int x, int y, int w, int h, GColor c) {
  int rw = DX(w), rh = DY(h);
  if (w > 0 && rw < 1) rw = 1;
  if (h > 0 && rh < 1) rh = 1;
  graphics_context_set_fill_color(ctx, c);
  graphics_fill_rect(ctx, GRect(DX(x), DY(y), rw, rh), 0, GCornerNone);
}
static void dv_gauge(GContext *ctx, int x, int y, int w, int pct, GColor c, bool mk) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  const int px = DX(x), py = DY(y), pw = DX(w), ph = DY(3) < 2 ? 2 : DY(3), f = pw * pct / 100;
  graphics_context_set_fill_color(ctx, C_RULE);
#if defined(PBL_COLOR)
  graphics_fill_rect(ctx, GRect(px, py, pw, ph), 0, GCornerNone);
#else
  graphics_fill_rect(ctx, GRect(px, py + ph / 2, pw, 1), 0, GCornerNone);   // noir et blanc : fond en trait fin, partie pleine en barre
#endif
  graphics_context_set_fill_color(ctx, c);
  graphics_fill_rect(ctx, GRect(px, py, f, ph), 0, GCornerNone);
  if (mk) {
    graphics_context_set_fill_color(ctx, C_TEXT);
    graphics_fill_rect(ctx, GRect(px + (f > 1 ? f - 1 : 0), py - DY(2), 2, ph + DY(4)), 0, GCornerNone);
  }
}
// pictogramme meteo 16 x 10 : ressource PICTO (6 images, 1 octet par pixel, 0 = transparent), lu ligne par ligne, pixel pour pixel
static void dv_wpic(GContext *ctx, int px, int py, int cls) {
  static uint8_t row[16];
  const int idx = cls == 3 ? 2 : cls > 3 ? cls - 1 : cls;   // brouillard : nuageux
  ResHandle rh = resource_get_handle(RESOURCE_ID_PICTO);
  for (int r = 0; r < 10; r++) {
    if (resource_load_byte_range(rh, idx * 160 + r * 16, row, 16) != 16) return;
    for (int x = 0; x < 16; x++) {
      if (!row[x]) continue;
      int e = x + 1;
      while (e < 16 && row[e] == row[x]) e++;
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
// dessin en pixel-art sans aucun agrandissement (pixel reel), identique sur toutes les montres
static void dv_pix1(GContext *ctx, int rx, int ry, const char *const *rows, int n, GColor c) {
  graphics_context_set_fill_color(ctx, c);
  for (int r = 0; r < n; r++)
    for (int i = 0; rows[r][i]; i++) {
      if (rows[r][i] != 'X') continue;
      int j = i;
      while (rows[r][j + 1] == 'X') j++;
      graphics_fill_rect(ctx, GRect(rx + i, ry + r, j - i + 1, 1), 0, GCornerNone);
      i = j;
    }
}
static int dv_deg(int c) { return use_fahrenheit() ? (c * 9 + (c < 0 ? -2 : 2)) / 5 + 32 : c; }

// icones en pixel-art : chaque ligne est une chaine de 'X' (pixel allume) ; coordonnees de base
static void dv_pix_at(GContext *ctx, int rx, int ry, const char *const *rows, int n, GColor c) {
  graphics_context_set_fill_color(ctx, c);
  for (int r = 0; r < n; r++)
    for (int i = 0; rows[r][i]; i++) {
      if (rows[r][i] != 'X') continue;
      int j = i;
      while (rows[r][j + 1] == 'X') j++;
      const int x0 = rx + i * dvw / 144, x1 = rx + (j + 1) * dvw / 144, y0 = ry + r * dvh / 168, y1 = ry + (r + 1) * dvh / 168;
      graphics_fill_rect(ctx, GRect(x0, y0, x1 > x0 ? x1 - x0 : 1, y1 > y0 ? y1 - y0 : 1), 0, GCornerNone);
      i = j;
    }
}
#if defined(PBL_COLOR)
static void dv_pix(GContext *ctx, int x, int y, const char *const *rows, int n, GColor c) {
  dv_pix_at(ctx, DX(x), DY(y), rows, n, c);
}
#endif
#if defined(PBL_COLOR)
static GColor dv_bfill(void) {   // teintes sombres : les chiffres blancs restent lisibles dessus
  return s_charging ? PBL_IF_COLOR_ELSE(GColorBlueMoon, GColorWhite)
       : s_battery > 30 ? PBL_IF_COLOR_ELSE(GColorDarkGreen, GColorWhite)
       : s_battery > 15 ? PBL_IF_COLOR_ELSE(GColorWindsorTan, GColorWhite)
       : PBL_IF_COLOR_ELSE(GColorDarkCandyAppleRed, GColorWhite);
}
static const char *const DV_BOLT[5] = {"..X", ".XX", "XXX", "XX.", "X.."};
#endif
// batterie horizontale 20 x hh (sans bout) : le corps se remplit selon la charge, le pourcentage est ecrit dedans en blanc
static void dv_batt_h(GContext *ctx, int x, int y, int hh) {
  const int px = DX(x), py = DY(y), w = DX(20), h = DY(hh);
  snprintf(dvb, sizeof dvb, "%d", s_battery);
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_rect(ctx, GRect(px, py, w, h));
#if defined(PBL_COLOR)
  int fw = (w - 2) * s_battery / 100;
  if (fw < 1) fw = 1;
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
// date hebraique : jour + jour du mois + mois + annee ; l'annee est raccourcie puis retiree si ca ne tient pas
static bool s_tinyd = false;   // vrai : toujours en petites lettres (montres rondes)
static void dv_hdate(GContext *ctx, int x, int y, int w, GColor c) {
  static char g1[8], g2[8], yr[12], t[56];
  const HDate hd = s_g.hd;
  const int maxw = DX(w - 2);
  if (s_g.eff_wd == 6) snprintf(g1, sizeof g1, "שבת"); else heb_gematria(s_g.eff_wd + 1, g1, sizeof g1);
  heb_gematria(hd.day, g2, sizeof g2);
  heb_gematria(hd.year % 1000, yr, sizeof yr);
  const char *mo = heb_month_text(hd.year, hd.month, true);
  snprintf(t, sizeof t, "%s %s %s %s", g1, g2, mo, yr);
  if (s_tinyd || str_width(t, s_g.hef, s_g.fn) > maxw) {   // trop long : meme date, annee complete, en petites lettres
    const int tw2 = dv_ts(ctx, t, 0, 0, false, c);
    if (tw2 >= 0 && tw2 <= maxw) { dv_ts(ctx, t, DX(x) + (DX(w) - tw2) / 2, DY(y + 4), true, c); return; }
  }
  if (str_width(t, s_g.hef, s_g.fn) > maxw && strncmp(yr, "תש", 4) == 0) snprintf(t, sizeof t, "%s %s %s %s", g1, g2, mo, yr + 4);
  if (str_width(t, s_g.hef, s_g.fn) > maxw) snprintf(t, sizeof t, "%s %s %s", g1, g2, mo);
  dv_lab(ctx, t, x, y, w, GTextAlignmentCenter, c);
}

// lever (fleche vers le haut) et coucher (fleche vers le bas) : demi-soleil 10 x 8 et heure, sur deux lignes
// wide : true si le premier chiffre de l'heure (ecran data) remplit toute sa cellule (tout sauf "1") et
// risque de chevaucher ces horaires ; dans ce cas on efface le petit logo lever/coucher et on decale
// l'heure a sa place pour gagner de la marge, plutot que de deplacer en permanence toute la bande.
static void dv_sun(GContext *ctx, int ix, int tx, int dw, int dh, int y1, int y2, bool wide) {
  const ZmLite *z = s_g.z;
  static const char *const UP[8] = {"...XXXX...", "..XX..XX..", ".XX....XX.", "XXXX..XXXX", "XXXX..XXXX", "XXXXXXXXXX", "..........", "XXXXXXXXXX"};
  static const char *const DN[8] = {"...XXXX...", "..XX..XX..", ".XXX..XXX.", "XXX....XXX", "XXXX..XXXX", "XXXXXXXXXX", "..........", "XXXXXXXXXX"};
  const int t[2] = {ZL_VALID(z->netz) ? zm_rnd(z->netz, 1) : -1, ZL_VALID(z->shkia) ? zm_rnd(z->shkia, 2) : -1};
  for (int i = 0; i < 2; i++) {
    const int y = i ? y2 : y1;
    if (!wide) dv_pix1(ctx, DX(ix), DY(y), i ? DN : UP, 8, C_GOLD);
    if (t[i] < 0) snprintf(dvb, sizeof dvb, "--:--");
    else {
      const int mm = (t[i] % 1440 + 1440) % 1440, hh = use24() ? mm / 60 : (mm / 60 % 12 == 0 ? 12 : mm / 60 % 12);
      snprintf(dvb, sizeof dvb, "%02d:%02d", hh, mm % 60);
    }
    dv_num(ctx, dvb, wide ? ix : tx, y, dw, dh, 2, C_TEXT, 0);
  }
}
// colonne du milieu : pas du jour (4 caracteres au plus : 10000 et plus en "10k") et sommeil d'aujourd'hui + bargraphe
static void dv_mid(GContext *ctx, int x, int y, int w) {
  const bool rd = s_side;
  int steps = -1, slp = -1;
#if defined(PBL_HEALTH)
  {
    const time_t t0 = time_start_of_today(), t1 = time(NULL);
    if (health_service_metric_accessible(HealthMetricStepCount, t0, t1) & HealthServiceAccessibilityMaskAvailable)
      steps = (int)health_service_sum_today(HealthMetricStepCount);
    if (health_service_metric_accessible(HealthMetricSleepSeconds, t0, t1) & HealthServiceAccessibilityMaskAvailable)
      slp = (int)(health_service_sum_today(HealthMetricSleepSeconds) / 60);   // meme valeur que l'application Sante de la montre
  }
#endif
  // chaussure (pas) et bulle avec Z (sommeil), dessinees pixel pour pixel : identiques sur toutes les montres
  static const char *const SHOE[5] = {"X..X.....", "XXXXX....", "XXXXXX...", "XX.....XX", "XXXXX.XXX"};
  static const char *const ZBUB[10] = {"..XXXXX..", ".X.....X.", "X.XXXXX.X", "X....X..X", "X...X...X", "X..X....X", "X.XXXXX.X", ".X.....X.", "XXXXXXX..", "X........"};
  static const char *const KGL[7] = {"X...", "X..X", "X.X.", "XX..", "X.X.", "X..X", "X..X"};
  const int ix = DX(x + 2), bx = rd ? x + 14 : (ix + 12) * 144 / dvw + 1;
  const int dw = rd ? 4 : 5, dh = rd ? 7 : 8, th = rd ? 1 : 2;
  const int ys = rd ? y + 3 : y + 2, yz = rd ? y + 14 : y + 13;
  dv_pix1(ctx, ix, rd ? DY(y + 5) : DY(y + 2) + (DY(8) - 5) / 2, SHOE, 5, C_LBL);
  dv_pix1(ctx, ix, rd ? DY(y + 13) : DY(y + 13) + (DY(8) - 10) / 2, ZBUB, 10, C_LBL);
  bool k = false;
  if (steps < 0) snprintf(dvb, sizeof dvb, "--");
  else if (steps >= 10000) { snprintf(dvb, sizeof dvb, "%d", steps >= 99000 ? 99 : steps / 1000); k = true; }
  else snprintf(dvb, sizeof dvb, "%d", steps);
  dv_num(ctx, dvb, bx, ys, !rd && dvb[3] ? 4 : dw, dh, !rd && dvb[3] ? 1 : th, C_TEXT, 0);   // 4 chiffres : plus etroits et plus fins
  if (k) dv_pix1(ctx, DX(bx) + dv_numw(dvb, dw, dh, th) + 1, DY(ys) + (DY(dh) - 7) / 2, KGL, 7, C_TEXT);
  if (slp >= 0) {
    const int gm = s_sleepg * 30;
    snprintf(dvb, sizeof dvb, "%d:%02d", slp / 60, slp % 60);
    dv_num(ctx, dvb, bx, yz, !rd && dvb[4] ? 4 : dw, dh, !rd && dvb[4] ? 1 : th, C_TEXT, 0);   // 10:00 et plus : plus etroits et plus fins
    int gx = x + 4, gw = w - 8;
    if (rd) {   // rondes : la barre finit exactement comme l'heure du lever (x = 12, chiffres 8 x 9)
      gx = x + 1;
      gw = (DX(12) + dv_numw("00:00", 8, 9, 2) - DX(gx)) * 144 / dvw;
    }
    dv_gauge(ctx, gx, rd ? y + 24 : y + 22, gw, slp * 100 / gm, slp >= gm ? C_GOLD : C_LBL, false);
  } else {
    dv_num(ctx, "--", bx, yz, dw, dh, th, C_TEXT, 0);
  }
}
// nom de fete avec un nombre ("10 טבת", "עצרת 8") : le nombre en petits chiffres, le mot en police hebraique.
// En hebreu le chiffre est toujours a droite du mot : [mot][chiffre]. Renvoie faux si ca ne tient pas.
static bool dv_fname(GContext *ctx, const char *nm, int x, int y, int w, GColor col) {
  static char word[24], num[8];   // statiques : la pile est tres limitee sur Pebble Time
  word[0] = num[0] = 0;
  const char *sp = strchr(nm, ' ');
  if (!sp || !sp[1]) return false;
  if (nm[0] >= '0' && nm[0] <= '9') {
    const int nl = (int)(sp - nm);
    if (nl >= (int)sizeof num) return false;
    memcpy(num, nm, nl); num[nl] = 0;
    snprintf(word, sizeof word, "%s", sp + 1);
  } else if (sp[1] >= '0' && sp[1] <= '9') {
    const int wl = (int)(sp - nm);
    if (wl >= (int)sizeof word) return false;
    memcpy(word, nm, wl); word[wl] = 0;
    snprintf(num, sizeof num, "%s", sp + 1);
  } else return false;
  {   // petites lettres pour le nom, petits chiffres a droite : tient presque toujours
    const int tws = dv_ts(ctx, word, 0, 0, false, col);
    if (tws >= 0) {
      const int ndw = DX(4), ndh = DY(7), nth = dv_th(ndh, 1), nw2 = dv_tw(num, ndw, nth), g2 = DX(4);
      if (tws + g2 + nw2 <= DX(w - 4)) {
        dv_ts(ctx, word, DX(x + 2), DY(y + 2), true, col);
        graphics_context_set_fill_color(ctx, col);
        tall_time(ctx, num, DX(x + 2) + tws + g2, DY(y + 2), ndw, ndh, nth);
        return true;
      }
    }
  }
  const int ww = str_width(word, s_g.hef, s_g.fn), gap = DX(3);
  int sdw = DX(4), sdh = DY(7), ny = y + 3;   // grands chiffres 5 x 8 si ca tient, sinon 3 x 6
  int sth = dv_th(sdh, 2), nw = dv_tw(num, sdw, sth);
  if (nw + gap + ww > DX(w - 4)) {
    sdw = DX(3); sdh = DY(5); ny = y + 6; sth = dv_th(sdh, 1);
    nw = dv_tw(num, sdw, sth);
    if (nw + gap + ww > DX(w - 4)) return false;
  }
  const int x0 = DX(x + 2), xw = x0, xn = x0 + ww + gap, hh = s_g.hh;
  text_l(ctx, word, s_g.fn, s_g.hef, GRect(xw, DY(y + 1) + (DY(12) - hh) / 2 - 2, ww + 6, hh + 4), GTextAlignmentLeft, col);
  graphics_context_set_fill_color(ctx, col);
  tall_time(ctx, num, xn, DY(ny), sdw, sdh, sth);
  return true;
}
// colonne "prochaine fete ou jeune" : nom court, jours restants, jauge sur 30 jours (jeunes en rouge)
static void dv_fest(GContext *ctx, int x, int y, int w) {
  const NextHol *nh = next_holiday(s_g.eff_rd, s_g.il);
  if (nh->id == H_NONE) return;
  const int id = nh->id;
  int days = nh->rd - s_g.eff_rd;
  if (days < 0) days = 0;
  const char *nm = FS_HE[id][0];
  const GColor col = C_GOLD;   // fetes et jeunes : orange
  const bool inv = s_side;      // montres rondes : jours restants en haut, nom de la fete dessous
  const int yn = inv ? y + 12 : y;
  const int wn = inv ? w + 9 : w;   // rondes : la ligne du nom peut deborder de 9 px vers la droite
  bool named = s_he && (dv_fname(ctx, FS_HE[id][0], x, yn, wn, col) || dv_fname(ctx, FS_HE[id][1], x, yn, wn, col));
  for (int k = 0; !named && k < 2; k++) {   // nom sans nombre, en petites lettres
    const int tw3 = dv_ts(ctx, FS_HE[id][k], 0, 0, false, col);
    if (tw3 >= 0 && tw3 <= DX(wn - 4)) { dv_ts(ctx, FS_HE[id][k], DX(x + 2), DY(yn + 2), true, col); named = true; }
  }
  if (!named) {
    if (str_width(nm, s_g.hef, s_g.fn) > DX(w - 4)) nm = FS_HE[id][1];
    if (str_width(nm, s_g.hef, s_g.fn) > DX(w - 4)) { const char *sp = strchr(nm, ' '); if (sp) nm = (sp[1] >= '0' && sp[1] <= '9') ? nm : sp + 1; }   // dernier recours : le mot seul
    dv_lab(ctx, nm, x + 2, yn + 1, w - 4, GTextAlignmentLeft, col);
  }
  if (days == 0) {
    dv_ts(ctx, "היום", DX(x + 2), DY(inv ? y + 5 : y + 13), true, C_TEXT);
  } else {
    snprintf(dvb, sizeof dvb, "%d", days);
    dv_num(ctx, dvb, x + 4, inv ? y + 3 : y + 10, 6, 10, 2, C_TEXT, 0);
    const int nx2 = DX(x + 4) + dv_numw(dvb, 6, 10, 2) + DX(3), tm = dv_ts(ctx, "ימים", 0, 0, false, C_LBL);
    if (nx2 + tm <= DX(x + w - 2)) dv_ts(ctx, "ימים", nx2, DY(inv ? y + 7 : y + 14), true, C_LBL);
  }
  dv_gauge(ctx, x + 4, inv ? y + 24 : y + 22, w - 8, 100 - 100 * (days > 30 ? 30 : days) / 30, col, false);
}

// ---------- horloge "pochoir" : les chiffres des heures laissent voir la meteo du jour, tout le reste est invisible ----------
static const unsigned char DV_SEG[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
// vrai si le pixel local (lx, ly) est dans un chiffre dessine comme par tall_time
static bool dv_hit(char ch, int lx, int ly, int dw, int h, int th) {
  if (ch == '1') {
    const int fl = (th < 2 && dw >= 5) ? 2 : th;
    return lx >= dw - th || (ly < th && lx >= dw - th - fl);
  }
  const int m = (ch >= '0' && ch <= '9') ? DV_SEG[ch - '0'] : 64, mid = (h - th) / 2;
  return ((m & 1) && ly < th) || ((m & 2) && lx >= dw - th && ly < mid + th) || ((m & 4) && lx >= dw - th && ly >= mid) ||
         ((m & 8) && ly >= h - th) || ((m & 16) && lx < th && ly >= mid) || ((m & 32) && lx < th && ly < mid + th) ||
         ((m & 64) && ly >= mid && ly < mid + th);
}
// 0 ciel clair, 1 eclaircies, 2 nuageux, 3 brouillard, 4 pluie, 5 neige, 6 orage
static int dv_wcls(int c) {
  if (c <= 1) return 0;
  if (c == 2) return 1;
  if (c == 3) return 2;
  if (c == 45 || c == 48) return 3;
  if (c >= 95) return 6;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return 5;
  return c >= 51 ? 4 : 2;
}
// fonds meteo en pixel art (67 x 40, 1 octet par pixel), stockes en ressources et lus ligne par ligne : aucune image en memoire
static const uint32_t DV_SCN[7] = {RESOURCE_ID_SCENE_0, RESOURCE_ID_SCENE_1, RESOURCE_ID_SCENE_2, RESOURCE_ID_SCENE_3,
                                   RESOURCE_ID_SCENE_4, RESOURCE_ID_SCENE_5, RESOURCE_ID_SCENE_6};
static bool dv_hitx(const char *hs, int x, int y, int dw, int dh, int th) {
  const int lx = x % (dw + 1);
  return lx < dw && dv_hit(hs[x / (dw + 1)], lx, y, dw, dh, th);
}

// ---------- horloge "pochoir" : les chiffres des heures laissent voir la meteo du jour, tout le reste est invisible ----------
// En noir et blanc : meme decor, tramé (Bayer 4 x 4), avec un contour blanc plein pour garder les chiffres lisibles.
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

// heures en gros (pochoir meteo, ou blanc plein sans meteo), minutes en petit calees sur le coin bas-droit du 2e chiffre
// (dwb, dhb, thb, cx, yb : chiffres des heures ; mdw, mdh : minutes ; coordonnees de base)
static void __attribute__((noinline)) dv_bigclock(GContext *ctx, bool scene, int cls, int dwb, int dhb, int thb, int cx, int yb, int mdw, int mdh) {
  static char hs[8];
  static uint8_t row[67];
  fmt_clock(buf, sizeof buf, lt.tm_hour, lt.tm_min);
  const char *mm = strchr(buf, ':');
  int nh = (int)(mm - buf);
  if (nh > 2) nh = 2;
  memcpy(hs, buf, nh); hs[nh] = 0;
  if (nh == 2 && hs[0] == '0') { hs[0] = hs[1]; hs[1] = 0; nh = 1; }   // pas de zero inutile (minuit compris : "0" et non "00")
  mm++;
  const int dw = DX(dwb), dh = DY(dhb), th = dv_th(dh, thb), w = nh * dw + (nh - 1);
  const int x0 = DX(cx) - w / 2, y0 = DY(yb);
  // rondes : les minutes sont a droite des heures, plus grosses, et prolongent le meme pochoir meteo
  const bool side = s_side;
  const int msdw = DX(mdw), msdh = DY(mdh), mt = dv_th(msdh, side ? 3 : 2), mw = dv_tw(mm, msdw, mt);
  const int mx0 = x0 + w + 1, my0 = y0 + dh - msdh;
#if defined(PBL_COLOR)
  const int tot = side ? w + 1 + mw : w;   // largeur du pochoir : la scene s'etale dessus
#else
  const int tot = w;
#endif
  ResHandle rh = resource_get_handle(DV_SCN[cls < 0 || cls > 6 ? 0 : cls]);
  if (scene) {
    int last = -1;
    for (int y = 0; y < dh; y++) {
      const int sy = y * 40 / dh;
      if (sy != last) {
        if (resource_load_byte_range(rh, sy * 67, row, 67) != 67) memset(row, 0xC0, sizeof row);
        last = sy;
      }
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
#if defined(PBL_COLOR)
    if (side) {   // minutes : memes couleurs de scene, dans la suite du pochoir
      last = -1;
      for (int y = 0; y < msdh; y++) {
        const int sy = (my0 - y0 + y) * 40 / dh;
        if (sy != last) {
          if (resource_load_byte_range(rh, sy * 67, row, 67) != 67) memset(row, 0xC0, sizeof row);
          last = sy;
        }
        int x = 0;
        while (x < mw) {
          if (!dv_hitx(mm, x, y, msdw, msdh, mt)) { x++; continue; }
          const uint8_t c = row[(w + 1 + x) * 67 / tot];
          int e = x + 1;
          while (e < mw && dv_hitx(mm, e, y, msdw, msdh, mt) && row[(w + 1 + e) * 67 / tot] == c) e++;
          graphics_context_set_fill_color(ctx, (GColor){ .argb = c });
          graphics_fill_rect(ctx, GRect(mx0 + x, my0 + y, e - x, 1), 0, GCornerNone);
          x = e;
        }
      }
      return;
    }
#endif
  } else {
    graphics_context_set_fill_color(ctx, C_TEXT);
    tall_time(ctx, hs, x0, y0, dw, dh, th);
  }
  if (side) {   // sans meteo (ou noir et blanc) : minutes en blanc plein, a droite des heures
    graphics_context_set_fill_color(ctx, C_TEXT);
    tall_time(ctx, mm, mx0, my0, msdw, msdh, mt);
    return;
  }
  // minutes : blanc, cerne de la couleur du fond, dans le coin bas-droit du 2e chiffre
  const int mxl = x0 + w - mw, myt = my0;
  graphics_context_set_fill_color(ctx, C_BG);
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++)
      if (dx || dy) tall_time(ctx, mm, mxl + dx, myt + dy, msdw, msdh, mt);
  graphics_context_set_fill_color(ctx, C_TEXT);
  tall_time(ctx, mm, mxl, myt, msdw, msdh, mt);
}

// coordonnees GPS "32.3/34.9" en petits chiffres : part 0 = avant le '/', 1 = apres. Renvoie la largeur en pixels.
static int dv_coord(GContext *ctx, const char *s, int part, int x, int y, bool draw) {
  static char t[10];
  const char *sl = strchr(s, '/');
  if (part) snprintf(t, sizeof t, "%s", sl + 1);
  else snprintf(t, sizeof t, "%.*s", (int)(sl - s), s);
  const int dw = DX(3), th = 1, w = dv_tw(t, dw, th);
  if (draw) { graphics_context_set_fill_color(ctx, C_LBL); tall_time(ctx, t, x, y, dw, DY(7), th); }
  return w;
}
// Ville des montres carrees (colonne de droite). Sur une ligne si elle tient ; sinon deux lignes
// (deux mots, ou latitude puis longitude) ; un mot seul trop long est abrege avec un geresh.
// Renvoie true si deux lignes sont utilisees.
static bool dv_city(GContext *ctx, const char *city) {
  const int maxw = dvw - DX(106) - 1;
  static char a[28], b[28];
  if (strchr(city, '/')) {
    for (int k = 0; k < 2; k++) {
      const int w = dv_coord(ctx, city, k, 0, 0, false);
      dv_coord(ctx, city, k, dvw - 1 - w < DX(110) ? dvw - 1 - w : DX(110), DY(k ? 52 : 44), true);
    }
    return true;
  }
  int w = dv_ts(ctx, city, 0, 0, false, C_LBL);
  if (w < 0) { dv_lab(ctx, city, 108, 44, 34, GTextAlignmentLeft, C_LBL); return false; }   // nom en lettres latines
  snprintf(a, sizeof a, "%s", city);
  b[0] = 0;
  char *sp = strchr(a, ' ');
  if (w > maxw && sp) { *sp = 0; snprintf(b, sizeof b, "%s", sp + 1); }
  for (int k = 0; k < (b[0] ? 2 : 1); k++) {
    char *t = k ? b : a;
    int n = strlen(t);
    while ((w = dv_ts(ctx, t, 0, 0, false, C_LBL)) > maxw && n > 4) {   // une lettre hebraique = 2 octets
      n -= (t[n - 2] == (char)0xD7 && t[n - 1] == (char)0xB3) ? 4 : 2;
      snprintf(t + n, 3, "\xD7\xB3");
      n += 2;
    }
    dv_ts(ctx, t, dvw - 1 - w < DX(110) ? dvw - 1 - w : DX(110), DY(b[0] ? (k ? 52 : 44) : 47), true, C_LBL);
  }
  return b[0] != 0;
}

static void __attribute__((noinline)) draw_page_data(GContext *ctx) {
  const ZmLite *z = s_g.z;
  const int nowm = s_g.nowm;
  const bool rnd = s_side;
  dvw = s_g.W;
  dvh = s_g.H;
#if !defined(PBL_COLOR)
  s_w2 = true;   // noir et blanc : plus de gris, tout est en blanc
#endif
  dv_rect(ctx, 0, 0, 144, 168, C_BG);

  // true si l'heure affichee (2 chiffres) commence par autre chose que "1" : ce chiffre remplit toute sa
  // cellule (le "1" est le seul dessine colle a droite) et peut chevaucher le lever/coucher a cote sur cet
  // ecran. De 1h a 9h (et a minuit) le zero inutile est supprime par dv_bigclock (un seul chiffre) : meme
  // regle ici, sinon les logos seraient masques inutilement tout le temps avant 10h.
  char hbuf_[8];
  fmt_clock(hbuf_, sizeof hbuf_, lt.tm_hour, lt.tm_min);
  const bool z9 = hbuf_[0] == '0';   // 0h-9h : un seul chiffre affiche
  const bool wide_hour = !z9 && hbuf_[0] != 0 && hbuf_[1] >= '0' && hbuf_[1] <= '9' && hbuf_[0] != '1';

  // ---- horaires : valeurs et prochain horaire
  int m[7], nx = -1;
  const int32_t v[7] = {z->tefila_sel, z->shma_sel, z->misheyakir, z->alot, z->tzeit, z->plag, z->mincha_gedola};
  static const unsigned char MD[7] = {1, 1, 2, 1, 2, 1, 1};
  for (int i = 0; i < 7; i++) {
    m[i] = ZL_VALID(v[i]) ? zm_rnd(v[i], MD[i]) : -1;
    if (m[i] > nowm && (nx < 0 || m[i] < m[nx])) nx = i;
  }

  // ---- barre du haut : date hebraique (petites lettres sur les montres rondes)
  if (rnd) { s_tinyd = true; dv_hdate(ctx, 0, 8, 144, C_TEXT); s_tinyd = false; }
  else dv_hdate(ctx, 0, 1, 144, C_TEXT);
  if (!rnd) dv_rect(ctx, 0, 14, 144, 2, s_g.band);   // couleur du jour (Chabbat, jeune, fete...) ; supprime sur les rondes

  // ---- bande 1 (y 16..42) : lever / coucher | pas + sommeil | prochaine fete
  if (rnd) { dv_mid(ctx, 8, 16, 40); dv_fest(ctx, 93, 16, 41); }   // rondes : pas + sommeil a gauche, l'heure monte au centre, plus de trait de separation
  else     { dv_sun(ctx, 1, 13, 8, 9, 19, 30, wide_hour); dv_mid(ctx, 52, 16, 38); dv_fest(ctx, 90, 16, 54); dv_rect(ctx, 0, 42, 144, 1, C_RULE); }

  const bool wok = s_wcode >= 0 && (int)s_g.now - s_wtime < 3 * 3600;
  const char *city = s_city[0] ? s_city : "נתניה";
  if (wok) snprintf(dvb, sizeof dvb, "%d", dv_deg(s_temp)); else snprintf(dvb, sizeof dvb, "--");
  static char tmp[8];
  snprintf(tmp, sizeof tmp, "%.7s", dvb);   // 7 caracteres au plus : "-12" ou "--" ici
  static const char *const DEG[3] = {"XXX", "X.X", "XXX"};
  const char *const gf = dvw >= 200 ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD;

  int yzm, yfc;
  if (!rnd) {
    // ---- zone heure (y 43..98) : date gregorienne | heures en pochoir meteo | ville, temperature, batterie ; parasha dessous
    text(ctx, DOW3[lt.tm_wday % 7], gf, GRect(0, DY(41), DX(36), DY(22)), GTextAlignmentCenter, C_LBL);
    snprintf(dvb, sizeof dvb, "%d", lt.tm_mday);
    dv_num(ctx, dvb, 18, 57, 9, 17, 3, C_TEXT, 1);
    text(ctx, MON3[lt.tm_mon % 12], gf, GRect(0, DY(73)-1, DX(36), DY(22)), GTextAlignmentCenter, C_DIM);
    const bool two = dv_city(ctx, city);   // si la ville prend deux lignes, temperature et batterie descendent un peu
    { const int ty = two ? 60 : 58;
      const int tdw = dv_numw(tmp, 7, 12, 2) + DX(5) <= DX(23) ? 7 : 5;   // la temperature ne doit pas passer sous le point Bluetooth
      dv_num(ctx, tmp, 110, ty, tdw, 12, 2, C_TEXT, 0);
      dv_pix_at(ctx, DX(110) + dv_numw(tmp, tdw, 12, 2) + DX(2), DY(ty), DEG, 3, C_TEXT); }
    dv_batt_h(ctx, 110, two ? 74 : 73, 12);
    graphics_context_set_fill_color(ctx, s_bt ? PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite)
                                              : PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
    graphics_fill_circle(ctx, GPoint(DX(137), DY(two ? 66 : 60)), DX(3));
    dv_bigclock(ctx, wok, dv_wcls(s_wcode), 33, 40, 10, 71, 44, 6, 10);
    dv_tiny(ctx, &DV_HASH, 113, 88, 29, C_DIM, 2);
    dv_lab(ctx, s_g.chag ? pnc : pn1, 73, 85, 38, GTextAlignmentRight, C_GOLD);
    dv_tiny(ctx, &DV_HABA, 47, 88, 24, C_DIM, 2);
    dv_lab(ctx, pnb, 2, 85, 43, GTextAlignmentRight, C_GOLD);
    dv_rect(ctx, 0, 98, 144, 1, C_RULE);
    yzm = 138; yfc = 99;
  } else {
    // ---- montres rondes : zone heure (y 43..71), puis les deux rangees de 7 colonnes au centre du cercle, parasha en bas
    const char *const rf = dvw >= 200 ? FONT_KEY_GOTHIC_14 : FONT_KEY_GOTHIC_09;
    dv_sun(ctx, 1, 12, 8, 9, 46, 58, wide_hour);   // lever / coucher, a gauche de l'heure (memes chiffres que les horaires)
    if (strchr(city, '/')) {   // coordonnees GPS : petits chiffres, latitude puis longitude sur une ligne
      const int w0 = dv_coord(ctx, city, 0, 0, 0, false), w1 = dv_coord(ctx, city, 1, 0, 0, false);
      const int x0 = DX(69) - (w0 + DX(5) + w1) / 2;
      dv_coord(ctx, city, 0, x0, DY(4), true);
      dv_coord(ctx, city, 1, x0 + w0 + DX(5), DY(4), true);
    } else { const int cw = dv_ts(ctx, city, 0, 0, false, C_LBL);   // ville centree au-dessus de l'heure
      if (cw >= 0 && cw <= DX(76)) dv_ts(ctx, city, DX(69) - cw / 2, DY(4), true, C_LBL);
      else dv_lab(ctx, city, 48, 10, 42, GTextAlignmentCenter, C_LBL); }
    text(ctx, DOW3[lt.tm_wday % 7], rf, GRect(DX(119), DY(42), DX(28), DY(14)), GTextAlignmentCenter, C_LBL);
    snprintf(dvb, sizeof dvb, "%d", lt.tm_mday);
    dv_num(ctx, dvb, 133, 53, 7, 9, 2, C_TEXT, 1);
    text(ctx, MON3[lt.tm_mon % 12], rf, GRect(DX(119), DY(61), DX(28), DY(14)), GTextAlignmentCenter, C_DIM);
    if (dvw >= 200) dv_bigclock(ctx, wok, dv_wcls(s_wcode), 26, 48, 7, 67, 21, 12, 24);
    else dv_bigclock(ctx, wok, dv_wcls(s_wcode), 24, 48, 7, 69, 21, 12, 24);
    dv_rect(ctx, 0, 71, 144, 1, C_RULE);
    yzm = 72; yfc = 103;
  }

  // ---- 7 horaires (chronologique), puis meteo 7 jours ; l'ordre des deux rangees depend de l'ecran
  {
    const int cw = 20, ox = 2, y = yzm;
    for (int c = 0; c < 7; c++) {
      const int i = DV_ORD[c], cx = ox + c * cw + cw / 2;
      const bool hot = i == nx;
      dv_tiny(ctx, DV_ZW[i], cx - 10, y + 2, 20, hot ? C_GOLD : C_LBL, 1);
      if (hot) dv_rect(ctx, cx - cw / 2 + 3, y - 1, cw - 6, 2, C_GOLD);
      if (m[i] < 0) { dv_num(ctx, "--", cx, y + 10, 8, 9, 2, C_TEXT, 1); dv_num(ctx, "--", cx, y + 20, 8, 9, 2, C_TEXT, 1); continue; }
      const int mm = ((m[i] % 1440) + 1440) % 1440, hh = use24() ? mm / 60 : (mm / 60 % 12 == 0 ? 12 : mm / 60 % 12);
      snprintf(dvb, sizeof dvb, "%02d", hh);
      dv_num(ctx, dvb, cx, y + 10, 8, 9, 2, C_TEXT, 1);
      snprintf(dvb, sizeof dvb, "%02d", mm % 60);
      dv_num(ctx, dvb, cx, y + 20, 8, 9, 2, C_TEXT, 1);
    }
    dv_rect(ctx, 0, y + (rnd ? 30 : -1), 144, 1, C_RULE);
  }
  {
    const int cw = 20, ox = 2, y = yfc;
    const int off = s_fc.rd > 0 ? s_g.today_rd - s_fc.rd : 99;
    for (int c = 0; c < 7; c++) {
      const int cx = ox + c * cw + cw / 2, dd = 6 - c, idx = off + dd;   // aujourd'hui a droite
      dv_tiny(ctx, dd == 0 ? &DV_HAYOM : &DV_DAY[rd_weekday(s_g.today_rd + dd)], cx - 10, y + 1, 20, dd == 0 ? C_GOLD : C_LBL, 1);
      if (idx >= 0 && idx < 7) {
        // pictogramme 16 x 10 : un pixel de marge au-dessus et en dessous (centre entre le titre et les chiffres sur emery)
        dv_wpic(ctx, DX(cx) - 8, dvh > 200 ? (DY(y) + 6 + DY(y + 18)) / 2 - 5 : DY(y + 7), dv_wcls(s_fc.d[idx * 3]));
        // temperatures : memes chiffres que les horaires (8 x 9) ; etroits (5 x 9) si 3 caracteres ne tiennent pas dans la colonne
        snprintf(dvb, sizeof dvb, "%d", dv_deg(s_fc.d[idx * 3 + 1]));
        dv_num(ctx, dvb, cx, y + 18, dv_numw(dvb, 8, 9, 2) <= DX(19) ? 8 : 5, 9, 2, C_TEXT, 1);
        snprintf(dvb, sizeof dvb, "%d", dv_deg(s_fc.d[idx * 3 + 2]));
        dv_num(ctx, dvb, cx, y + 28, dv_numw(dvb, 8, 9, 2) <= DX(19) ? 8 : 5, 9, 2, C_DIM, 1);
      } else {
        dv_num(ctx, "--", cx, y + 23, 8, 9, 2, C_DIM, 1);
      }
    }
    if (rnd) dv_rect(ctx, 0, 141, 144, 1, C_RULE);
  }

  // ---- montres rondes : bas du cercle, noms des parasha avec leur titre en dessous
  if (rnd) {
    dv_lab(ctx, pnb, 28, 143, 42, GTextAlignmentCenter, C_GOLD);
    dv_tiny(ctx, &DV_HABA, 28, 156, 42, C_DIM, 1);
    dv_lab(ctx, s_g.chag ? pnc : pn1, 74, 143, 42, GTextAlignmentCenter, C_GOLD);
    dv_tiny(ctx, &DV_HASH, 74, 156, 42, C_DIM, 1);
  }
#if !defined(PBL_COLOR)
  s_w2 = false;
#endif
}

// ---------- Prototype : disposition personnalisable, positionnement absolu (X, Y) ----------
// Chaque element est ancre par son coin superieur gauche (x, y), exprime sur l'ecran de reference
// 144x168 et mis a l'echelle via DX()/DY() (deja utilisees ailleurs dans ce fichier, pour la page
// "data"). La hauteur n'est plus un choix libre : elle est propre a chaque element (et a son style),
// mesuree une fois pour toutes (slot_natural_h) ; seule la position (x, y) se choisit. C'est la page
// de reglages (cote telephone) qui verifie qu'un element ne chevauche pas un autre et ne depasse pas
// l'ecran avant d'enregistrer ; la montre se contente de dessiner aux coordonnees recues.
typedef enum {
  SLOT_NONE=0, SLOT_HDATE=1, SLOT_GDATE=2, SLOT_CLOCK=3, SLOT_SUN=4, SLOT_MID=5, SLOT_FETE=6,
  SLOT_BATTERY=7, SLOT_CITY=8, SLOT_TEMP=9, SLOT_PARACHA=10, SLOT_HORAIRES=11, SLOT_FORECAST7=12,
  SLOT_MOLAD=13, SLOT_ROSH=14, SLOT_BT=15
} SlotItem;
// w/h = 0 : taille par defaut (largeur jusqu'au bord droit, hauteur = slot_natural_h).
// outline : 0 = aucun contour, 1 = contour noir, 2 = contour blanc.
typedef struct { unsigned char item; unsigned char outline; unsigned short style; short x, y, w, h; } SlotCfg;
static const Day *s_slot_today;   // pour l'element "liste des horaires" (styles qui ont besoin de la liste complete)

#define MAX_SLOTS 24
static SlotCfg s_slots[MAX_SLOTS] = {
  { SLOT_HDATE,     2,   2, 0, 0, 0, 0 },
  { SLOT_CLOCK,     2,  30, 0, 0, 0, 0 },
  { SLOT_FORECAST7, 2,  98, 0, 0, 0, 0 },
  { SLOT_BATTERY,   2, 145, 0, 0, 0, 0 },
};
static int s_nslots = 4;

// Hauteur propre a chaque element (coin superieur gauche a coin inferieur), sur l'ecran de reference
// 144x168 -- A VERIFIER/AJUSTER au fur et a mesure avec l'outil de rendu (valeurs de depart reprises
// des mesures prises pendant le prototype en bandes empilees : non re-verifiees une a une ici).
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
static char s_pbuf[220];   // tampon partage : lecture persistante et message du telephone
static void parse_slots_inplace(char *buf) {
  int n = 0;
  char *p = buf;
  while (p && *p && n < MAX_SLOTS) {
    char *comma = strchr(p, ',');
    if (comma) *comma = 0;
    char *f[7] = { 0, 0, 0, 0, 0, 0, 0 };
    int nf = 0;
    char *q = p;
    while (q && nf < 7) {
      f[nf++] = q;
      char *c = strchr(q, ':');
      if (c) { *c = 0; q = c + 1; } else q = NULL;
    }
    if (nf == 7) {
      SlotItem it = slot_item_from_code(f[0]);
      if (it != SLOT_NONE) {
        s_slots[n].item = it;
        s_slots[n].x = atoi(f[1]);
        s_slots[n].y = atoi(f[2]);
        s_slots[n].w = atoi(f[3]);
        s_slots[n].h = atoi(f[4]);
        s_slots[n].style = atoi(f[5]);
        s_slots[n].outline = atoi(f[6]);
        n++;
      }
    }
    p = comma ? comma + 1 : NULL;
  }
  if (n > 0) s_nslots = n;
}
static void parse_slots_str(const char *str) {
  if (!str || !str[0]) return;
  strncpy(s_pbuf, str, sizeof s_pbuf - 1); s_pbuf[sizeof s_pbuf - 1] = 0;
  parse_slots_inplace(s_pbuf);
}

// x et y sont deja mis a l'echelle de l'ecran reel (DX()/DY() appliques par l'appelant). h vient de
// slot_natural_h, mis a l'echelle lui aussi. W = largeur disponible a partir de x (pas encore de
// decoupage en colonnes : chaque element s'etend de x jusqu'au bord droit).
// NOTE : FETE, MOLAD, ROSHCHODESH et WEATHER_NOW reutilisent des fonctions de dessin partagees avec
// l'ancien ecran plein (sec_fete, draw_molad, draw_rosh_chodesh, sec_meteo) qui dessinent toujours
// depuis le bord gauche : pour ces 4 elements, x est pour l'instant ignore (comme si x = 0). A adapter
// si on veut vraiment les decaler horizontalement.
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

static void dv_fest_v(GContext *ctx, int x, int y, int w, bool with_gauge) {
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
static void dv_fest_full_v(GContext *ctx, int x, int y, int w) {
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
static bool dv_city_v(GContext *ctx, const char *city, int x, int y, int w) {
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
  if (var == 2) { dv_fest_full_v(ctx, x, y, w); return; }
  dv_fest_v(ctx, x, y, w, var == 0);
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

static void draw_item_col(GContext *ctx, SlotItem item, int var, int x, int y, int w, int h, GColor tc) {
  (void)h;
  switch (item) {
    case SLOT_HDATE: draw_hdate_v(ctx, var, x, y, w, tc); break;
    case SLOT_GDATE: draw_gdate_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_CLOCK: draw_clock_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_SUN: draw_sun_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_MID: draw_mid_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_FETE: draw_fete_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_BATTERY: draw_battery_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_CITY: { const char *city = s_city[0] ? s_city : "נתניה"; dv_city_v(ctx, city, x, y, w); break; }
    case SLOT_TEMP: draw_temp_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_PARACHA: draw_paracha_v(ctx, var, x, y, w, tc); break;
    case SLOT_HORAIRES: draw_horaires_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_FORECAST7: draw_forecast_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_MOLAD: draw_molad_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_ROSH: draw_rosh_v(ctx, var, x, y, w, h, tc); break;
    case SLOT_BT: draw_bt_v(ctx, var, x, y, w, h, tc); break;
    default: break;
  }
}
// Contour : l'element est dessine 4 fois decale d'un pixel dans la couleur du contour, puis en normal.
static void draw_slot_item(GContext *ctx, SlotItem item, int style, int x, int y, int h, int W, int outline) {
  const int var = ST_VAR(style), fnt = ST_FONT(style), colidx = ST_COL(style);
  GColor tc = C_TEXT;
  if (colidx >= 1 && colidx <= 12) tc = slot_pal(colidx - 1);
  const int save_font = s_slot_font;
  s_slot_font = fnt;
  if (outline) {
    GColor oc = outline == 2 ? GColorWhite : GColorBlack;
    static const int ox[4] = {-1, 1, 0, 0}, oy[4] = {0, 0, -1, 1};
    for (int k = 0; k < 4; k++) draw_item_col(ctx, item, var, x + ox[k], y + oy[k], W, h, oc);
  }
  draw_item_col(ctx, item, var, x, y, W, h, tc);
  s_slot_font = save_font;
}

static void __attribute__((noinline)) draw_slots_test(GContext *ctx, const Day *today) {
  s_slot_today = today;
  dvw = s_g.W; dvh = s_g.H;
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, GRect(0, 0, s_g.W, s_g.H), 0, GCornerNone);
  for (int i = 0; i < s_nslots; i++) {
    int x = DX(s_slots[i].x), y = DY(s_slots[i].y);
    int h = s_slots[i].h > 0 ? DY(s_slots[i].h) : DY(slot_natural_h(s_slots[i].item, s_slots[i].style));
    int w = s_slots[i].w > 0 ? DX(s_slots[i].w) : s_g.W - x;
    if (x >= s_g.W || y >= s_g.H || x + w <= 0 || y + h <= 0) continue;   // entierement hors ecran : rien a dessiner ; un depassement partiel est dessine et coupe par l'ecran
    draw_slot_item(ctx, s_slots[i].item, s_slots[i].style, x, y, h, w, s_slots[i].outline);
  }
}

static void draw_page_main(Layer *layer, GContext *ctx, const Day *today,
                           time_t now, int nowm, int off) {
  prepare(layer, today, now, nowm, off);
  if (s_slot_test) { draw_slots_test(ctx, today); return; }   // prototype : disposition personnalisable (test)
  if (s_data) { draw_page_data(ctx); return; }
  s_cn = 0;
  RESET_NB();
  ROW(99);
#ifndef PBL_COLOR
  s_nwr = 0;
#endif
  s_forcing = false;
  sec_date_hebraique(ctx);
  sec_jour(ctx);
  sec_heure(ctx);
  sec_meteo(ctx);
  if (!s_simple) sec_molad(ctx);
  s_forcing = false;
  sec_zmanim(ctx);
  sec_zmanim_soir(ctx);
  mark_next_zman(ctx);
  s_forcing = false;
  if (!s_simple) sec_fete(ctx);
  sec_bas(ctx);
#ifndef PBL_COLOR
  invert_white_cells(ctx);
#endif
}

// ---------- Page 2 en mode simplifie : tableau a deux colonnes + molad / Rosh Hodesh / prochaine fete ----------
static int ev_min(const Day *d, int zid) {
  for (int i = 0; i < d->n; i++) if (d->ev[i].zid == zid) return d->ev[i].mins;
  return -1;
}

// Deux bougies rapprochees (entree de Chabbat / fete), environ 10 x 12 pixels.
static void draw_candles_icon(GContext *ctx, int x, int y) {
  for (int k = 0; k < 2; k++) {
    graphics_context_set_fill_color(ctx, C_TEXT);
    graphics_fill_rect(ctx, GRect(x + k * 5, y + 4, 3, 8), 0, GCornerNone);
    graphics_context_set_fill_color(ctx, C_GOLD);
    graphics_fill_rect(ctx, GRect(x + k * 5 + 1, y + 1, 1, 2), 0, GCornerNone);
  }
}

// Bougie de Havdala tressee (sortie de Chabbat / fete), environ 7 x 13 pixels.
static void draw_havdalah_icon(GContext *ctx, int x, int y) {
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(x, y + 4, 7, 9), 0, GCornerNone);
  graphics_context_set_stroke_color(ctx, C_BG);          // tresse : traits en diagonale
  graphics_draw_line(ctx, GPoint(x, y + 8), GPoint(x + 6, y + 5));
  graphics_draw_line(ctx, GPoint(x, y + 12), GPoint(x + 6, y + 9));
  graphics_context_set_fill_color(ctx, C_GOLD);          // trois flammes
  graphics_fill_rect(ctx, GRect(x, y + 1, 1, 3), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x + 3, y, 1, 4), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(x + 6, y + 1, 1, 3), 0, GCornerNone);
}

// Case du tableau : nom a gauche (version longue si la place le permet), heure a droite.
static void tcell2(GContext *ctx, int x, int y, int w, int h, const char *he_l, const char *he_s,
                   const char *en_l, const char *en_s, int m, int zid, int nzid, int nowm,
                   int nonlabel_w) {
  static char tb[8];
  cell(ctx, x, y, w, h, C_BG);
  const char *fn = s_g.fn, *fb = s_g.fb;
  GFont hef = s_g.hef;
  const int fo = s_g.fh + 4;
  const int avail = w - nonlabel_w - 6;
  const char *lab = s_he ? he_l : en_l;
  if (str_width(lab, hef, fn) > avail) lab = s_he ? he_s : en_s;
  const GColor tc = (m >= 0 && m <= nowm) ? C_DIM : C_TEXT;
  text_l(ctx, lab, fn, hef, GRect(x + 3, y + (h - fo) / 2 - 3, avail + 3, fo + 4), GTextAlignmentLeft, tc);
  if (m < 0) put_str(tb, "--:--"); else fmt_hm(tb, sizeof tb, m);
  text(ctx, tb, fb, GRect(x, y + (h - fo) / 2 - 3, w - 3, fo + 4), GTextAlignmentRight, tc);
  if (zid == nzid) nx_line(ctx, x, y, w, h);
}

static void __attribute__((noinline)) draw_page_table(Layer *layer, GContext *ctx, const Day *today,
                                                      time_t now, int nowm, int off) {
  prepare(layer, today, now, nowm, off);
  s_w2 = true;
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  s_cn = 0;
  RESET_NB();
  ROW(99);
  s_forcing = false;
  const int W = s_g.W, H = s_g.H;
  const bool hav = ev_min(today, Z_HAVDALAH) >= 0;
  const bool cdl = ev_min(today, Z_CANDLES) >= 0;
  const int rows = 5 + ((cdl || hav) ? 1 : 0);
  const int total = rows + 3;
#define YR(i) ((i) * H / total)
  int nzid = -1;
  for (int i = 0; i < today->n; i++) if (today->ev[i].mins > nowm) { nzid = today->ev[i].zid; break; }
  if (nzid == Z_HAVDALAH) nzid = Z_TZEIT;
  const int tz = hav ? ev_min(today, Z_HAVDALAH) : ev_min(today, Z_TZEIT);
  const int hw = W / 2;
  // largeur reelle d'une heure dans la police utilisee (et non une estimation) : le libelle recoit tout le reste
  const int tw = graphics_text_layout_get_content_size("00:00", fonts_get_system_font(s_g.fb), GRect(0, 0, 200, 30),
                                                       GTextOverflowModeWordWrap, GTextAlignmentLeft).w + 2;
  int y, h;
  y = YR(0); h = YR(1) - y;
  tcell2(ctx, 0, y, hw, h, "עלות השחר", "עלות", "Alot", "Alot", ev_min(today, Z_ALOT), Z_ALOT, nzid, nowm, tw);
  tcell2(ctx, hw, y, W - hw, h, "הנץ החמה", "נץ", "Sunrise", "Netz", ev_min(today, Z_NETZ), Z_NETZ, nzid, nowm, tw);
  // Chema : le mot une seule fois, puis les deux heures (מ = Magen Avraham, ג = Gra)
  y = YR(1); h = YR(2) - y;
  {
    const int w1 = W / 4, w2 = (W - w1) / 2;
    cell(ctx, 0, y, w1, h, C_BG);
    text_l(ctx, s_he ? "שמע" : "Shma", s_g.fn, s_g.hef, GRect(2, y + (h - s_g.fh - 4) / 2 - 3, w1 - 2, s_g.fh + 8),
           GTextAlignmentCenter, C_TEXT);
    tcell2(ctx, w1, y, w2, h, "מג״א", "מג", "MGA", "MA", ev_min(today, Z_SHMA_MGA), Z_SHMA_MGA, nzid, nowm, tw);
    tcell2(ctx, w1 + w2, y, W - w1 - w2, h, "גר״א", "גר", "GRA", "GR", ev_min(today, Z_SHMA_GRA), Z_SHMA_GRA, nzid, nowm, tw);
  }
  y = YR(2); h = YR(3) - y;
  tcell2(ctx, 0, y, hw, h, "סוף תפילה", "ס״ת", "end Tefila", "end T", ev_min(today, Z_TEFILA), Z_TEFILA, nzid, nowm, tw);
  tcell2(ctx, hw, y, W - hw, h, "חצות", "חצות", "Chatzot", "Chatz", ev_min(today, Z_CHATZOT), Z_CHATZOT, nzid, nowm, tw);
  y = YR(3); h = YR(4) - y;
  tcell2(ctx, 0, y, hw, h, "מנחה גדולה", "מ״ג", "Mincha G", "Min G", ev_min(today, Z_MINCHA), Z_MINCHA, nzid, nowm, tw);
  tcell2(ctx, hw, y, W - hw, h, "פלג", "פלג", "Plag", "Plag", ev_min(today, Z_PLAG), Z_PLAG, nzid, nowm, tw);
  y = YR(4); h = YR(5) - y;
  tcell2(ctx, 0, y, hw, h, "שקיעה", "שק׳", "Sunset", "Shkia", ev_min(today, Z_SHKIA), Z_SHKIA, nzid, nowm, tw);
  tcell2(ctx, hw, y, W - hw, h, "צאת הכוכבים", "צאת", "Tzeit", "Tzeit", tz, Z_TZEIT, nzid, nowm, tw);
  if (cdl || hav) {   // bougies (entree) a gauche, bougie de Havdala tressee (sortie) a droite
    static char tb[8];
    y = YR(5); h = YR(6) - y;
    cell(ctx, 0, y, hw, h, C_BG);
    cell(ctx, hw, y, W - hw, h, C_BG);
    const int fo = s_g.fh + 4;
    if (cdl) {
      const int m = ev_min(today, Z_CANDLES);
      draw_candles_icon(ctx, 8, y + (h - 12) / 2);
      fmt_hm(tb, sizeof tb, m);
      text(ctx, tb, s_g.fb, GRect(0, y + (h - fo) / 2 - 3, hw - 3, fo + 4), GTextAlignmentRight, m <= nowm ? C_DIM : C_TEXT);
      if (nzid == Z_CANDLES) nx_line(ctx, 0, y, hw, h);
    }
    if (hav) {
      draw_havdalah_icon(ctx, hw + 8, y + (h - 13) / 2);
      fmt_hm(tb, sizeof tb, tz);
      text(ctx, tb, s_g.fb, GRect(hw, y + (h - fo) / 2 - 3, W - hw - 3, fo + 4), GTextAlignmentRight, tz <= nowm ? C_DIM : C_TEXT);
    }
  }
  // molad, Rosh Hodesh, prochaine fete : memes dessins que sur la page 1 complete
  s_g.ry[4] = YR(rows);
  s_g.ry[5] = YR(rows + 1);
  s_g.ry[6] = YR(rows + 2);
  s_g.ry[8] = YR(rows + 2);
  s_g.ry[9] = H;
  sec_molad(ctx);
  s_forcing = false;
  sec_fete(ctx);
  s_w2 = false;
#undef YR
}

static void draw_page_list(Layer *layer, GContext *ctx, const Day *today, int nowm) {
  GRect b = layer_get_bounds(layer);
  const bool rect = b.size.w <= 144;   // zone rectangulaire (basalt, ou centree sur gabbro)
  const int LM = rect ? 4 : PBL_IF_ROUND_ELSE(34, 4);
  const int W = b.size.w - 2 * LM;

  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  int n = today->n;
  if (n == 0) {
    text_l(ctx, s_he ? "אין זריחה / שקיעה" : "No sunrise / sunset today", FONT_KEY_GOTHIC_14, s_font_he14,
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

  static char buf[16];
  for (int i = 0; i < n; i++) {
    int y = top + i * row_h;
    if (i == next_i) {
      graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorDukeBlue, GColorDarkGray));
      graphics_fill_rect(ctx, GRect(LM - 4, y, W + 8, row_h), 4, GCornersAll);
    }
    bool past = today->ev[i].mins <= nowm;
    GColor tc = past ? C_DIM : C_TEXT;
    graphics_context_set_fill_color(ctx, today->ev[i].color);
    graphics_fill_circle(ctx, GPoint(LM + 3, y + row_h / 2), 3);
    text_l(ctx, zman_text(today->ev[i].zid, s_he), lf, bigf ? s_font_he16 : s_font_he14,
           GRect(LM + 9, y + (row_h - fo) / 2 - 3, W - 9, fo + 4), GTextAlignmentLeft, tc);
    fmt_hm(buf, sizeof buf, today->ev[i].mins);
    text(ctx, buf, lf, GRect(LM, y + (row_h - fo) / 2 - 3, W, fo + 4), GTextAlignmentRight, tc);
  }
}

// Batterie verticale (tient dans la marge de 18 pixels du petit ecran rond).
#if defined(PBL_ROUND)
static void draw_battery_round_v(GContext *ctx, int x, int y) {
  GColor col = s_charging ? PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite)
             : s_battery > 30 ? PBL_IF_COLOR_ELSE(GColorMalachite, GColorWhite)
             : s_battery > 15 ? PBL_IF_COLOR_ELSE(GColorOrange, GColorWhite)
             : PBL_IF_COLOR_ELSE(GColorRed, GColorWhite);
  graphics_context_set_stroke_color(ctx, C_TEXT);
  graphics_draw_rect(ctx, GRect(x, y + 2, 9, 18));
  graphics_context_set_fill_color(ctx, C_TEXT);
  graphics_fill_rect(ctx, GRect(x + 3, y, 3, 2), 0, GCornerNone);
  int h = (s_battery * 14) / 100;
  if (h < 1) h = 1;
  graphics_context_set_fill_color(ctx, col);
  graphics_fill_rect(ctx, GRect(x + 2, y + 4 + (14 - h), 5, h), 0, GCornerNone);
}

// Petit ecran rond : lune et Bluetooth a gauche, batterie a droite, au milieu du cercle.
static void side_update_proc(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, C_BG);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  time_t now = time(NULL);
  struct tm tmv = eff_tm(now);
  int nowm = tmv.tm_hour * 60 + tmv.tm_min;
  double jd = greg_to_rd(tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday) + 1721424.5
              + (nowm - eff_off(now)) / 1440.0;
  int cy = b.size.h / 2;
  const int mc = (b.size.w - s_lw) / 4;            // milieu d'une marge (9 sur chalk, 15 sur gabbro)
  const bool wide = s_lw > 144;
  const int dy = wide ? 22 : 16;
  if (s_data) {   // layout data : point Bluetooth dans la marge gauche, batterie verticale (sans bout de pile) dans la marge droite
    graphics_context_set_fill_color(ctx, s_bt ? PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite)
                                              : PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
    graphics_fill_circle(ctx, GPoint(mc, cy + (wide ? 14 : 10)), wide ? 4 : 3);
    const int bw = wide ? 16 : 12, bh = wide ? 32 : 24;
    const int bx = b.size.w - mc - bw / 2, by = cy - bh / 2;
    graphics_context_set_stroke_color(ctx, C_TEXT);
    graphics_draw_rect(ctx, GRect(bx, by, bw, bh));
    int fh = (bh - 2) * s_battery / 100;
    if (fh < 1) fh = 1;
    graphics_context_set_fill_color(ctx, dv_bfill());
    graphics_fill_rect(ctx, GRect(bx + 1, by + bh - 1 - fh, bw - 2, fh), 0, GCornerNone);
    dvw = 144; dvh = 168;   // ici les coordonnees sont celles de l'ecran, sans mise a l'echelle
    snprintf(dvb, sizeof dvb, "%d", s_battery > 99 ? 99 : s_battery);
    dv_num(ctx, dvb, bx + bw / 2, by + (bh - (wide ? 7 : 5)) / 2, wide ? 4 : 3, wide ? 7 : 5, 1, C_TEXT, 1);
    {   // temperature au-dessus du point Bluetooth (marge gauche) ; chiffres plus etroits si elle ne tient pas
      static const char *const DG[3] = {"XXX", "X.X", "XXX"};
      static char tb[8];
      if (s_wcode >= 0 && (int)now - s_wtime < 3 * 3600) snprintf(tb, sizeof tb, "%d", dv_deg(s_temp)); else snprintf(tb, sizeof tb, "--");
      const int tdh = wide ? 12 : 9, tth = wide ? 2 : 1, maxw = (b.size.w - s_lw) / 2 - 2;
      int tdw = wide ? 7 : 5;
      while (tdw > 3 && dv_numw(tb, tdw, tdh, tth) + 5 > maxw) tdw--;
      const int tw = dv_numw(tb, tdw, tdh, tth) + 5, tx = mc - tw / 2, ty = cy + (wide ? 14 : 10) - (wide ? 4 : 3) - 5 - tdh;
      dv_num(ctx, tb, tx, ty, tdw, tdh, tth, C_TEXT, 0);
      dv_pix_at(ctx, tx + tw - 3, ty, DG, 3, C_TEXT);
    }
    return;
  }
  draw_moon(ctx, mc, cy - dy, wide ? 8 : 6, moon_phase(jd));
  graphics_context_set_fill_color(ctx, s_bt ? PBL_IF_COLOR_ELSE(GColorVividCerulean, GColorWhite)
                                            : PBL_IF_COLOR_ELSE(GColorRed, GColorBlack));
  graphics_fill_circle(ctx, GPoint(mc, cy + dy), wide ? 4 : 3);
  draw_battery_round_v(ctx, b.size.w - mc - 5, cy - 11);
}
#endif

static void update_proc(Layer *layer, GContext *ctx) {
  time_t now = time(NULL);
  static struct tm lt;
  lt = eff_tm(now);
  int off = eff_off(now);
  int nowm = lt.tm_hour * 60 + lt.tm_min;

  static Day today;
  // calcul astronomique : seulement si le jour, le fuseau ou les reglages changent
  const int dkey = (lt.tm_year * 400 + lt.tm_yday) * 2000 + off;
  if (dkey != s_dkey) { s_dkey = dkey; build_day(&today, lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, off); }

  if (s_page == 0) draw_page_main(layer, ctx, &today, now, nowm, off);
  else if (s_simple) draw_page_table(layer, ctx, &today, now, nowm, off);
  else draw_page_list(layer, ctx, &today, nowm);
}

// ---------- Evenements ----------
static void tick_handler(struct tm *t, TimeUnits u) { mark_all(); }

static void battery_handler(BatteryChargeState st) {
  s_battery = st.charge_percent;
  s_charging = st.is_charging;
  mark_all();
}

static void bt_handler(bool connected) {
  s_bt = connected;
  mark_all();
}

static void back_to_main(void *data) {
  s_page_timer = NULL;
  s_page = 0;
  mark_all();
}

// Secouer ouvre la liste des zmanim ; secouer a nouveau revient a la page principale.
static void tap_handler(AccelAxisType axis, int32_t direction) {
  // Un seul geste peut produire plusieurs secousses : on les ignore pendant 0,8 s.
  static time_t last_s = 0;
  static uint16_t last_ms = 0;
  time_t now_s;
  uint16_t now_ms;
  time_ms(&now_s, &now_ms);
  long since = (long)(now_s - last_s) * 1000 + (int)now_ms - (int)last_ms;
  last_s = now_s;
  last_ms = now_ms;
  if (since >= 0 && since < 800) return;

  if (s_page_timer) {
    app_timer_cancel(s_page_timer);
    s_page_timer = NULL;
  }
  if (s_page == 0) {
    s_page = 1;
    s_page_timer = app_timer_register(10000, back_to_main, NULL);   // retour automatique
  } else {
    s_page = 0;
  }
  mark_all();
}

static void apply_opts(int v);
static void apply_fmt(int v);

// Langue affichee : la disposition "data" est toujours en hebreu. Le reglage et la disposition arrivent dans
// des messages separes : on recalcule donc apres chacun.
static int s_lang = 0;
static void apply_lang(void) {
  s_he = s_data || s_lang != 1;
}

static void inbox_handler(DictionaryIterator *it, void *ctx) {
  Tuple *t;
  if ((t = dict_find(it, MESSAGE_KEY_LAT))) {
    s_lat = zl_deg4(t->value->int32);
    persist_write_int(PK_LAT, t->value->int32);
    persist_write_bool(PK_HAVE_LOC, true);
  }
  if ((t = dict_find(it, MESSAGE_KEY_LON))) {
    s_lon = zl_deg4(t->value->int32);
    persist_write_int(PK_LON, t->value->int32);
  }
  if ((t = dict_find(it, MESSAGE_KEY_CANDLE))) {
    s_candle_opt = t->value->int32;
    persist_write_int(PK_CANDLE, s_candle_opt);
  }
  if ((t = dict_find(it, MESSAGE_KEY_ISRAEL))) {
    s_israel_opt = t->value->int32;
    persist_write_int(PK_ISRAEL, s_israel_opt);
  }
  if ((t = dict_find(it, MESSAGE_KEY_CITYNAME))) {
    strncpy(s_city, t->value->cstring, sizeof s_city - 1);
    s_city[sizeof s_city - 1] = 0;
    persist_write_string(PK_CITY, s_city);
  }
  if ((t = dict_find(it, MESSAGE_KEY_TEMP))) {
    s_temp = t->value->int32;
    s_wtime = (int)time(NULL);
    persist_write_int(PK_TEMP, s_temp);
    persist_write_int(PK_WTIME, s_wtime);
  }
  if ((t = dict_find(it, MESSAGE_KEY_WCODE))) {
    s_wcode = t->value->int32;
    persist_write_int(PK_WCODE, s_wcode);
  }
  if ((t = dict_find(it, MESSAGE_KEY_WDAY))) {
    s_wday = t->value->int32;
    persist_write_int(PK_WDAY, s_wday);
  }
  if ((t = dict_find(it, MESSAGE_KEY_STYLE))) {
    s_style = t->value->int32 == 1;
    persist_write_int(PK_STYLE, s_style);
  }
  if ((t = dict_find(it, MESSAGE_KEY_SIMPLE))) {
    s_simple = t->value->int32 >= 1;
    s_data = t->value->int32 == 2;
    persist_write_int(PK_SIMPLE, t->value->int32);
  }
  if ((t = dict_find(it, MESSAGE_KEY_ZTZ))) { s_ztz = t->value->int32; s_ztzset = s_ztz != NO_ZONE; persist_write_int(PK_ZTZ, s_ztz); }
  if ((t = dict_find(it, MESSAGE_KEY_FC)) && t->length >= 21) {
    time_t n = time(NULL);
    struct tm lcl = eff_tm(n);
    struct tm *l = &lcl;
    s_fc.rd = greg_to_rd(l->tm_year + 1900, l->tm_mon + 1, l->tm_mday);
    const uint8_t *src = t->value->data;   // 21 octets recus (verifies ci-dessus)
    for (int i = 0; i < 21; i++) s_fc.d[i] = (signed char)((int)src[i] - 50);
    persist_write_data(PK_FC, &s_fc, sizeof s_fc);
  }
  if ((t = dict_find(it, MESSAGE_KEY_SLEEPG))) {
    s_sleepg = t->value->int32 >= 12 && t->value->int32 <= 20 ? t->value->int32 : 16;
    persist_write_int(PK_SLEEPG, s_sleepg);
  }
  if ((t = dict_find(it, MESSAGE_KEY_LBLPOS))) {
    s_lblpos = t->value->int32 >= 0 && t->value->int32 <= 2 ? t->value->int32 : 0;
    persist_write_int(PK_LBL, s_lblpos);
  }
  if ((t = dict_find(it, MESSAGE_KEY_PAT))) {
    s_pat = t->value->int32;
    persist_write_int(PK_PAT, s_pat);
  }
  if ((t = dict_find(it, MESSAGE_KEY_CELLCOL)) && t->length >= 40) {
    memcpy(s_cc, (const uint8_t *)t->value, 40);
    persist_write_data(PK_CELLCOL, s_cc, 40);
  }
  if ((t = dict_find(it, MESSAGE_KEY_SLOTS))) {
    persist_write_string(PK_SLOTS, t->value->cstring);
    parse_slots_str(t->value->cstring);
    s_slot_test = s_nslots > 0;
  }
  if ((t = dict_find(it, MESSAGE_KEY_BIGZ))) {
    s_bigz = t->value->int32 == 1;
    persist_write_int(PK_BIGZ, t->value->int32);
  }
  if ((t = dict_find(it, MESSAGE_KEY_FMT))) {
    apply_fmt(t->value->int32);
    persist_write_int(PK_FMT, t->value->int32);
  }
  if ((t = dict_find(it, MESSAGE_KEY_OPTS))) {
    apply_opts(t->value->int32);
    persist_write_int(PK_OPTS, t->value->int32);
  }
  if ((t = dict_find(it, MESSAGE_KEY_LANG))) {
    s_lang = t->value->int32;
    persist_write_int(PK_LANG, s_lang);
  }
  apply_lang();
  s_dkey = -1;
  mark_all();
}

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
  s_ftemp = (v >> 6) & 3;
}

static void load_settings(void) {
  if (persist_exists(PK_FMT)) apply_fmt(persist_read_int(PK_FMT));
  if (persist_exists(PK_STYLE)) s_style = persist_read_int(PK_STYLE) == 1;
  if (persist_exists(PK_PAT)) s_pat = persist_read_int(PK_PAT);
  if (persist_exists(PK_OPTS)) apply_opts(persist_read_int(PK_OPTS));
  if (persist_exists(PK_SIMPLE)) { int v = persist_read_int(PK_SIMPLE); s_simple = v >= 1; s_data = v == 2; }
  if (persist_exists(PK_SLEEPG)) s_sleepg = persist_read_int(PK_SLEEPG);
  if (persist_exists(PK_ZTZ)) { s_ztz = persist_read_int(PK_ZTZ); s_ztzset = s_ztz != NO_ZONE; }
  if (persist_exists(PK_FC)) persist_read_data(PK_FC, &s_fc, sizeof s_fc);
  if (persist_exists(PK_LBL)) { s_lblpos = persist_read_int(PK_LBL); if (s_lblpos < 0 || s_lblpos > 2) s_lblpos = 0; }
  if (persist_exists(PK_CELLCOL)) persist_read_data(PK_CELLCOL, s_cc, 40);
  if (persist_exists(PK_SLOTS)) {
    persist_read_string(PK_SLOTS, s_pbuf, sizeof s_pbuf);
    parse_slots_inplace(s_pbuf);
    s_slot_test = s_nslots > 0;
  }
  if (persist_exists(PK_BIGZ)) s_bigz = persist_read_int(PK_BIGZ) == 1;
  if (persist_exists(PK_CITY)) persist_read_string(PK_CITY, s_city, sizeof s_city);
  if (persist_exists(PK_WTIME)) {
    s_wtime = persist_read_int(PK_WTIME);
    s_temp = persist_read_int(PK_TEMP);
    s_wcode = persist_read_int(PK_WCODE);
    s_wday = persist_read_int(PK_WDAY);
  }
  if (persist_exists(PK_LANG)) {
    s_lang = persist_read_int(PK_LANG);
  }
  apply_lang();
  if (persist_exists(PK_LAT) && persist_exists(PK_LON)) {
    s_lat = zl_deg4(persist_read_int(PK_LAT));
    s_lon = zl_deg4(persist_read_int(PK_LON));
  }
  if (persist_exists(PK_CANDLE)) s_candle_opt = persist_read_int(PK_CANDLE);
  if (persist_exists(PK_ISRAEL)) s_israel_opt = persist_read_int(PK_ISRAEL);
}

static void window_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect rb = layer_get_bounds(root);
#if defined(PBL_ROUND)
  if (rb.size.w >= 180 && rb.size.w == rb.size.h) {
    // Ecrans ronds : chalk (180) dessine le cadran 144x168, gabbro (260) la mise en page des
    // grands ecrans 200x228, centree. Lune, batterie et Bluetooth sont sur les cotes.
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

static void window_unload(Window *w) {
  layer_destroy(s_layer);
  if (s_sidel) { layer_destroy(s_sidel); s_sidel = NULL; }
}

// Type de montre envoye au telephone au demarrage (1 = Aplite, 0 = autre) : la page de reglages
// sait ainsi quels reglages afficher, meme si le telephone ne peut pas lire le modele.
static void send_platform(void) {
  DictionaryIterator *it;
  if (app_message_outbox_begin(&it) == APP_MSG_OK) {
    dict_write_uint8(it, MESSAGE_KEY_PLAT, 0);
    app_message_outbox_send();
  }
}

static void init(void) {
  load_settings();
  s_font_he14 = (GFont)1;      // valeurs distinctes : elles choisissent la taille du dessin (14 / 16)
  s_font_he16 = (GFont)2;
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
  accel_tap_service_subscribe(tap_handler);

  app_message_register_inbox_received(inbox_handler);
  app_message_open(192, 16);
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

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
#endif  // !PBL_PLATFORM_APLITE