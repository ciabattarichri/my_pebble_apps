# Simple Home

![Simple Home](store/banner_720x320.png)

A fast, minimal remote for the lights, smart plugs and thermostats you already have in Google Home.

<img src="store/screenshots/emery_1_list.png" width="200" alt="Device list"> <img src="store/screenshots/emery_3_thermostat.png" width="200" alt="Thermostat"> <img src="store/screenshots/emery_4_actions.png" width="200" alt="Device actions">

[Get it on the Pebble Appstore](https://apps.repebble.com/c928514eeea042e1993abc04)

## Requirements

Simple Home does not talk to Google by itself. It needs:

- the Pebble app with plugins enabled (a preview feature at the time of writing);
- the [Google Home plugin](https://github.com/coredevices/pebble-apps/tree/main/googlehome) by
  Core Devices, signed in to your Google account;
- your permission for Simple Home to use the plugin, when the Pebble app asks.

Sign-in and device control are handled by the plugin. Thanks to Core Devices for making it.

## Features

- One click on SELECT turns a light or plug on or off.
- Dimmable lights: long-press SELECT, then *Brightness*, to change it in 5% steps.
- Thermostats: change the target temperature in 0.5° steps.
- Your own rooms and folders, or imported from Google Home, in the order you want.
- "All on / All off" for a whole room.
- Hide the devices you never use.
- Opens with the last known devices, then refreshes.
- Touch only scrolls the list, so an accidental tap never switches anything.

It shows up to 32 devices. Platforms: basalt, chalk, diorite, emery, flint, gabbro.

## Code

| File | Contents |
|---|---|
| `src/c/main.c` | Watch app |
| `src/c/touch_input.c/.h` | Touch scrolling |
| `src/pkjs/index.js` | Phone side: talks to the plugin, stores rooms and order |
| `config/config.html` | **Source** of the settings page |
| `src/pkjs/config_page.js` | **Generated** from `config.html` by `python3 tools/embed_config.py` |
| `store/` | Store texts, logo, banner and screenshots |

## Build

```sh
pebble build
pebble install --emulator emery
```

In the emulator there is no plugin, so the app shows sample devices.

## License

[Apache License 2.0](../LICENSE)

Simple Home is an independent app. It is not affiliated with or endorsed by Google.
Google Home is a trademark of Google LLC.
