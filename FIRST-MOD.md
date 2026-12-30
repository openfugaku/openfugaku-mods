# Make your first mod

This guide adds a picture to the camera's screen, with a menu row that turns it
off. You run it in the emulator first, so nothing touches your camera until you
choose to. It uses the X-E2S; the X70, X-E2 and X100T work the same way, with
their own ID in each command.

Before you start, follow [Build](README.md#build) and
[Test in the emulator](README.md#test-in-the-emulator) once for your camera.

## 1. Copy the example

```sh
cp -r examples/smile-mark decomp/mods/smile-mark
```

A mod is a directory in `decomp/mods/`. This one has four files:

| File | What it is |
| --- | --- |
| `mod.json` | The mod's name and one line about it |
| `smile_mark.c` | The code |
| `assets/smile.png` | The picture: 36 by 36 pixels, transparent around the edge |
| `assets.json` | Tells the build to turn the picture into something the camera can draw |

## 2. Add it to the build

Open `decomp/mods/fujimod.json`. Its first list, `mods`, near the top of the
file, names the mods in every build. Add yours on the line after `"fujimod"`:

```json
    "fujimod",
    "smile-mark",
```

## 3. Build it and look at it

```sh
mise run build xe2s-111
mise run boot xe2s-111 --picture screen.png
```

Open `screen.png`. It is the camera's shooting screen, with a smile at the top
left. If the build leaves your mod out, it prints the mod's name and the reason.

## 4. Change it

Draw your own `assets/smile.png` and repeat step 3. To move the picture, change
this line in `smile_mark.c`. The screen is 720 pixels wide and 480 high, and the
two numbers are the picture's left and top edges:

```c
x70_osd_asset(40, 90, &smile_mark_assets[SMILE_MARK_SMILE], 0, 0);
```

## How the code works

`smile_mark.c` has four parts, and most mods have the same ones:

- **The setting** is an ordinary variable. `FM_CHOICE_SETTING` saves it on the
  SD card, in `FUJIMOD/SETTINGS.JSN`, and reads it back at the next start.
- **The menu row.** `FM_ACTION` describes a row and its choices.
  `FM_MENU_ATTACH` puts it on the FUJIMOD page, and `ORDER` sets its place there.
- **The drawing.** The camera calls `draw` each time it draws its screen, after
  its own icons.
- **The start.** `FM_ON(FM_BootScreenOn, start)` runs `start` once, when the
  screen comes on. A mod reacts to events like this one; it does not wait in a
  loop.

You never name an address in the camera's firmware. The headers name what the
camera can do, and the build finds it in each camera.

## 5. Make it yours

Rename the directory, the `name` in `mod.json`, the `prefix` in `assets.json`
and the names in the C file, so that yours can live beside this one. Then look
at a mod that does something close to your idea:

| To do this | Read |
| --- | --- |
| Draw over live view | `decomp/mods/framing-guideline/` |
| Change how a photo looks | `decomp/mods/film-grain/` |
| Change what a button does | `decomp/mods/controls/` |
| Add a page of settings | `decomp/mods/date-stamp/` |
| Test a mod by pressing the camera's buttons | `decomp/mods/menu-animations/walkthroughs/` |

## 6. Try it on your camera

Read [fujimod.com/safety](https://fujimod.com/safety) first. The release's own
`README.md`, in `out/firmware/xe2s-111/release`, says how to put it on an SD
card and start it. Take the SD card out and the camera starts as it always did.
