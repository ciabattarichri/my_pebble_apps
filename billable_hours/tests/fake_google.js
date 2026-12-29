// In-memory stand-in for Google Sheets / Apps Script services, enough to run
// backup/google_sheets_backup.gs in node. Strict like the real thing: setValues
// throws when the data size does not match the range.
'use strict';
var fs = require('fs');
var path = require('path');
var vm = require('vm');

function makeGoogle(token, opts) {
  opts = opts || {};
  var sheets = [];
  var props = {};

  function Sheet(name) { this.name = name; this.cells = {}; this.maxRow = 0; this.maxCol = 0; }
  Sheet.prototype.getName = function () { return this.name; };
  Sheet.prototype.cell = function (r, c) {
    var k = r + ',' + c;
    if (!this.cells[k]) this.cells[k] = { v: '' };
    return this.cells[k];
  };
  Sheet.prototype.getLastRow = function () {
    var max = 0;
    for (var k in this.cells) if (this.cells[k].v !== '') max = Math.max(max, +k.split(',')[0]);
    return max;
  };
  Sheet.prototype.getLastColumn = function () {
    var max = 0;
    for (var k in this.cells) if (this.cells[k].v !== '') max = Math.max(max, +k.split(',')[1]);
    return max;
  };
  Sheet.prototype.clear = function () { this.cells = {}; return this; };
  Sheet.prototype.setFrozenRows = function () {};
  Sheet.prototype.setColumnWidth = function () {};
  Sheet.prototype.getRange = function (r, c, nr, nc) {
    nr = nr || 1; nc = nc || 1;
    if (r < 1 || c < 1 || nr < 1 || nc < 1) throw new Error('bad range ' + [r, c, nr, nc]);
    var sh = this;
    function each(fn) { for (var i = 0; i < nr; i++) for (var j = 0; j < nc; j++) fn(sh.cell(r + i, c + j), i, j); }
    var range = {
      setValues: function (vals) {
        if (vals.length !== nr) throw new Error('setValues: ' + vals.length + ' rows for a range of ' + nr);
        vals.forEach(function (row) {
          if (row.length !== nc) throw new Error('setValues: ' + row.length + ' columns for a range of ' + nc);
        });
        each(function (cell, i, j) { cell.v = vals[i][j] === undefined ? '' : vals[i][j]; });
        return range;
      },
      getValues: function () {
        var out = [];
        for (var i = 0; i < nr; i++) {
          var row = [];
          for (var j = 0; j < nc; j++) {
            var cell = sh.cells[(r + i) + ',' + (c + j)];
            row.push(cell ? cell.v : '');
          }
          out.push(row);
        }
        return out;
      },
      clearContent: function () { each(function (cell) { cell.v = ''; }); return range; },
      setFontWeight: function (w) { each(function (cell) { cell.bold = w === 'bold'; }); return range; },
      setFontSize: function (s) { each(function (cell) { cell.size = s; }); return range; },
      setBackground: function (b) { each(function (cell) { cell.bg = b; }); return range; },
      setFontColor: function (f) { each(function (cell) { cell.fg = f; }); return range; },
      setNumberFormat: function (f) { each(function (cell) { cell.fmt = f; }); return range; }
    };
    return range;
  };

  var ss = {
    getSheetByName: function (n) { return sheets.filter(function (s) { return s.name === n; })[0] || null; },
    insertSheet: function (n) { var s = new Sheet(n); sheets.push(s); return s; },
    getSheets: function () { return sheets.slice(); },
    deleteSheet: function (s) { sheets.splice(sheets.indexOf(s), 1); },
    setActiveSheet: function (s) { this.active = s; return s; },
    moveActiveSheet: function (pos) {
      sheets.splice(sheets.indexOf(this.active), 1);
      sheets.splice(pos - 1, 0, this.active);
    },
    getSpreadsheetLocale: function () { return opts.locale || 'it_IT'; }
  };
  ss.insertSheet('Foglio1');

  var ctx = {
    SpreadsheetApp: { getActiveSpreadsheet: function () { return ss; } },
    ContentService: {
      MimeType: { JSON: 'json' },
      createTextOutput: function (txt) { return { txt: txt, setMimeType: function () { return this; } }; }
    },
    LockService: { getScriptLock: function () { return { waitLock: function () {}, releaseLock: function () {} }; } },
    PropertiesService: { getScriptProperties: function () { return {
      getProperty: function (k) { return props.hasOwnProperty(k) ? props[k] : null; },
      setProperty: function (k, v) { props[k] = String(v); }
    }; } },
    Utilities: {
      formatDate: function (d, tz, f) {
        var p = function (n) { return (n < 10 ? '0' : '') + n; };
        return f.replace('yyyy', d.getFullYear()).replace('MM', p(d.getMonth() + 1)).replace('dd', p(d.getDate()))
          .replace('HH', p(d.getHours())).replace('mm', p(d.getMinutes()));
      }
    },
    Session: { getScriptTimeZone: function () { return 'Europe/Rome'; } },
    console: { error: function (m) { ctx.errors.push(m); console.log('  [script error] ' + m); }, log: function () {} },
    errors: [],
    JSON: JSON, Math: Math, Date: Date, String: String, Number: Number, Object: Object
  };
  var code = fs.readFileSync(path.join(__dirname, '..', 'backup/google_sheets_backup.gs'), 'utf8')
    .replace("var TOKEN = 'CHANGE-ME';", 'var TOKEN = ' + JSON.stringify(token) + ';');
  vm.createContext(ctx);
  vm.runInContext(code, ctx);
  ctx.ss = ss;
  ctx.props = props;
  ctx.online = true;
  ctx.sheetNames = function () { return sheets.map(function (s) { return s.name; }); };
  ctx.rows = function (name) { var s = ss.getSheetByName(name); return s ? Math.max(0, s.getLastRow() - 1) : 0; };
  ctx.values = function (name) {
    var s = ss.getSheetByName(name);
    return s ? s.getRange(1, 1, Math.max(1, s.getLastRow()), Math.max(1, s.getLastColumn())).getValues() : [];
  };
  ctx.toHTML = function (name) { return sheetHTML(ss.getSheetByName(name)); };
  return ctx;
}

function fmtValue(cell) {
  var v = cell.v;
  if (v instanceof Date) {
    var p = function (n) { return (n < 10 ? '0' : '') + n; };
    return p(v.getDate()) + '/' + p(v.getMonth() + 1) + '/' + v.getFullYear();
  }
  if (typeof v === 'number' && cell.fmt) {
    var s = v.toFixed(2).replace('.', ',').replace(/\B(?=(\d{3})+(?!\d))/g, '.');
    var cur = /"([^"]*)"/.exec(cell.fmt);
    return cur ? s + ' ' + cur[1] : s;
  }
  return String(v);
}

function sheetHTML(sh) {
  var rows = sh.getLastRow(), cols = sh.getLastColumn();
  var html = '<table style="border-collapse:collapse;font:13px Arial">';
  for (var r = 1; r <= rows; r++) {
    html += '<tr>';
    for (var c = 1; c <= cols; c++) {
      var cell = sh.cells[r + ',' + c] || { v: '' };
      var style = 'border:1px solid #e0e0e0;padding:3px 8px;white-space:nowrap;';
      if (cell.bold) style += 'font-weight:bold;';
      if (cell.size) style += 'font-size:' + cell.size + 'px;';
      if (cell.bg) style += 'background:' + cell.bg + ';';
      if (cell.fg) style += 'color:' + cell.fg + ';';
      if (typeof cell.v === 'number') style += 'text-align:right;';
      html += '<td style="' + style + '">' + fmtValue(cell).replace(/</g, '&lt;') + '</td>';
    }
    html += '</tr>';
  }
  return html + '</table>';
}

module.exports = { makeGoogle: makeGoogle };
