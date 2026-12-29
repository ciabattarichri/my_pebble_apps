# Simple Notes

![Simple Notes](store/banner_720x320.png)

Fast, minimalist voice notes for Pebble, with timeline pins and editing from the phone.

<img src="store/screenshots/emery/1_list.png" width="200" alt="Note list"> <img src="store/screenshots/emery/2_detail.png" width="200" alt="Open note"> <img src="store/screenshots/emery/3_days.png" width="200" alt="Add to timeline">

[Get it on the Pebble Appstore](https://apps.repebble.com/simple-notes_a34cb50e5ee0477abf0a4780)

## Features

- **Voice dictation:** press SELECT on *New Note* and speak.
- **Quick Launch:** opens straight to dictation, saves the note and closes by itself.
- **Quick Launch to timeline** (optional, off by default): after dictation, choose the day and time
  for the timeline pin, or press Back to just save the note. Turn it on in the app settings on the phone. It works in any language the
  dictation supports, because the date is picked by hand.
- **Timeline pins:** send a note to today, tomorrow or the day after, all day or at a set time with
  a reminder.
- **Phone editing:** read, edit, add and delete notes from the app settings in the Pebble app.
- **Text Size:** the interface follows the watch setting.

It keeps up to 10 notes of 127 bytes each (accented letters and emoji take more than one byte).

Platforms: aplite, basalt, chalk, diorite, emery, flint, gabbro. Dictation needs a watch with a
microphone. Timeline pins are created by the Pebble app on the phone; with older Pebble apps they go
through the Rebble timeline service (`timeline-api.rebble.io`).

## Code

| File | Contents |
|---|---|
| `src/c/main.c` | Watch app: list, note view, dictation, timeline menu, storage, sync |
| `src/pkjs/index.js` | Phone side: copy of the notes, settings page, timeline pins |
| `src/pkjs/config_page.js` | Settings page |
| `store/` | Store banner and screenshots |

Comments in the code are in Italian.

## Build

Needs Pebble SDK 4.44 or newer (touch support) and pebble-tool 5.1 or newer.

```sh
pebble build
pebble install --emulator emery
```

## License

[Apache License 2.0](../LICENSE)
