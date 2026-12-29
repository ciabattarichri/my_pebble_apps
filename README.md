# My Pebble apps

Small, focused watchapps for Pebble smartwatches, written in C and PebbleKit JS.
They run on Pebble Time 2 and on the other rectangular and round models.

| | App | What it does |
|---|---|---|
| <img src="billable_hours/store/screenshots/emery_1_running.png" width="150" alt="Billable Hours on Pebble Time 2"> | **[Billable Hours](billable_hours/)** | Track the hours you spend on each project with one click, and get a report ready to invoice.<br>[Get it on the Pebble Appstore](https://apps.repebble.com/billable-hours_9635215179174a4c8b465bcd) |
| <img src="simple_notes/store/screenshots/emery/1_list.png" width="150" alt="Simple Notes on Pebble Time 2"> | **[Simple Notes](simple_notes/)** | Voice notes on your wrist, with timeline pins and editing from the phone.<br>[Get it on the Pebble Appstore](https://apps.repebble.com/simple-notes_a34cb50e5ee0477abf0a4780) |
| <img src="home_remote/store/screenshots/emery_1_list.png" width="150" alt="Simple Home on Pebble Time 2"> | **[Simple Home](home_remote/)** | Control your Google Home lights, plugs and thermostats from your wrist.<br>[Get it on the Pebble Appstore](https://apps.repebble.com/c928514eeea042e1993abc04) |

Also by me, in its own repository:
[Google Health and Fitbit Air workout companion](https://github.com/ciabattarichri/Google-Health-Pebble-Companion),
an Android app and watchapp that show live workout data on the Pebble.

## Download

Install the apps from the Pebble Appstore, or get the `.pbw` files from the
[Releases](https://github.com/ciabattarichri/my_pebble_apps/releases) page.

## Build

Each folder is a standalone Pebble project. You need the
[Pebble SDK](https://developer.repebble.com/sdk/), version 4.44 or newer (needs
pebble-tool 5.1 or newer). Simple Notes doesn't build with older SDKs.

```sh
cd billable_hours        # or simple_notes, home_remote
pebble build
pebble install --emulator emery
```

## License

Copyright 2026 ciabattarichri. Released under the [Apache License 2.0](LICENSE).

These are independent apps, not affiliated with or endorsed by Core Devices, Google or Fitbit.
