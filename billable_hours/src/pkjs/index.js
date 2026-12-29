/* Billable Hours - phone side (PebbleKit JS)
 *
 * The phone is the master copy: it keeps the full history in localStorage.
 * The watch keeps only the running timer and the most recent sessions, and
 * pushes every change here as soon as the phone is reachable.
 *
 * IMPORTANT: since Core app 1.18, removing the app wipes its localStorage and
 * the watch storage too. To survive that, every change is backed up to the
 * user's own Google Sheet (backup/google_sheets_backup.gs), and the settings
 * page can export/import a backup file.
 */
var CONFIG_HTML = require('./config_page');

var STORAGE_KEY = 'wt_state_v1';
var MSG_HELLO = 1, MSG_PROJECTS = 2, MSG_SESSION = 3, MSG_ACTIVE = 4, MSG_RESTORE = 5;
var HELLO_PHONE_EMPTY = 1;
var FLAG_DELETED = 2;
var LANG_CODES = { auto: 0, en: 1, it: 2 };
var NAME_MAX_BYTES = 23;
var WATCH_KEEP_SECONDS = 3 * 86400;  // sessions older than this are not sent to the watch
// Backup right after a change. The phone stops this script as soon as the
// watch app is closed, so the request must leave immediately: the short delay
// only groups the messages the watch sends together (e.g. stop = timer state +
// the new session).
var BACKUP_DELAY_MS = 500;

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
function loadState() {
  var s = null;
  try { s = JSON.parse(localStorage.getItem(STORAGE_KEY)); } catch (e) { /* ignore */ }
  s = s || {};
  s.projects = s.projects || [];     // [{id, name, rate, archived}]
  s.sessions = s.sessions || {};     // id -> {id, proj, start, end}
  s.active = s.active || null;       // {proj, start, id}
  s.nextSessId = s.nextSessId || 1;  // ids for sessions created on the phone
  s.toWatch = s.toWatch || [];       // pending session ops for the watch
  // true once there is real data on this phone (saved settings, restored backup,
  // or projects received from the watch)
  s.configured = s.configured || s.projects.length > 0;
  s.settings = s.settings || { lang: 'auto', currency: '€', csv: 'auto' };
  // Google Sheets backup: url/token typed by the user; verified = the cloud copy
  // has been merged in, so uploading cannot wipe data that only exists there.
  s.backup = s.backup || { url: '', token: '', verified: false, dirty: false, lastOk: 0, lastError: '' };
  s.watchWantsRestore = !!s.watchWantsRestore;
  return s;
}

var state = loadState();

function saveState() {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(state));
}

function sessionList() {
  return Object.keys(state.sessions).map(function (k) { return state.sessions[k]; });
}

// The complete data set, as stored in a backup (file or Google Sheet)
function snapshot(withBackupConfig) {
  var data = {
    format: 'billable-hours-backup',
    version: 1,
    savedAt: new Date().toISOString(),
    projects: state.projects,
    sessions: sessionList(),
    active: state.active,
    settings: state.settings,
    nextSessId: state.nextSessId
  };
  if (withBackupConfig) data.backup = { url: state.backup.url, token: state.backup.token };
  return data;
}

// ---------------------------------------------------------------------------
// Outgoing message queue (one message at a time, as AppMessage requires)
// ---------------------------------------------------------------------------
var queue = [];
var sending = false;

function enqueue(msg, onSent) {
  queue.push({ msg: msg, onSent: onSent, tries: 0 });
  pump();
}

function pump() {
  if (sending || !queue.length) return;
  sending = true;
  var item = queue[0];
  Pebble.sendAppMessage(item.msg, function () {
    queue.shift();
    sending = false;
    if (item.onSent) item.onSent();
    pump();
  }, function () {
    sending = false;
    if (++item.tries >= 3) {
      // Watch app probably closed: drop the in-memory queue. Session ops are
      // persisted in state.toWatch and resent on the next "ready".
      queue = [];
      return;
    }
    setTimeout(pump, 1000 * item.tries);
  });
}

function utf8Truncate(str, maxBytes) {
  var out = '';
  for (var i = 0; i < str.length; i++) {
    var next = out + str.charAt(i);
    if (unescape(encodeURIComponent(next)).length > maxBytes) break;
    out = next;
  }
  return out;
}

function sendProjects() {
  var visible = state.projects.filter(function (p) { return !p.archived; }).slice(0, 12);
  var msg = {
    Type: MSG_PROJECTS,
    Lang: LANG_CODES[state.settings.lang] || 0,
    // bit 0: no confirmation; bits 8-15: first day of the billing period
    Opts: (state.settings.confirm === false ? 1 : 0) | (periodDay() << 8),
    ProjNames: visible.map(function (p) {
      return utf8Truncate(p.name.replace(/\n/g, ' '), NAME_MAX_BYTES);
    }).join('\n')
  };
  // An empty byte array cannot be sent: no ProjIds key means "no projects"
  if (visible.length) {
    msg.ProjIds = visible.map(function (p) { return p.id; });
    // Hourly rates in cents, int32 little endian, same order
    var bytes = [];
    visible.forEach(function (p) {
      var c = Math.round((p.rate || 0) * 100) | 0;
      bytes.push(c & 255, (c >> 8) & 255, (c >> 16) & 255, (c >>> 24) & 255);
    });
    msg.ProjRates = bytes;
  }
  msg.Currency = utf8Truncate(state.settings.currency || '\u20ac', 7);
  var mb = monthBase();
  msg.MonthSecs = mb.secs;
  msg.MonthCents = mb.cents;
  msg.MonthDay = mb.day;
  enqueue(msg);
}

// First day of the billing period (1 = calendar month), 1..28
function periodDay() {
  var d = parseInt(state.settings.periodDay, 10) || 1;
  return Math.min(28, Math.max(1, d));
}

// Start (local midnight) of the billing period containing date d
function periodStart(d) {
  var y = d.getFullYear(), m = d.getMonth();
  if (d.getDate() < periodDay()) m--;
  return Math.floor(new Date(y, m, periodDay()).getTime() / 1000);
}

// Hours and amount of the current billing period before today (local
// midnight), for the watch Summary: the watch adds today from its own sessions.
function monthBase() {
  var d = new Date();
  d.setHours(0, 0, 0, 0);
  var day0 = Math.floor(d.getTime() / 1000);
  var month0 = periodStart(d);
  var rates = {};
  state.projects.forEach(function (p) { rates[p.id] = p.rate || 0; });
  var perProj = {}, secs = 0;
  sessionList().forEach(function (s) {
    var a = Math.max(s.start, month0), b = Math.min(s.end, day0);
    if (b > a) {
      perProj[s.proj] = (perProj[s.proj] || 0) + (b - a);
      secs += b - a;
    }
  });
  var cents = 0;
  Object.keys(perProj).forEach(function (id) {
    cents += Math.round(perProj[id] / 3600 * (rates[id] || 0) * 100);
  });
  return { secs: secs, cents: cents, day: day0 };
}

function sessionMessage(op) {
  if (op.op === 'delete') {
    return { Type: MSG_SESSION, Id: op.id, Flags: FLAG_DELETED, Proj: 0, Start: 0, End: 0 };
  }
  var s = op.session;
  return { Type: MSG_SESSION, Id: s.id, Proj: s.proj, Start: s.start, End: s.end, Flags: 0 };
}

function sendPendingOps() {
  state.toWatch.forEach(function (op) {
    enqueue(sessionMessage(op), function () {
      var i = state.toWatch.indexOf(op);
      if (i >= 0) state.toWatch.splice(i, 1);
      saveState();
    });
  });
}

// Full handshake with the watch app
function greetWatch() {
  if (!state.configured) {
    // Nothing stored on this phone (new phone, or the Pebble app wiped the
    // app's data). Never overwrite the watch with an empty project list: ask
    // the watch to send back what it has.
    enqueue({ Type: MSG_HELLO, Flags: HELLO_PHONE_EMPTY });
    return;
  }
  enqueue({ Type: MSG_HELLO, Flags: 0 });
  sendProjects();
  sendPendingOps();
}

// The watch was (re)installed and lost its storage: send back the running
// timer and the sessions it shows (today and yesterday).
function sendRestore() {
  var a = state.active;
  enqueue({ Type: MSG_ACTIVE, Proj: a ? a.proj : 0, Start: a ? a.start : 0, Id: a ? a.id : 0 });
  var d = new Date();
  d.setHours(0, 0, 0, 0);
  var since = d.getTime() / 1000 - 86400;
  sessionList().forEach(function (s) {
    if (s.end >= since) enqueue(sessionMessage({ op: 'upsert', session: s }));
  });
}

// Project list sent by the watch after the phone lost its data
function adoptWatchProjects(m) {
  if (state.configured && state.projects.length) return;
  var ids = m.ProjIds || [];
  var names = (m.ProjNames || '').split('\n');
  state.projects = ids.map(function (id, i) {
    return { id: id, name: names[i] || ('Project ' + id), rate: 0, archived: false };
  });
  state.configured = state.projects.length > 0;
}

// ---------------------------------------------------------------------------
// Merging a backup (Google Sheet or file) into the phone data.
// Never deletes anything: sessions and projects missing here are added.
// ---------------------------------------------------------------------------
function mergeBackup(data, includeActive) {
  if (!data || typeof data !== 'object') return 0;
  var added = 0;
  (data.projects || []).forEach(function (bp) {
    var mine = null;
    state.projects.forEach(function (p) { if (p.id === bp.id) mine = p; });
    if (!mine) {
      state.projects.push({ id: bp.id, name: bp.name, rate: bp.rate || 0, archived: !!bp.archived });
    } else if (!mine.rate && bp.rate) {
      mine.rate = bp.rate;   // e.g. projects recovered from the watch have no rate
    }
  });
  (data.sessions || []).forEach(function (s) {
    if (!s || !s.id || state.sessions[s.id]) return;
    state.sessions[s.id] = { id: s.id, proj: s.proj, start: s.start, end: s.end };
    added++;
  });
  if (includeActive && data.active && data.active.proj) restoreActive(data.active);
  if (!state.configured && data.settings) state.settings = data.settings;
  state.nextSessId = Math.max(state.nextSessId, data.nextSessId || 0);
  if (state.projects.length) state.configured = true;
  return added;
}

// The timer that was running when the backup was taken. If something else was
// recorded after it started (the watch was used before the backup came back),
// it ran until then; otherwise it is still running.
function restoreActive(old) {
  if (state.active && state.active.id === old.id) return;
  if (state.sessions[old.id]) return;            // already closed and recorded
  var next = null;
  sessionList().forEach(function (s) {
    if (s.start >= old.start && (next === null || s.start < next)) next = s.start;
  });
  if (state.active && state.active.start >= old.start && (next === null || state.active.start < next)) {
    next = state.active.start;
  }
  if (next !== null) {
    if (next > old.start) {
      state.sessions[old.id] = { id: old.id, proj: old.proj, start: old.start, end: next };
    }
  } else if (!state.active) {
    state.active = old;
  }
}

// After data came back from a backup: update the watch (if it is waiting for a
// restore, the hello makes it ask again) and push recent sessions to it.
function afterRestore() {
  saveState();
  greetWatch();
}

// ---------------------------------------------------------------------------
// Google Sheets backup
// ---------------------------------------------------------------------------
var backupTimer = null;
var backupRunning = false;

function backupConfigured() {
  return !!(state.backup.url && state.backup.token);
}

function markChanged() {
  state.backup.dirty = true;
  saveState();
  scheduleBackup();
}

function scheduleBackup() {
  if (!backupConfigured()) return;
  if (backupTimer) clearTimeout(backupTimer);
  backupTimer = setTimeout(function () {
    backupTimer = null;
    runBackup();
  }, BACKUP_DELAY_MS);
}

function http(method, url, body, done) {
  var xhr = new XMLHttpRequest();
  xhr.open(method, url, true);
  xhr.timeout = 30000;
  if (body) xhr.setRequestHeader('Content-Type', 'text/plain;charset=utf-8');
  xhr.onload = function () {
    var res = null;
    try { res = JSON.parse(xhr.responseText); } catch (e) { /* not JSON */ }
    if (xhr.status >= 200 && xhr.status < 300 && res && res.ok) done(null, res);
    else done((res && res.error) || ('HTTP ' + xhr.status), res);
  };
  xhr.onerror = function () { done('network error'); };
  xhr.ontimeout = function () { done('timeout'); };
  xhr.send(body || null);
}

function setBackupResult(err) {
  if (err) {
    state.backup.lastError = String(err);
  } else {
    state.backup.lastError = '';
    state.backup.lastOk = Date.now();
  }
  saveState();
}

// Downloads the Google Sheet copy and merges it in
function pullBackup(done) {
  var url = state.backup.url + (state.backup.url.indexOf('?') >= 0 ? '&' : '?') +
    'token=' + encodeURIComponent(state.backup.token);
  http('GET', url, null, function (err, res) {
    if (err) {
      setBackupResult('restore: ' + err);
      if (done) done(err);
      return;
    }
    mergeBackup(res.data, true);
    state.backup.verified = true;
    state.backup.dirty = true;   // upload the merged result
    setBackupResult(null);
    afterRestore();
    if (done) done(null);
  });
}

function runBackup() {
  if (!backupConfigured() || backupRunning) return;
  if (!state.backup.verified) {
    // First contact with this sheet on this phone (new setup, or after the app
    // was reinstalled): bring its data in before overwriting it.
    backupRunning = true;
    pullBackup(function (err) {
      backupRunning = false;
      if (!err) runBackup();
    });
    return;
  }
  if (!state.backup.dirty) return;
  backupRunning = true;
  state.backup.dirty = false;
  saveState();
  var body = JSON.stringify({ token: state.backup.token, data: snapshot(false) });
  http('POST', state.backup.url, body, function (err) {
    backupRunning = false;
    if (err) state.backup.dirty = true;   // retry on the next change / launch
    setBackupResult(err);
    // Something changed while this backup was being sent: send it now
    if (!err && state.backup.dirty) scheduleBackup();
  });
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
Pebble.addEventListener('ready', function () {
  queue = [];
  sending = false;
  greetWatch();
  if (backupConfigured() && (state.backup.dirty || !state.backup.verified)) runBackup();
});

Pebble.addEventListener('appmessage', function (e) {
  var m = e.payload;
  if (m.Type === MSG_SESSION) {
    if (m.Flags & FLAG_DELETED) {
      delete state.sessions[m.Id];
    } else {
      state.sessions[m.Id] = { id: m.Id, proj: m.Proj, start: m.Start, end: m.End };
    }
    markChanged();
  } else if (m.Type === MSG_ACTIVE) {
    state.active = m.Proj ? { proj: m.Proj, start: m.Start, id: m.Id } : null;
    markChanged();
  } else if (m.Type === MSG_RESTORE) {
    if (state.configured) {
      state.watchWantsRestore = false;
      sendRestore();
    } else {
      // Nothing to give yet: the watch keeps waiting and asks again after the
      // data is back (backup restored), see afterRestore().
      state.watchWantsRestore = true;
    }
    saveState();
  } else if (m.Type === MSG_PROJECTS) {
    adoptWatchProjects(m);
    markChanged();
  }
});

Pebble.addEventListener('showConfiguration', function () {
  var pageState = {
    projects: state.projects,
    sessions: sessionList(),
    active: state.active,
    nextSessId: state.nextSessId,
    settings: state.settings,
    backup: {
      url: state.backup.url,
      token: state.backup.token,
      lastOk: state.backup.lastOk,
      lastError: state.backup.lastError
    },
    now: Math.floor(Date.now() / 1000)
  };
  var json = JSON.stringify(pageState).replace(/</g, '\\u003c');
  var html = CONFIG_HTML.replace('/*__STATE__*/null', function () { return json; });
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(html));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;
  var result;
  try {
    result = JSON.parse(decodeURIComponent(e.response));
  } catch (err) {
    try { result = JSON.parse(e.response); } catch (err2) { return; }
  }
  if (!result || !result.projects) return;

  // 1. Project list and edits made on the page
  state.projects = result.projects;
  if (state.projects.length) state.configured = true;
  if (result.settings) state.settings = result.settings;
  state.nextSessId = Math.max(state.nextSessId, result.nextSessId || 0);
  var recent = Math.floor(Date.now() / 1000) - WATCH_KEEP_SECONDS;
  (result.ops || []).forEach(function (op) {
    if (op.op === 'delete') {
      delete state.sessions[op.id];
      state.toWatch.push(op);
    } else if (op.session) {
      state.sessions[op.session.id] = op.session;
      if (op.session.end >= recent) state.toWatch.push(op);
    }
  });

  // 2. Backup file imported on the page
  if (result.importData) {
    mergeBackup(result.importData, false);
    var ib = result.importData.backup;
    if (ib && ib.url && ib.token && !(result.backup && result.backup.url)) {
      result.backup = { url: ib.url, token: ib.token };
    }
  }

  // 3. Google Sheets settings
  if (result.backup) {
    var changedTarget = result.backup.url !== state.backup.url || result.backup.token !== state.backup.token;
    state.backup.url = (result.backup.url || '').trim();
    state.backup.token = (result.backup.token || '').trim();
    if (changedTarget) {
      state.backup.verified = false;   // merge that sheet in before writing to it
      state.backup.lastError = '';
    }
  }
  if (result.restoreCloud) state.backup.verified = false;

  state.backup.dirty = true;
  saveState();
  greetWatch();
  if (backupConfigured()) runBackup();
});
