// Tests for the phone side (src/pkjs/index.js) together with the real Google
// Apps Script (backup/google_sheets_backup.gs) running on a fake spreadsheet.
// Run: node tests/test_pkjs.js
'use strict';
var fs = require('fs');
var path = require('path');
var vm = require('vm');

var ROOT = path.join(__dirname, '..');
var fails = 0, checks = 0;
function check(cond, msg) { checks++; if (!cond) { fails++; console.log('  FAIL: ' + msg); } }

var makeGoogle = require('./fake_google').makeGoogle;

// ---------------------------------------------------------------- fake phone runtime
var URL_ = 'https://script.google.com/macros/s/TEST/exec';
function makePhone(google, storage) {
  var listeners = {};
  var toWatch = [];
  var timers = [];
  var sandbox = {
    console: console, JSON: JSON, Math: Math, Date: Date, Object: Object, String: String,
    encodeURIComponent: encodeURIComponent, decodeURIComponent: decodeURIComponent,
    unescape: unescape, escape: escape,
    localStorage: {
      getItem: function (k) { return storage.hasOwnProperty(k) ? storage[k] : null; },
      setItem: function (k, v) { storage[k] = String(v); }
    },
    setTimeout: function (fn) { timers.push(fn); return timers.length; },
    clearTimeout: function () {},
    Pebble: {
      addEventListener: function (e, fn) { listeners[e] = fn; },
      sendAppMessage: function (m, ok) { toWatch.push(m); ok(); },
      openURL: function (u) { sandbox.openedURL = u; }
    },
    XMLHttpRequest: function () {
      var x = this;
      x.open = function (m, u) { x.m = m; x.u = u; };
      x.setRequestHeader = function () {};
      x.send = function (body) {
        if (!google.online) { x.onerror(); return; }
        var out;
        if (x.m === 'GET') {
          var tok = decodeURIComponent((x.u.match(/token=([^&]*)/) || [])[1] || '');
          out = google.doGet({ parameter: { token: tok } });
        } else {
          out = google.doPost({ postData: { contents: body } });
        }
        x.status = 200;
        x.responseText = out.txt;
        // google.slow: the answer arrives later (call google.answer())
        if (google.slow) google.pending.push(function () { x.onload(); });
        else x.onload();
      };
    },
    require: function (p) {
      if (p === './config_page') return '<html>/*__STATE__*/null</html>';
      throw new Error('unexpected require ' + p);
    },
    module: { exports: {} }
  };
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(ROOT, 'src/pkjs/index.js'), 'utf8'), sandbox);
  return {
    emit: function (e, arg) { listeners[e](arg); },
    flushTimers: function () { while (timers.length) timers.shift()(); },
    toWatch: toWatch,
    state: function () { return JSON.parse(storage.wt_state_v1 || 'null'); },
    msg: function (payload) { listeners.appmessage({ payload: payload }); },
    save: function (result) { listeners.webviewclosed({ response: encodeURIComponent(JSON.stringify(result)) }); },
    sandbox: sandbox
  };
}

function rows(google, name) { return google.rows(name); }

// ---------------------------------------------------------------- scenario
var now = Math.floor(Date.now() / 1000);
var google = makeGoogle('s3cret-word');
var storage = {};
var phone = makePhone(google, storage);
phone.emit('ready');
check(phone.toWatch[0].Type === 1 && phone.toWatch[0].Flags === 1, 'fresh phone says it is empty');

console.log('setup: projects, backup config, sessions from the watch');
phone.save({ projects: [{ id: 1, name: 'Alpha', rate: 50 }, { id: 2, name: 'Beta', rate: 70 }],
             ops: [], nextSessId: 1, settings: { lang: 'it', currency: '€', csv: 'auto' },
             backup: { url: URL_, token: 's3cret-word' } });
phone.flushTimers();
check(phone.state().backup.verified, 'sheet verified');
for (var i = 0; i < 40; i++) {
  phone.msg({ Type: 3, Id: 1000 + i, Proj: 1 + (i % 2), Start: now - 86400 * 20 + i * 3600, End: now - 86400 * 20 + i * 3600 + 1800, Flags: 0 });
}
phone.msg({ Type: 3, Id: 2000, Proj: 1, Start: now - 7200, End: now - 3600, Flags: 0 });
phone.msg({ Type: 4, Proj: 2, Start: now - 3000, Id: 3000 });
phone.flushTimers();
check(rows(google, 'Sessions') === 41, 'sheet has 41 sessions (' + rows(google, 'Sessions') + ')');
check(rows(google, 'Projects') === 2, 'sheet has the projects');
check(!phone.state().backup.dirty && !phone.state().backup.lastError, 'backup ok: ' + phone.state().backup.lastError);
var before = phone.state();

console.log('app removed: phone storage wiped, watch wiped');
storage = {};
phone = makePhone(google, storage);
phone.emit('ready');
check(phone.toWatch[0].Flags === 1, 'empty phone does not push an empty project list');
check(!phone.toWatch.some(function (m) { return m.Type === 2; }), 'no project list sent to the watch');
phone.msg({ Type: 5 });   // fresh watch asks for its state
check(phone.toWatch.length === 1, 'phone does not answer the restore while empty');
phone.flushTimers();
check(rows(google, 'Sessions') === 41, 'nothing uploaded while empty');

console.log('user types URL + secret word again and saves');
phone.toWatch.length = 0;
phone.save({ projects: [], ops: [], nextSessId: 1, settings: { lang: 'auto', currency: '€', csv: 'auto' },
             backup: { url: URL_, token: 's3cret-word' } });
phone.flushTimers();
var after = phone.state();
check(Object.keys(after.sessions).length === 41, 'all 41 sessions restored (' + Object.keys(after.sessions).length + ')');
check(after.projects.length === 2 && after.projects[0].rate === 50, 'projects and rates restored');
check(after.active && after.active.proj === 2 && after.active.start === before.active.start, 'running timer restored');
check(after.settings.lang === 'it', 'settings restored');
check(rows(google, 'Sessions') === 41, 'sheet still complete (' + rows(google, 'Sessions') + ')');
check(phone.toWatch.some(function (m) { return m.Type === 1 && m.Flags === 0; }), 'watch greeted again');
check(phone.toWatch.some(function (m) { return m.Type === 2 && m.ProjIds.length === 2; }), 'projects sent to the watch');
phone.toWatch.length = 0;
phone.msg({ Type: 5 });
var restoreActive = phone.toWatch.filter(function (m) { return m.Type === 4; })[0];
check(restoreActive && restoreActive.Proj === 2 && restoreActive.Start === before.active.start, 'watch gets the running timer');
check(phone.toWatch.some(function (m) { return m.Type === 3 && m.Id === 2000; }), 'watch gets today\'s session');

console.log('safety: an empty upload never replaces the sheet');
var res = JSON.parse(google.doPost({ postData: { contents: JSON.stringify({ token: 's3cret-word', data: { sessions: [] } }) } }).txt);
check(!res.ok && rows(google, 'Sessions') === 41, 'empty upload refused');
res = JSON.parse(google.doPost({ postData: { contents: JSON.stringify({ token: 'wrong', data: { sessions: [] } }) } }).txt);
check(!res.ok, 'wrong token refused');
res = JSON.parse(google.doGet({ parameter: { token: 'wrong' } }).txt);
check(!res.ok, 'wrong token cannot read');

console.log('offline: a new phone with the sheet unreachable never uploads');
var storage3 = {};
var phone3 = makePhone(google, storage3);
google.online = false;
phone3.save({ projects: [{ id: 9, name: 'Only here', rate: 1 }], ops: [], nextSessId: 1, settings: {},
              backup: { url: URL_, token: 's3cret-word' } });
phone3.flushTimers();
check(phone3.state().backup.lastError.indexOf('network') >= 0, 'error recorded');
google.online = true;
phone3.emit('ready');
phone3.flushTimers();
check(Object.keys(phone3.state().sessions).length === 41, 'merged the sheet when back online');
check(rows(google, 'Projects') === 3, 'then uploaded the union (projects: ' + rows(google, 'Projects') + ')');

console.log('backup file import');
var storage4 = {};
var phone4 = makePhone(makeGoogle('x'), storage4);
var file = { format: 'billable-hours-backup', version: 1, projects: before.projects,
             sessions: Object.keys(before.sessions).map(function (k) { return before.sessions[k]; }),
             active: before.active, settings: before.settings, nextSessId: 5,
             backup: { url: '', token: '' } };
phone4.save({ projects: [], ops: [], nextSessId: 1, settings: { lang: 'auto' }, importData: file,
              backup: { url: '', token: '' } });
var s4 = phone4.state();
check(Object.keys(s4.sessions).length === 41 && s4.projects.length === 2, 'file imported');
check(!s4.active, 'running timer not taken from a (possibly old) file');
phone4.save({ projects: s4.projects, ops: [], nextSessId: 1, settings: s4.settings, importData: file,
              backup: { url: '', token: '' } });
check(Object.keys(phone4.state().sessions).length === 41, 'importing twice does not duplicate');

console.log('watch used after reinstall, before the backup was linked again');
var storage5 = {};
var phone5 = makePhone(google, storage5);
phone5.emit('ready');
phone5.msg({ Type: 5 });
// the fresh watch is used: a session and a new running timer arrive
phone5.msg({ Type: 3, Id: 7000, Proj: 1, Start: now - 600, End: now - 300, Flags: 0 });
phone5.msg({ Type: 4, Proj: 1, Start: now - 300, Id: 7001 });
phone5.save({ projects: [], ops: [], nextSessId: 1, settings: {}, backup: { url: URL_, token: 's3cret-word' } });
phone5.flushTimers();
var s5 = phone5.state();
var oldRun = s5.sessions[before.active.id];
check(oldRun && oldRun.start === before.active.start && oldRun.end === now - 600,
      'old running timer closed when the watch was used again');
check(s5.active && s5.active.id === 7001, 'current timer kept');
check(s5.sessions[7000], 'new session kept');

console.log('change arriving while a backup is being sent');
var g6 = makeGoogle('tok6');
g6.pending = [];
var phone6 = makePhone(g6, {});
phone6.save({ projects: [{ id: 1, name: 'A', rate: 10 }], ops: [], nextSessId: 1, settings: {},
              backup: { url: URL_, token: 'tok6' } });
phone6.flushTimers();
check(g6.rows('Projects') === 1, 'first backup done');
g6.slow = true;
phone6.msg({ Type: 3, Id: 1, Proj: 1, Start: now - 7200, End: now - 3600, Flags: 0 });
phone6.flushTimers();                      // upload #1 is now in flight
phone6.msg({ Type: 3, Id: 2, Proj: 1, Start: now - 3000, End: now - 600, Flags: 0 });
phone6.flushTimers();                      // must not start a parallel upload
check(g6.pending.length === 1, 'one upload at a time (' + g6.pending.length + ')');
g6.slow = false;
g6.pending.shift()();                      // upload #1 completes
phone6.flushTimers();                      // follow-up upload for the second change
check(g6.rows('Sessions') === 2, 'second change uploaded right after (' + g6.rows('Sessions') + ' rows)');
check(!phone6.state().backup.dirty, 'nothing left to send');

console.log('\n' + checks + ' checks, ' + fails + ' failed');
process.exit(fails ? 1 : 0);
