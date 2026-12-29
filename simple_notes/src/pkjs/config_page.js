// ============================================================
// PAGINA IMPOSTAZIONI - consulta / modifica / aggiungi note
// ============================================================
//
// Pagina HTML autonoma aperta come data: URI dalla app
// Core Devices. Stile allineato alla watchapp:
//   - "New Note" su blu cobalto con cerchio +
//   - righe bianche, testo nero, data grigia
//   - selezione nera / dettaglio nota su blu cobalto
//

module.exports = function buildConfigPage(notes, opts) {
    var data = JSON.stringify({
        notes: notes,
        maxNotes: opts.maxNotes,
        maxBytes: opts.maxBytes,
        quickPin: opts.quickPin
    }).replace(/</g, '\\u003c');

    return '<!DOCTYPE html>\n' +
'<html lang="en"><head>' +
'<meta charset="utf-8">' +
'<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">' +
'<title>Simple Notes</title>' +
'<style>' + CSS + '</style>' +
'</head><body>' +
HTML +
'<script>var DATA = ' + data + ';</script>' +
'<script>' + SCRIPT + '</script>' +
'</body></html>';
};


// Palette Pebble a 64 colori
var CSS = [
':root{',
'  --cobalt:#0055AA; --cobalt-dark:#004488; --black:#000; --white:#fff;',
'  --light-gray:#AAAAAA; --dark-gray:#555555; --red:#FF0055; --line:#E6E6E6;',
'  --font:"Roboto Condensed","Arial Narrow","Helvetica Neue",sans-serif-condensed,system-ui,sans-serif;',
'}',
'*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}',
'html,body{margin:0;padding:0;background:var(--white);color:var(--black);font-family:var(--font);}',
'body{min-height:100vh;}',
'.wrap{max-width:520px;margin:0 auto;}',

/* status bar */
'.bar{position:sticky;top:0;z-index:5;display:flex;align-items:center;justify-content:space-between;',
'  background:var(--black);color:var(--white);padding:calc(10px + env(safe-area-inset-top)) 16px 10px;}',
'.bar h1{margin:0;font-size:20px;font-weight:700;letter-spacing:.2px}',
'.bar .count{font-size:15px;color:var(--light-gray);font-variant-numeric:tabular-nums}',

/* righe */
'.row{display:flex;align-items:center;min-height:68px;padding:10px 16px;border-bottom:1px solid var(--line);',
'  cursor:pointer;user-select:none;-webkit-user-select:none;width:100%;border-left:0;border-right:0;border-top:0;',
'  background:var(--white);color:var(--black);font-family:inherit;text-align:left;}',
'.row:active,.row:focus-visible{background:var(--black);color:var(--white);outline:none}',
'.row:active .date,.row:focus-visible .date{color:var(--light-gray)}',
'.row .body{flex:1;min-width:0}',
'.row .text{font-size:22px;line-height:1.15;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}',
'.row .date{font-size:15px;color:var(--dark-gray);margin-top:3px}',
'.row .chev{font-size:22px;color:var(--light-gray);margin-left:10px}',

'.new{background:var(--cobalt);color:var(--white);border-bottom:0;min-height:60px}',
'.new:active,.new:focus-visible{background:var(--cobalt-dark)}',
'.new .plus{width:22px;height:22px;border-radius:50%;background:var(--white);position:relative;margin-right:14px;flex:none}',
'.new .plus:before,.new .plus:after{content:"";position:absolute;background:var(--cobalt);left:50%;top:50%;transform:translate(-50%,-50%)}',
'.new .plus:before{width:10px;height:2.5px}.new .plus:after{width:2.5px;height:10px}',
'.new .label{font-size:26px;font-weight:700}',
'.new[disabled]{opacity:.55;cursor:default}',

'.empty{padding:48px 24px;text-align:center;color:var(--dark-gray);font-size:17px;line-height:1.4}',
'.list{padding-bottom:110px}',

/* impostazioni */
'.section{background:var(--black);color:var(--white);font-size:16px;font-weight:700;text-align:center;padding:7px 16px}',
'.setting{display:flex;align-items:center;gap:16px;padding:14px 16px;border-bottom:1px solid var(--line);cursor:pointer}',
'.setting .body{flex:1;min-width:0}',
'.setting .title{display:block;font-size:20px;font-weight:700;line-height:1.2}',
'.setting .help{display:block;font-size:15px;line-height:1.35;color:var(--dark-gray);margin-top:4px}',
'.setting input{position:absolute;opacity:0;width:1px;height:1px}',
'.switch{flex:none;width:50px;height:30px;border-radius:15px;background:var(--light-gray);position:relative;transition:background .15s}',
'.switch:after{content:"";position:absolute;left:3px;top:3px;width:24px;height:24px;border-radius:50%;background:var(--white);transition:left .15s}',
'.setting input:checked + .switch{background:var(--cobalt)}',
'.setting input:checked + .switch:after{left:23px}',
'.setting input:focus-visible + .switch{outline:2px solid var(--black);outline-offset:2px}',

/* azioni in basso */
'.actions{position:fixed;left:0;right:0;bottom:0;z-index:6;background:var(--white);border-top:1px solid var(--line);',
'  padding:12px 16px calc(12px + env(safe-area-inset-bottom));}',
'.actions .inner{max-width:520px;margin:0 auto;display:flex;gap:10px}',
'.btn{flex:1;font-family:inherit;font-size:18px;font-weight:700;border-radius:10px;padding:13px 10px;border:2px solid var(--black);',
'  background:var(--white);color:var(--black);cursor:pointer}',
'.btn.primary{background:var(--cobalt);border-color:var(--cobalt);color:var(--white)}',
'.btn.danger{border-color:var(--white);background:transparent;color:var(--white)}',
'.btn.light{background:var(--white);border-color:var(--white);color:var(--cobalt)}',
'.btn:active{transform:translateY(1px)}',
'.dirty-dot{display:none;width:8px;height:8px;border-radius:50%;background:var(--white);margin-left:8px;vertical-align:middle}',
'.is-dirty .dirty-dot{display:inline-block}',

/* editor (come il dettaglio sul Pebble) */
'.editor{position:fixed;inset:0;z-index:10;background:var(--cobalt);color:var(--white);display:none;flex-direction:column}',
'.editor.open{display:flex}',
'.editor .top{display:flex;align-items:center;justify-content:space-between;padding:calc(10px + env(safe-area-inset-top)) 8px 6px}',
'.link{background:none;border:0;color:var(--white);font-family:inherit;font-size:18px;padding:8px;cursor:pointer}',
'.editor .meta{color:var(--light-gray);font-size:15px;padding-right:8px}',
'.editor .content{flex:1;display:flex;flex-direction:column;max-width:520px;width:100%;margin:0 auto;padding:8px 20px}',
'.editor textarea{flex:1;width:100%;resize:none;border:0;outline:none;background:transparent;color:var(--white);',
'  font-family:inherit;font-weight:700;font-size:28px;line-height:1.25;text-align:center;padding:16px 0}',
'.editor textarea::placeholder{color:rgba(255,255,255,.45)}',
'.editor .date{text-align:center;color:var(--light-gray);font-size:17px;margin:6px 0 2px}',
'.editor .bytes{text-align:center;color:var(--light-gray);font-size:14px;font-variant-numeric:tabular-nums}',
'.editor .bytes.over{color:var(--white);font-weight:700}',
'.editor .foot{display:flex;gap:10px;max-width:520px;width:100%;margin:0 auto;padding:12px 20px calc(16px + env(safe-area-inset-bottom))}'
].join('\n');


var HTML = [
'<div class="wrap">',
'  <header class="bar"><h1>Simple Notes</h1><span class="count" id="count"></span></header>',
'  <main class="list">',
'    <button class="row new" id="newBtn" type="button"><span class="plus"></span><span class="label">New Note</span></button>',
'    <div id="notes"></div>',
'    <div class="section">Quick Launch</div>',
'    <label class="setting">',
'      <span class="body"><span class="title">Add to timeline after recording</span>',
'      <span class="help">After you dictate a note with Quick Launch, choose the day and time for its timeline pin. Press Back on the watch to just save the note.</span></span>',
'      <input type="checkbox" id="quickPin"><span class="switch"></span>',
'    </label>',
'  </main>',
'</div>',
'<div class="actions"><div class="inner">',
'  <button class="btn" id="cancelBtn" type="button">Cancel</button>',
'  <button class="btn primary" id="saveBtn" type="button">Save to watch<span class="dirty-dot"></span></button>',
'</div></div>',
'<section class="editor" id="editor" aria-modal="true" role="dialog">',
'  <div class="top"><button class="link" id="backBtn" type="button">&#8249; Notes</button><span class="meta" id="edMeta"></span></div>',
'  <div class="content">',
'    <textarea id="edText" placeholder="Write a note" maxlength="200"></textarea>',
'    <div class="date" id="edDate"></div>',
'    <div class="bytes" id="edBytes"></div>',
'  </div>',
'  <div class="foot">',
'    <button class="btn danger" id="deleteBtn" type="button">Delete</button>',
'    <button class="btn light" id="doneBtn" type="button">Done</button>',
'  </div>',
'</section>'
].join('\n');


var SCRIPT = [
'(function(){',
'var notes = (DATA.notes || []).map(function(n){ return {time:n.time, text:n.text}; });',
'var MAX = DATA.maxNotes, MAX_BYTES = DATA.maxBytes;',
'var editing = -1, dirty = false;',
'var MONTHS = ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"];',
'function $(id){ return document.getElementById(id); }',
'function pad(n){ return (n < 10 ? "0" : "") + n; }',
'function fmt(ts){',
'  var d = ts ? new Date(ts * 1000) : new Date();',
'  return pad(d.getDate()) + " " + MONTHS[d.getMonth()] + ", " + pad(d.getHours()) + ":" + pad(d.getMinutes());',
'}',
'function bytes(s){ return unescape(encodeURIComponent(s)).length; }',
'function esc(s){ return s.replace(/[&<>"]/g, function(c){ return {"&":"&amp;","<":"&lt;",">":"&gt;","\\"":"&quot;"}[c]; }); }',
'function setDirty(v){ dirty = v; document.body.classList.toggle("is-dirty", v); }',

'function render(){',
'  $("count").textContent = notes.length + " / " + MAX;',
'  $("newBtn").disabled = notes.length >= MAX;',
'  $("newBtn").querySelector(".label").textContent = notes.length >= MAX ? "Notes full" : "New Note";',
'  if (!notes.length){',
'    $("notes").innerHTML = "<div class=\\"empty\\">No notes yet.<br>Dictate one on your Pebble or tap New Note.</div>";',
'    return;',
'  }',
'  $("notes").innerHTML = notes.map(function(n, i){',
'    return "<button class=\\"row\\" type=\\"button\\" data-i=\\"" + i + "\\"><div class=\\"body\\">" +',
'      "<div class=\\"text\\">" + esc(n.text) + "</div>" +',
'      "<div class=\\"date\\">" + (n.time ? fmt(n.time) : "New") + "</div></div><span class=\\"chev\\">&#8250;</span></button>";',
'  }).join("");',
'}',

'function updateBytes(){',
'  var b = bytes($("edText").value);',
'  $("edBytes").textContent = b + " / " + MAX_BYTES;',
'  $("edBytes").classList.toggle("over", b > MAX_BYTES);',
'}',

'function openEditor(i){',
'  editing = i;',
'  var n = i >= 0 ? notes[i] : null;',
'  $("edText").value = n ? n.text : "";',
'  $("edDate").textContent = n && n.time ? fmt(n.time) : "Now";',
'  $("edMeta").textContent = n ? "Note " + (i + 1) + " of " + notes.length : "New note";',
'  $("deleteBtn").style.visibility = n ? "visible" : "hidden";',
'  updateBytes();',
'  $("editor").classList.add("open");',
'  setTimeout(function(){ $("edText").focus(); }, 50);',
'}',

'function trimBytes(s){',
'  var chars = Array.from ? Array.from(s) : s.split("");',
'  while (chars.length && bytes(chars.join("")) > MAX_BYTES) chars.pop();',
'  return chars.join("");',
'}',

'function closeEditor(save){',
'  if (save){',
'    var text = trimBytes($("edText").value.replace(/^\\s+|\\s+$/g, ""));',
'    if (editing >= 0){',
'      if (!text){ notes.splice(editing, 1); setDirty(true); }',
'      else if (text !== notes[editing].text){ notes[editing].text = text; setDirty(true); }',
'    } else if (text && notes.length < MAX){',
'      notes.push({time: 0, text: text}); setDirty(true);',
'    }',
'  }',
'  $("edText").blur();',
'  $("editor").classList.remove("open");',
'  editing = -1;',
'  render();',
'}',

'function close(payload){ location.href = "pebblejs://close#" + payload; }',

'$("newBtn").addEventListener("click", function(){ if (notes.length < MAX) openEditor(-1); });',
'$("notes").addEventListener("click", function(e){',
'  var row = e.target.closest ? e.target.closest(".row") : null;',
'  if (row) openEditor(parseInt(row.getAttribute("data-i"), 10));',
'});',
'$("edText").addEventListener("input", updateBytes);',
'$("doneBtn").addEventListener("click", function(){ closeEditor(true); });',
'$("backBtn").addEventListener("click", function(){ closeEditor(true); });',
'$("deleteBtn").addEventListener("click", function(){',
'  if (editing >= 0 && confirm("Delete this note?")){ notes.splice(editing, 1); setDirty(true); closeEditor(false); }',
'});',
'$("cancelBtn").addEventListener("click", function(){',
'  if (!dirty || confirm("Discard changes?")) close("CANCELLED");',
'});',
'$("saveBtn").addEventListener("click", function(){',
'  close(encodeURIComponent(JSON.stringify({notes: notes, quickPin: $("quickPin").checked})));',
'});',
'$("quickPin").checked = !!DATA.quickPin;',
'$("quickPin").addEventListener("change", function(){ setDirty(true); });',
'render();',
'})();'
].join('\n');
