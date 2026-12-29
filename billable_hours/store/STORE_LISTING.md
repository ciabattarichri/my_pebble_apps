# Store listing — Billable Hours

**Name:** Billable Hours
**Category:** Tools & Utilities (or Productivity)
**Short tagline:** One click to switch project. Monthly report ready to invoice.

Assets in this folder:
- `icon_144.png` (large icon), `icon_48.png` (small icon), `icon_512.png` (source/hi-res)
- `banner_720x320.png` (header image)
- `screenshots/` — emery (Pebble Time 2) and chalk (round) at native resolution
- Launcher icon (25×25) is built into the app: `resources/images/menu_icon.png`

---

## Description (English)

Track the hours you spend on each project right from your wrist, and get a month-end
report ready for your invoice.

Billable Hours is made for freelancers and consultants who bill by the hour, with a different
rate for each client. Press a project to start its timer; press another one and the first
stops automatically. Forgot to stop or switch? Fix it in a few clicks on the watch or
from your phone.

**Features**
- One-click project switching: starting a project stops the previous one
- Running timer and today's hours for each project on the watch
- Keeps counting with the app closed. The launcher shows what's running and for how long
- Fix mistakes on the watch: "Stopped at…", "Started at…", edit start/end, delete
- Full history on the phone: edit, add or delete sessions month by month
- Monthly report: day-by-day hours per project, totals, hourly rates and amounts to invoice
- Export to Excel (CSV), plain text, clipboard or email
- Works offline: the watch syncs with the phone as soon as it reconnects
- English and Italian, custom currency symbol
- Automatic backup to your own Google Sheet, plus backup files: your hours survive even if
  the app is removed
- Follows the watch Text Size setting
- Asks for confirmation before starting or switching a timer (can be turned off)
- Touchscreen on Pebble Time 2 / Round 2: scroll the list with your finger; every action uses
  the buttons, so an accidental touch never starts anything
- The backup sheet also contains a ready-made report for every month and a monthly summary

**Quick guide**

*1. Set up your projects*
Open the app settings in the Pebble app on your phone. In **Projects**, add your projects
with an hourly rate (up to 12 active projects; names up to 23 characters). Tap **Save**.

*2. Track time on the watch*
- **SELECT on a project** starts its timer. If another project was running, it is stopped
  and saved.
- The card at the top shows the running project and elapsed time. **SELECT on the card** to
  open: *Stop now*, *Stopped at…*, *Edit start*, *Discard timer*.
- **Long-press a project** for *Start now*, *Started at…* (set when you actually started it:
  if you forgot to switch, the previous session is shortened automatically) and **Create…**
  (add a past session by hand: start, end, confirm).
- **More → Summary**: hours and amount for today and this month, and the sync status.
- If a time you pick isn't possible (in the future, or overlapping another session), the
  app moves it to the nearest valid time and tells you.
- The time picker shows whether the chosen time is *Today* or *Yesterday*. For example,
  "Stopped at 18:00" the next morning means yesterday at 18:00.

*3. Fix past sessions*
- On the watch: **More → Recent sessions** → edit start, edit end or delete.
- On the phone: the **Sessions** tab lists every session of the month. You can change
  project, date and times, delete sessions, or add one manually.

*4. Get your monthly report*
In the **Report** tab, pick the month. You'll see each day's hours per project, total hours,
rate and amount per project, and the grand total. Use **Share Excel (CSV)** to send the file
to Excel, Google Sheets, Drive or email. You can also share a text version, copy it, or
email it.

*5. Settings*
- Language: Automatic / English / Italiano, for both the watch and the phone.
- Currency symbol.
- CSV format: Europe uses `;` and `1,5`, US/UK uses `,` and `1.5`.

*6. Backup — set it up on day one*
Removing the app from the Pebble app deletes all its data, on the phone and on the watch.
In **Settings → Backup** follow the 5-step guide to connect a Google Sheet: every change is
then copied there, and after a reinstall you only re-enter the link and secret word to get
everything back. You can also save a backup file. To update the app, install the new version
over the old one, without removing it.

**Good to know**
- The full history is stored by the Pebble app on your phone, with a copy in your Google
  Sheet if you set up the backup. The watch keeps only the recent sessions.
- Internet access is used only to reach your own Google Sheet (script.google.com).
- Overnight sessions are split correctly across days in the report.

---

## Descrizione (Italiano)

Conta le ore che dedichi a ogni progetto direttamente dal polso, e a fine mese hai il report
pronto per la fattura.

Billable Hours è pensata per freelance e consulenti pagati a ore, con una tariffa diversa per
ogni cliente. Premi un progetto e parte il suo timer; premi un altro progetto e il primo si
ferma da solo. Hai dimenticato di fermarlo o di cambiarlo? Lo correggi in pochi click
sull'orologio o dal telefono.

**Funzioni**
- Cambio progetto con un click: avviarne uno ferma il precedente
- Timer in corso e ore di oggi per ogni progetto sull'orologio
- Continua a contare anche ad app chiusa. Nel launcher vedi cosa sta girando e da quanto
- Correzioni dall'orologio: "Fermato alle…", "Avviato alle…", modifica inizio/fine, elimina
- Storico completo sul telefono: modifica, aggiungi o elimina sessioni mese per mese
- Report mensile: ore giorno per giorno per progetto, totali, tariffe e importi da fatturare
- Export in Excel (CSV), testo, appunti o email
- Funziona offline: l'orologio si sincronizza appena il telefono è di nuovo raggiungibile
- Italiano e inglese, simbolo di valuta personalizzabile
- Backup automatico su un tuo Foglio Google, più file di backup: le ore restano al sicuro
  anche se l'app viene rimossa
- Segue l'impostazione Dimensione testo dell'orologio
- Chiede conferma prima di avviare o cambiare timer (disattivabile)
- Touchscreen su Pebble Time 2 / Round 2: scorri la lista col dito; tutte le azioni si fanno coi
  pulsanti, così un tocco involontario non avvia mai niente
- Il foglio del backup contiene anche un report pronto per ogni mese e un riepilogo mensile

**Guida rapida**

*1. Configura i progetti*
Apri le impostazioni dell'app nell'app Pebble sul telefono. In **Progetti** aggiungi i
progetti con la tariffa oraria (fino a 12 progetti attivi; nomi fino a 23 caratteri).
Premi **Salva**.

*2. Conta le ore sull'orologio*
- **SELECT su un progetto** avvia il suo timer. Se un altro era in corso, viene fermato e
  salvato.
- La card in alto mostra il progetto in corso e il tempo trascorso. **SELECT sulla card**
  apre: *Ferma ora*, *Fermato alle…*, *Modifica inizio*, *Annulla timer*.
- **Pressione lunga su un progetto** per *Avvia ora*, *Avviato alle…* (indica quando l'hai
  iniziato davvero: se hai dimenticato di cambiare progetto, la sessione precedente viene
  accorciata da sola) e **Crea…** (aggiungi a mano una sessione passata: inizio, fine, conferma).
- **Altro → Riepilogo**: ore e importo di oggi e del mese, e lo stato della sincronizzazione.
- Se scegli un orario non possibile (nel futuro o sovrapposto a un'altra sessione), l'app lo
  sposta all'orario valido più vicino e te lo segnala.
- Il selettore dell'ora indica se l'orario è *Oggi* o *Ieri*. Per esempio, "Fermato alle
  18:00" la mattina dopo vuol dire ieri alle 18:00.

*3. Correggi le sessioni passate*
- Sull'orologio: **Altro → Sessioni recenti** → modifica inizio, modifica fine o elimina.
- Sul telefono: la scheda **Sessioni** elenca tutte le sessioni del mese. Puoi cambiare
  progetto, data e orari, eliminare sessioni o aggiungerne una a mano.

*4. Il report mensile*
Nella scheda **Report** scegli il mese. Vedi le ore di ogni giorno per progetto, il totale
ore, la tariffa e l'importo per progetto e il totale generale. Con **Condividi Excel (CSV)**
mandi il file a Excel, Google Fogli, Drive o via email. Puoi anche condividere la versione
testo, copiarla o inviarla per email.

*5. Opzioni*
- Lingua: Automatica / English / Italiano, sia per l'orologio che per il telefono.
- Simbolo di valuta.
- Formato CSV: Europa usa `;` e `1,5`, USA/UK usa `,` e `1.5`.

*6. Backup — attivalo subito*
Rimuovere l'app dall'app Pebble cancella tutti i suoi dati, sul telefono e sull'orologio.
In **Opzioni → Backup** segui la guida in 5 passi per collegare un Foglio Google: da quel
momento ogni modifica viene copiata lì, e dopo una reinstallazione basta reinserire link e
parola segreta per riavere tutto. Puoi anche salvare un file di backup. Per aggiornare l'app
installa la nuova versione sopra la vecchia, senza rimuoverla.

**Da sapere**
- Lo storico completo è salvato dall'app Pebble sul telefono, con una copia nel tuo Foglio
  Google se hai attivato il backup. L'orologio tiene solo le sessioni recenti.
- L'accesso a internet serve solo per raggiungere il tuo Foglio Google (script.google.com).
- Le sessioni a cavallo della mezzanotte vengono divise correttamente tra i due giorni.
