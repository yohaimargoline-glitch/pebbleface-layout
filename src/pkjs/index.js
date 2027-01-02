// Cote telephone : sert UNIQUEMENT a donner la position / les reglages a la montre.
// Tous les calculs se font sur la montre, sans connexion. Une fois la position
// enregistree, la montre n'a plus besoin du telephone.

// OPTIONS DE LA VERSION APLITE : a garder identiques aux OPT_* en haut de lite_main.c.
// Un reglage dont l'option est a false est cache dans la page de reglages (il ne servirait a rien).
var LITE_OPTS = { grands: true, bougies: true, anglais: false, meteo: true, lignes: true };

var NO_ZONE = -1000;
var CITIES = [
  // [anglais, hebreu, latitude, longitude, fuseau horaire (IANA), decalage standard en minutes (sans heure d'ete)]
  ['Netanya', 'נתניה', 32.324, 34.856, 'Asia/Jerusalem', 120],
  ['Jerusalem', 'ירושלים', 31.778, 35.235, 'Asia/Jerusalem', 120],
  ['Tel Aviv', 'תל אביב', 32.085, 34.782, 'Asia/Jerusalem', 120],
  ['Haifa', 'חיפה', 32.794, 34.990, 'Asia/Jerusalem', 120],
  ['Beer Sheva', 'באר שבע', 31.253, 34.791, 'Asia/Jerusalem', 120],
  ['Ashdod', 'אשדוד', 31.804, 34.655, 'Asia/Jerusalem', 120],
  ['Ashkelon', 'אשקלון', 31.669, 34.571, 'Asia/Jerusalem', 120],
  ['Rishon LeZion', 'ראשון לציון', 31.973, 34.789, 'Asia/Jerusalem', 120],
  ['Petah Tikva', 'פתח תקווה', 32.084, 34.887, 'Asia/Jerusalem', 120],
  ['Bnei Brak', 'בני ברק', 32.084, 34.834, 'Asia/Jerusalem', 120],
  ['Tiberias', 'טבריה', 32.795, 35.531, 'Asia/Jerusalem', 120],
  ['Safed', 'צפת', 32.965, 35.496, 'Asia/Jerusalem', 120],
  ['Eilat', 'אילת', 29.558, 34.952, 'Asia/Jerusalem', 120],
  ['Paris', 'פריז', 48.857, 2.352, 'Europe/Paris', 60],
  ['Marseille', 'מרסיי', 43.296, 5.370, 'Europe/Paris', 60],
  ['Lyon', 'ליון', 45.764, 4.836, 'Europe/Paris', 60],
  ['London', 'לונדון', 51.507, -0.128, 'Europe/London', 0],
  ['Brussels', 'בריסל', 50.850, 4.352, 'Europe/Brussels', 60],
  ['Geneva', 'ז׳נבה', 46.204, 6.143, 'Europe/Zurich', 60],
  ['Antwerp', 'אנטוורפן', 51.220, 4.400, 'Europe/Brussels', 60],
  ['New York', 'ניו יורק', 40.713, -74.006, 'America/New_York', -300],
  ['Miami', 'מיאמי', 25.762, -80.192, 'America/New_York', -300],
  ['Los Angeles', 'לוס אנג׳לס', 34.052, -118.244, 'America/Los_Angeles', -480],
  ['Chicago', 'שיקגו', 41.878, -87.630, 'America/Chicago', -360],
  ['Montreal', 'מונטריאול', 45.502, -73.567, 'America/Toronto', -300],
  ['Toronto', 'טורונטו', 43.653, -79.383, 'America/Toronto', -300],
  ['Buenos Aires', 'בואנוס איירס', -34.604, -58.382, 'America/Argentina/Buenos_Aires', -180],
  ['Sao Paulo', 'סאו פאולו', -23.551, -46.633, 'America/Sao_Paulo', -180],
  ['Moscow', 'מוסקווה', 55.756, 37.617, 'Europe/Moscow', 180],
  ['Melbourne', 'מלבורן', -37.814, 144.963, 'Australia/Melbourne', 600],
  ['Johannesburg', 'יוהנסבורג', -26.204, 28.047, 'Africa/Johannesburg', 120],
  ['Casablanca', 'קזבלנקה', 33.573, -7.590, 'Africa/Casablanca', 60]
];

// File d'attente : un seul message a la fois (le telephone en refuse un second tant que le premier n'est pas
// acquitte), avec 3 essais en cas d'echec. Sans cela, la meteo envoyee juste apres un autre message etait perdue.
var Q = [], busy = false;
function pump() {
  if (busy || !Q.length) return;
  busy = true;
  var it = Q[0];
  Pebble.sendAppMessage(it.d, function () {
    Q.shift(); busy = false;
    if (it.done) it.done();
    pump();
  }, function () {
    it.n = (it.n || 0) + 1;
    busy = false;
    if (it.n >= 3) { Q.shift(); if (it.done) it.done(); pump(); }
    else setTimeout(pump, 700 * it.n);
  });
}
function sendToWatch(dict, done) {
  Q.push({ d: dict, done: done });
  pump();
}

// ---- Meteo : le telephone interroge Open-Meteo et envoie temperature + icone a la montre.
function wxPos() {
  var la = parseFloat(localStorage.getItem('wlat')), lo = parseFloat(localStorage.getItem('wlon'));
  return (isNaN(la) || isNaN(lo)) ? [CITIES[0][2], CITIES[0][3]] : [la, lo];
}
// La montre ne demande jamais rien au telephone : c'est lui qui envoie. Pour ne pas la solliciter trop souvent
// (une montre Pebble relance le cadran a chaque retour dessus), la meteo et le GPS sont limites dans le temps.
function recent(key, minutes) {
  try { return Date.now() - parseInt(localStorage.getItem(key), 10) < minutes * 60000; } catch (err) { return false; }
}
function stamp(key) { try { localStorage.setItem(key, String(Date.now())); } catch (err) {} }
function wxNow() { requestWeather(true); }
function fetchWeather(force) {
  try { if (!LITE_OPTS.meteo && Pebble.getActiveWatchInfo().platform === 'aplite') return; } catch (err) {}
  if (force !== true && recent('wxt', 60)) return;      // au plus une mise a jour par heure
  var p = wxPos();
  var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + p[0] + '&longitude=' + p[1] +
            '&current_weather=true&daily=weathercode,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=7';
  var x = new XMLHttpRequest();
  x.onload = function () {
    stamp('wxt');
    try {
      var j = JSON.parse(x.responseText), c = j.current_weather, d = j.daily;
      var wx = { TEMP: Math.round(c.temperature), WCODE: c.weathercode, WDAY: c.is_day ? 1 : 0 };
      if (d && d.weathercode && d.weathercode.length >= 7) {   // previsions 7 jours : code, max + 50, min + 50
        wx.FC = [];
        for (var i = 0; i < 7; i++) wx.FC.push(d.weathercode[i] | 0, Math.round(d.temperature_2m_max[i]) + 50, Math.round(d.temperature_2m_min[i]) + 50);
      }
      var srcLabel = (localStorage.getItem('mode') !== 'gps' && weatherPluginSource()) ? 'Open-Meteo (ville manuelle)' : 'Open-Meteo';
      try { localStorage.setItem('wx_src', srcLabel); } catch (err) {}
      console.log('[WX] Source:', srcLabel);

      try { localStorage.setItem('wxv', JSON.stringify([wx, Date.now()])); } catch (err) {}
      sendToWatch(wx);
    } catch (e) {}
  };
  x.open('GET', url);
  x.onerror = function () {};
  x.send();
}

// Meteo hybride :
// - detecte les plugins qui exposent une source weather/location via Pebble.enumeratePlugins();
// - utilise Pebble.subscribeToSource() en mode GPS pour recevoir temperature, condition, jour/nuit et previsions;
// - normalise les temperatures en degres Celsius et construit FC sur 21 octets (code, max + 50, min + 50);
// - utilise le format existant TEMP, WCODE, WDAY et FC, puis passe les donnees par sendToWatch();
// - repli automatiquement sur fetchWeather()/Open-Meteo si l'API/plugin est absent, si aucun plugin est actif,
//   si aucune reponse n'arrive sous 5 secondes, ou si une ville GPS/manuelle/choisie remplace la position du telephone.
function weatherPluginSource() {
  if (typeof Pebble.subscribeToSource !== 'function' || typeof Pebble.enumeratePlugins !== 'function') return null;
  try {
    var catalog = Pebble.enumeratePlugins();
    var plugins = Array.isArray(catalog) ? catalog : (catalog && (catalog.plugins || catalog.items || catalog.results)) || [];
    if (!Array.isArray(plugins)) return null;
    for (var i = 0; i < plugins.length; i++) {
      var plugin = plugins[i];
      if (!plugin || plugin.enabled === false || plugin.active === false || plugin.isEnabled === false || plugin.available === false) continue;
      var sources = Array.isArray(plugin.sources) ? plugin.sources : [];
      for (var j = 0; j < sources.length; j++) {
        var source = sources[j];
        if (!source || source.category !== 'weather') continue;
        var items = Array.isArray(source.items) ? source.items : [];
        var servesLocation = source.item === 'location' || items.some(function (item) {
          return item === 'location' || (item && (item.name === 'location' || item.item === 'location'));
        });
        if (!servesLocation) continue;
        return { properties: source.properties || {}, name: plugin.name || plugin.title || plugin.id || 'Pebble' };
        
      }
    }
  } catch (err) {}
  return null;
}

function wxShape(value, shape) {
  if (!value || typeof value !== 'object') return value;
  if (shape && value[shape] !== undefined) value = value[shape];
  else if (value.numericValue !== undefined) value = value.numericValue;
  else if (value.longText !== undefined) value = value.longText;
  else if (value.shortText !== undefined) value = value.shortText;
  else if (value.boolean !== undefined) value = value.boolean;
  else if (value.timestamp !== undefined) value = value.timestamp;
  else if (value.value !== undefined) return value;
  if (value && typeof value === 'object') {
    if (value.value !== undefined) return value;
    if (value.text !== undefined) return value.text;
    if (value.values !== undefined) return value.values;
  }
  return value;
}

function wxNumber(value) {
  value = wxShape(value);
  if (Array.isArray(value)) value = value[0];
  if (value && typeof value === 'object' && value.value !== undefined) value = value.value;
  var n = typeof value === 'number' ? value : parseFloat(value);
  return isFinite(n) ? n : null;
}

function wxCelsius(value) {
  var raw = value, unit = '';
  if (raw && typeof raw === 'object') {
    if (raw.numericValue !== undefined) raw = raw.numericValue;
    unit = String(raw.unit || '').toLowerCase();
  }
  var n = wxNumber(raw);
  if (n === null) return null;
  if (unit.indexOf('f') !== -1 || (typeof raw === 'string' && /f\s*$/i.test(raw))) n = (n - 32) * 5 / 9;
  else if (unit === 'k' || unit.indexOf('kelvin') !== -1) n -= 273.15;
  return Math.round(n);
}

function wxCondition(value, day) {
  value = wxShape(value);
  if (value && typeof value === 'object' && value.value !== undefined) value = value.value;
  var numeric = typeof value === 'number' ? value : (typeof value === 'string' && /^\s*\d+\s*$/.test(value) ? parseInt(value, 10) : NaN);
  if (isFinite(numeric)) {
    if (numeric >= 0 && numeric <= 99) return numeric;
    if (numeric >= 200 && numeric < 300) return 95;
    if (numeric >= 300 && numeric < 600) return 61;
    if (numeric >= 600 && numeric < 700) return 71;
    if (numeric >= 700 && numeric < 800) return 45;
    if (numeric === 800) return 0;
    if (numeric > 800 && numeric < 900) return 3;
    return day ? 3 : 1;
  }
  var text = String(value || '').toLowerCase().replace(/[_-]+/g, ' ');
  if (/thunder|storm|lightning/.test(text)) return 95;
  if (/snow|sleet|ice|blizzard/.test(text)) return 71;
  if (/rain|drizzle|shower/.test(text)) return /heavy|moderate|downpour|strong/.test(text) ? 65 : 61;
  if (/fog|mist|haze/.test(text)) return 45;
  if (/clear|sun|fair/.test(text)) return 0;
  if (/cloud|overcast/.test(text)) return /partly|mostly/.test(text) ? 2 : 3;
  return day ? 3 : 1;
}

function wxSeries(properties, name, shape) {
  var value = properties[name];
  if (!value) return null;
  if (value.series) value = value.series;
  if (shape && value[shape] && value[shape].values) return value[shape].values;
  if (value.values) return value.values;
  return null;
}

function wxSeriesUnit(properties, name, shape) {
  var value = properties[name];
  if (!value) return '';
  if (value.series) value = value.series;
  return value[shape] && value[shape].unit ? value[shape].unit : '';
}

function wxForecast(properties) {
  var daily = properties.daily || properties.forecast;
  if (daily && daily.series) daily = daily.series;
  if (daily && !Array.isArray(daily) && Array.isArray(daily.days)) daily = daily.days;
  if (daily && !Array.isArray(daily) && Array.isArray(daily.values)) daily = daily.values;
  var highs = wxSeries(properties, 'daily_high', 'numericValue');
  var lows = wxSeries(properties, 'daily_low', 'numericValue');
  var codes = wxSeries(properties, 'daily_condition_code', 'longText') ||
    wxSeries(properties, 'daily_condition', 'shortText');
  if (!Array.isArray(daily) && highs && lows) {
    daily = [];
    var highUnit = wxSeriesUnit(properties, 'daily_high', 'numericValue');
    var lowUnit = wxSeriesUnit(properties, 'daily_low', 'numericValue');
    for (var i = 0; i < Math.min(7, highs.length, lows.length); i++) {
      daily.push({
        high: { value: highs[i], unit: highUnit },
        low: { value: lows[i], unit: lowUnit },
        code: codes && codes[i]
      });
    }
  }
  if (!Array.isArray(daily) || daily.length < 7) return null;
  var result = [];
  for (var j = 0; j < 7; j++) {
    var item = daily[j] || {};
    var high = wxCelsius(item.high !== undefined ? item.high : (item.max !== undefined ? item.max :
      (item.temperature_2m_max !== undefined ? item.temperature_2m_max :
        (item.temperatureMax !== undefined ? item.temperatureMax : item.maxTemp))));
    var low = wxCelsius(item.low !== undefined ? item.low : (item.min !== undefined ? item.min :
      (item.temperature_2m_min !== undefined ? item.temperature_2m_min :
        (item.temperatureMin !== undefined ? item.temperatureMin : item.minTemp))));
    var code = item.code !== undefined ? item.code :
      (item.weathercode !== undefined ? item.weathercode :
        (item.condition_code !== undefined ? item.condition_code :
          (item.condition !== undefined ? item.condition : (codes && codes[j]))));
    if (high === null || low === null || code === undefined || code === null) return null;
    result.push(wxCondition(code, true), high + 50, low + 50);
  }
  return result;
}

function wxFromPlugin(data) {
  var envelope = data && (data.envelope || data.data || data);
  var instances = envelope && envelope.instances;
  if (!Array.isArray(instances) || !instances.length) return null;
  var instance = instances[0];
  for (var i = 0; i < instances.length; i++) {
    var p = instances[i].properties || {};
    var current = wxShape(p.current);
    var name = String(wxShape(p.name) || '').toLowerCase();
    if (current === true || current === 1 || /current|gps|location/.test(name)) { instance = instances[i]; break; }
  }
  var properties = instance.properties || {};
  var condition = properties.condition_code !== undefined ? properties.condition_code : properties.condition;
  var rawDay = wxShape(properties.isDay !== undefined ? properties.isDay : properties.is_day);
  if (rawDay && typeof rawDay === 'object' && rawDay.value !== undefined) rawDay = rawDay.value;
  var day;
  if (rawDay === undefined || rawDay === null) {
    var sunrise = wxTimestamp(properties.sunrise), sunset = wxTimestamp(properties.sunset), now = Date.now();
    day = sunrise !== null && sunset !== null ? now >= sunrise && now < sunset : true;
  } else {
    day = rawDay === true || rawDay === 1 || String(rawDay).toLowerCase() === 'true' || String(rawDay) === '1';
  }
  var temperature = wxCelsius(properties.temperature);
  if (temperature === null || condition === undefined || condition === null) return null;
  var weather = { TEMP: temperature, WCODE: wxCondition(condition, day), WDAY: day ? 1 : 0 };
  var forecast = wxForecast(properties);
  if (forecast) weather.FC = forecast;
  return weather;
}

function wxTimestamp(value) {
  value = wxShape(value);
  if (value && typeof value === 'object' && value.value !== undefined) value = value.value;
  if (typeof value === 'string' && isNaN(Number(value))) {
    var parsed = Date.parse(value);
    return isNaN(parsed) ? null : parsed;
  }
  var n = Number(value);
  if (!isFinite(n)) return null;
  return n < 100000000000 ? n * 1000 : n;
}

function requestWeather(force) {
  try { if (!LITE_OPTS.meteo && Pebble.getActiveWatchInfo().platform === 'aplite') return; } catch (err) {}
  if (force !== true && recent('wxt', 60)) return;
  var source = weatherPluginSource();
  if (!source) { fetchWeather(force); return; }
  // Les sources météo du téléphone suivent sa position GPS, pas la ville choisie dans les réglages.
  if (localStorage.getItem('mode') !== 'gps') { fetchWeather(force); return; }
  var properties = ['temperature', 'condition', 'isDay', 'forecast', 'daily'];
  Object.keys(source.properties).forEach(function (name) {
    if (properties.indexOf(name) === -1) properties.push(name);
  });
  var settled = false, subscription = null;
  var timeout = setTimeout(fallback, 5000);
  function unsubscribe() {
    if (subscription && typeof subscription.unsubscribe === 'function') subscription.unsubscribe();
  }
  function fallback() {
    if (settled) return;
    settled = true;
    clearTimeout(timeout);
    unsubscribe();
    fetchWeather(true);
  }
  function onData(data) {
    if (settled) return;
    var weather = wxFromPlugin(data);
    if (!weather) return;
    settled = true;
    clearTimeout(timeout);
    unsubscribe();
    stamp('wxt');
    var pLabel = 'Plugin Pebble (' + source.name + ')';
try { localStorage.setItem('wx_src', pLabel); } catch (err) {}
console.log('[WX] Source:', pLabel);
    try { localStorage.setItem('wxv', JSON.stringify([weather, Date.now()])); } catch (err) {}
    sendToWatch(weather);
  }
  try {
    subscription = Pebble.subscribeToSource({
      category: 'weather',
      item: 'location',
      properties: properties,
      onData: onData,
      onError: fallback
    });
    if (settled) unsubscribe();
  } catch (err) { fallback(); }
}

function pushGps(force) {
  if (force !== true && recent('gpst', 60)) return;     // position : au plus une fois par heure
  stamp('gpst');
  navigator.geolocation.getCurrentPosition(function (pos) {
    localStorage.setItem('wlat', pos.coords.latitude);
    localStorage.setItem('wlon', pos.coords.longitude);
    sendToWatch({
      LAT: Math.round(pos.coords.latitude * 10000),
      LON: Math.round(pos.coords.longitude * 10000),
      CITYNAME: pos.coords.latitude.toFixed(1) + '/' + pos.coords.longitude.toFixed(1)
    }, wxNow);
  }, function () {}, { timeout: 30000, maximumAge: 3600000 });
}

// Type de montre envoye par l'application au demarrage (1 = Aplite) : memorise pour la page de reglages.
Pebble.addEventListener('appmessage', function (e) {
  if (e && e.payload && 'PLAT' in e.payload) localStorage.setItem('plat', String(e.payload.PLAT));
});

Pebble.addEventListener('ready', function () {
  // Decalage horaire du telephone (utile a l'Aplite / emulateur) : envoye seulement s'il a change.
  var tz = String(-new Date().getTimezoneOffset());
  if (localStorage.getItem('tzsent') !== tz) { localStorage.setItem('tzsent', tz); sendToWatch({ TZOFF: parseInt(tz, 10) }); }
  if (localStorage.getItem('mode') === 'gps') pushGps();
  // Derniere meteo connue (moins de 3 h) renvoyee sans reseau : la montre la retrouve meme apres une reinstallation.
  try {
    var cw = JSON.parse(localStorage.getItem('wxv'));
    if (cw && Date.now() - cw[1] < 3 * 3600000 && (LITE_OPTS.meteo || Pebble.getActiveWatchInfo().platform !== 'aplite')) sendToWatch(cw[0]);
  } catch (err) {}
  requestWeather();
  setInterval(function () { requestWeather(); }, 60 * 60 * 1000);
});

// ---- Page de reglages : anglais ou hebreu selon la langue du telephone.
var STR = {
  en: {
    dir: 'ltr', loc: 'Location', tz: 'Time zone', tzdef: 'Default', o_city: 'City from the list', o_gps: 'Phone GPS (updated at launch)',
    o_man: 'Manual coordinates', city: 'City', latlon: 'Latitude / Longitude (manual)',
    candle: 'Candle lighting (minutes before sunset)', o_cauto: 'Auto (40 in Jerusalem, 20 elsewhere)',
    hol: 'Holidays', o_hauto: 'Auto (by location)', o_hil: 'Israel (1 day)', o_hdi: 'Diaspora (2 days)',
    lang: 'Language', o_lhe: 'עברית (Hebrew)', o_len: 'English',
    f_pat: 'Colored backgrounds', o_k0: 'Pattern 1', o_k1: 'Automatic (no similar colors side by side)', o_k2: 'My own colors',
    disp: 'Background style', o_d0: 'Grid, no colored backgrounds', o_d1: 'No grid, colored backgrounds',
    tim: 'Size of the times', o_t0: 'Normal', o_t1: 'Large digits',
    fmts: 'Formats', fmtnote: 'Auto follows the language and settings of the watch.', fmtdata: 'Data layout: Clock (12/24 h) applies to the main time and the 7 prayer times (not to sunrise/sunset, always 24 h). Leading zero applies to the main time only. Date order applies to the small date at top left only. Temperature applies to the city temperature and the 7-day forecast.',
    f_clock: 'Clock', o_c0: 'Auto (watch setting)', o_c1: '24-hour', o_c2: '12-hour',
    f_lz: 'Leading zero in hours', o_l0: 'Auto (24-hour: 08:05, 12-hour: 8:05)', o_l1: 'Always (08:05)', o_l2: 'Never (8:05)',
    f_date: 'Date order', o_e0: 'Auto (watch language)', o_e1: 'Day/Month', o_e2: 'Month/Day',
    f_temp: 'Temperature', o_p0: 'Auto (watch language)', o_p1: 'Celsius (\u00b0C)', o_p2: 'Fahrenheit (\u00b0F)',
    lbl: '3-letter titles (צאת, פלג, מ״ג): position (Hebrew only; other watches: simplified layout only)', o_q0: 'On the side (stacked)', o_q1: 'Above the time', o_q2: 'Below the time',
    simple: 'Layout', o_s0: 'Full (all lines)', o_s1: 'Simplified (no molad, Rosh Chodesh, next holiday)', o_s2: 'Simplified, data layout (7-day weather, Hebrew titles)', o_s3: 'Custom (free layout, see Disposition below)', sleepg: 'Sleep goal (data layout)', o_g12: '6 h', o_g13: '6.5 h', o_g14: '7 h', o_g15: '7.5 h', o_g16: '8 h', o_g17: '8.5 h', o_g18: '9 h', o_g19: '9.5 h', o_g20: '10 h',
    f_inv: 'Colors', o_i0: 'White text on black', o_i1: 'Black text on white',
    opin: 'Halachic opinions', opinnote: 'Default: Rabbi Ovadia Yosef.',
    alot: 'Alot HaShachar (עלות השחר)', o_a0: '72 proportional min (Rav Ovadia)', o_a1: '72 fixed min',
    o_a2: '90 fixed min', o_a3: '90 proportional min', o_a4: '16.1° below the horizon',
    tzeit: 'Tzeit HaKochavim (צאת הכוכבים)', o_z0: '13.5 proportional min (Rav Ovadia)',
    o_z1: '8.5° below the horizon', o_z2: '18 fixed min', o_z3: '24 fixed min (Baal HaTanya)',
    o_z4: '40 fixed min (Chazon Ish)', o_z5: '72 fixed min (Rabbenu Tam)', o_z6: '72 proportional min (Rabbenu Tam)',
    base: 'End of Shema and Tefila (סוף זמן ק״ש ותפילה)', o_b0: 'Gra (sunrise to sunset)',
    o_b1: 'Magen Avraham (alot to tzeit)',
    mincha: 'Mincha Gedola (מנחה גדולה)', o_m0: 'Standard (30 proportional min after Chatzot)',
    o_m1: 'Lehumra (at least 30 fixed min after Chatzot)',
    rnd: 'Minute rounding', o_r0: 'By time (sunset and nightfall round up)', o_r1: 'Always down',
    o_r2: 'Always up', o_r3: 'Nearest minute',
    cc_t2: 'Look of each row', cc_n2: 'Tap a cell, then choose the look of its whole row.',
    cc_m: ['Normal (black)', 'White', 'Checkerboard (black first)', 'Checkerboard (white first)'],
    cc_e: ['Battery', 'Weather', 'Bluetooth'],
    cc_t: 'Background color of each cell', cc_n: 'Tap a cell, then choose its color. Applies when the style is "colored backgrounds".', cc_def: 'Default', cc_rst: 'Reset all cells', cc_b: 'Black', cc_w: 'White',
    cc_pal: ['Oxford blue', 'Dark green', 'Imperial purple', 'Bulgarian rose', 'Cobalt blue', 'Duke blue', 'Midnight green', 'Indigo', 'Dark red', 'Army green', 'Dark gray', 'Black'],
    cc_lab: [[], ['Day', 'Date', 'Hebrew day'], ['Sunrise', 'Time', 'Sunset'], ['Weather', 'City', 'Temp.'], ['Molad', 'Date'], ['R. Chodesh', 'Date'], ['End Tef.', 'End Shema', 'Tefilin', 'Alot'], ['Tzeit', 'Plag', 'Mincha'], ['Next holiday'], ['Moon', 'Parasha', 'Battery']],
    save: 'Save', foot: 'After saving, the watch computes everything by itself, with no phone or internet.'
  },
  he: {
    dir: 'rtl', loc: 'מיקום', tz: 'אזור זמן', tzdef: 'ברירת מחדל', o_city: 'עיר מהרשימה', o_gps: 'GPS של הטלפון (מתעדכן בהפעלה)',
    o_man: 'קואורדינטות ידניות', city: 'עיר', latlon: 'קו רוחב / קו אורך (ידני)',
    candle: 'הדלקת נרות (דקות לפני השקיעה)', o_cauto: 'אוטומטי (40 בירושלים, 20 במקומות אחרים)',
    hol: 'חגים', o_hauto: 'אוטומטי (לפי המיקום)', o_hil: 'ארץ ישראל (יום אחד)', o_hdi: 'חו״ל (יומיים)',
    lang: 'שפה (Language)', o_lhe: 'עברית', o_len: 'English',
    f_pat: 'רקעים צבעוניים', o_k0: 'דפוס 1', o_k1: 'אוטומטי (בלי צבעים דומים זה לצד זה)', o_k2: 'צבעים משלי',
    disp: 'סגנון רקע', o_d0: 'עם רשת, בלי רקע צבעוני', o_d1: 'בלי רשת, עם רקע צבעוני',
    tim: 'גודל הזמנים', o_t0: 'רגיל', o_t1: 'ספרות גדולות',
    fmts: 'תבניות', fmtnote: 'אוטומטי = לפי השפה וההגדרות של השעון.', fmtdata: 'פריסת נתונים: שעון (12/24) חל על השעה הראשית ועל 7 זמני היום (לא על זריחה/שקיעה, תמיד 24 שעות). אפס מוביל חל על השעה הראשית בלבד. סדר התאריך חל על התאריך הקטן בפינה השמאלית העליונה בלבד. טמפרטורה חלה על הטמפרטורה בעיר ועל תחזית 7 הימים.',
    f_clock: 'שעון', o_c0: 'אוטומטי (הגדרת השעון)', o_c1: '24 שעות', o_c2: '12 שעות',
    f_lz: 'אפס מוביל בשעות', o_l0: 'אוטומטי (24 שעות: 08:05, 12 שעות: 8:05)', o_l1: 'תמיד (08:05)', o_l2: 'אף פעם (8:05)',
    f_date: 'סדר התאריך', o_e0: 'אוטומטי (שפת השעון)', o_e1: 'יום/חודש', o_e2: 'חודש/יום',
    f_temp: 'טמפרטורה', o_p0: 'אוטומטי (שפת השעון)', o_p1: 'צלזיוס (\u00b0C)', o_p2: 'פרנהייט (\u00b0F)',
    lbl: 'כותרות בשלוש אותיות (צאת, פלג, מ״ג): מיקום (בעברית בלבד; בשאר השעונים רק בתצוגה מפושטת)', o_q0: 'בצד (אחת מתחת לשנייה)', o_q1: 'מעל השעה', o_q2: 'מתחת לשעה',
    simple: 'פריסה', o_s0: 'מלאה (כל השורות)', o_s1: 'מפושטת (בלי מולד, ראש חודש וחג הבא)', o_s2: 'מפושטת, פריסת נתונים (מזג אוויר ל-7 ימים)', o_s3: 'אישית (פריסה חופשית, ראו "Disposition" למטה)', sleepg: 'יעד שינה (פריסת נתונים)', o_g12: '6 ש׳', o_g13: '6.5 ש׳', o_g14: '7 ש׳', o_g15: '7.5 ש׳', o_g16: '8 ש׳', o_g17: '8.5 ש׳', o_g18: '9 ש׳', o_g19: '9.5 ש׳', o_g20: '10 ש׳',
    f_inv: 'צבעים', o_i0: 'כתב לבן על רקע שחור', o_i1: 'כתב שחור על רקע לבן',
    opin: 'דעות הלכתיות', opinnote: 'ברירת מחדל: הרב עובדיה יוסף.',
    alot: 'עלות השחר (Alot HaShachar)', o_a0: '72 דקות זמניות (הרב עובדיה)', o_a1: '72 דקות קבועות',
    o_a2: '90 דקות קבועות', o_a3: '90 דקות זמניות', o_a4: '16.1° מתחת לאופק',
    tzeit: 'צאת הכוכבים (Tzeit HaKochavim)', o_z0: '13.5 דקות זמניות (הרב עובדיה)',
    o_z1: '8.5° מתחת לאופק', o_z2: '18 דקות קבועות', o_z3: '24 דקות קבועות (בעל התניא)',
    o_z4: '40 דקות קבועות (החזון איש)', o_z5: '72 דקות קבועות (רבנו תם)', o_z6: '72 דקות זמניות (רבנו תם)',
    base: 'סוף זמן ק״ש ותפילה (Shema / Tefila)', o_b0: 'הגר״א (מהנץ עד השקיעה)',
    o_b1: 'מגן אברהם (מעלות עד צאת)',
    mincha: 'מנחה גדולה (Mincha Gedola)', o_m0: 'רגיל (חצי שעה זמנית אחרי חצות)',
    o_m1: 'לחומרא (לפחות 30 דקות קבועות אחרי חצות)',
    rnd: 'עיגול דקות', o_r0: 'לפי הזמן (שקיעה וצאת הכוכבים כלפי מעלה)', o_r1: 'תמיד כלפי מטה',
    o_r2: 'תמיד כלפי מעלה', o_r3: 'לדקה הקרובה',
    cc_t2: 'מראה כל שורה', cc_n2: 'לחצו על תא ובחרו את מראה כל השורה.',
    cc_m: ['רגיל (שחור)', 'לבן', 'דמקה (שחור ראשון)', 'דמקה (לבן ראשון)'],
    cc_e: ['סוללה', 'מזג אוויר', 'בלוטות׳'],
    cc_t: 'צבע הרקע של כל תא', cc_n: 'לחצו על תא ובחרו צבע. פועל כשהסגנון הוא "רקעים צבעוניים".', cc_def: 'ברירת מחדל', cc_rst: 'איפוס כל התאים', cc_b: 'שחור', cc_w: 'לבן',
    cc_pal: ['כחול אוקספורד', 'ירוק כהה', 'סגול אימפריאלי', 'ורד בולגרי', 'כחול קובלט', 'כחול דיוק', 'ירוק חצות', 'אינדיגו', 'אדום כהה', 'ירוק צבא', 'אפור כהה', 'שחור'],
    cc_lab: [[], ['יום', 'תאריך', 'יום עברי'], ['זריחה', 'שעה', 'שקיעה'], ['מזג אוויר', 'עיר', 'טמפ׳'], ['מולד', 'תאריך'], ['ר״ח', 'תאריך'], ['ס״ת', 'ס״ש', 'תפילין', 'עלות'], ['צאת', 'פלג', 'מנחה'], ['החג הבא'], ['ירח', 'פרשה', 'סוללה']],
    save: 'שמירה', foot: 'לאחר השמירה השעון מחשב הכול בעצמו, בלי טלפון ובלי אינטרנט.'
  }
};

// Execute dans la page de reglages (navigateur du telephone) : construit le formulaire.
function pageMain(cur, C, S, plat, LO) {
  var lite = plat === 'aplite';   // Aplite : version allegee, certains reglages n'existent pas
  var lg = String(navigator.language || 'en').toLowerCase();
  var T = (lg.indexOf('he') === 0 || lg.indexOf('iw') === 0) ? S.he : S.en;
  document.documentElement.dir = T.dir;
  function $(i) { return document.getElementById(i); }
  function opts(list) {
    return list.map(function (o) { return '<option value="' + o[0] + '">' + (T[o[1]] || o[1]) + '</option>'; }).join('');
  }
  var cities = C.map(function (c, i) { return [i, c[0] + ' / ' + c[1]]; });
  function cityOff(i) { return (C[parseInt(i, 10)] || C[0])[5]; }
  var tzOpts = [];
  for (var tm = -720; tm <= 840; tm += 15) {
    var ta = Math.abs(tm);
    tzOpts.push([tm, (tm < 0 ? '-' : '+') + Math.floor(ta / 60) + ':' + (ta % 60 < 10 ? '0' : '') + (ta % 60)]);
  }
  var SEL = [
    ['mode', 'loc', [['city', 'o_city'], ['gps', 'o_gps'], ['manual', 'o_man']]],
    ['city', 'city', cities],
    ['tzoff', 'tz', tzOpts],
    'LATLON',
    ['candle', 'candle', [[0, 'o_cauto'], [18, '18'], [20, '20'], [22, '22'], [30, '30'], [40, '40']]],
    ['israel', 'hol', [[0, 'o_hauto'], [1, 'o_hil'], [2, 'o_hdi']]],
    ['lang', 'lang', [[0, 'o_lhe'], [1, 'o_len']]],
    ['simple', 'simple', [[0, 'o_s0'], [1, 'o_s1'], [2, 'o_s2'], [3, 'o_s3']]],
    ['sleepg', 'sleepg', [[12, 'o_g12'], [13, 'o_g13'], [14, 'o_g14'], [15, 'o_g15'], [16, 'o_g16'], [17, 'o_g17'], [18, 'o_g18'], [19, 'o_g19'], [20, 'o_g20']]],
    ['bigz', 'tim', [[0, 'o_t0'], [1, 'o_t1']]],
    ['lbl', 'lbl', [[0, 'o_q0'], [1, 'o_q1'], [2, 'o_q2']]],
    ['style', 'disp', [[0, 'o_d0'], [1, 'o_d1']]],
    ['pat', 'f_pat', [[0, 'o_k0'], [1, 'o_k1'], [2, 'o_k2']]],
    ['f_inv', 'f_inv', [[0, 'o_i0'], [1, 'o_i1']]],
    'COLORS',
    'FMT',
    ['f_clock', 'f_clock', [[0, 'o_c0'], [1, 'o_c1'], [2, 'o_c2']]],
    ['f_lz', 'f_lz', [[0, 'o_l0'], [1, 'o_l1'], [2, 'o_l2']]],
    ['f_date', 'f_date', [[0, 'o_e0'], [1, 'o_e1'], [2, 'o_e2']]],
    ['f_temp', 'f_temp', [[0, 'o_p0'], [1, 'o_p1'], [2, 'o_p2']]],
    'OPIN',
    ['o_alot', 'alot', [[0, 'o_a0'], [1, 'o_a1'], [2, 'o_a2'], [3, 'o_a3'], [4, 'o_a4']]],
    ['o_tzeit', 'tzeit', [[0, 'o_z0'], [1, 'o_z1'], [2, 'o_z2'], [3, 'o_z3'], [4, 'o_z4'], [5, 'o_z5'], [6, 'o_z6']]],
    ['o_base', 'base', [[0, 'o_b0'], [1, 'o_b1']]],
    ['o_lehumra', 'mincha', [[0, 'o_m0'], [1, 'o_m1']]],
    ['o_round', 'rnd', [[0, 'o_r0'], [1, 'o_r1'], [2, 'o_r2'], [3, 'o_r3']]]
  ];
  var BW = plat === 'diorite' || plat === 'flint' || lite;
  var PALH = ['#000055', '#005500', '#550055', '#550000', '#0055AA', '#0000AA', '#005555', '#5500AA', '#AA0000', '#555500', '#555555', '#000000'];
  // Fonds colores (reglage "pat") : 0 = motif de la photo, 1 = automatique, 2 = couleurs choisies (ancien tirage).
  // Index = ligne*4 + colonne ; valeur = numero de couleur dans PALH (1 a 12), 0 = pas de motif pour cette case.
  var IMG = [0, 0, 0, 0,  3, 2, 3, 0,  2, 6, 2, 0,  5, 4, 5, 0,  2, 1, 0, 0,  1, 3, 0, 0,  4, 2, 6, 4,  9, 5, 9, 0,  4, 0, 0, 0,  1, 2, 3, 0];
  function nearSame(a, b) {   // deux couleurs qui semblent identiques (une seule marche d'ecart sur un canal)
    var x = PALH[a - 1], y = PALH[b - 1], s = 0;
    for (var i = 1; i <= 5; i += 2) { var d = (parseInt(x.substr(i, 2), 16) - parseInt(y.substr(i, 2), 16)) / 85; s += d * d; }
    return s <= 1;
  }
  function touches(a, b) {   // partage un bord (pas seulement un coin)
    var hx = Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x);
    var vy = Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y);
    return (vy > 0 && (a.x + a.w === b.x || b.x + b.w === a.x)) || (hx > 0 && (a.y + a.h === b.y || b.y + b.h === a.y));
  }
  function imageTones(list, CC) {   // motif de la photo, sauf case choisie par l'utilisateur
    list.forEach(function (c) { var k = IMG[c.r * 4 + c.c]; if (k && !CC[c.r * 4 + c.c]) c.d = k; });
  }
  function autoTones(list, CC) {   // aucune case voisine n'a la meme couleur ni une couleur quasi identique
    var ORDER = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12];
    list.forEach(function (c) { c.k = CC[c.r * 4 + c.c] || 0; });
    list.forEach(function (c) {
      if (c.k) return;
      var nb = [];
      list.forEach(function (o) { if (o !== c && o.k && touches(c, o)) nb.push(o.k); });
      var pick = 0;
      for (var n = 0; n < ORDER.length && !pick; n++) {
        var k = ORDER[n], ok = true;
        for (var m = 0; m < nb.length; m++) { if (nb[m] === k || nearSame(k, nb[m])) { ok = false; break; } }
        if (ok) pick = k;
      }
      c.k = pick || 1;
    });
    list.forEach(function (c) { if (!CC[c.r * 4 + c.c]) c.d = c.k; });
  }
  var HEB = T.dir === 'rtl';
  function colorEditor() {
    var sel = null;
    function liteCells() {
      var L = T.cc_lab, e = T.cc_e, out = [];
      function add(r, c, x, y, w, h, t) { out.push({ r: r, c: c, x: x, y: y, w: w, h: h, d: 0, t: t }); }
      [0, 48, 96].forEach(function (x, c) { add(1, c, x, 18, 48, 14, L[1][c]); });
      add(2, 0, 0, 32, 34, 44, L[2][0]); add(2, 1, 34, 32, 76, 44, L[2][1]); add(2, 2, 110, 32, 34, 44, L[2][2]);
      [0, 36, 72, 108].forEach(function (x, c) { add(3, c, x, 76, 36, 40, L[6][c]); });
      [0, 48, 96].forEach(function (x, c) { add(4, c, x, 116, 48, 38, L[7][c]); });
      add(5, 0, 0, 154, 34, 14, e[0]); add(5, 1, 34, 154, 76, 14, e[1]); add(5, 2, 110, 154, 34, 14, e[2]);
      return { c: out, H: 168, top: 18 };
    }
    function cells() {
      if (lite) return liteCells();
      var simple = $('simple') && $('simple').value !== '0', bigz = $('bigz') && $('bigz').value === '1', round = plat === 'chalk';
      var rht = bigz ? [12, 12, 38, 14, 12, 12, 26, 15, 14, 13] : [13, 13, 40, 14, 12, 12, 24, 13, 14, 13];
      if (simple) {
        var fr = rht[4] + rht[5] + rht[8];
        rht[4] = rht[5] = rht[8] = 0;
        var tot = rht[6] + rht[7] + fr;   // 4 cases un peu plus basses, 3 cases un peu plus hautes
        rht[6] = Math.floor(tot / 2);
        rht[7] = tot - rht[6];
      }
      if (round) { rht[0] += 2; rht[1] -= 2; }
      var ry = [0];
      for (var i = 0; i < 10; i++) ry.push(ry[i] + Math.floor(rht[i] * 168 / 168));
      var lb = T.cc_lab, out = [], n = 0, TONE = [1, 3, 4, 2];
      TONE = [1, 2, 3, 4];
      function add(r, c, x, w, forced) {
        var y = ry[r], h = ry[r + 1];
        if (r === 1 && round) { y = ry[0]; h = ry[1]; } else if (r === 0 && round) { y = ry[1]; h = ry[2]; }
        var d = TONE[n & 3]; n++;
        if (forced) d = forced;
        out.push({ r: r, c: c, x: x, y: y, h: h - y, w: w, d: BW ? 0 : d, t: (lb[r] || [])[c] || '' });
      }
      if (round) { /* chalk : la 2e ligne (jour) est resserree au centre */
        add(1, 0, 26, 28); add(1, 1, 54, 38); add(1, 2, 92, 26);
      } else { add(1, 0, 0, 48); add(1, 1, 48, 48); add(1, 2, 96, 48); }
      add(2, 0, 0, 34); add(2, 1, 34, 76); add(2, 2, 110, 34);
      add(3, 0, 0, 34); add(3, 1, 34, 76); add(3, 2, 110, 34);
      if (!simple) { add(4, 0, 90, 54, 2); add(4, 1, 0, 90, 2); add(5, 0, 90, 54, 5); add(5, 1, 0, 90, 5); }
      add(6, 0, 0, 36); add(6, 1, 36, 36); add(6, 2, 72, 36); add(6, 3, 108, 36);
      add(7, 0, 0, 48, 12); add(7, 1, 48, 48, 12); add(7, 2, 96, 48, 12);
      if (!simple) add(8, 0, 0, 144);
      if (round) add(9, 0, 0, 144); else { add(9, 0, 0, 20); add(9, 1, 20, 90); add(9, 2, 110, 34); }
      var pat = $('pat') ? parseInt($('pat').value, 10) : 0;
      if (pat === 0) imageTones(out, CC);
      else if (pat === 1) autoTones(out, CC);
      return { c: out, H: ry[10] };
    }
    function colOf(cell) {
      var v = CC[cell.r * 4 + cell.c];
      if (lite) { var m = CC[cell.r * 4]; return (m === 1 || (m === 2 && cell.c % 2 === 1) || (m === 3 && cell.c % 2 === 0)) ? '#ffffff' : '#000000'; }
      if (BW) return v === 2 ? '#ffffff' : '#000000';
      return PALH[(v ? v : cell.d) - 1];
    }
    function render() {
      var g = cells(), S = 2, html = '<div dir="ltr" style="position:relative;width:' + (144 * S) + 'px;height:' + (g.H * S) + 'px;margin:12px auto;background:#222;border:3px solid #666;border-radius:8px">';
      html += '<div style="position:absolute;left:0;top:0;width:' + (144 * S) + 'px;height:' + ((lite ? 17 : 13) * S) + 'px;background:#555"></div>';
      g.c.forEach(function (c, i) {
        var bg = colOf(c), fg = BW && bg === '#ffffff' ? '#000' : '#fff';
        html += '<div data-i="' + i + '" style="position:absolute;box-sizing:border-box;left:' + (c.x * S) + 'px;top:' + (c.y * S) + 'px;width:' + (c.w * S) + 'px;height:' + (c.h * S) + 'px;background:' + bg + ';color:' + fg + ';font-size:10px;display:flex;align-items:center;justify-content:center;text-align:center;overflow:hidden;cursor:pointer;border:' + ((sel !== null && (lite ? c.r === g.c[sel].r : sel === i)) ? '2px solid #ffb000' : '1px solid #0b1530') + '">' + c.t + '</div>';
      });
      html += '</div>';
      $('ccw').innerHTML = html;
      var p = '';
      if (sel !== null) {
        p += '<div dir="ltr" style="display:flex;flex-wrap:wrap;gap:8px;justify-content:center;margin:6px 0">';
        if (!lite) p += '<div data-v="0" style="padding:8px 10px;border-radius:8px;background:#1b2a55;font-size:13px;cursor:pointer">' + T.cc_def + '</div>';
        var N = lite ? 4 : BW ? 2 : 12;
        for (var k = 0; k < N; k++) {
          if (lite) {
            var bgs = ['#000', '#fff', 'linear-gradient(90deg,#000 50%,#fff 50%)', 'linear-gradient(90deg,#fff 50%,#000 50%)'];
            p += '<div data-v="' + k + '" style="width:130px;padding:6px;border-radius:8px;background:#1b2a55;font-size:12px;cursor:pointer;text-align:center"><div style="height:22px;border:1px solid #7f93c9;background:' + bgs[k] + ';margin-bottom:4px"></div>' + T.cc_m[k] + '</div>';
            continue;
          }
          var hx = BW ? (k ? '#ffffff' : '#000000') : PALH[k], nm = BW ? (k ? T.cc_w : T.cc_b) : T.cc_pal[k];
          p += '<div data-v="' + (k + 1) + '" title="' + nm + '" style="width:44px;height:44px;border-radius:8px;background:' + hx + ';border:2px solid #7f93c9;cursor:pointer"></div>';
        }
        p += '</div><div style="text-align:center;font-size:13px;color:#9fb4e8">' + (sel !== null ? '' : '') + '</div>';
      }
      p += '<button type="button" id="ccr" style="margin-top:8px;background:#1b2a55;color:#fff;font-size:14px;padding:9px">' + T.cc_rst + '</button>';
      $('ccp').innerHTML = p;
      var els = $('ccw').querySelectorAll('[data-i]');
      for (var e = 0; e < els.length; e++) els[e].onclick = function () { sel = parseInt(this.getAttribute('data-i'), 10); render(); };
      var vs = $('ccp').querySelectorAll('[data-v]');
      for (var f = 0; f < vs.length; f++) vs[f].onclick = function () {
        var c = cells().c[sel];
        if (lite) CC[c.r * 4] = parseInt(this.getAttribute('data-v'), 10);
        else CC[c.r * 4 + c.c] = parseInt(this.getAttribute('data-v'), 10);
        render();
      };
      $('ccr').onclick = function () { for (var q = 0; q < 40; q++) CC[q] = 0; render(); };
    }
    function vis() {
      $('ccbox').style.display = (lite || ($('style') && $('style').value === '1')) ? 'block' : 'none';
      if ($('patbox')) $('patbox').style.display = ($('style') && $('style').value === '1') ? 'block' : 'none';
      render();
    }
    ['style', 'simple', 'bigz', 'pat'].forEach(function (k) { if ($(k)) $(k).onchange = vis; });
    vis();
  }
  var h = '<div class="narrow"><h1>Zmanim Color</h1>';
  var ids = [];
  var NOLITE = ['style', 'simple', 'sleepg', 'pat'], LITEONLY = ['f_inv'];
  if (!LO.grands) { NOLITE.push('bigz'); NOLITE.push('lbl'); }
  if (!LO.bougies) NOLITE.push('candle');
  if (!LO.anglais) NOLITE.push('lang');
  SEL.forEach(function (s) {
    if (typeof s !== 'string' && (lite ? NOLITE : LITEONLY).indexOf(s[0]) >= 0) return;
    if (typeof s !== 'string' && s[0] === 'pat' && BW) return;   // noir et blanc : systeme d'origine, sans motif
    if (s === 'LATLON') {
      h += '<div id="w_latlon"><label>' + T.latlon + '</label><input id="lat" dir="ltr" placeholder="31.778" inputmode="decimal">' +
           '<input id="lon" dir="ltr" placeholder="35.235" inputmode="decimal" style="margin-top:6px"></div>';
    } else if (s === 'COLORS') {
      if (!lite || LO.lignes) h += '<div id="w_cc"><div id="ccbox" style="display:none"><label>' + (lite ? T.cc_t2 : T.cc_t) + '</label><small>' + (lite ? T.cc_n2 : T.cc_n) + '</small><div id="ccw"></div><div id="ccp"></div></div></div>';
    } else if (s === 'FMT') {
      h += '<h1 style="margin-top:26px">' + T.fmts + '</h1><small>' + T.fmtnote + '</small>' +
           '<small id="fmtdata" style="display:none;margin-top:6px"><b>' + T.fmtdata + '</b></small>';
    } else if (s === 'OPIN') {
      h += '<h1 style="margin-top:26px">' + T.opin + '</h1><small>' + T.opinnote + '</small>';
    } else {
      ids.push(s[0]);
      var sel1 = '<label>' + T[s[1]] + '</label><select id="' + s[0] + '">' + opts(s[2]) + '</select>';
      if (s[0] === 'tzoff') sel1 += ' <button id="tzdef" type="button">' + T.tzdef + '</button>';
      h += '<div id="w_' + s[0] + '">' + (s[0] === 'pat' ? '<div id="patbox" style="display:none">' + sel1 + '</div>' : sel1) + '</div>';
    }
  });
  // Prototype : disposition personnalisable, canevas de reference 144 x hauteur d'ecran. Chaque element
  // est place par X, Y (coin superieur gauche) et dimensionne par W, H, en pixels de reference
  // (memes unites que la montre, qui les met a l'echelle via DX()/DY()).
  // Catalogue limite a 3 elements pour cette premiere validation.
  // Catalogue. Variantes et tailles recopiees de main.c (draw_*_v, slot_natural_w/h) : a garder identiques.
  // w/h : une valeur, ou une liste par variante (la derniere vaut pour les suivantes).
  // font : la police agit sur cet element ; col : variantes ou la couleur agit (true = toutes).
  var ZMANIM = ['Alot', 'Netz', 'Shema MA', 'Shema Gra', 'Tefila', 'Chatzot', 'Mincha', 'Plag', 'Shkia', 'Tzeit', 'Allumage', 'Havdala', 'Tefilin'];
  var SLOTS_CAT = [
    { code: 'HDATE', tab: 'date', label: 'Date hebraique', w: [144, 40, 70, 55, 45], h: [24], sample: 'תשפ״ו', outline: true, font: true, col: true,
      v: ['Complete', 'Jour', 'Mois', 'Annee', 'Jour de semaine'] },
    { code: 'CLOCK', tab: 'date', label: 'Horloge', w: [144], h: [48], sample: '10:59', outline: true, col: [1, 2],
      v: ['Grands chiffres (decor meteo)', 'Police LECO', 'Chiffres pleins'] },
    { code: 'GDATE', tab: 'date', label: 'Date gregorienne', w: [36], h: [48, 20, 28, 24], sample: '30', col: true,
      v: ['Complete', 'Jour de semaine', 'Numero', 'Mois'] },
    { code: 'SUN', tab: 'zmanim', label: 'Lever / Coucher', w: [52], h: [24, 14], sample: '06:39', col: true, v: ['Les deux', 'Lever', 'Coucher'] },
    { code: 'MID', tab: 'statut', label: 'Pas / Sommeil', w: [44], h: [28, 14, 20], sample: 'Pas 8000', v: ['Les deux', 'Pas', 'Sommeil'] },
    { code: 'FETE', tab: 'zmanim', label: 'Prochaine fete', w: [48, 48, 144], h: [26, 22, 14], sample: 'Fete', font: true,
      v: ['Avec jauge', 'Sans jauge', 'Ligne complete'] },
    { code: 'BATTERY', tab: 'statut', label: 'Batterie', w: [20, 16, 20], h: [14], sample: '61', col: [1, 2], v: ['Icone', 'Nombre', 'Eclair'] },
    { code: 'CITY', tab: 'divers', label: 'Ville', w: [34], h: [20], sample: 'Netanya', v: ['Nom'] },
    { code: 'TEMP', tab: 'statut', label: 'Temperature', w: [25, 20, 44, 20], h: [15], sample: '18°', col: [0, 1, 2],
      v: ['Avec degre', 'Sans degre', 'Icone + temperature', 'Icone seule'] },
    { code: 'PARACHA', tab: 'zmanim', label: 'Paracha', w: [42], h: [20], sample: 'Paracha', font: true, col: true, v: ['Principale', 'Ligne du bas', 'Fete'] },
    { code: 'HORAIRES', tab: 'zmanim', label: 'Horaires', w: [140, 40], h: [30], sample: '7 horaires', font: true,
      col: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13], v: ['Grille de 7'].concat(ZMANIM) },
    { code: 'FORECAST7', tab: 'statut', label: 'Previsions 7 jours', w: [144], h: [52, 16], sample: 'Previsions', col: [0, 1],
      v: ['Complet', 'Maximales', 'Minimales', 'Icones', 'Jours'] },
    { code: 'MOLAD', tab: 'zmanim', label: 'Molad', w: [144], h: [16], sample: 'Molad', font: true, col: true, v: ['Ligne'] },
    { code: 'ROSH', tab: 'zmanim', label: 'Roch Hodech', w: [144, 100], h: [16], sample: 'Roch Hodech', font: true, col: true, v: ['Titre + dates', 'Dates'] },
    { code: 'BT', tab: 'statut', label: 'Bluetooth', w: [10], h: [10], sample: '•', v: ['Point'] }
  ];
  // Points de depart approximatifs pour le canevas, inspires du contenu des 3 dispositions integrees
  // (Full/Simple/Data). Ces dispositions empilent leurs lignes dynamiquement dans le firmware (pas de
  // X/Y fixes) : ceci n'est donc pas une reproduction pixel pres, seulement une base a ajuster ensuite.
  var LAYOUT_PRESETS = {
    full: [
      { code: 'HDATE', x: 0, y: 0, w: 144, h: 24, style: 0, outline: 0 },
      { code: 'CLOCK', x: 0, y: 24, w: 144, h: 48, style: 0, outline: 0 },
      { code: 'SUN', x: 0, y: 72, w: 52, h: 24, style: 0, outline: 0 },
      { code: 'TEMP', x: 60, y: 72, w: 25, h: 15, style: 0, outline: 0 },
      { code: 'BATTERY', x: 100, y: 72, w: 20, h: 14, style: 0, outline: 0 },
      { code: 'HORAIRES', x: 0, y: 96, w: 140, h: 30, style: 0, outline: 0 },
      { code: 'FETE', x: 0, y: 126, w: 48, h: 22, style: 1, outline: 0 },
      { code: 'PARACHA', x: 50, y: 126, w: 42, h: 20, style: 0, outline: 0 },
      { code: 'MOLAD', x: 0, y: 148, w: 144, h: 16, style: 0, outline: 0 }
    ],
    simple: [
      { code: 'HDATE', x: 0, y: 0, w: 144, h: 24, style: 0, outline: 0 },
      { code: 'CLOCK', x: 0, y: 24, w: 144, h: 48, style: 0, outline: 0 },
      { code: 'SUN', x: 0, y: 72, w: 52, h: 24, style: 0, outline: 0 },
      { code: 'TEMP', x: 60, y: 72, w: 25, h: 15, style: 0, outline: 0 },
      { code: 'BATTERY', x: 100, y: 72, w: 20, h: 14, style: 0, outline: 0 },
      { code: 'HORAIRES', x: 0, y: 96, w: 140, h: 30, style: 0, outline: 0 },
      { code: 'CITY', x: 0, y: 126, w: 34, h: 20, style: 0, outline: 0 },
      { code: 'BT', x: 40, y: 126, w: 10, h: 10, style: 0, outline: 0 }
    ],
    data: [
      { code: 'HDATE', x: 0, y: 0, w: 144, h: 24, style: 0, outline: 0 },
      { code: 'CLOCK', x: 0, y: 24, w: 144, h: 48, style: 0, outline: 0 },
      { code: 'FORECAST7', x: 0, y: 72, w: 144, h: 52, style: 0, outline: 0 },
      { code: 'HORAIRES', x: 0, y: 124, w: 140, h: 30, style: 0, outline: 0 },
      { code: 'BATTERY', x: 0, y: 154, w: 20, h: 14, style: 0, outline: 0 },
      { code: 'BT', x: 30, y: 154, w: 10, h: 10, style: 0, outline: 0 }
    ]
  };
  var MAX_ITEMS = 32;   // limite de la montre (MAX_SLOTS dans main.c)
  var TABS = [['date', 'Date/Heure'], ['zmanim', 'Horaires'], ['statut', 'Statut'], ['divers', 'Divers']];
  var curTab = 'date';
  var FONTS = ['Par defaut', 'Petite', 'Moyenne', 'Grande'];
  var COLORS = [['Par defaut', '#ffffff'], ['Blanc', '#ffffff'], ['Or', '#ffaa00'], ['Orange', '#ff5500'], ['Violet', '#aa00ff'],
    ['Bleu', '#00aaff'], ['Aigue-marine', '#55ffaa'], ['Corail', '#ff5555'], ['Jaune', '#ffff00'], ['Rose pale', '#ffaaaa'],
    ['Sable', '#ffaa55'], ['Vert clair', '#aaff00'], ['Lavande', '#5555aa']];
  function nat(list, v) { return list[Math.min(v, list.length - 1)]; }
  function hasCol(c, v) { return c.col === true || (!!c.col && c.col.indexOf(v) >= 0); }
  function stOf(it, part) {   // lit un champ du style (bits : variante 0-3, police 4-5, couleur 6-9)
    var st = it.style || 0;
    if (part === 'var') return st & 15;
    if (part === 'font') return (st >> 4) & 3;
    return (st >> 6) & 15;
  }
  function setSt(it, part, v) {
    var c = catOf(it.code), old = stOf(it, 'var');
    var sh = { var: 0, font: 4, col: 6 }[part], mask = { var: 15, font: 3, col: 15 }[part];
    it.style = ((it.style || 0) & ~(mask << sh)) | ((v & mask) << sh);
    if (part === 'var') {   // la taille suit la variante, sauf si elle a ete reglee a la main
      if (it.w === nat(c.w, old)) it.w = nat(c.w, v);
      if (it.h === nat(c.h, old)) it.h = nat(c.h, v);
    }
  }
  function catOf(code) { return SLOTS_CAT.filter(function (c) { return c.code === code; })[0] || null; }
  function slotLabel(code) { var f = catOf(code); return f ? f.label : code; }
  function sampleOf(code) { var f = catOf(code); return f ? f.sample : code; }
  // Format envoye a la montre : "CODE:X:Y:W:H:STYLE:CONTOUR,..." (lu par parse_slots dans src/c/main.c).
  function parseSlotsStr(str) {
    var out = [];
    (str || '').split(',').forEach(function (p) {
      var f = p.split(':');
      if (f.length === 7 && catOf(f[0])) out.push({ code: f[0], x: +f[1], y: +f[2], w: +f[3], h: +f[4], style: +f[5] || 0, outline: +f[6] || 0 });
    });
    return out;
  }
  // Grille de reference FIXE 144x168, quelle que soit la montre : c'est ce que DX()/DY() utilisent
  // cote firmware (main.c) pour mettre chaque element a l'echelle du vrai ecran au dessin. Si ce
  // canevas variait ici selon la plateforme, les coordonnees choisies ici (sur un canevas different)
  // ne correspondraient plus a ce que DX()/DY() appliquent reellement sur la montre -> decalages et
  // chevauchements qui n'existent que dans l'editeur, ou inversement qui n'apparaissent que sur la
  // montre. (plat n'est donc plus utilise pour la taille du canevas de disposition.)
  var W_REF = 144;
  var screenH = 168;
  var SCALE = 1;   // apercu proche de la taille reelle de l'ecran de la montre (144x168), pas agrandi
  var items = parseSlotsStr(cur.slots);
  if (!items.length) items = [
    // Positions reprises du layout "data" (dv_hdate en y 1, zone heure y 43..98, batterie en x 110 y 73).
    // L'horloge s'arrete a x 104 pour ne pas chevaucher la batterie ; a ajuster dans l'apercu.
    { code: 'HDATE', x: 0, y: 1, w: 144, h: 13, style: 0, outline: 0 },
    { code: 'CLOCK', x: 0, y: 43, w: 104, h: 56, style: 0, outline: 0 },
    { code: 'BATTERY', x: 110, y: 73, w: 20, h: 12, style: 0, outline: 0 }
  ];
  var sel = items.length ? 0 : -1;   // element selectionne (index dans items, -1 = aucun)
  function overlaps(a, b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }
  // Un element est "signale" s'il sort de l'ecran ou chevauche un autre. C'est un avertissement seulement : l'enregistrement reste possible.
  function isBad(i) {
    var it = items[i];
    if (it.x < 0 || it.y < 0 || it.w < 1 || it.h < 1 || it.x + it.w > W_REF || it.y + it.h > screenH) return true;
    return items.some(function (o, j) { return j !== i && overlaps(it, o); });
  }
  function anyBad() { return items.some(function (it, i) { return isBad(i); }); }
  function drawCanvas() {
    var cv = $('slotcv');
    cv.width = W_REF * SCALE; cv.height = screenH * SCALE;
    cv.style.width = (W_REF * SCALE) + 'px'; cv.style.height = (screenH * SCALE) + 'px';
    $('slotleft').style.width = Math.max(W_REF * SCALE + 2, 180) + 'px';   // largeur mini independante du canevas pour que les onglets/liste restent compacts meme si le canevas est petit (taille reelle montre)
    var g = cv.getContext('2d');
    g.setTransform(SCALE, 0, 0, SCALE, 0, 0);
    g.fillStyle = '#000'; g.fillRect(0, 0, W_REF, screenH);
    g.font = '9px sans-serif'; g.textBaseline = 'top';
    items.forEach(function (it, i) {
      g.fillStyle = isBad(i) ? '#5a1f1f' : '#1b2a55';
      g.fillRect(it.x, it.y, it.w, it.h);
      var cat = catOf(it.code), v = stOf(it, 'var');
      g.fillStyle = hasCol(cat, v) ? COLORS[stOf(it, 'col')][1] : '#ffffff';
      g.fillText(v ? cat.v[v] : cat.sample, it.x + 2, it.y + 2);
      g.strokeStyle = i === sel ? '#ffb300' : '#4a5a8a';
      g.strokeRect(it.x + 0.5, it.y + 0.5, it.w - 1, it.h - 1);
    });
  }
  var STEP = 1;   // pas des fleches de la croix, en pixels
  var STEP_PRESETS = [1, 5, 10];
  var stepCustom = false;   // true : affiche le champ libre a la place du menu 1/5/10/Personnalise
  function renderPanel() {
    var box = $('slotpanel');
    if (sel < 0) { box.innerHTML = ''; return; }
    var it = items[sel];
    function selectOf(label, part, names) {
      var cur = stOf(it, part), o = '';
      for (var v = 0; v < names.length; v++) o += '<option value="' + v + '"' + (v === cur ? ' selected' : '') + '>' + names[v] + '</option>';
      return '<label style="flex:1 1 120px;min-width:100px;margin:2px 0;font-size:12px">' + label +
        '<select data-st="' + part + '" style="min-height:34px;padding:4px 6px;max-width:100%">' + o + '</select></label>';
    }
    function field(key, label) {
      return '<label style="font-size:11px;margin:0">' + label +
        '<input type="number" data-k="' + key + '" value="' + it[key] + '" style="width:100%;font-size:14px;min-height:34px;padding:4px 6px;margin-top:1px"></label>';
    }
    function arrow(k, d, s) {
      return '<button type="button" data-act="nudge" data-k="' + k + '" data-d="' + d + '" class="sq" style="margin:1px">' + s + '</button>';
    }
    // Centre de la croix : fixe le pas (px) applique par un appui sur une des 4 fleches (un seul
    // reglage pour les deux axes). Menu 1 / 5 / 10 / Personnalise ; ce dernier choix affiche un
    // champ libre a la place, pour taper n'importe quelle valeur.
    var stepCenter;
    if (stepCustom) {
      stepCenter = '<input type="number" data-act="stepval" value="' + STEP + '" min="1" aria-label="Pas en pixels (personnalise)" ' +
        'style="width:100%;height:30px;min-height:0;text-align:center;font-size:12px;padding:0;' +
        'border:1px solid var(--border);border-radius:6px;background:var(--surface-2);color:var(--on-surface)">';
    } else {
      var stepOpts = STEP_PRESETS.map(function (s) {
        return '<option value="' + s + '"' + (s === STEP ? ' selected' : '') + '>' + s + '</option>';
      }).join('') + '<option value="custom">...</option>';
      stepCenter = '<select data-act="stepsel" aria-label="Pas en pixels" ' +
        'style="width:100%;height:30px;min-height:0;text-align:center;font-size:12px;padding:0 2px;' +
        'border:1px solid var(--border);border-radius:6px;background:var(--surface-2);color:var(--on-surface)">' +
        stepOpts + '</select>';
    }
    var cross = '<div style="display:grid;grid-template-columns:36px 36px 36px;gap:2px;justify-content:center;align-items:center">' +
      '<span></span>' + arrow('y', -1, '&#9650;') + '<span></span>' +
      arrow('x', -1, '&#9664;') + stepCenter + arrow('x', 1, '&#9654;') +
      '<span></span>' + arrow('y', 1, '&#9660;') + '<span></span></div>';
    box.innerHTML = '<div class="card" style="overflow:hidden">' +
      '<div style="display:flex;align-items:flex-start;justify-content:space-between;margin-bottom:4px">' +
        '<div><div style="font-size:15px;font-weight:700">' + slotLabel(it.code) + '</div>' +
        '<div style="font-size:10px;letter-spacing:.05em;color:var(--on-surface-var);text-transform:uppercase">' + it.code + '</div></div>' +
        '<button type="button" data-act="del" aria-label="Supprimer" class="sq" style="background:var(--danger-bg);color:var(--danger);width:36px;height:36px;font-size:15px">\ud83d\uddd1</button>' +
      '</div>' +
      '<div style="margin-bottom:4px">' + cross + '</div>' +
      '<div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(64px,1fr));gap:3px 5px">' +
        field('x', 'X') + field('y', 'Y') + field('w', 'W (largeur)') + field('h', 'H (hauteur)') +
      '</div>' +
      (catOf(it.code).outline ? '<div style="margin:4px 0 2px;font-size:12px">Contour : <select data-k="outline" style="font-size:13px;min-height:34px;padding:4px 6px">' +
        '<option value="0"' + (!it.outline ? ' selected' : '') + '>aucun</option>' +
        '<option value="1"' + (it.outline === 1 ? ' selected' : '') + '>noir</option>' +
        '<option value="2"' + (it.outline === 2 ? ' selected' : '') + '>blanc</option></select></div>' : '') +
      '<div style="display:flex;flex-wrap:wrap;gap:3px 8px;margin:4px 0 2px">' +
        (catOf(it.code).v.length > 1 ? selectOf('Variante', 'var', catOf(it.code).v) : '') +
        (catOf(it.code).font ? selectOf('Police', 'font', FONTS) : '') +
        (hasCol(catOf(it.code), stOf(it, 'var')) ? selectOf('Couleur', 'col', COLORS.map(function (c) { return c[0]; })) : '') + '</div>' +
      '<div style="margin-top:3px">' +
        '<button type="button" data-act="ctrh" class="chip">Centrer H</button>' +
        '<button type="button" data-act="ctrv" class="chip">Centrer V</button>' +
        '<button type="button" data-act="full" class="chip">Pleine largeur</button>' +
        '<button type="button" data-act="auto" class="chip">Taille auto</button>' +
        '<button type="button" data-act="front" class="chip">Premier plan</button>' +
        '<button type="button" data-act="back" class="chip">Arriere-plan</button></div></div>';
  }
  // Liste des elements, regroupee par onglet pour ne pas afficher les 15 d'un coup. Une case par element (cochee = affiche).
  function renderLayers() {
    function countIn(tab) { return items.filter(function (it) { return catOf(it.code).tab === tab; }).length; }
    function row(c, idx, name, first) {
      var on = idx >= 0;
      var actions = (on ? '<button type="button" data-act="up" data-i="' + idx + '" class="sq sm">\u2191</button>' +
          '<button type="button" data-act="dn" data-i="' + idx + '" class="sq sm">\u2193</button>' : '') +
        (on && first ? '<button type="button" data-act="add" data-code="' + c.code + '" class="sq sm" style="font-size:16px">+</button>' : '');
      return '<div class="row' + (on && idx === sel ? ' sel' : '') + '">' +
        '<input type="checkbox" data-act="toggle" data-code="' + c.code + '" data-i="' + idx + '"' + (on ? ' checked' : '') + ' style="margin:0;flex:0 0 auto">' +
        '<div data-act="sel" data-i="' + idx + '" style="flex:1 1 60px;min-width:60px;overflow-wrap:break-word;font-size:12.5px;line-height:22px;cursor:' + (on ? 'pointer' : 'default') + '">' + name +
        (on && isBad(idx) ? '<br><small style="color:var(--danger)">depasse ou chevauche</small>' : '') + '</div>' +
        (actions ? '<div style="display:flex;gap:3px;margin-left:auto;flex:0 0 auto">' + actions + '</div>' : '') + '</div>';
    }
    var tabs = TABS.map(function (t) {
      var n = countIn(t[0]);
      return '<button type="button" data-act="tab" data-tab="' + t[0] + '" class="chip' + (t[0] === curTab ? ' active' : '') + '">' + t[1] + (n ? ' (' + n + ')' : '') + '</button>';
    }).join('');
    $('slotlayers').innerHTML = tabs + '<div>' + SLOTS_CAT.filter(function (c) { return c.tab === curTab; }).map(function (c) {
      var rows = '';
      items.forEach(function (it, j) {
        if (it.code !== c.code) return;
        rows += row(c, j, c.label + (stOf(it, 'var') ? ' : ' + c.v[stOf(it, 'var')] : ''), !rows);
      });
      return rows || row(c, -1, c.label, false);
    }).join('') + '</div><small>' + items.length + ' / ' + MAX_ITEMS + ' elements au total. Le bouton + ajoute un autre exemplaire.</small>';
  }
  function addItem(code) {
    if (items.length >= MAX_ITEMS) return false;
    var c = catOf(code), bottom = 0;
    curTab = c.tab;
    items.forEach(function (it) { bottom = Math.max(bottom, it.y + it.h); });
    items.push({ code: code, x: 0, y: Math.max(0, Math.min(bottom, screenH - nat(c.h, 0))), w: nat(c.w, 0), h: nat(c.h, 0), style: 0, outline: 0 });
    sel = items.length - 1;
    return true;
  }
  function slotsToStr() {
    return items.map(function (it) {
      return [it.code, it.x, it.y, it.w, it.h, it.style || 0, it.outline || 0].join(':');   // 7 champs
    }).join(',');
  }
  function renderAll() {
    drawCanvas(); renderPanel(); renderLayers();
    $('slotwarn').innerHTML = anyBad() ? '<div class="card" style="background:var(--danger-bg);color:var(--danger);margin-top:10px">Attention : un ou plusieurs elements depassent l\'ecran ou se chevauchent. C\'est possible : l\'enregistrement reste autorise.</div>' : '';
    // Note : pas d'auto-sauvegarde possible ici. Cette page est ouverte via une URL data: (voir
    // configHtml()), et Chrome/le webview interdisent purement et simplement localStorage sur les
    // pages data: ("Storage is disabled inside 'data:' URLs") - verifie par test. Tant que cette
    // page reste ouverte, les modifications non enregistrees existent uniquement en memoire (tableau
    // items) : si la page/l'emulateur se ferme avant le clic sur Save, elles sont perdues, sans
    // solution cote code.
  }
  function editSlot(fn) { if (sel < 0) return; fn(items[sel]); renderAll(); }
  function loadPreset(key) {
    var preset = LAYOUT_PRESETS[key];
    if (!preset) return;
    if (items.length) {
      var ok = true;
      try { ok = window.confirm('Remplacer le contenu actuel du canevas par ce point de depart ?'); } catch (eConf) { ok = true; }
      if (!ok) return;
    }
    items = preset.map(function (p) { return { code: p.code, x: p.x, y: p.y, w: p.w, h: p.h, style: p.style || 0, outline: p.outline || 0 }; });
    sel = items.length ? 0 : -1;
    if (items.length) curTab = catOf(items[0].code).tab;
    renderAll();
  }
  function wireSlots() {
    // Toucher un bloc de l'apercu le selectionne (le dernier dessine, donc celui du dessus, est pris en premier).
    $('slotcv').addEventListener('click', function (e) {
      var r = this.getBoundingClientRect();
      var rx = (e.clientX - r.left) * W_REF / r.width, ry = (e.clientY - r.top) * screenH / r.height;
      for (var i = items.length - 1; i >= 0; i--) {
        var it = items[i];
        if (rx >= it.x && rx < it.x + it.w && ry >= it.y && ry < it.y + it.h) { sel = i; curTab = catOf(it.code).tab; renderAll(); return; }
      }
    });
    $('slotpanel').addEventListener('click', function (e) {
      var t = e.target, act = t.getAttribute('data-act');
      if (!act) return;
      if (act === 'stepval' || act === 'stepsel') return;   // laisser le champ/menu recevoir le focus/la frappe, pas de reconstruction du panneau
      if (act === 'del') { items.splice(sel, 1); sel = -1; renderAll(); return; }
      editSlot(function (it) {
        if (act === 'nudge') it[t.getAttribute('data-k')] += +t.getAttribute('data-d') * STEP;
        else if (act === 'ctrh') it.x = Math.round((W_REF - it.w) / 2);
        else if (act === 'ctrv') it.y = Math.round((screenH - it.h) / 2);
        else if (act === 'full') { it.x = 0; it.w = W_REF; }
        else if (act === 'auto') { var c = catOf(it.code); it.w = nat(c.w, stOf(it, 'var')); it.h = nat(c.h, stOf(it, 'var')); }
        else if (act === 'front') { items.splice(sel, 1); items.push(it); sel = items.length - 1; }
        else if (act === 'back') { items.splice(sel, 1); items.unshift(it); sel = 0; }
      });
    });
    // Pas (px) saisi au centre de la croix : lu en direct, sans reconstruire le panneau
    // (sinon la frappe perdrait le focus/curseur du champ).
    $('slotpanel').addEventListener('input', function (e) {
      if (e.target.getAttribute('data-act') !== 'stepval') return;
      var n = parseInt(e.target.value, 10);
      if (!isNaN(n) && n > 0) STEP = n;
    });
    $('slotpanel').addEventListener('change', function (e) {
      if (e.target.getAttribute('data-act') === 'stepsel') {
        var sel2 = e.target.value;
        if (sel2 === 'custom') { stepCustom = true; } else { STEP = +sel2; stepCustom = false; }
        renderPanel();
        return;
      }
      var st = e.target.getAttribute('data-st');
      if (st && sel >= 0) { var sv = +e.target.value; editSlot(function (it) { setSt(it, st, sv); }); return; }
      var k = e.target.getAttribute('data-k');
      if (!k || sel < 0) return;
      var n = Math.round(Number(e.target.value));
      if (!isNaN(n)) editSlot(function (it) { it[k] = n; });
    });
    $('slotlayers').addEventListener('click', function (e) {
      var t = e.target, act = t.getAttribute('data-act');
      if (act === 'tab') { curTab = t.getAttribute('data-tab'); renderLayers(); return; }
      if (act === 'add') { if (addItem(t.getAttribute('data-code'))) renderAll(); return; }
      if (act === 'up' || act === 'dn') {
        var i = +t.getAttribute('data-i'), j = act === 'up' ? i - 1 : i + 1;
        if (j < 0 || j >= items.length) return;
        var tmp = items[i]; items[i] = items[j]; items[j] = tmp;
        if (sel === i) sel = j; else if (sel === j) sel = i;
        renderAll(); return;
      }
      if (act !== 'sel') return;
      var i = +t.getAttribute('data-i');
      if (i >= 0) { sel = i; renderAll(); }
    });
    $('slotlayers').addEventListener('change', function (e) {
      var t = e.target;
      if (t.getAttribute('data-act') !== 'toggle') return;
      if (t.checked) { if (!addItem(t.getAttribute('data-code'))) t.checked = false; }
      else {
        var k = +t.getAttribute('data-i');
        items.splice(k, 1);
        if (k < sel) sel--;
        if (sel >= items.length) sel = items.length - 1;
      }
      renderAll();
    });
    $('slotpresets').addEventListener('click', function (e) {
      var k = e.target.getAttribute('data-preset');
      if (k) loadPreset(k);
    });
  }
  h += '</div><div class="wide"><h1>Disposition</h1>' +
       '<small>Touchez un bloc de l\'apercu pour le selectionner, puis reglez X, Y, W (largeur) et H (hauteur) au pixel pres. Le bloc orange est celui qui est selectionne ; les rouges depassent l\'ecran ou se chevauchent (l\'enregistrement reste possible). ' +
       'Cette disposition ne s\'affiche sur la montre que si le Layout ci-dessus est regle sur \u00ab\u00a0Personnalise\u00a0\u00bb (les elements choisis ici restent en memoire entre-temps).</small>' +
       '<div style="margin:8px 0">' +
       '<small style="display:block;margin-bottom:4px">Partir d\'un point de depart (remplace le contenu actuel) :</small>' +
       '<div id="slotpresets">' +
       '<button type="button" class="chip" data-preset="full">Full</button>' +
       '<button type="button" class="chip" data-preset="simple">Simple</button>' +
       '<button type="button" class="chip" data-preset="data">Data</button>' +
       '</div></div>' +
       '<div id="slotbox">' +
       '<div class="dispo-row">' +
       '<div id="slotleft" style="flex:0 0 auto;min-width:0;display:flex;flex-direction:column;gap:8px">' +
       '<div style="text-align:center;font-size:11px;letter-spacing:.06em;color:var(--on-surface-var);text-transform:uppercase">Canevas ' + W_REF + '\u00d7' + screenH + '</div>' +
       '<canvas id="slotcv" style="display:block;border:1px solid var(--border);border-radius:var(--r-sm);touch-action:manipulation"></canvas>' +
       '<div id="slotlayers"></div></div>' +
       '<div id="slotpanel" style="flex:1 1 320px;min-width:0;max-width:640px"></div></div>' +
       '<div id="slotwarn"></div>' +
       '</div>';
  h += '</div><div class="narrow"><button id="ok">' + T.save + '</button><p><small>' + T.foot + '</small></p></div>';
  $('app').innerHTML = h;
  wireSlots();
  renderAll();
  ids.forEach(function (k) { $(k).value = cur[k]; });
  $('city').addEventListener('change', function () { $('tzoff').value = String(cityOff($('city').value)); });
  $('tzdef').onclick = function () { $('tzoff').value = String(cityOff($('city').value)); };
  var CC = [];
  try { CC = JSON.parse(cur.cc || '[]'); } catch (e1) {}
  while (CC.length < 40) CC.push(0);
  if ($('ccbox')) colorEditor();
  // N'affiche que les reglages qui agissent : selon la disposition, la langue et le type de lieu.
  var wasEn = false;
  function show(k, on) { if ($('w_' + k)) $('w_' + k).style.display = on ? '' : 'none'; }
  function applyLayout() {
    var v = $('simple') ? $('simple').value : '', d = v === '2';
    var L = $('lang');
    if (L) {   // layout "data" : pas d'anglais (on le remet si l'on change de disposition avant d'enregistrer)
      var en = L.querySelector('option[value="1"]');
      en.hidden = en.disabled = d;
      if (d && L.value === '1') { wasEn = true; L.value = '0'; }
      else if (!d && wasEn) { wasEn = false; L.value = '1'; }
    }
    ['bigz', 'style', 'pat', 'cc'].forEach(function (k) { show(k, !d); });
    show('lang', !d);   // disposition data : toujours en hebreu, le choix de langue ne sert pas
    show('lbl', !d && v !== '0' && !(L && L.value === '1'));   // titres : hebreu, et pas en disposition complete
    show('sleepg', d);
    show('city', $('mode').value === 'city');
    show('tzoff', $('mode').value === 'city');   // le fuseau ne sert qu'en mode ville
    show('latlon', $('mode').value === 'manual');
    if ($('fmtdata')) $('fmtdata').style.display = d ? 'block' : 'none';
  }
  ['simple', 'lang', 'mode'].forEach(function (k) { if ($(k)) $(k).addEventListener('change', applyLayout); });
  applyLayout();
  $('lat').value = cur.lat;
  $('lon').value = cur.lon;
  $('ok').onclick = function () {
    var o = { lat: $('lat').value, lon: $('lon').value, cc: JSON.stringify(CC), slots: slotsToStr() };
    ids.forEach(function (k) { o[k] = $(k).value; });
    var q = (location.search.match(/return_to=([^&]+)/) || [])[1];
    var r = q ? decodeURIComponent(q) : 'pebblejs://close#';
    location.href = r + encodeURIComponent(JSON.stringify(o));
  };
}

// Disposition -> octets pour la montre : paquets [premier indice, total, 16 elements de 10 octets au plus].
// Ordre des codes = SlotItem dans main.c ; format d'un element = struct SlotCfg.
function packSlots(str) {
  var IDS = ['', 'HDATE', 'GDATE', 'CLOCK', 'SUN', 'MID', 'FETE', 'BATTERY', 'CITY', 'TEMP', 'PARACHA', 'HORAIRES', 'FORECAST7', 'MOLAD', 'ROSH', 'BT'];
  function le(v) { return [v & 255, (v >> 8) & 255]; }
  function byte(v) { return Math.max(0, Math.min(255, v | 0)); }
  var recs = str.split(',').map(function (p) {
    var f = p.split(':'), id = IDS.indexOf(f[0]);
    if (f.length !== 7 || id < 1) return null;
    return [id, byte(+f[6])].concat(le(+f[5]), le(+f[1]), le(+f[2]), [byte(+f[3]), byte(+f[4])]);
  }).filter(function (r) { return r; }).slice(0, 32);
  var out = [];
  for (var i = 0; i === 0 || i < recs.length; i += 16) {
    var m = [i, recs.length];
    recs.slice(i, i + 16).forEach(function (r) { m = m.concat(r); });
    out.push(m);
  }
  return out;
}

function configHtml() {
  var plat = '';
  try { plat = Pebble.getActiveWatchInfo().platform; } catch (err) {}
  var sp = localStorage.getItem('plat');
  if (sp === '1') plat = 'aplite'; else if (sp === '0' && plat === 'aplite') plat = '';
  var cur = {
    mode: localStorage.getItem('mode') || 'city',
    city: localStorage.getItem('city') || '0',
    tzoff: localStorage.getItem('tzoff') || String((CITIES[parseInt(localStorage.getItem('city') || '0', 10)] || CITIES[0])[5]),
    lat: localStorage.getItem('lat') || '',
    lon: localStorage.getItem('lon') || '',
    candle: localStorage.getItem('candle') || '0',
    israel: localStorage.getItem('israel') || '0',
    lang: localStorage.getItem('lang') || '0',
    style: localStorage.getItem('style') || '0',
    bigz: localStorage.getItem('bigz') || '0',
    simple: localStorage.getItem('simple') || '0',
    sleepg: localStorage.getItem('sleepg') || '16',
    lbl: localStorage.getItem('lbl') || '0',
    cc: localStorage.getItem('cc') || '[]',
    f_clock: localStorage.getItem('f_clock') || '0',
    f_lz: localStorage.getItem('f_lz') || '0',
    f_date: localStorage.getItem('f_date') || '0',
    f_temp: localStorage.getItem('f_temp') || '0',
    f_inv: localStorage.getItem('f_inv') || '0',
    pat: localStorage.getItem('pat') || '0',
    o_alot: localStorage.getItem('o_alot') || '0',
    o_tzeit: localStorage.getItem('o_tzeit') || '0',
    o_base: localStorage.getItem('o_base') || '0',
    o_lehumra: localStorage.getItem('o_lehumra') || '0',
    o_round: localStorage.getItem('o_round') || '0',
    o_round: localStorage.getItem('o_round') || '0',
    wx_src: localStorage.getItem('wx_src') || 'Open-Meteo',
    slots: localStorage.getItem('slots') || ''
  };
  return '<!doctype html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Zmanim Color</title><style>' +
    ':root{--bg:#0b1530;--surface:#1b2a55;--surface-2:#223569;--on-surface:#fff;--on-surface-var:#b7c6ef;' +
    '--primary:#ffb300;--on-primary:#1a1200;--selected:#30488c;--danger:#ff8a80;--danger-bg:#5a1f1f;' +
    '--border:#44598a;--focus:#8ab4ff;--r-lg:16px;--r-md:12px;--r-sm:10px;--sp-1:6px;--sp-2:10px;--sp-3:16px}' +
    '*{box-sizing:border-box}body{font-family:-apple-system,Roboto,sans-serif;background:var(--bg);color:var(--on-surface);' +
    'margin:0;padding:var(--sp-3);line-height:1.4}' +
    '.narrow{max-width:560px;margin:0 auto}.wide{max-width:960px;margin:0 auto}' +
    'h1{font-size:20px;margin:28px 0 12px;color:var(--primary);padding-top:var(--sp-3);border-top:1px solid rgba(255,255,255,.08)}' +
    'h1:first-child{margin-top:0;padding-top:0;border-top:0}' +
    'label{display:block;margin:var(--sp-3) 0 var(--sp-1);font-size:13px;color:var(--on-surface-var)}' +
    'select,input{width:100%;box-sizing:border-box;font-size:16px;min-height:46px;padding:10px 12px;border-radius:var(--r-md);' +
    'border:1px solid transparent;background:var(--surface);color:var(--on-surface)}' +
    'input[type=checkbox]{width:22px;height:22px;min-height:0;accent-color:var(--primary)}' +
    'button{margin-top:22px;width:100%;min-height:48px;font-size:16px;font-weight:700;padding:13px;border:0;border-radius:var(--r-md);' +
    'background:var(--primary);color:var(--on-primary);box-shadow:0 2px 6px rgba(0,0,0,.35)}' +
    'button:active{box-shadow:none;transform:translateY(1px)}' +
    'select:focus-visible,input:focus-visible,button:focus-visible{outline:3px solid var(--focus);outline-offset:1px}' +
    'small{color:var(--on-surface-var);font-size:12.5px}' +
    '.card{background:var(--surface);border-radius:var(--r-lg);padding:10px;box-shadow:0 1px 4px rgba(0,0,0,.3)}' +
    '.chip{display:inline-flex;align-items:center;justify-content:center;width:auto;min-height:34px;margin:0 4px 3px 0;' +
    'padding:0 10px;font-size:13px;font-weight:600;border-radius:999px;background:var(--surface-2);color:var(--on-surface)}' +
    '.chip.active{background:var(--primary);color:var(--on-primary)}' +
    '.sq{width:36px;height:36px;min-height:0;padding:0;font-size:15px;border-radius:var(--r-sm);background:var(--surface-2)}' +
    '.sq.sm{width:24px;height:24px;font-size:11px}' +
    '.row{background:var(--surface);border-radius:var(--r-md);padding:4px 8px;margin-bottom:3px;display:flex;flex-wrap:wrap;align-items:center;gap:3px 6px}' +
    '.row.sel{background:var(--selected)}' +
    '.dispo-row{display:flex;flex-wrap:nowrap;gap:10px;align-items:flex-start;margin:8px 0}' +
    '</style></head><body><div style="font-size:12px;opacity:.75;margin-bottom:8px">Source m\u00e9t\u00e9o : ' + cur.wx_src + '</div><div id="app"></div>' +
    '<script>(' + pageMain.toString() + ')(' + JSON.stringify(cur) + ',' + JSON.stringify(CITIES) + ',' +
    JSON.stringify(STR) + ',' + JSON.stringify(plat) + ',' + JSON.stringify(LITE_OPTS) + ');</script></body></html>';
}

Pebble.addEventListener('showConfiguration', function () {
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(configHtml()));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;
  var o;
  try { o = JSON.parse(decodeURIComponent(e.response)); } catch (err) { return; }

  localStorage.setItem('mode', o.mode);
  localStorage.setItem('city', o.city);
  localStorage.setItem('tzoff', o.tzoff || '0');
  localStorage.setItem('lat', o.lat);
  localStorage.setItem('lon', o.lon);
  localStorage.setItem('candle', o.candle);
  localStorage.setItem('israel', o.israel);
  localStorage.setItem('lang', o.lang);
  localStorage.setItem('style', o.style);
  localStorage.setItem('bigz', o.bigz);
  localStorage.setItem('simple', o.simple || '0');
  localStorage.setItem('sleepg', o.sleepg || '16');
  localStorage.setItem('lbl', o.lbl || '0');
  localStorage.setItem('cc', o.cc || '[]');
  localStorage.setItem('pat', o.pat || '0');
  localStorage.setItem('slots', o.slots || '');
  ['o_alot', 'o_tzeit', 'o_base', 'o_lehumra', 'o_round', 'f_clock', 'f_lz', 'f_date', 'f_temp', 'f_inv'].forEach(function (k) { localStorage.setItem(k, o[k] || '0'); });

  var msg = {
    TZOFF: -new Date().getTimezoneOffset(),
    CANDLE: parseInt(o.candle, 10) || 0,
    ISRAEL: parseInt(o.israel, 10) || 0,
    LANG: parseInt(o.lang, 10) || 0,
    STYLE: parseInt(o.style, 10) || 0,
    BIGZ: parseInt(o.bigz, 10) || 0,
    SIMPLE: parseInt(o.simple, 10) || 0,
    SLEEPG: parseInt(o.sleepg, 10) || 16,
    LBLPOS: parseInt(o.lbl, 10) || 0,
    PAT: parseInt(o.pat, 10) || 0,
    FMT: (parseInt(o.f_clock, 10) || 0) | ((parseInt(o.f_lz, 10) || 0) << 2) | ((parseInt(o.f_date, 10) || 0) << 4) |
         ((parseInt(o.f_temp, 10) || 0) << 6) | ((parseInt(o.f_inv, 10) || 0) << 9),
    OPTS: (parseInt(o.o_alot, 10) || 0) | ((parseInt(o.o_tzeit, 10) || 0) << 4) | ((parseInt(o.o_base, 10) || 0) << 8) |
          ((parseInt(o.o_lehumra, 10) || 0) << 12) | ((parseInt(o.o_round, 10) || 0) << 16)
  };

  if (msg.SIMPLE === 2) {   // layout "data" : hebreu seulement, grille normale sur la page 2
    if (msg.LANG === 1) msg.LANG = 0;
    msg.STYLE = 0;
  }

  msg.ZTZ = NO_ZONE;   // heure de la montre (telephone) sauf si une ville est choisie
  if (o.mode === 'city') {
    var c = CITIES[parseInt(o.city, 10)] || CITIES[0];
    msg.LAT = Math.round(c[2] * 10000);
    msg.LON = Math.round(c[3] * 10000);
    localStorage.setItem('wlat', c[2]);
    localStorage.setItem('wlon', c[3]);
    msg.CITYNAME = (msg.LANG === 1) ? c[0] : c[1];
    msg.ZTZ = isNaN(parseInt(o.tzoff, 10)) ? NO_ZONE : parseInt(o.tzoff, 10);   // decalage choisi (par defaut : celui de la ville)
  } else if (o.mode === 'manual') {
    var la = parseFloat(o.lat), lo = parseFloat(o.lon);
    if (!isNaN(la) && !isNaN(lo) && Math.abs(la) <= 90 && Math.abs(lo) <= 180) {
      msg.LAT = Math.round(la * 10000);
      msg.LON = Math.round(lo * 10000);
      localStorage.setItem('wlat', la);
      localStorage.setItem('wlon', lo);
      msg.CITYNAME = la.toFixed(1) + '/' + lo.toFixed(1);
    }
  }

  // La boite de reception de l'Aplite ne fait que 128 octets : un seul message avec tous les reglages
  // (+ position + nom de ville) depasse cette taille et serait rejete en bloc. On l'envoie donc en deux
  // messages courts, l'un apres l'autre.
  var A = {}, B = {}, C = {};
  ['TZOFF', 'CANDLE', 'ISRAEL', 'LANG', 'STYLE', 'BIGZ', 'PAT'].forEach(function (k) { if (k in msg) A[k] = msg[k]; });
  ['SIMPLE', 'SLEEPG', 'LBLPOS', 'ZTZ'].forEach(function (k) { if (k in msg) C[k] = msg[k]; });
  ['FMT', 'OPTS', 'LAT', 'LON', 'CITYNAME'].forEach(function (k) { if (k in msg) B[k] = msg[k]; });
  var D = null, wp = '';
  try { wp = Pebble.getActiveWatchInfo().platform; } catch (err2) {}
  if (wp === 'aplite' || localStorage.getItem('plat') === '1') {
    try {
      var cl = JSON.parse(o.cc || '[]');
      D = { CELLCOL: [4, 8, 12, 16, 20].map(function (i) { return parseInt(cl[i], 10) || 0; }) };
    } catch (err4) { D = null; }
  } else {
    try {
      var cc = JSON.parse(o.cc || '[]');
      D = { CELLCOL: [] };
      for (var qi = 0; qi < 40; qi++) D.CELLCOL.push(parseInt(cc[qi], 10) || 0);
    } catch (err3) { D = null; }
  }
  var E = packSlots(o.slots || '');
  sendToWatch(A, function () { sendToWatch(B, function () { sendToWatch(C, function () {
    function afterD() { E.forEach(function (m, i) { sendToWatch({ SLOTS: m }, i === E.length - 1 ? wxNow : null); }); }
    if (D) sendToWatch(D, afterD); else afterD();
  }); }); });
  if (o.mode === 'gps') pushGps(true);
});
