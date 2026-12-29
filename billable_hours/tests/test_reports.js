// Tests for the monthly report sheets built by backup/google_sheets_backup.gs
// Run: node tests/test_reports.js   (writes build/tests/report_*.html to look at)
'use strict';
var fs = require('fs');
var path = require('path');
var makeGoogle = require('./fake_google').makeGoogle;
var fails = 0, checks = 0;
function check(cond, msg) { checks++; if (!cond) { fails++; console.log('  FAIL: ' + msg); } }
function ts(y, m, d, h, min) { return new Date(y, m - 1, d, h, min || 0).getTime() / 1000; }
function post(g, data) {
  return JSON.parse(g.doPost({ postData: { contents: JSON.stringify({ token: 'tok', data: data }) } }).txt);
}

var now = new Date();
var Y = now.getFullYear(), M = now.getMonth() + 1;            // current month
var PY = M === 1 ? Y - 1 : Y, PM = M === 1 ? 12 : M - 1;      // previous month
var projects = [{ id: 1, name: 'Alpha', rate: 50 }, { id: 2, name: 'Beta', rate: 80 }, { id: 3, name: 'Old', rate: 30, archived: true }];
var sessions = [
  { id: 1, proj: 1, start: ts(PY, PM, 3, 9), end: ts(PY, PM, 3, 12, 30) },     // 3.5 h
  { id: 2, proj: 2, start: ts(PY, PM, 3, 14), end: ts(PY, PM, 3, 16) },        // 2 h
  { id: 3, proj: 3, start: ts(PY, PM, 10, 9), end: ts(PY, PM, 10, 10) },       // 1 h archived project
  { id: 4, proj: 1, start: ts(Y, M, 1, 22), end: ts(Y, M, 2, 1) },             // across midnight: 2 h + 1 h
  { id: 5, proj: 2, start: ts(Y, M, 2, 9), end: ts(Y, M, 2, 10, 15) }          // 1.25 h
];
var g = makeGoogle('tok', { locale: 'it_IT' });
g.ss.insertSheet('Riepilogo');   // left by script v2
var res = post(g, { projects: projects, sessions: sessions, settings: { lang: 'auto', currency: '€' },
                    active: { proj: 1, start: ts(Y, M, 2, 11), id: 99 } });
check(res.ok, 'backup ok');
check(g.errors.length === 0, 'no script errors: ' + g.errors.join('; '));
var cur = 'Report ' + Y + '-' + (M < 10 ? '0' : '') + M, prev = 'Report ' + PY + '-' + (PM < 10 ? '0' : '') + PM;
var names = g.sheetNames();
check(names.indexOf('Riepilogo') < 0, 'old Italian summary removed');
check(names[0] === 'Summary' && names[1] === cur && names[2] === prev, 'sheet order: ' + names.join(', '));
check(names.indexOf('Sessions') > 2, 'data sheets after the reports');

function findRow(vals, label) { for (var i = 0; i < vals.length; i++) if (vals[i][0] === label) return vals[i]; return null; }
var pv = g.values(prev);
check(/Hours report - .* \d{4}/.test(pv[0][0]), 'english title: ' + pv[0][0]);
var header = pv[3];
check(header[2] === 'Alpha' && header[3] === 'Beta' && header[4] === 'Old' && header[5] === 'Total', 'columns: ' + header);
var day3 = pv[3 + 3];
check(day3[2] === 3.5 && day3[3] === 2 && day3[5] === 5.5, 'day 3 hours: ' + day3);
var tot = findRow(pv, 'Total hours'), amt = findRow(pv, 'Amount');
check(tot && tot[2] === 3.5 && tot[3] === 2 && tot[4] === 1 && tot[5] === 6.5, 'month totals: ' + tot);
check(amt && amt[2] === 175 && amt[3] === 160 && amt[4] === 30 && amt[5] === 365, 'amounts: ' + amt);
var inv = findRow(pv, 'To invoice');
check(inv && inv[1] === 365, 'to invoice 365');

var cv = g.values(cur);
check(cv[3 + 1][2] === 2 && cv[3 + 2][2] === 1 && cv[3 + 2][3] === 1.25, 'midnight split: ' + cv[4] + ' / ' + cv[5]);
check(String(cv[1][0]).indexOf('Timer running') >= 0, 'running timer noted');

var sv = g.values('Summary');
check(sv[2][0] === 'Month' && sv[3][0].indexOf(String(Y)) > 0, 'summary newest first: ' + sv[3][0]);
var last = sv[2].length - 1;
check(sv[4][last] === 365 && sv[4][last - 1] === 6.5, 'summary previous month totals: ' + sv[4]);

// Rate change: closed month keeps the old rate, current month uses the new one
projects[0].rate = 60;
post(g, { projects: projects, sessions: sessions, settings: { lang: 'auto', currency: '€' } });
check(findRow(g.values(prev), 'Amount')[2] === 175, 'closed month keeps the old rate');
check(findRow(g.values(cur), 'Amount')[2] === 180, 'open month uses the new rate (3h x 60)');

// Deleting the only sessions of a month removes its sheet; restore still works
post(g, { projects: projects, sessions: sessions.slice(3), settings: { lang: 'en', currency: '$' } });
names = g.sheetNames();
check(names.indexOf(prev) < 0, 'empty month sheet removed');
check(names[0] === 'Summary' && names.indexOf('Riepilogo') < 0, 'summary always in English: ' + names);
var back = JSON.parse(g.doGet({ parameter: { token: 'tok' } }).txt).data;
check(back.sessions.length === 2 && back.projects.length === 3, 'restore data intact');
check(g.errors.length === 0, 'no script errors: ' + g.errors.join('; '));

// Many sessions over a year: still fine
var many = [];
for (var i = 0; i < 1500; i++) {
  var st = ts(Y - 1, 1, 1, 9) + i * 6 * 3600;
  many.push({ id: 1000 + i, proj: 1 + (i % 2), start: st, end: st + 3600 * 2 });
}
var t0 = Date.now();
post(g, { projects: projects, sessions: many, settings: { lang: 'it', currency: '€' } });
check(g.errors.length === 0 && g.sheetNames().filter(function (n) { return n.indexOf('Report') === 0; }).length >= 12,
      'year of data: ' + g.sheetNames().length + ' sheets in ' + (Date.now() - t0) + ' ms');

// Billing period starting on the 15th
var gp = makeGoogle('tok', { locale: 'en_US' });
var ps = [
  { id: 1, proj: 1, start: ts(2025, 11, 10, 9), end: ts(2025, 11, 10, 11) },   // period Oct 15 - Nov 14
  { id: 2, proj: 2, start: ts(2025, 11, 14, 23), end: ts(2025, 11, 15, 1) },   // crosses the period boundary
  { id: 3, proj: 1, start: ts(2025, 11, 20, 9), end: ts(2025, 11, 20, 12) }    // period Nov 15 - Dec 14
];
res = post(gp, { projects: projects, sessions: ps, settings: { periodDay: 15, currency: '€' } });
check(res.ok && gp.errors.length === 0, 'period backup ok ' + gp.errors.join('; '));
var oct = gp.values('Report 2025-10'), nov = gp.values('Report 2025-11');
check(oct.length > 0 && nov.length > 0, 'one sheet per period: ' + gp.sheetNames().join(', '));
check(oct[0][0] === 'Hours report - 15 Oct - 14 Nov 2025', 'period title: ' + oct[0][0]);
var firstDay = oct[4][0], lastRow = findRow(oct, 'Total hours');
check(firstDay.getDate() === 15 && firstDay.getMonth() === 9, 'table starts on Oct 15');
check(oct.indexOf(lastRow) - 4 === 31, 'Oct 15 - Nov 14 = 31 days (' + (oct.indexOf(lastRow) - 4) + ')');
var octTot = findRow(oct, 'Total hours'), novTot = findRow(nov, 'Total hours');
check(octTot[oct[3].indexOf('Total')] === 3, 'old period: 2h + 1h before midnight = 3h (' + octTot + ')');
check(novTot[nov[3].indexOf('Total')] === 4, 'new period: 1h after midnight + 3h = 4h (' + novTot + ')');
var psum = gp.values('Summary');
check(psum[3][0] === '15 Nov - 14 Dec 2025' && psum[4][0] === '15 Oct - 14 Nov 2025', 'summary labels: ' + psum[3][0] + ' / ' + psum[4][0]);

// Write HTML previews
var out = path.join(__dirname, '..', 'build', 'tests');
fs.mkdirSync(out, { recursive: true });
var g2 = makeGoogle('tok', { locale: 'it_IT' });
projects[0].rate = 50;
post(g2, { projects: projects, sessions: sessions, settings: { lang: 'it', currency: '€' } });
['Summary', prev, cur].forEach(function (n, i) {
  fs.writeFileSync(path.join(out, 'report_' + i + '.html'), '<meta charset="utf-8"><body style="margin:8px">' + g2.toHTML(n));
});
console.log(checks + ' checks, ' + fails + ' failed');
process.exit(fails ? 1 : 0);
