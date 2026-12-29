# Billable Hours

![Billable Hours](store/banner_720x320.png)

Track the hours you spend on each project from your wrist, and get a report ready to invoice: daily
hours per project, totals, and amounts based on your hourly rates.

<img src="store/screenshots/emery_1_running.png" width="200" alt="Running timer"> <img src="store/screenshots/emery_4_sessions.png" width="200" alt="Recent sessions"> <img src="store/screenshots/emery_3_edit_time.png" width="200" alt="Time picker">

[Get it on the Pebble Appstore](https://apps.repebble.com/billable-hours_9635215179174a4c8b465bcd)

Platforms: emery (Pebble Time 2), gabbro, basalt, chalk, diorite, flint. English and Italian.

## How it works

**Watch**
- SELECT on a project starts its timer. If another one is running, it is stopped and saved. A
  confirmation is asked first (it can be turned off).
- The card at the top shows the running timer. SELECT on it: *Stop now / Stopped at… / Edit start /
  Discard timer*.
- Long-press a project: *Start now / Started at…* if you forgot to switch (the previous session is
  shortened automatically), or *Create…* to add a past session by hand.
- *More → Summary*: hours and amount for today and for the billing period, and the sync status.
- *More → Recent sessions*: edit or delete recent sessions.
- The time picker shows whether the time is *Today* or *Yesterday*: "Stopped at 18:00" the next
  morning means yesterday at 18:00.
- The app doesn't need to stay open. It stores the start time, so it keeps counting when closed or
  after a restart. The launcher shows the running project and elapsed time.

**Phone** (Pebble app → app settings)
- *Projects*: name, hourly rate, order, archive (up to 12 active on the watch).
- *Sessions*: the full history; edit, delete or add sessions.
- *Report*: day-by-day table per project, total hours, amounts and grand total. Export as CSV for
  Excel, plain text, copy or email.
- *Settings*: language, currency, CSV format, first day of the billing period, backup.

**Sync:** the watch keeps only the recent sessions (up to 72) and sends every change to the phone as
soon as it is reachable, even after hours offline. The full history is on the phone (PebbleKit JS
localStorage). Changes made on the phone reach the watch the next time the app starts.

## Backup (important)

Since version 1.18 of the Pebble app, **removing the app deletes all its data**, on the phone and on
the watch.

- **To update,** install the new version *over* the old one, without removing it.
- **Automatic backup to Google Sheets** (`backup/google_sheets_backup.gs`): every change is copied to
  your own Google Sheet, which also gets a **Summary** sheet and a **Report YYYY-MM** sheet for each
  billing period. The rates of closed periods stay locked. The guide, with the script to copy, is in
  *Settings → Backup*. After a reinstall, enter the URL and secret word again: the app first recovers
  everything from the sheet, then starts writing to it. The script refuses to replace a full backup
  with an empty one.
- **Backup file:** save and import it from the same tab. Importing adds missing data and never
  deletes anything. The file also contains the URL and secret word of the Google backup, so keep it
  private.

The app declares access only to `script.google.com` and `script.googleusercontent.com`
(`usesPermissions` in `package.json`). Your data goes only to your own sheet.

## Code

| File | Contents |
|---|---|
| `src/c/main.c` | UI: project list, timer card, recent sessions, action menu, glance |
| `src/c/data.c/.h` | Data, storage, AppMessage sync |
| `src/c/time_picker.c/.h` | HH:MM picker |
| `src/c/confirm.c/.h` | Confirmation screen |
| `src/c/touch_input.c/.h` | Touch scrolling |
| `src/c/ui_common.c/.h` | Date and duration formatting, colours, picker time calculation |
| `src/c/ui_theme.c/.h` | Fonts and row heights based on the watch Text Size |
| `src/c/i18n.c/.h` | Watch texts in English and Italian |
| `src/pkjs/index.js` | Phone side: history, message queue, backup, settings page |
| `config/config.html` | **Source** of the settings and report page |
| `src/pkjs/config_page.js` | **Generated** from `config.html` and the backup script by `python3 tools/embed_config.py` |
| `backup/google_sheets_backup.gs` | Google Apps Script for the backup |
| `tools/make_icons.py` | Draws the icons (needs Pillow) |
| `store/` | Store texts, icons, banner and screenshots |

## Development

```sh
pebble build
pebble install --emulator emery        # or --phone <phone IP>
pebble emu-app-config --emulator emery # opens the settings page
```

- To see the settings page with demo data, open `config/config.html` in a browser (add `#tab=report`
  for the report).
- After changing `config.html` or the backup script, run `python3 tools/embed_config.py`.
- Touch needs SDK 4.44 or newer. With older SDKs the app still builds, without touch.
- Touch only scrolls the main list. Every action uses the buttons, to avoid accidental starts.
- Text Size in the emulator: `pebble emu-set-content-size --emulator emery large`, then restart the
  app.

**CloudPebble:** import a zip of `package.json`, `wscript`, `src` and `resources`. If you create the
project by hand, copy the message keys and permissions from `package.json`: without
`usesPermissions` the Google Sheets backup is blocked by the Pebble app.

**Tests** (need gcc and Node.js):

```sh
sh tests/run_tests.sh       # watch data logic, in 3 time zones
node tests/test_pkjs.js     # phone side and Google script, on a simulated sheet
node tests/test_reports.js  # reports in the Google Sheet
```

## License

[Apache License 2.0](../LICENSE)
