# 3 Tasks

[![Get it on the Pebble App Store](https://img.shields.io/badge/Get_it_on-Pebble_App_Store-55AAFF)](https://apps.repebble.com/3-tasks_6c4070f4bcae4887863f6ac1)

Focus on your top tasks. A Pebble Time 2 app that shows three tasks at a time,
one beside each button.

![The three steps: your top three, press to complete, the next task moves in](design/banner-720x320-labelled.png)

## How it works

- Write a plain-text todo list on your phone, in the app's settings: one task
  per line.
- The watch shows the first three. Each sits beside one of the right-hand
  buttons.
- Press a task's button, then press again to confirm. The task disappears and
  the next one in line takes its place.
- It keeps working when your phone is out of range. Completed tasks are
  reported to the phone when it reconnects.

The watch holds up to 100 tasks at a time. Any extra stay on the phone and are
sent when the watch has room.

## Design

Black and white, built to look and feel like a stock Pebble app: system fonts,
the standard action bar, and a settings page made with
[Clay](https://github.com/pebble-dev/clay).

![A task being completed](screenshots/emery_0_complete.gif)

## Building

You need the [Pebble SDK](https://developer.repebble.com).

```sh
pebble package install @rebble/clay   # once, to fetch the settings library
pebble build
pebble install --emulator emery       # run in the emulator
pebble install --cloudpebble          # or send to your own watch
```

The app is built for Pebble Time 2 (`emery`) only.

## Project layout

```
src/c/pebble-tasks.c     the watch app
src/pkjs/index.js        phone side: stores the list and syncs with the watch
src/pkjs/config.js       the settings page
src/pkjs/textarea.js     multi-line text box for the settings page
src/pkjs/page-style.js   settings page: button colours, full-width items
resources/images/        launcher icon and action bar icons
design/                  store icons and banner
screenshots/             store screenshots
notes/                   preferences and reference notes
```

## Credits

- Inspired by 3 Things by Barnaby Fredric.
- The tick and cross in the action bar are Pebble's own system icons.

## Licence

MIT. See [LICENSE](LICENSE).
