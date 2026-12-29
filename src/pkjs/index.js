// Cote telephone : sert UNIQUEMENT a donner la position / les reglages a la montre.
// Tous les calculs se font sur la montre, sans connexion. Une fois la position
// enregistree, la montre n'a plus besoin du telephone.

var LITE_OPTS = { grands: true, bougies: true, anglais: false, meteo: true, lignes: true };

var NO_ZONE = -1000;
var CITIES = [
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

function wxPos() {
  var la = parseFloat(localStorage.getItem('wlat')), lo = parseFloat(localStorage.getItem('wlon'));
  return (isNaN(la) || isNaN(lo)) ? [CITIES[0][2], CITIES[0][3]] : [la, lo];
}
function recent(key, minutes) {
  try { return Date.now() - parseInt(localStorage.getItem(key), 10) < minutes * 60000; } catch (err) { return false; }
}
function stamp(key) { try { localStorage.setItem(key, String(Date.now())); } catch (err) {} }
function wxNow() { requestWeather(true); }
function fetchWeather(force) {
  try { if (!LITE_OPTS.meteo && Pebble.getActiveWatchInfo().platform === 'aplite') return; } catch (err) {}
  if (force !== true && recent('wxt', 60)) return;
  var p = wxPos();
  var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + p[0] + '&longitude=' + p[1] +
            '&current_weather=true&daily=weathercode,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=7';
  var x = new XMLHttpRequest();
  x.onload = function () {
    stamp('wxt');
    try {
      var j = JSON.parse(x.responseText), c = j.current_weather, d = j.daily;
      var wx = { TEMP: Math.round(c.temperature), WCODE: c.weathercode, WDAY: c.is_day ? 1 : 0 };
      if (d && d.weathercode && d.weathercode.length >= 7) {
        wx.FC = [];
        for (var i = 0; i < 7; i++) wx.FC.push(d.weathercode[i] | 0, Math.round(d.temperature_2m_max[i]) + 50, Math.round(d.temperature_2m_min[i]) + 50);
      }
      var srcLabel = (localStorage.getItem('mode') !== 'gps' && weatherPluginSource()) ? 'Open-Meteo (ville manuelle)' : 'Open-Meteo';
      try { localStorage.setItem('wx_src', srcLabel); } catch (err) {}
      try { localStorage.setItem('wxv', JSON.stringify([wx, Date.now()])); } catch (err) {}
      sendToWatch(wx);
    } catch (e) {}
  };
  x.open('GET', url);
  x.onerror = function () {};
  x.send();
}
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
  if (force !== true && recent('gpst', 60)) return;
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

Pebble.addEventListener('appmessage', function (e) {
  if (e && e.payload && 'PLAT' in e.payload) localStorage.setItem('plat', String(e.payload.PLAT));
});

Pebble.addEventListener('ready', function () {
  var tz = String(-new Date().getTimezoneOffset());
  if (localStorage.getItem('tzsent') !== tz) { localStorage.setItem('tzsent', tz); sendToWatch({ TZOFF: parseInt(tz, 10) }); }
  if (localStorage.getItem('mode') === 'gps') pushGps();
  try {
    var cw = JSON.parse(localStorage.getItem('wxv'));
    if (cw && Date.now() - cw[1] < 3 * 3600000 && (LITE_OPTS.meteo || Pebble.getActiveWatchInfo().platform !== 'aplite')) sendToWatch(cw[0]);
  } catch (err) {}
  requestWeather();
  setInterval(function () { requestWeather(); }, 60 * 60 * 1000);
});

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
    simple: 'Layout', o_s0: 'Full (all lines)', o_s1: 'Simplified (no molad, Rosh Chodesh, next holiday)', o_s2: 'Simplified, data layout (7-day weather, Hebrew titles)', sleepg: 'Sleep goal (data layout)', o_g12: '6 h', o_g13: '6.5 h', o_g14: '7 h', o_g15: '7.5 h', o_g16: '8 h', o_g17: '8.5 h', o_g18: '9 h', o_g19: '9.5 h', o_g20: '10 h',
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
    simple: 'פריסה', o_s0: 'מלאה (כל השורות)', o_s1: 'מפושטת (בלי מולד, ראש חודש וחג הבא)', o_s2: 'מפושטת, פריסת נתונים (מזג אוויר ל-7 ימים)', sleepg: 'יעד שינה (פריסת נתונים)', o_g12: '6 ש׳', o_g13: '6.5 ש׳', o_g14: '7 ש׳', o_g15: '7.5 ש׳', o_g16: '8 ש׳', o_g17: '8.5 ש׳', o_g18: '9 ש׳', o_g19: '9.5 ש׳', o_g20: '10 ש׳',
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

function pageMain(cur, C, S, plat, LO) {
  var lite = plat === 'aplite';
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
    ['simple', 'simple', [[0, 'o_s0'], [1, 'o_s1'], [2, 'o_s2']]],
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
  var IMG = [0, 0, 0, 0,  3, 2, 3, 0,  2, 6, 2, 0,  5, 4, 5, 0,  2, 1, 0, 0,  1, 3, 0, 0,  4, 2, 6, 4,  9, 5, 9, 0,  4, 0, 0, 0,  1, 2, 3, 0];
  function nearSame(a, b) {
    var x = PALH[a - 1], y = PALH[b - 1], s = 0;
    for (var i = 1; i <= 5; i += 2) { var d = (parseInt(x.substr(i, 2), 16) - parseInt(y.substr(i, 2), 16)) / 85; s += d * d; }
    return s <= 1;
  }
  function touches(a, b) {
    var hx = Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x);
    var vy = Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y);
    return (vy > 0 && (a.x + a.w === b.x || b.x + b.w === a.x)) || (hx > 0 && (a.y + a.h === b.y || b.y + b.h === a.y));
  }
  function imageTones(list, CC) {
    list.forEach(function (c) { var k = IMG[c.r * 4 + c.c]; if (k && !CC[c.r * 4 + c.c]) c.d = k; });
  }
  function autoTones(list, CC) {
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
        var tot = rht[6] + rht[7] + fr;
        rht[6] = Math.floor(tot / 2);
        rht[7] = tot - rht[6];
      }
      if (round) { rht[0] += 2; rht[1] -= 2; }
      var ry = [0];
      for (var i = 0; i < 10; i++) ry.push(ry[i] + Math.floor(rht[i] * 168 / 168));
      var lb = T.cc_lab, out = [], n = 0, TONE = [1, 2, 3, 4];
      function add(r, c, x, w, forced) {
        var y = ry[r], h = ry[r + 1];
        if (r === 1 && round) { y = ry[0]; h = ry[1]; } else if (r === 0 && round) { y = ry[1]; h = ry[2]; }
        var d = TONE[n & 3]; n++;
        if (forced) d = forced;
        out.push({ r: r, c: c, x: x, y: y, h: h - y, w: w, d: BW ? 0 : d, t: (lb[r] || [])[c] || '' });
      }
      if (round) { add(1, 0, 26, 28); add(1, 1, 54, 38); add(1, 2, 92, 26); }
      else { add(1, 0, 0, 48); add(1, 1, 48, 48); add(1, 2, 96, 48); }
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
        p += '</div>';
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
  var h = '<h1>Zmanim Color</h1>';
  var ids = [];
  var NOLITE = ['style', 'simple', 'sleepg', 'pat'], LITEONLY = ['f_inv'];
  if (!LO.grands) { NOLITE.push('bigz'); NOLITE.push('lbl'); }
  if (!LO.bougies) NOLITE.push('candle');
  if (!LO.anglais) NOLITE.push('lang');
  SEL.forEach(function (s) {
    if (typeof s !== 'string' && (lite ? NOLITE : LITEONLY).indexOf(s[0]) >= 0) return;
    if (typeof s !== 'string' && s[0] === 'pat' && BW) return;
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

  var SLOTS_CAT = [
    { code: 'HDATE',     label: 'Date hebraique', h: 24, w: 144, x: 0,  y: 0   },
    { code: 'CLOCK',     label: 'Horloge',        h: 48, w: 144, x: 0,  y: 24  },
    { code: 'SUN',       label: 'Lever/Coucher',  h: 24, w: 52,  x: 0,  y: 74  },
    { code: 'MID',       label: 'Pas/Sommeil',    h: 28, w: 44,  x: 52, y: 74  },
    { code: 'FETE',      label: 'Prochaine fete', h: 26, w: 48,  x: 96, y: 74  },
    { code: 'BATTERY',   label: 'Batterie',       h: 14, w: 20,  x: 0,  y: 100 },
    { code: 'FORECAST7', label: 'Previsions 7j',  h: 52, w: 144, x: 0,  y: 116 },
    { code: 'GDATE',     label: 'Date greg.',     h: 48, w: 36,  x: 0,  y: 0   },
    { code: 'CITY',      label: 'Ville',          h: 20, w: 34,  x: 0,  y: 0   },
    { code: 'TEMP',      label: 'Temperature',    h: 15, w: 25,  x: 0,  y: 0   },
    { code: 'PARACHA',   label: 'Paracha',        h: 20, w: 42,  x: 0,  y: 0   },
    { code: 'HORAIRES',  label: '7 horaires',     h: 30, w: 140, x: 0,  y: 0   }
  ];
  var DEFAULT_SLOTS = [
    { code: 'HDATE',     x: 0,  y: 0   },
    { code: 'CLOCK',     x: 0,  y: 24  },
    { code: 'SUN',       x: 0,  y: 74  },
    { code: 'MID',       x: 52, y: 74  },
    { code: 'FETE',      x: 96, y: 74  },
    { code: 'BATTERY',   x: 0,  y: 100 },
    { code: 'FORECAST7', x: 0,  y: 116 }
  ];
  function catOf(code) { for (var i = 0; i < SLOTS_CAT.length; i++) if (SLOTS_CAT[i].code === code) return SLOTS_CAT[i]; return null; }
  function slotRect(s) { var c = catOf(s.code); return { x: s.x, y: s.y, w: c ? c.w : 40, h: c ? c.h : 20 }; }
  function rectsOverlap(a, b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }
  function slotConflicts(idx) {
    var s = slotsList[idx], r = slotRect(s), reasons = [];
    if (r.x + r.w > 144 || r.y + r.h > 168) reasons.push('d\u00e9passe');
    for (var i = 0; i < slotsList.length; i++) if (i !== idx && rectsOverlap(r, slotRect(slotsList[i]))) reasons.push(slotsList[i].code);
    return reasons;
  }
  var PREV = {
    hdate: '\u05d9\u05f4\u05d3 \u05d8\u05d1\u05ea \u05ea\u05e9\u05e4\u05f4\u05d5',
    clock: '14:32', battery: 72,
    sunrise: '06:41', sunset: '16:45', steps: '1234', sleep: '8:00',
    fete: '\u05e9\u05d1\u05d5\u05e2\u05d5\u05ea', gdate: 'TUE<br>29<br>DEC',
    forecast: [
      { d: '\u05d0', c: 0, hi: 18, lo: 9 }, { d: '\u05d1', c: 2, hi: 17, lo: 8 }, { d: '\u05d2', c: 61, hi: 15, lo: 7 },
      { d: '\u05d3', c: 3, hi: 16, lo: 8 }, { d: '\u05d4', c: 0, hi: 19, lo: 10 }, { d: '\u05d5', c: 1, hi: 20, lo: 11 },
      { d: '\u05d4\u05d9\u05d5\u05dd', c: 2, hi: 21, lo: 12 }
    ]
  };
  function wxIcon(c) {
    if (c <= 1) return '\u2600'; if (c === 2) return '\u26c5'; if (c === 3) return '\u2601';
    if (c === 45 || c === 48) return '\ud83c\udf2b'; if (c >= 95) return '\u26c8';
    if ((c >= 71 && c <= 77) || c === 85 || c === 86) return '\u2744';
    return c >= 51 ? '\ud83c\udf27' : '\u2601';
  }
  function drawSlotPreview(cont, code, w, h) {
    cont.style.background = '#00205a';
    cont.style.color = '#fff';
    cont.style.overflow = 'hidden';
    cont.style.display = 'flex';
    cont.style.flexDirection = 'column';
    cont.style.alignItems = 'center';
    cont.style.justifyContent = 'center';
    cont.style.fontFamily = '-apple-system,Roboto,sans-serif';
    if (code === 'HDATE') {
      cont.style.fontSize = Math.max(8, Math.round(h * 0.42)) + 'px';
      cont.style.whiteSpace = 'nowrap';
      cont.textContent = PREV.hdate;
    } else if (code === 'CLOCK') {
      cont.style.fontSize = Math.max(18, Math.round(h * 0.62)) + 'px';
      cont.style.fontWeight = '700'; cont.style.letterSpacing = '1px';
      cont.textContent = PREV.clock;
    } else if (code === 'BATTERY') {
      var bodyW = Math.max(10, Math.round(w * 0.9)), bodyH = Math.max(6, Math.round(h * 0.55));
      var wrap = document.createElement('div'); wrap.style.cssText = 'display:flex;align-items:center;gap:2px';
      var body = document.createElement('div'); body.style.cssText = 'position:relative;width:' + bodyW + 'px;height:' + bodyH + 'px;border:1px solid #fff;box-sizing:border-box';
      var fillW = Math.max(1, Math.round((bodyW - 2) * PREV.battery / 100));
      var fill = document.createElement('div'); fill.style.cssText = 'position:absolute;left:1px;top:1px;bottom:1px;width:' + fillW + 'px;background:#00c853';
      body.appendChild(fill);
      var tip = document.createElement('div'); tip.style.cssText = 'width:2px;height:' + Math.max(3, Math.round(bodyH * 0.5)) + 'px;background:#fff';
      wrap.appendChild(body); wrap.appendChild(tip); cont.appendChild(wrap);
    } else if (code === 'FORECAST7') {
      var row = document.createElement('div'); row.style.cssText = 'display:flex;width:100%;height:100%;align-items:stretch';
      PREV.forecast.forEach(function (f) {
        var col = document.createElement('div');
        col.style.cssText = 'flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;' +
          'font-size:' + Math.max(6, Math.round(h * 0.11)) + 'px;line-height:1.1';
        col.innerHTML = '<div style="color:#9fb4e8">' + f.d + '</div>' +
          '<div style="font-size:' + Math.max(9, Math.round(h * 0.16)) + 'px">' + wxIcon(f.c) + '</div>' +
          '<div>' + f.hi + '\u00b0</div><div style="opacity:0.7">' + f.lo + '\u00b0</div>';
        row.appendChild(col);
      });
      cont.appendChild(row);
    } else if (code === 'SUN') {
      cont.style.fontSize = Math.max(7, Math.round(h * 0.3)) + 'px';
      cont.style.lineHeight = '1.15';
      cont.innerHTML = '<div>\u2191 ' + PREV.sunrise + '</div><div>\u2193 ' + PREV.sunset + '</div>';
    } else if (code === 'MID') {
      cont.style.fontSize = Math.max(7, Math.round(h * 0.28)) + 'px';
      cont.style.lineHeight = '1.15';
      cont.innerHTML = '<div>\ud83d\udc5f ' + PREV.steps + '</div><div>\ud83d\udca4 ' + PREV.sleep + '</div>';
    } else if (code === 'FETE') {
      cont.style.fontSize = Math.max(7, Math.round(h * 0.36)) + 'px';
      cont.textContent = PREV.fete;
    } else if (code === 'GDATE') {
      cont.style.fontSize = Math.max(7, Math.round(h * 0.24)) + 'px';
      cont.style.lineHeight = '1.1';
      cont.innerHTML = PREV.gdate;
    } else if (code === 'CITY') {
      cont.style.fontSize = Math.max(7, Math.round(h * 0.4)) + 'px';
      cont.textContent = '\u05e0\u05ea\u05e0\u05d9\u05d4';
    } else if (code === 'TEMP') {
      cont.style.fontSize = Math.max(8, Math.round(h * 0.6)) + 'px';
      cont.style.fontWeight = '700';
      cont.textContent = '18\u00b0';
    } else if (code === 'PARACHA') {
      cont.style.fontSize = Math.max(7, Math.round(h * 0.4)) + 'px';
      cont.textContent = '\u05ea\u05d5\u05dc\u05d3\u05d5\u05ea';
    } else if (code === 'HORAIRES') {
      cont.style.fontSize = Math.max(6, Math.round(h * 0.28)) + 'px';
      cont.textContent = '19 20 21 22 23 0 1';
    }
  }
  function parseSlots(str) {
    var out = [];
    (str || '').split(',').forEach(function (p) {
      var parts = p.split(':');
      if (!parts[0] || !catOf(parts[0])) return;
      var cat = catOf(parts[0]);
      var x = parseInt(parts[1], 10); if (isNaN(x)) x = cat.x;
      var y = parseInt(parts[2], 10); if (isNaN(y)) y = cat.y;
      var st = parseInt(parts[3], 10); if (isNaN(st)) st = 0;
      if (x + cat.w > 144) x = 144 - cat.w;
      if (x < 0) x = 0;
      if (y + cat.h > 168) y = 168 - cat.h;
      if (y < 0) y = 0;
      out.push({ code: parts[0], x: x, y: y, style: st });
    });
    return out;
  }
  var slotsList = parseSlots(cur.slots);
  if (!slotsList.length) slotsList = DEFAULT_SLOTS.map(function (d) { return { code: d.code, x: d.x, y: d.y, style: 0 }; });
  var selSlot = -1;
  var PREVIEW_SCALE = 2;
  function renderSlotsUI() {
    $('slotbox').innerHTML =
      '<div id="sltPrevWrap" style="position:relative;margin:12px auto;width:' + (144 * PREVIEW_SCALE) +
        'px;height:' + (168 * PREVIEW_SCALE) + 'px;background:#00205a;border:3px solid #666;border-radius:8px;overflow:hidden"></div>' +
      '<div id="sltWarn" style="color:#f44336;font-size:12px;text-align:center;margin-top:4px"></div>' +
      '<div id="sltEdit" style="margin-top:10px"></div>' +
      '<div id="sltBtns" style="margin-top:8px"></div>' +
      '<div id="sltAdd" style="margin-top:8px"></div>' +
      '<div id="sltReset" style="margin-top:8px"></div>';
    renderPreview(); renderEdit(); renderButtons(); renderAddMenu(); renderReset();
  }
  function renderPreview() {
    var wrap = $('sltPrevWrap'); wrap.innerHTML = '';
    var warns = [];
    function addWarn(t) { for (var k = 0; k < warns.length; k++) if (warns[k] === t) return; warns.push(t); }
    slotsList.forEach(function (s, i) {
      var c = catOf(s.code), h = c ? c.h : 20, w = c ? c.w : 40;
      var el = document.createElement('div');
      el.style.position = 'absolute';
      el.style.boxSizing = 'border-box';
      el.style.cursor = 'pointer';
      el.style.left = (s.x * PREVIEW_SCALE) + 'px';
      el.style.top = (s.y * PREVIEW_SCALE) + 'px';
      el.style.width = (w * PREVIEW_SCALE) + 'px';
      el.style.height = (h * PREVIEW_SCALE) + 'px';
      drawSlotPreview(el, s.code, w * PREVIEW_SCALE, h * PREVIEW_SCALE);
      var bad = slotConflicts(i).length > 0;
      el.style.border = i === selSlot ? '3px solid #ffb000' : bad ? '2px dashed #f44336' : '1px solid #2a3d6b';
      el.onclick = function (ev) { ev.stopPropagation(); selSlot = i; renderPreview(); renderEdit(); renderButtons(); };
      wrap.appendChild(el);
    });
    slotsList.forEach(function (s, i) {
      var r = slotRect(s);
      if (r.x + r.w > 144 || r.y + r.h > 168) addWarn(s.code + ' : d\u00e9passe');
      for (var j = i + 1; j < slotsList.length; j++) {
        if (rectsOverlap(r, slotRect(slotsList[j]))) addWarn(s.code + ' / ' + slotsList[j].code);
      }
    });
    wrap.onclick = function () { selSlot = -1; renderPreview(); renderEdit(); renderButtons(); };
    $('sltWarn').innerHTML = warns.length
      ? '\u26a0 ' + warns.join(' \u2022 ') + ' (chevauchement / d\u00e9bordement, enregistrement autoris\u00e9)'
      : '';
  }
  function renderEdit() {
    var e = $('sltEdit');
    if (selSlot < 0 || selSlot >= slotsList.length) { e.innerHTML = '<small>Touchez un \u00e9l\u00e9ment dans l\'aper\u00e7u pour l\'\u00e9diter.</small>'; return; }
    var s = slotsList[selSlot], c = catOf(s.code);
    var mw = c ? c.w : 40, mh = c ? c.h : 20;
    e.innerHTML = '<div style="background:#1b2a55;border-radius:8px;padding:10px">' +
      '<div style="font-weight:700;margin-bottom:6px">' + (c ? c.label : s.code) + '</div>' +
      '<label>X : <span id="xv">' + s.x + '</span></label>' +
      '<input type="range" id="sltX" min="0" max="' + Math.max(0, 144 - mw) + '" value="' + s.x + '" style="width:100%">' +
      '<label>Y : <span id="yv">' + s.y + '</span></label>' +
      '<input type="range" id="sltY" min="0" max="' + Math.max(0, 168 - mh) + '" value="' + s.y + '" style="width:100%">' +
      '</div>';
    $('sltX').oninput = function () { s.x = parseInt(this.value, 10); $('xv').textContent = s.x; renderPreview(); };
    $('sltY').oninput = function () { s.y = parseInt(this.value, 10); $('yv').textContent = s.y; renderPreview(); };
  }
  function renderButtons() {
    var b = $('sltBtns');
    if (selSlot < 0) { b.innerHTML = ''; return; }
    b.innerHTML = '<div style="display:flex;gap:6px;justify-content:center">' +
      '<button type="button" id="sltUp" style="width:auto;margin:0;padding:8px 14px">\u25b2</button>' +
      '<button type="button" id="sltDn" style="width:auto;margin:0;padding:8px 14px">\u25bc</button>' +
      '<button type="button" id="sltRm" style="width:auto;margin:0;padding:8px 14px;color:#ff6666">\u2715</button>' +
      '</div>';
    $('sltUp').onclick = function () { if (selSlot > 0) { var t = slotsList[selSlot - 1]; slotsList[selSlot - 1] = slotsList[selSlot]; slotsList[selSlot] = t; selSlot--; renderSlotsUI(); } };
    $('sltDn').onclick = function () { if (selSlot < slotsList.length - 1) { var t = slotsList[selSlot + 1]; slotsList[selSlot + 1] = slotsList[selSlot]; slotsList[selSlot] = t; selSlot++; renderSlotsUI(); } };
    $('sltRm').onclick = function () { slotsList.splice(selSlot, 1); selSlot = -1; renderSlotsUI(); };
  }
  function renderAddMenu() {
    var a = $('sltAdd');
    var rem = SLOTS_CAT.filter(function (c) { return !slotsList.some(function (s) { return s.code === c.code; }); });
    if (!rem.length) { a.innerHTML = ''; return; }
    a.innerHTML = '<select id="slotadd" style="width:100%"><option value="">+ Ajouter un \u00e9l\u00e9ment</option>' +
      rem.map(function (c) { return '<option value="' + c.code + '">' + c.label + ' (' + c.w + '\u00d7' + c.h + ')</option>'; }).join('') + '</select>';
    $('slotadd').onchange = function () {
      if (!this.value) return;
      var c = catOf(this.value);
      var bestX = 0, bestY = 0, zero = false;
      for (var yy = 0; yy <= 168 - c.h && !zero; yy += 2) {
        for (var xx = 0; xx <= 144 - c.w; xx += 2) {
          var r = { x: xx, y: yy, w: c.w, h: c.h }, hit = false;
          for (var i = 0; i < slotsList.length; i++) {
            if (rectsOverlap(r, slotRect(slotsList[i]))) { hit = true; break; }
          }
          if (!hit) { bestX = xx; bestY = yy; zero = true; break; }
        }
      }
      if (!zero) {
        var bestScore = 1e9;
        for (var yy2 = 0; yy2 <= 168 - c.h; yy2 += 4) {
          for (var xx2 = 0; xx2 <= 144 - c.w; xx2 += 4) {
            var r2 = { x: xx2, y: yy2, w: c.w, h: c.h }, ov = 0;
            for (var j = 0; j < slotsList.length; j++) {
              var s2 = slotRect(slotsList[j]);
              var iw = Math.min(r2.x + r2.w, s2.x + s2.w) - Math.max(r2.x, s2.x);
              var ih = Math.min(r2.y + r2.h, s2.y + s2.h) - Math.max(r2.y, s2.y);
              if (iw > 0 && ih > 0) ov += iw * ih;
            }
            if (ov < bestScore || (ov === bestScore && yy2 > bestY)) { bestScore = ov; bestX = xx2; bestY = yy2; }
          }
        }
      }
      slotsList.push({ code: c.code, x: bestX, y: bestY, style: 0 });
      selSlot = slotsList.length - 1; renderSlotsUI();
    };
  }
  function renderReset() {
    $('sltReset').innerHTML = '<button type="button" id="sltRst" style="width:100%;background:#5a3a1b;color:#ffcc80;font-size:14px;padding:10px;border:0;border-radius:8px;cursor:pointer">R\u00e9initialiser la disposition</button>';
    $('sltRst').onclick = function () {
      slotsList = DEFAULT_SLOTS.map(function (d) { return { code: d.code, x: d.x, y: d.y, style: 0 }; });
      selSlot = -1; renderSlotsUI();
    };
  }
  h += '<h1 style="margin-top:26px">Disposition</h1>' +
       '<small>Touchez un element dans l\'apercu pour le deplacer (X, Y). Les chevauchements sont signales mais autorises.</small>' +
       '<div id="slotbox"></div>';
  h += '<button id="ok">' + T.save + '</button><p><small>' + T.foot + '</small></p>';
  $('app').innerHTML = h;
  renderSlotsUI();
  ids.forEach(function (k) { $(k).value = cur[k]; });
  $('city').addEventListener('change', function () { $('tzoff').value = String(cityOff($('city').value)); });
  $('tzdef').onclick = function () { $('tzoff').value = String(cityOff($('city').value)); };
  var CC = [];
  try { CC = JSON.parse(cur.cc || '[]'); } catch (e1) {}
  while (CC.length < 40) CC.push(0);
  if ($('ccbox')) colorEditor();
  var wasEn = false;
  function show(k, on) { if ($('w_' + k)) $('w_' + k).style.display = on ? '' : 'none'; }
  function applyLayout() {
    var v = $('simple') ? $('simple').value : '', d = v === '2';
    var L = $('lang');
    if (L) {
      var en = L.querySelector('option[value="1"]');
      en.hidden = en.disabled = d;
      if (d && L.value === '1') { wasEn = true; L.value = '0'; }
      else if (!d && wasEn) { wasEn = false; L.value = '1'; }
    }
    ['bigz', 'style', 'pat', 'cc'].forEach(function (k) { show(k, !d); });
    show('lang', !d);
    show('lbl', !d && v !== '0' && !(L && L.value === '1'));
    show('sleepg', d);
    show('city', $('mode').value === 'city');
    show('tzoff', $('mode').value === 'city');
    show('latlon', $('mode').value === 'manual');
    if ($('fmtdata')) $('fmtdata').style.display = d ? 'block' : 'none';
  }
  ['simple', 'lang', 'mode'].forEach(function (k) { if ($(k)) $(k).addEventListener('change', applyLayout); });
  applyLayout();
  $('lat').value = cur.lat;
  $('lon').value = cur.lon;
  $('ok').onclick = function () {
    var slotsStr = slotsList.map(function (s) {
      return s.code + ':' + s.x + ':' + s.y + ':' + (s.style || 0);
    }).join(',');
    var o = { lat: $('lat').value, lon: $('lon').value, cc: JSON.stringify(CC), slots: slotsStr };
    ids.forEach(function (k) { o[k] = $(k).value; });
    var q = (location.search.match(/return_to=([^&]+)/) || [])[1];
    var r = q ? decodeURIComponent(q) : 'pebblejs://close#';
    location.href = r + encodeURIComponent(JSON.stringify(o));
  };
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
    wx_src: localStorage.getItem('wx_src') || 'Open-Meteo',
    slots: localStorage.getItem('slots') || ''
  };
  return '<!doctype html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>Zmanim Color</title><style>' +
    'body{font-family:-apple-system,Roboto,sans-serif;background:#0b1530;color:#fff;margin:0;padding:18px}' +
    'h1{font-size:20px;margin:0 0 14px;color:#ffb000}label{display:block;margin:14px 0 4px;font-size:13px;color:#9fb4e8}' +
    'select,input{width:100%;box-sizing:border-box;font-size:16px;padding:10px;border-radius:8px;border:0;background:#1b2a55;color:#fff}' +
    'button{margin-top:22px;width:100%;font-size:17px;font-weight:700;padding:13px;border:0;border-radius:10px;background:#ffb000;color:#000}' +
    'small{color:#7f93c9}</style></head><body><div style="font-size:12px;opacity:0.75;margin-bottom:8px;">Source m\u00e9t\u00e9o : ' + cur.wx_src + '</div><div id="app"></div>' +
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

  if (msg.SIMPLE === 2) {
    if (msg.LANG === 1) msg.LANG = 0;
    msg.STYLE = 0;
  }

  msg.ZTZ = NO_ZONE;
  if (o.mode === 'city') {
    var c = CITIES[parseInt(o.city, 10)] || CITIES[0];
    msg.LAT = Math.round(c[2] * 10000);
    msg.LON = Math.round(c[3] * 10000);
    localStorage.setItem('wlat', c[2]);
    localStorage.setItem('wlon', c[3]);
    msg.CITYNAME = (msg.LANG === 1) ? c[0] : c[1];
    msg.ZTZ = isNaN(parseInt(o.tzoff, 10)) ? NO_ZONE : parseInt(o.tzoff, 10);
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
  var E = o.slots ? { SLOTS: o.slots } : null;
  sendToWatch(A, function () { sendToWatch(B, function () { sendToWatch(C, function () {
    function afterD() { if (E) sendToWatch(E, wxNow); else wxNow(); }
    if (D) sendToWatch(D, afterD); else afterD();
  }); }); });
  if (o.mode === 'gps') pushGps(true);
});