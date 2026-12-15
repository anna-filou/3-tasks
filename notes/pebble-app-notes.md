# Making a Pebble app: what I learned

Notes from building and publishing **3 Tasks** for the Pebble Time 2, November 2026.

## My app at a glance

| | |
| --- | --- |
| Store page | https://apps.repebble.com/3-tasks_6c4070f4bcae4887863f6ac1 |
| Source code | https://github.com/anna-filou/3-tasks |
| Project folder | `~/Documents/GitHub/pebble-tasks` |
| Author / developer name | PET Projects |
| Watch | Pebble Time 2 (platform name `emery`, screen 200×228) |
| Docs | https://developer.repebble.com (add `.md` to any page for plain text) |

## The tools

- **Homebrew (`brew`)**: installs software on a Mac from the terminal.
- **Node**: runs JavaScript outside a browser. The Pebble build needs it.
- **uv**: installs Python tools, each in its own isolated space.
- **pebble-tool**: the `pebble` command. Installed with `uv tool install pebble-tool --python 3.13`.
- **Pebble SDK**: the libraries, compiler and emulator the command uses. A separate download, kept in `~/Library/Application Support/Pebble SDK`.
- Uninstall with `brew uninstall …` and `uv tool uninstall pebble-tool`, not by deleting files.

## Languages

- **C** runs on the watch. Works on every Pebble.
- **JavaScript** runs on the phone, inside the Pebble app (called PebbleKit JS). It handles settings and anything needing the phone.
- **Alloy** lets you write the watch side in JavaScript, but only on Pebble Time 2 and Round 2.
- 3 Tasks uses C on the watch and JavaScript on the phone.

## What is in a project

| File | Job |
| --- | --- |
| `package.json` | The app's identity card: name, author, version, unique ID, target watches, images, message names |
| `src/c/` | Watch code |
| `src/pkjs/` | Phone code |
| `resources/` | Images the app uses |
| `build/pebble-tasks.pbw` | The installable app. A zip under another name, like an APK on Android |

## Everyday commands

Run these from the project folder.

```bash
pebble build                       # compile
pebble install --emulator emery    # run in the emulator
pebble screenshot shot.png         # picture of the emulator screen
pebble emu-button click select     # press a button (back, up, select, down)
pebble install --cloudpebble       # send to my real watch
pebble wipe                        # reset the emulator if it sticks on the boot screen
```

## Making it look stock

- **Fonts**: system fonts come in fixed sizes and weights only (Gothic 14, 18, 24, 28, regular or bold). No thinner weight, no line-height setting.
- **Action bar**: the strip of icons beside the buttons. You can set its icons and colour, not its width (34 pixels on Pebble Time 2).
- **Launcher icon**: 25×25 PNG inside the app. Shown in grey shades for apps on colour watches.
- **Settings page**: built with **Clay**, Pebble's settings kit. It is an ordinary web page shown inside the phone app. Clay allows custom pieces (I have a multi-line text box) and a "custom function" for extra styling.

## How watch and phone work together

- They exchange small messages (AppMessage). Each message field needs a name listed under `messageKeys` in `package.json`.
- The watch can store data itself, so the app works with the phone out of range.
- Each app gets 128 KB of working memory on the Pebble Time 2. It belongs to that app alone, so unused memory helps nobody. 3 Tasks uses about a fifth.

## Getting it onto my watch

- Everything goes through the phone. The charging cable carries no data.
- In the Pebble phone app: **Devices** → three dots on the watch → **Dev Connection**.
- **CloudPebble route**: needs the same Pebble account on phone and Mac (`pebble login`). Works anywhere.
- **LAN route**: no account, same Wi-Fi, `pebble install --phone <IP>`. Anyone on that Wi-Fi could install apps, so use at home only.
- An app installed this way stays on the watch. It shows a grey placeholder picture in the phone app, because pictures come from the store.
- Turn Dev Connection off when done.

## Publishing to the store

Done on the Developer Dashboard: https://developer.repebble.com/dashboard

| Image | Size | Notes |
| --- | --- | --- |
| Screenshots | 200×228 for Pebble Time 2 | Up to 5, exact size, no watch frame. GIFs allowed |
| Small icon | 80×80 | Shown beside the app name |
| Large icon | 144×144 | Optional |
| Banner | 720×320 | Optional, top of the listing |

- **The first screenshot is the app's picture in lists.** Mine is a GIF.
- **One name**: the store's "App name" is also the name in the watch's launcher for anyone who installs from the store. `displayName` in `package.json` only names a sideloaded .pbw. Keep them the same. (This note used to say they were separate; it only looked true because both were "3 Tasks".)
- **Developer name**: set on the dashboard and editable there. The `pebble publish` command creates the account without asking for a name, and always publishes as public.
- **Visibility**: Listed (public), Unlisted (link only), Hidden.
- **Search** matches words in the name and the description. Names count for more. "todo" and "to-do" are different words to it.
- **Categories**: Daily, Tools & Utilities, Notifications, Remotes, Health & Fitness, Games.
- **A version number can never be reused.**

## Releasing an update

1. Raise `version` in `package.json` (for example 1.0.1).
2. `pebble build`
3. Dashboard → the app → **New Release** → upload the new `.pbw`.

## Keep in mind

- The store version and a test build from my Mac share one ID, so each replaces the other. They never sit side by side.
- Removing the app from the watch erases its tasks. Copy the list out of the settings page first.
