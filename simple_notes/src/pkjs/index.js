// ============================================================
// SIMPLE NOTES - PebbleKit JS
// ============================================================
//
// - Tiene una copia delle note sul telefono (localStorage)
// - Apre la pagina impostazioni (consulta / modifica / aggiungi)
// - Crea / rimuove i pin nella timeline
// - Invia all'orologio l'impostazione "timeline dopo Quick Launch"
//

var buildConfigPage = require('./config_page');

var MAX_NOTES = 10;
var MAX_NOTE_BYTES = 127;       // NOTE_TEXT_LEN - 1 lato C
var NOTE_SEP = '\x1e';
var FIELD_SEP = '\x1f';
var STORAGE_KEY = 'snotes-notes';
var QUICK_PIN_KEY = 'snotes-quick-pin';

// Devono coincidere con l'enum in src/c/main.c
var CMD = {
    REQUEST_NOTES: 1,
    NOTES: 2,
    SET_NOTES: 3,
    PIN: 4,
    PIN_RESULT: 5,
    UNPIN: 6
};


// ============================================================
// UTILITA'
// ============================================================

function utf8Length(str) {
    return unescape(encodeURIComponent(str)).length;
}

// Tronca al limite di byte senza spezzare un carattere UTF-8.
function truncateUtf8(str, maxBytes) {
    if (utf8Length(str) <= maxBytes) {
        return str;
    }
    var chars = Array.from ? Array.from(str) : str.split('');
    while (chars.length && utf8Length(chars.join('')) > maxBytes) {
        chars.pop();
    }
    return chars.join('');
}

function sanitizeText(text) {
    return truncateUtf8(
        String(text || '')
            .replace(/[\x00-\x09\x0b-\x1f\x7f]/g, ' ')
            .replace(/\s+$/, '')
            .replace(/^\s+/, ''),
        MAX_NOTE_BYTES
    );
}


// ============================================================
// CACHE NOTE
// ============================================================

function loadCache() {
    try {
        var data = JSON.parse(localStorage.getItem(STORAGE_KEY));
        return Array.isArray(data) ? data : [];
    } catch (e) {
        return [];
    }
}

function saveCache(notes) {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(notes));
}

// true / false, oppure null se l'utente non ha mai salvato le impostazioni.
function loadQuickPin() {
    var v = localStorage.getItem(QUICK_PIN_KEY);
    return v === '1' ? true : v === '0' ? false : null;
}

// Aggiunge l'impostazione al messaggio, se e' stata scelta.
function withSettings(dict) {
    var quickPin = loadQuickPin();
    if (quickPin !== null) {
        dict.QuickPin = quickPin ? 1 : 0;
    }
    return dict;
}

function parsePayload(payload) {
    if (!payload) {
        return [];
    }
    return payload.split(NOTE_SEP).map(function (chunk) {
        var i = chunk.indexOf(FIELD_SEP);
        return {
            time: parseInt(chunk.substring(0, i), 10) || 0,
            text: chunk.substring(i + 1)
        };
    }).filter(function (n) {
        return n.text.length > 0;
    });
}

function buildPayload(notes) {
    return notes.map(function (n) {
        return String(n.time) + FIELD_SEP + n.text;
    }).join(NOTE_SEP);
}


// ============================================================
// CODA APPMESSAGE (un messaggio alla volta, con retry)
// ============================================================

var queue = [];
var sending = false;

function send(dict, retries) {
    queue.push({ dict: dict, retries: retries === undefined ? 3 : retries });
    pump();
}

function pump() {
    if (sending || !queue.length) {
        return;
    }
    sending = true;
    var item = queue[0];

    Pebble.sendAppMessage(item.dict, function () {
        queue.shift();
        sending = false;
        pump();
    }, function (e) {
        sending = false;
        if (item.retries-- <= 0) {
            console.log('AppMessage dropped: ' + JSON.stringify(e));
            queue.shift();
        }
        setTimeout(pump, 1000);
    });
}


// ============================================================
// TIMELINE
// ============================================================

function pinId(noteTime) {
    return 'snotes-' + noteTime;
}

function buildPin(msg) {
    var text = msg.Text || '';
    var date = new Date();
    date.setHours(0, 0, 0, 0);
    date.setDate(date.getDate() + (msg.DayOffset || 0));

    var allDay = msg.AllDay === 1;
    if (!allDay) {
        date.setHours(msg.Hour || 0, msg.Minute || 0, 0, 0);
    }

    var title = text.length > 40 ? text.substring(0, 39) + '…' : text;

    var pin = {
        id: pinId(msg.NoteTime),
        time: date.toISOString(),
        layout: {
            type: 'genericPin',
            title: title,
            subtitle: allDay ? 'All day' : 'Simple Notes',
            body: text,
            tinyIcon: 'system://images/NOTIFICATION_REMINDER'
        }
    };

    if (allDay) {
        pin.duration = 24 * 60;
    } else {
        pin.reminders = [{
            time: date.toISOString(),
            layout: {
                type: 'genericReminder',
                title: title,
                tinyIcon: 'system://images/NOTIFICATION_REMINDER'
            }
        }];
    }
    return pin;
}

// Gestisce sia API sincrone che basate su Promise.
function callMaybeAsync(fn, arg, onOk, onFail) {
    try {
        var res = fn(arg);
        if (res && typeof res.then === 'function') {
            res.then(onOk, onFail);
        } else if (res === false) {
            onFail('returned false');
        } else {
            onOk();
        }
    } catch (e) {
        onFail(e);
    }
}

// Fallback per la vecchia app Pebble / Rebble: timeline web API.
function legacyTimelineRequest(method, pin, id, done) {
    if (typeof Pebble.getTimelineToken !== 'function') {
        done(false);
        return;
    }
    Pebble.getTimelineToken(function (token) {
        var xhr = new XMLHttpRequest();
        xhr.open(method, 'https://timeline-api.rebble.io/v1/user/pins/' + id);
        xhr.setRequestHeader('Content-Type', 'application/json');
        xhr.setRequestHeader('X-User-Token', token);
        xhr.onload = function () { done(xhr.status >= 200 && xhr.status < 300); };
        xhr.onerror = function () { done(false); };
        xhr.send(pin ? JSON.stringify(pin) : null);
    }, function () {
        done(false);
    });
}

function insertPin(msg) {
    var pin = buildPin(msg);
    var reply = function (ok) {
        console.log('Pin ' + pin.id + (ok ? ' inserted' : ' FAILED'));
        send({ Cmd: CMD.PIN_RESULT, Status: ok ? 1 : 0 });
    };

    if (typeof Pebble.insertTimelinePin === 'function') {
        callMaybeAsync(Pebble.insertTimelinePin, pin,
            function () { reply(true); },
            function (e) { console.log('insertTimelinePin: ' + e); reply(false); });
    } else {
        legacyTimelineRequest('PUT', pin, pin.id, reply);
    }
}

function deletePin(noteTime) {
    var id = pinId(noteTime);
    var log = function () {};

    if (typeof Pebble.deleteTimelinePin === 'function') {
        callMaybeAsync(Pebble.deleteTimelinePin, id, log, log);
    } else {
        legacyTimelineRequest('DELETE', null, id, log);
    }
}


// ============================================================
// EVENTI
// ============================================================

var notesWaiters = [];

Pebble.addEventListener('ready', function () {
    send(withSettings({ Cmd: CMD.REQUEST_NOTES }));
});

Pebble.addEventListener('appmessage', function (e) {
    var msg = e.payload || {};

    switch (msg.Cmd) {
        case CMD.NOTES:
            saveCache(parsePayload(msg.Notes));
            var waiters = notesWaiters;
            notesWaiters = [];
            waiters.forEach(function (fn) { fn(); });
            break;

        case CMD.PIN:
            insertPin(msg);
            break;

        case CMD.UNPIN:
            deletePin(msg.NoteTime);
            break;
    }
});


// ------------------------------------------------------------
// PAGINA IMPOSTAZIONI (Core Devices / Pebble app)
// ------------------------------------------------------------

Pebble.addEventListener('showConfiguration', function () {
    var opened = false;

    function open() {
        if (opened) {
            return;
        }
        opened = true;
        var html = buildConfigPage(loadCache(), {
            maxNotes: MAX_NOTES,
            maxBytes: MAX_NOTE_BYTES,
            quickPin: loadQuickPin() === true
        });
        Pebble.openURL('data:text/html;charset=utf-8,' + encodeURIComponent(html));
    }

    // Prova a prendere le note aggiornate dall'orologio,
    // altrimenti usa la copia locale.
    notesWaiters.push(open);
    send({ Cmd: CMD.REQUEST_NOTES }, 0);
    setTimeout(open, 1500);
});

Pebble.addEventListener('webviewclosed', function (e) {
    if (!e || !e.response || e.response === 'CANCELLED') {
        return;
    }

    // Alcune app decodificano gia' la risposta, altre no.
    var incoming;
    try {
        incoming = JSON.parse(decodeURIComponent(e.response));
    } catch (err) {
        try {
            incoming = JSON.parse(e.response);
        } catch (err2) {
            console.log('Invalid config response');
            return;
        }
    }
    if (!incoming || !Array.isArray(incoming.notes)) {
        return;
    }

    localStorage.setItem(QUICK_PIN_KEY, incoming.quickPin ? '1' : '0');

    var now = Math.floor(Date.now() / 1000);
    var notes = incoming.notes
        .map(function (n, i) {
            return {
                time: parseInt(n.time, 10) || (now + i),
                text: sanitizeText(n.text)
            };
        })
        .filter(function (n) { return n.text.length > 0; })
        .slice(0, MAX_NOTES);

    // Rimuove dalla timeline i pin delle note eliminate dal telefono.
    var keep = {};
    notes.forEach(function (n) { keep[n.time] = true; });
    loadCache().forEach(function (n) {
        if (!keep[n.time]) {
            deletePin(n.time);
        }
    });

    saveCache(notes);
    send(withSettings({ Cmd: CMD.SET_NOTES, Notes: buildPayload(notes) }), 5);
});
