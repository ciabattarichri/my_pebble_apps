// Simple Home — phone side. Reads devices and homes from the Core Devices "Google Home" plugin
// and forwards commands to it. Rooms/folders (sections), order and hidden devices are user
// choices kept in localStorage. Until the user creates rooms, the sections are the homes.
var GOOGLE_HOME = 'd93ea4f2-6bb2-4f51-a766-29dbe481c170';
var MAX_DEVICES = 32;
var KIND_SWITCH = 0, KIND_THERMO = 1, KIND_RESTORE = 2, KIND_ALL = 3;
var MAX_GROUPS = 10;
var OTHER = 'Other';
var CONFIG_HTML = require('./config_page');

var lastEnvelope = null;
var homes = [];        // home names, from home/home
var known = load('known', {});   // last state seen per device: { name: {sp, on} }

/** Where the "All on / All off" row goes in each section: 'top', 'bottom' or 'off'. */
function allRowsPos() {
  var v = load('allRows', 'top');
  return v === true ? 'top' : v === false ? 'off' : v;
}

/** Switches the user left out of their room's "All on / All off". */
function inAll(d) {
  return d.kind === KIND_SWITCH && load('allExclude', []).indexOf(d.name) === -1;
}

/** Sections the user can file devices under: their own rooms, or the homes until they make some. */
function groups() {
  var g = load('groups', null);
  return (g || homes).slice(0, MAX_GROUPS);
}
var devices = [];      // what the watch shows, flat, ordered by section
var queue = [], sending = false;

function load(key, def) {
  try { var v = JSON.parse(localStorage.getItem(key)); return v == null ? def : v; } catch (e) { return def; }
}
function save(key, v) {
  try { localStorage.setItem(key, JSON.stringify(v)); } catch (e) {}
}

function prop(inst, key) {
  var p = inst.properties && inst.properties[key];
  if (!p) return undefined;
  if (p.boolean) return p.boolean.value;
  if (p.numericValue) return p.numericValue.value;
  return p.shortText ? p.shortText.text : p.longText ? p.longText.text : undefined;
}

function send(msg) { queue.push(msg); pump(); }
function pump() {
  if (sending || !queue.length) return;
  sending = true;
  Pebble.sendAppMessage(queue.shift(),
    function () { sending = false; pump(); },
    function () { sending = false; pump(); });
}

var sentRows = [];     // last message sent for each row
var sentLayout = '';   // sections + row names/kinds the watch currently has
// Commands just sent: the plugin's next refreshes can still report the old state for a few
// seconds, so the requested state wins until it expires. { name: {on, setpoint, until} }
var pending = {};
var PENDING_MS = 8000;

// Rows travel in batches: several rows per AppMessage, fields joined by US (\x1f) and rows
// by RS (\x1e). One message per row made a full list take seconds to arrive.
var FS = '\x1f', RS = '\x1e', BATCH_BYTES = 900;

function rowFields(i) {
  var d = devices[i];
  var sub = d.kind === KIND_RESTORE ? '' : d.kind === KIND_ALL ? d.sub : d.room + ' · ' + (d.kind === KIND_THERMO
    ? (d.mode ? d.mode.charAt(0).toUpperCase() + d.mode.slice(1) : 'Thermostat')
    : (d.on ? 'On' : 'Off'));
  return [i, d.sec, d.kind, d.on ? 1 : 0,
          Math.round((d.kind === KIND_SWITCH ? d.brightness : d.setpoint) * 10),
          clean(d.name).substring(0, 31), clean(sub).substring(0, 31)].join(FS);
}
function clean(t) { return String(t).replace(/[\x1e\x1f]/g, ' '); }

/** Sends the given rows (all of them, or only the changed ones), packed into few messages. */
function sendRows(onlyIfChanged) {
  var batch = '';
  for (var i = 0; i < devices.length; i++) {
    var row = rowFields(i);
    if (onlyIfChanged && sentRows[i] === row) continue;
    sentRows[i] = row;
    if (batch && batch.length + row.length + 1 > BATCH_BYTES) { send({ ROWS: batch }); batch = ''; }
    batch += (batch ? RS : '') + row;
  }
  if (batch) send({ ROWS: batch });
}

// Every switchable device / thermostat, hidden ones included, in the user's order.
function allDevices() {
  if (!lastEnvelope) return [];
  var hide = load('hidden', []), order = load('order', []), assign = load('assign', {});
  var gs = groups(), list = [];
  (lastEnvelope.instances || []).forEach(function (inst) {
    var sp = prop(inst, 'setpoint'), on = prop(inst, 'on'), name = prop(inst, 'name') || '?';
    var bright = prop(inst, 'brightness');
    if (sp === undefined && on === undefined) {
      // No state this time (Google's state call failed): keep the last one we saw.
      var k = known[name];
      if (!k) return;
      sp = k.sp; on = k.on; bright = k.br;
    } else known[name] = { sp: sp, on: on, br: bright };
    list.push({
      name: name,
      room: prop(inst, 'room') || '',
      kind: sp !== undefined ? KIND_THERMO : KIND_SWITCH,
      on: !!on,
      setpoint: sp || 0,
      // %, or -1 if the light can't be dimmed
      brightness: /\bbrightness\b/.test(prop(inst, 'capabilities') || '') ? bright || 0 : -1,
      mode: prop(inst, 'thermostat_mode'),
      group: gs.indexOf(assign[name]) !== -1 ? assign[name] : OTHER,
      hidden: hide.indexOf(name) !== -1,
    });
    var pend = pending[name], d = list[list.length - 1];
    if (pend && Date.now() < pend.until) {
      if (pend.on !== undefined) d.on = pend.on;
      if (pend.setpoint !== undefined) d.setpoint = pend.setpoint;
      if (pend.brightness !== undefined) d.brightness = pend.brightness;
    } else delete pending[name];
  });
  var secOrder = gs.concat([OTHER]);
  function rank(d) { var r = order.indexOf(d.name); return r === -1 ? 1e6 : r; }
  list.sort(function (a, b) {
    return secOrder.indexOf(a.group) - secOrder.indexOf(b.group) || rank(a) - rank(b) ||
      (a.room + a.name).localeCompare(b.room + b.name);
  });
  return list;
}

function build(focusName) {
  if (!lastEnvelope) return;
  var all = allDevices(), nHidden = 0;
  var list = all.filter(function (d) { if (d.hidden) nHidden++; return !d.hidden; });
  // Sections: the rooms/folders (or homes) in the user order, then the unassigned devices.
  var secs = groups().concat([OTHER]).filter(function (h) {
    return list.some(function (d) { return d.group === h; });
  });
  list.forEach(function (d) { d.sec = Math.max(0, secs.indexOf(d.group)); });
  if (secs.length === 1 && secs[0] === OTHER) secs = ['Devices'];
  // An "All on / All off" row on top of every section with at least two switches.
  var rows = [];
  secs.forEach(function (name, sec) {
    var members = list.filter(function (d) { return d.sec === sec; });
    var sw = members.filter(inAll);
    var pos = allRowsPos(), all = null;
    if (sw.length >= 2 && pos !== 'off') {
      var nOn = sw.filter(function (d) { return d.on; }).length;
      all = { name: (nOn ? 'All off ' : 'All on ') + name, room: '', kind: KIND_ALL, on: nOn > 0,
              setpoint: 0, sec: sec, sub: nOn + ' of ' + sw.length + ' on' };
    }
    if (all && pos === 'top') rows.push(all);
    rows = rows.concat(members);
    if (all && pos === 'bottom') rows.push(all);
  });
  devices = rows.slice(0, nHidden ? MAX_DEVICES - 1 : MAX_DEVICES);
  if (nHidden) {
    secs.push('Hidden');
    devices.push({ name: 'Show hidden (' + nHidden + ')', room: '', kind: KIND_RESTORE,
                   on: false, setpoint: 0, sec: secs.length - 1 });
  }
  // The All row's title changes with the state ("All on/off"), so it isn't part of the layout.
  var layout = JSON.stringify([secs, groups(), devices.map(function (d) {
    return [d.kind === KIND_ALL ? '' : d.name, d.kind, d.sec];
  })]);
  var same = layout === sentLayout;
  if (!same) {
    // Structure changed: full resend (the watch keeps the selected device by name).
    sentLayout = layout;
    sentRows = [];
    queue = [];
    send({ COUNT: devices.length, SECNAMES: secs.join('\n'), HOMES: groups().join('\n') });
  }
  // Same structure: only rows whose content changed, so the list doesn't jump.
  sendRows(same);
  if (focusName) {
    for (var j = 0; j < devices.length; j++) {
      if (devices[j].name === focusName) { send({ FOCUS: j }); break; }
    }
  }
}

// Runs a plugin action for one device; returns a promise. The optimistic state is already in
// `pending`, so a rebuild (only changed rows are sent) confirms it; a failure drops it.
function invoke(action, args) {
  if (isDemo) { build(); return Promise.resolve(); } // emulator demo
  return Pebble.invokeAction({ plugin: GOOGLE_HOME, action: action, args: args })
    .then(function (r) {
      if (!r.ok) {
        delete pending[args.name];
        send({ ERROR: 'Error: ' + (r.code || 'action') });
      }
      build();
    });
}

function setOn(name, on) {
  pending[name] = { on: on, until: Date.now() + PENDING_MS };
}

function onError(err) {
  send({ ERROR: err && err.code === 'PERMISSION_DENIED'
    ? 'Allow Google Home in the Pebble app'
    : 'Google Home plugin not available' });
}

// Emulator only (no plugin API): sample data, used for the store screenshots.
var isDemo = false;
function demo() {
  isDemo = true;
  function inst(name, room, on, sp, mode) {
    var p = { name: { shortText: { text: name } }, room: { shortText: { text: room } } };
    if (sp !== undefined) { p.setpoint = { numericValue: { value: sp } }; p.thermostat_mode = { shortText: { text: mode } }; }
    else p.on = { boolean: { value: on } };
    if (/light|lamp/i.test(name)) {
      p.capabilities = { longText: { text: 'on_off, brightness' } };
      p.brightness = { numericValue: { value: 60 } };
    }
    return { instanceId: name, properties: p };
  }
  homes = ['Home', 'Office'];
  save('assign', { 'Ceiling light': 'Home', 'Floor lamp': 'Home', 'Thermostat': 'Home', 'Coffee maker': 'Home',
                   'Desk lamp': 'Office', 'Heater': 'Office' });
  lastEnvelope = { instances: [
    inst('Ceiling light', 'Living room', true), inst('Floor lamp', 'Living room', false),
    inst('Thermostat', 'Hallway', false, 21.5, 'heat'), inst('Coffee maker', 'Kitchen', true),
    inst('Desk lamp', 'Studio', true), inst('Heater', 'Studio', false, 19, 'eco') ] };
  build();
}

Pebble.addEventListener('ready', function () {
  var w = Pebble.getActiveWatchInfo ? Pebble.getActiveWatchInfo() : null;
  if (w && /qemu/.test(w.model || '')) { demo(); return; }
  // Last list seen: on screen straight away, refreshed when the plugin answers.
  var cache = load('cache', null);
  if (cache && cache.envelope) { homes = cache.homes || []; lastEnvelope = cache.envelope; build(); }
  Pebble.subscribeToSource({
    category: 'home', item: 'home', plugin: GOOGLE_HOME, properties: ['name'],
    onData: function (env) {
      homes = (env.instances || []).map(function (i) { return prop(i, 'name') || '?'; }).slice(0, 6);
      build();
    },
    onError: onError,
  });
  Pebble.subscribeToSource({
    category: 'home', item: 'device', plugin: GOOGLE_HOME,
    properties: ['name', 'room', 'on', 'setpoint', 'thermostat_mode', 'capabilities', 'brightness'],
    onData: function (env) {
      lastEnvelope = env;
      build();
      save('cache', { homes: homes, envelope: env });
      save('known', known);
    },
    onError: onError,
  });
});

// CMD: 1 toggle, 2 setpoint, 3 hide, 4 restore hidden, 5 move up, 6 move down, 7 assign home (ARG),
// 8 all on/off, 9 brightness
Pebble.addEventListener('appmessage', function (e) {
  var p = e.payload, i = p.INDEX, d = devices[i];
  if (!d) return;
  switch (p.CMD) {
    case 1:
      setOn(d.name, !d.on);
      build();
      invoke(!d.on ? 'turn_on' : 'turn_off', { name: d.name });
      break;
    case 2:
      pending[d.name] = { setpoint: p.SETPOINT / 10, until: Date.now() + PENDING_MS };
      build();
      invoke('set_thermostat', { name: d.name, temperature_c: p.SETPOINT / 10 });
      break;
    case 9: // setting the brightness also turns the light on
      var pct = Math.round(p.SETPOINT / 10);
      pending[d.name] = { on: true, brightness: pct, until: Date.now() + PENDING_MS };
      build();
      invoke('set_brightness', { name: d.name, brightness_pct: pct });
      break;
    case 8: // All on / All off: every switch of the section, one after the other
      var turnOn = !d.on;
      var targets = devices.filter(function (x) { return x.sec === d.sec && inAll(x); })
                           .map(function (x) { return x.name; });
      targets.forEach(function (name) { setOn(name, turnOn); });
      build();
      targets.reduce(function (chain, name) {
        return chain.then(function () { return invoke(turnOn ? 'turn_on' : 'turn_off', { name: name }); });
      }, Promise.resolve());
      break;
    case 3:
      save('hidden', load('hidden', []).concat([d.name]));
      build();
      break;
    case 4:
      save('hidden', []);
      build();
      break;
    case 5:
    case 6:
      var j = p.CMD === 5 ? i - 1 : i + 1, n = devices[j];
      if (!n || n.sec !== d.sec || n.kind === KIND_RESTORE || n.kind === KIND_ALL) return;
      var names = allDevices().map(function (x) { return x.name; });
      var a = names.indexOf(d.name), b = names.indexOf(n.name);
      names[a] = n.name; names[b] = d.name;
      save('order', names);
      build(d.name);
      break;
    case 7:
      var assign = load('assign', {});
      var gs = groups();
      if (gs[p.ARG]) assign[d.name] = gs[p.ARG]; else delete assign[d.name];
      save('assign', assign);
      build(d.name);
      break;
  }
});

Pebble.addEventListener('showConfiguration', function () {
  var state = {
    groups: groups(),
    allRows: allRowsPos(),
    devices: allDevices().map(function (d) {
      return { name: d.name, room: d.room, home: d.group === OTHER ? '' : d.group, hidden: d.hidden,
               sw: d.kind === KIND_SWITCH, inAll: inAll(d) };
    }),
  };
  var json = JSON.stringify(state).replace(/</g, '\\u003c');
  var html = CONFIG_HTML.replace('/*__STATE__*/null', function () { return json; });
  Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(html));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) return;
  var r;
  try { r = JSON.parse(decodeURIComponent(e.response)); } catch (err) {
    try { r = JSON.parse(e.response); } catch (err2) { return; }
  }
  if (!r || !r.order) return;
  if (r.groups) save('groups', r.groups.slice(0, MAX_GROUPS));
  if (['top', 'bottom', 'off'].indexOf(r.allRows) !== -1) save('allRows', r.allRows);
  save('order', r.order);
  save('assign', r.assign || {});
  save('hidden', r.hidden || []);
  if (r.allExclude) save('allExclude', r.allExclude);
  build();
});
