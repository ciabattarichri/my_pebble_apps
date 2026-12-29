/**
 * Billable Hours - Google Sheets backup and monthly reports      (script v4)
 *
 * Keeps a copy of all your projects and sessions in this spreadsheet, so they
 * survive if the app is removed from the watch/phone. The app sends a full
 * copy after every change and can restore everything from here.
 * It also builds, after every backup:
 *   - "Summary": one row per month, hours and amounts per project
 *   - "Report YYYY-MM": days x projects, totals, rates, amounts, session list
 *     (one per billing period: with a period starting on day 15, "Report
 *     2026-11" covers 15 Nov - 14 Dec; the start day is set in the app)
 *
 * Setup (once):
 *  1. Create a new Google Sheet, then Extensions > Apps Script.
 *  2. Replace the code with this file and change TOKEN below to a secret word
 *     of your choice (letters and numbers, at least 8 characters).
 *  3. Deploy > New deployment > type "Web app":
 *       Execute as: Me      Who has access: Anyone
 *     Authorize when asked, then copy the "Web app URL".
 *  4. In the app settings on the phone (Settings > Backup), paste the URL and
 *     the same secret word, then Save.
 *
 * Updating this script later (keeps the same URL):
 *  paste the new code (keep your TOKEN), save, then Deploy > Manage deployments >
 *  pencil icon > Version: "New version" > Deploy. Then run rebuildReports() once
 *  from the editor (select it in the toolbar and press Run).
 *
 * Do not edit the Sessions / Projects / State sheets or the report sheets by
 * hand: they are rewritten by the app. Add your own sheets for formulas/pivots.
 */
var TOKEN = 'CHANGE-ME';

var SHEET_SESSIONS = 'Sessions';
var SHEET_PROJECTS = 'Projects';
var SHEET_STATE = 'State';
var SESSION_HEADER = ['ID', 'Project ID', 'Project', 'Start (unix)', 'End (unix)',
                      'Date', 'Start', 'End', 'Hours'];
var PROJECT_HEADER = ['ID', 'Name', 'Rate', 'Archived'];
var REPORT_PREFIX = 'Report ';

var TEXT = {
  en: {
    summary: 'Summary', title: 'Hours report', updated: 'Updated', date: 'Date', day: 'Day',
    total: 'Total', totalHours: 'Total hours', rate: 'Rate', amount: 'Amount', toInvoice: 'To invoice',
    month: 'Month', hours: 'hours', hoursCol: 'Hours', sessions: 'Sessions', project: 'Project', start: 'Start', end: 'End',
    running: 'Timer running since %s (not included until stopped)',
    frozen: 'Month closed: rates as of the end of the month',
    days: ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'],
    monthsShort: ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'],
    months: ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September',
             'October', 'November', 'December']
  }
};

var COLOR_HEADER = '#ff4700';
var COLOR_WEEKEND = '#f3f3f3';
var COLOR_TOTAL = '#fde7dc';

// ---------------------------------------------------------------------------
// Web app entry points (called by the phone)
// ---------------------------------------------------------------------------
function doGet(e) {
  if (!authorized(e.parameter.token)) return reply({ ok: false, error: 'bad token' });
  return reply({ ok: true, data: readSnapshot() });
}

function doPost(e) {
  var req;
  try {
    req = JSON.parse(e.postData.contents);
  } catch (err) {
    return reply({ ok: false, error: 'bad request' });
  }
  if (!authorized(req.token)) return reply({ ok: false, error: 'bad token' });
  var data = req.data || {};
  var lock = LockService.getScriptLock();
  lock.waitLock(20000);
  try {
    var existing = countRows(SHEET_SESSIONS);
    var incoming = (data.sessions || []).length;
    // Safety net: never replace a backup full of sessions with an empty one
    // (e.g. a freshly reinstalled app), unless explicitly forced.
    if (existing > 0 && incoming === 0 && !req.force) {
      return reply({ ok: false, error: 'refused: empty backup would replace ' + existing + ' sessions' });
    }
    writeSnapshot(data);
    try {
      buildReports(data, false);
    } catch (err) {
      // The backup itself is safe; report problems must not make it fail
      console.error('report error: ' + err);
    }
  } finally {
    lock.releaseLock();
  }
  return reply({ ok: true, sessions: (data.sessions || []).length, at: new Date().toISOString() });
}

/** Run this from the editor after updating the script: rebuilds every report. */
function rebuildReports() {
  buildReports(readSnapshot(), true);
}

function authorized(token) {
  return TOKEN !== 'CHANGE-ME' && token === TOKEN;
}

function reply(obj) {
  return ContentService.createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}

// ---------------------------------------------------------------------------
// Raw data sheets (used to restore the app)
// ---------------------------------------------------------------------------
function sheet(name, header) {
  var ss = SpreadsheetApp.getActiveSpreadsheet();
  var sh = ss.getSheetByName(name) || ss.insertSheet(name);
  if (header) {
    sh.getRange(1, 1, 1, header.length).setValues([header]).setFontWeight('bold');
    sh.setFrozenRows(1);
  }
  return sh;
}

function countRows(name) {
  var sh = SpreadsheetApp.getActiveSpreadsheet().getSheetByName(name);
  return sh ? Math.max(0, sh.getLastRow() - 1) : 0;
}

function replaceRows(sh, width, rows) {
  var last = sh.getLastRow();
  if (last > 1) sh.getRange(2, 1, last - 1, Math.max(width, sh.getLastColumn())).clearContent();
  if (rows.length) sh.getRange(2, 1, rows.length, width).setValues(rows);
}

function writeSnapshot(data) {
  var tz = Session.getScriptTimeZone();
  var projects = data.projects || [];
  var names = {};
  projects.forEach(function (p) { names[p.id] = p.name; });

  var sessions = (data.sessions || []).slice().sort(function (a, b) { return a.start - b.start; });
  replaceRows(sheet(SHEET_SESSIONS, SESSION_HEADER), SESSION_HEADER.length, sessions.map(function (s) {
    var a = new Date(s.start * 1000), b = new Date(s.end * 1000);
    return [s.id, s.proj, names[s.proj] || '', s.start, s.end,
            Utilities.formatDate(a, tz, 'yyyy-MM-dd'), Utilities.formatDate(a, tz, 'HH:mm'),
            Utilities.formatDate(b, tz, 'HH:mm'), Math.round((s.end - s.start) / 36) / 100];
  }));

  replaceRows(sheet(SHEET_PROJECTS, PROJECT_HEADER), PROJECT_HEADER.length, projects.map(function (p) {
    return [p.id, p.name, p.rate || 0, p.archived ? 'yes' : ''];
  }));

  var state = [
    ['active', JSON.stringify(data.active || null)],
    ['settings', JSON.stringify(data.settings || {})],
    ['nextSessId', String(data.nextSessId || 1)],
    ['savedAt', new Date().toISOString()]
  ];
  replaceRows(sheet(SHEET_STATE, ['Key', 'Value']), 2, state);
}

function readSnapshot() {
  var ss = SpreadsheetApp.getActiveSpreadsheet();
  var data = { format: 'billable-hours-backup', version: 1, projects: [], sessions: [] };

  var sh = ss.getSheetByName(SHEET_PROJECTS);
  if (sh && sh.getLastRow() > 1) {
    sh.getRange(2, 1, sh.getLastRow() - 1, 4).getValues().forEach(function (r) {
      if (r[0] === '') return;
      data.projects.push({ id: Number(r[0]), name: String(r[1]), rate: Number(r[2]) || 0,
                           archived: r[3] === 'yes' });
    });
  }
  sh = ss.getSheetByName(SHEET_SESSIONS);
  if (sh && sh.getLastRow() > 1) {
    sh.getRange(2, 1, sh.getLastRow() - 1, 5).getValues().forEach(function (r) {
      if (r[0] === '') return;
      data.sessions.push({ id: Number(r[0]), proj: Number(r[1]), start: Number(r[3]), end: Number(r[4]) });
    });
  }
  sh = ss.getSheetByName(SHEET_STATE);
  if (sh && sh.getLastRow() > 1) {
    sh.getRange(2, 1, sh.getLastRow() - 1, 2).getValues().forEach(function (r) {
      try {
        if (r[0] === 'active') data.active = JSON.parse(r[1]);
        if (r[0] === 'settings') data.settings = JSON.parse(r[1]);
        if (r[0] === 'nextSessId') data.nextSessId = Number(r[1]) || 1;
        if (r[0] === 'savedAt') data.savedAt = String(r[1]);
      } catch (err) { /* ignore a damaged cell */ }
    });
  }
  return data;
}

// ---------------------------------------------------------------------------
// Monthly reports
// ---------------------------------------------------------------------------
function pad2(n) { return (n < 10 ? '0' : '') + n; }
function monthKey(y, m) { return y + '-' + pad2(m + 1); }

// The spreadsheet is always in English
function texts() {
  return TEXT.en;
}

// Splits every session on local midnights: {monthKey: {days: {d: {proj: sec}}, list: [...]}}
function isoDay(d) { return d.getFullYear() + '-' + pad2(d.getMonth() + 1) + '-' + pad2(d.getDate()); }

// First day of the billing period (1 = calendar month), set in the app
function periodDay(settings) {
  var d = parseInt(settings && settings.periodDay, 10) || 1;
  return Math.min(28, Math.max(1, d));
}

// The billing period containing date d: it starts on day `first` of a month
function periodOf(d, first) {
  var mo = d.getMonth() - (d.getDate() < first ? 1 : 0);
  var start = new Date(d.getFullYear(), mo, first);
  return { key: monthKey(start.getFullYear(), start.getMonth()), start: start };
}

function periodLabel(m, first, T) {
  if (first === 1) return T.months[m.month] + ' ' + m.year;
  var a = m.start, b = new Date(a.getFullYear(), a.getMonth() + 1, first - 1);
  return a.getDate() + ' ' + T.monthsShort[a.getMonth()] +
    (a.getFullYear() !== b.getFullYear() ? ' ' + a.getFullYear() : '') + ' - ' +
    b.getDate() + ' ' + T.monthsShort[b.getMonth()] + ' ' + b.getFullYear();
}

// Splits every session on local midnights and groups the days by billing
// period: {key: {start, dates, days: {yyyy-mm-dd: {proj: sec}}, list: [...]}}
function groupByPeriod(sessions, first) {
  var periods = {};
  sessions.forEach(function (s) {
    var t = s.start;
    while (t < s.end) {
      var d = new Date(t * 1000);
      var next = new Date(d.getFullYear(), d.getMonth(), d.getDate() + 1).getTime() / 1000;
      var segEnd = Math.min(s.end, next);
      var p = periodOf(d, first);
      var m = periods[p.key];
      if (!m) {
        m = periods[p.key] = { year: p.start.getFullYear(), month: p.start.getMonth(), start: p.start,
                               dates: [], days: {}, list: [] };
        var end = new Date(p.start.getFullYear(), p.start.getMonth() + 1, first);
        for (var x = p.start; x < end; x = new Date(x.getFullYear(), x.getMonth(), x.getDate() + 1)) m.dates.push(x);
      }
      var key = isoDay(d);
      var day = m.days[key] = m.days[key] || {};
      day[s.proj] = (day[s.proj] || 0) + (segEnd - t);
      if (t === s.start) m.list.push(s);
      t = segEnd;
    }
  });
  return periods;
}

function simpleHash(str) {
  var h = 5381;
  for (var i = 0; i < str.length; i++) h = ((h * 33) ^ str.charCodeAt(i)) >>> 0;
  return String(h);
}

function buildReports(data, force) {
  var ss = SpreadsheetApp.getActiveSpreadsheet();
  var props = PropertiesService.getScriptProperties();
  var tz = Session.getScriptTimeZone();
  var T = texts(data.settings);
  var currency = (data.settings && data.settings.currency) || '€';
  var moneyFmt = '#,##0.00 "' + currency.replace(/"/g, '') + '"';
  var projects = data.projects || [];
  var byId = {};
  projects.forEach(function (p) { byId[p.id] = p; });
  var first = periodDay(data.settings);
  var months = groupByPeriod(data.sessions || [], first);
  var keys = Object.keys(months).sort();
  var now = new Date();
  var currentKey = periodOf(now, first).key;
  var summary = [];

  keys.forEach(function (key) {
    var m = months[key];
    // Rates: the current ones for the open month; a closed month keeps the
    // rates it had when it was closed, so invoiced amounts never change.
    var rates = {};
    var frozen = key < currentKey;
    var saved = props.getProperty('rates_' + key);
    if (frozen && saved) {
      rates = JSON.parse(saved);
    } else {
      projects.forEach(function (p) { rates[p.id] = p.rate || 0; });
      if (frozen) props.setProperty('rates_' + key, JSON.stringify(rates));
    }
    // Columns: projects with hours this month, in the app's order
    var used = {};
    Object.keys(m.days).forEach(function (d) { Object.keys(m.days[d]).forEach(function (p) { used[p] = true; }); });
    var cols = projects.filter(function (p) { return used[p.id]; }).map(function (p) { return p.id; });
    Object.keys(used).forEach(function (p) { if (cols.indexOf(Number(p)) < 0) cols.push(Number(p)); });

    var totals = {}, grandSec = 0, grandAmount = 0;
    cols.forEach(function (id) {
      totals[id] = 0;
      Object.keys(m.days).forEach(function (d) { totals[id] += m.days[d][id] || 0; });
      grandSec += totals[id];
      grandAmount += Math.round(totals[id] / 3600 * (rates[id] || 0) * 100) / 100;
    });
    summary.push({ key: key, m: m, cols: cols, totals: totals, rates: rates, grandSec: grandSec,
                   grandAmount: grandAmount });

    var running = key === currentKey && data.active && data.active.proj ? data.active : null;
    m.label = periodLabel(m, first, T);
    var fingerprint = simpleHash(JSON.stringify([first, m.days, m.list, cols, rates, T.title, currency,
      cols.map(function (id) { return byId[id] ? byId[id].name : id; }), running]));
    if (!force && props.getProperty('hash_' + key) === fingerprint && ss.getSheetByName(REPORT_PREFIX + key)) return;
    writeMonthSheet(ss, key, m, cols, totals, rates, grandSec, grandAmount, byId, T, moneyFmt, tz,
                    running, frozen);
    props.setProperty('hash_' + key, fingerprint);
  });

  // Remove report sheets of months that no longer have sessions
  ss.getSheets().forEach(function (sh) {
    var n = sh.getName();
    if (n.indexOf(REPORT_PREFIX) === 0 && !months[n.substring(REPORT_PREFIX.length)]) ss.deleteSheet(sh);
  });

  writeSummary(ss, summary, projects, byId, T, moneyFmt);
  arrangeSheets(ss, keys, T);
}

function writeMonthSheet(ss, key, m, cols, totals, rates, grandSec, grandAmount, byId, T, moneyFmt, tz,
                         running, frozen) {
  var name = REPORT_PREFIX + key;
  var sh = ss.getSheetByName(name) || ss.insertSheet(name);
  sh.clear();
  var width = cols.length + 3;
  var nDays = m.dates.length;
  var names = cols.map(function (id) { return byId[id] ? byId[id].name : ('#' + id); });

  sh.getRange(1, 1, 1, 1).setValues([[T.title + ' - ' + m.label]])
    .setFontWeight('bold').setFontSize(14);
  var note = T.updated + ': ' + Utilities.formatDate(new Date(), tz, 'yyyy-MM-dd HH:mm');
  if (frozen) note += '   ·   ' + T.frozen;
  if (running) {
    note += '   ·   ' + T.running.replace('%s', Utilities.formatDate(new Date(running.start * 1000), tz, 'dd/MM HH:mm'));
  }
  sh.getRange(2, 1, 1, 1).setValues([[note]]);

  // Day x project table (hours as numbers)
  var top = 4;
  sh.getRange(top, 1, 1, width).setValues([[T.date, T.day].concat(names, [T.total])])
    .setFontWeight('bold').setBackground(COLOR_HEADER).setFontColor('#ffffff');
  var rows = [];
  for (var d = 1; d <= nDays; d++) {
    var date = m.dates[d - 1];
    var day = m.days[isoDay(date)] || {};
    var sum = 0;
    var vals = cols.map(function (id) { sum += day[id] || 0; return day[id] ? round2(day[id] / 3600) : ''; });
    rows.push([date, T.days[date.getDay()]].concat(vals, [sum ? round2(sum / 3600) : '']));
  }
  sh.getRange(top + 1, 1, nDays, width).setValues(rows);
  sh.getRange(top + 1, 1, nDays, 1).setNumberFormat('dd/MM/yyyy');
  sh.getRange(top + 1, 3, nDays, cols.length + 1).setNumberFormat('0.00');
  for (d = 1; d <= nDays; d++) {
    var wd = m.dates[d - 1].getDay();
    if (wd === 0 || wd === 6) sh.getRange(top + d, 1, 1, width).setBackground(COLOR_WEEKEND);
  }

  // Totals, rates, amounts
  var r = top + nDays + 1;
  var totalRow = [T.totalHours, ''].concat(cols.map(function (id) { return round2(totals[id] / 3600); }),
                                           [round2(grandSec / 3600)]);
  var rateRow = [T.rate + ' / h', ''].concat(cols.map(function (id) { return rates[id] || 0; }), ['']);
  var amountRow = [T.amount, ''].concat(cols.map(function (id) {
    return Math.round(totals[id] / 3600 * (rates[id] || 0) * 100) / 100;
  }), [grandAmount]);
  sh.getRange(r, 1, 3, width).setValues([totalRow, rateRow, amountRow]).setFontWeight('bold')
    .setBackground(COLOR_TOTAL);
  sh.getRange(r, 3, 1, cols.length + 1).setNumberFormat('0.00');
  sh.getRange(r + 1, 3, 2, cols.length + 1).setNumberFormat(moneyFmt);
  sh.getRange(r + 4, 1, 1, 2).setValues([[T.toInvoice, grandAmount]]).setFontWeight('bold').setFontSize(13);
  sh.getRange(r + 4, 2, 1, 1).setNumberFormat(moneyFmt);

  // Session list
  var s0 = r + 7;
  sh.getRange(s0, 1, 1, 6).setValues([[T.sessions, '', '', '', '', '']]).setFontWeight('bold');
  sh.getRange(s0 + 1, 1, 1, 6).setValues([[T.date, T.day, T.project, T.start, T.end, T.hoursCol]])
    .setFontWeight('bold').setBackground(COLOR_HEADER).setFontColor('#ffffff');
  var list = m.list.slice().sort(function (a, b) { return a.start - b.start; }).map(function (s) {
    var a = new Date(s.start * 1000), b = new Date(s.end * 1000);
    return [new Date(a.getFullYear(), a.getMonth(), a.getDate()), T.days[a.getDay()],
            byId[s.proj] ? byId[s.proj].name : ('#' + s.proj),
            Utilities.formatDate(a, tz, 'HH:mm'), Utilities.formatDate(b, tz, 'HH:mm'),
            round2((s.end - s.start) / 3600)];
  });
  if (list.length) {
    sh.getRange(s0 + 2, 1, list.length, 6).setValues(list);
    sh.getRange(s0 + 2, 1, list.length, 1).setNumberFormat('dd/MM/yyyy');
    sh.getRange(s0 + 2, 6, list.length, 1).setNumberFormat('0.00');
  }
  sh.setFrozenRows(top);
  sh.setColumnWidth(1, 95);
}

function writeSummary(ss, summary, projects, byId, T, moneyFmt) {
  var sh = ss.getSheetByName(T.summary) || ss.insertSheet(T.summary);
  sh.clear();
  // One column per project that has hours in any month
  var ids = [];
  summary.forEach(function (s) { s.cols.forEach(function (id) { if (ids.indexOf(id) < 0) ids.push(id); }); });
  var order = projects.map(function (p) { return p.id; });
  ids.sort(function (a, b) {
    var ia = order.indexOf(a), ib = order.indexOf(b);
    return (ia < 0 ? 999 : ia) - (ib < 0 ? 999 : ib);
  });
  var names = ids.map(function (id) { return byId[id] ? byId[id].name : ('#' + id); });
  var width = ids.length * 2 + 3;

  sh.getRange(1, 1, 1, 1).setValues([[T.summary]]).setFontWeight('bold').setFontSize(14);
  var head1 = [T.month];
  ids.forEach(function (id, i) { head1.push(names[i] + ' (' + T.hours + ')', names[i] + ' (' + T.amount + ')'); });
  head1.push(T.totalHours, T.toInvoice);
  sh.getRange(3, 1, 1, width).setValues([head1]).setFontWeight('bold')
    .setBackground(COLOR_HEADER).setFontColor('#ffffff');

  var rows = summary.slice().reverse().map(function (s) {
    var row = [s.m.label];
    ids.forEach(function (id) {
      var sec = s.totals[id] || 0;
      row.push(sec ? round2(sec / 3600) : '', sec ? Math.round(sec / 3600 * (s.rates[id] || 0) * 100) / 100 : '');
    });
    row.push(round2(s.grandSec / 3600), s.grandAmount);
    return row;
  });
  if (rows.length) {
    sh.getRange(4, 1, rows.length, width).setValues(rows);
    for (var i = 0; i < ids.length; i++) {
      sh.getRange(4, 2 + i * 2, rows.length, 1).setNumberFormat('0.00');
      sh.getRange(4, 3 + i * 2, rows.length, 1).setNumberFormat(moneyFmt);
    }
    sh.getRange(4, width - 1, rows.length, 1).setNumberFormat('0.00').setFontWeight('bold');
    sh.getRange(4, width, rows.length, 1).setNumberFormat(moneyFmt).setFontWeight('bold');
  }
  sh.setFrozenRows(3);
  sh.setColumnWidth(1, 130);
}

// Summary first, then months (newest first), then the raw data sheets
function arrangeSheets(ss, keys, T) {
  var order = [T.summary].concat(keys.slice().reverse().map(function (k) { return REPORT_PREFIX + k; }));
  order.forEach(function (name, i) {
    var sh = ss.getSheetByName(name);
    if (!sh) return;
    ss.setActiveSheet(sh);
    ss.moveActiveSheet(i + 1);
  });
  // Remove the Italian summary sheet created by script v2
  var old = ss.getSheetByName('Riepilogo');
  if (old) ss.deleteSheet(old);
}

function round2(x) { return Math.round(x * 100) / 100; }
