# LiteMixer

**A tiny volume mixer for Windows with a separate slider for every app, and themes that change the whole look.**

LiteMixer waits in the tray and pops up when you press a shortcut. It is written in plain C++ with no frameworks, and uses about 3 MB of memory while it waits.

Made by **Hane Axal**

![LiteMixer in all eight themes](docs/images/themes.png)

## What it does

- **One slider per app**, plus your main volume and microphone
- **Live level meters** and a mute button for every channel
- **Two layouts:** a compact List, or a Console with vertical faders
- **Pops up with a shortcut** (Ctrl + Alt + M, and you can change it)
- **Switches your output and input device** in the settings
- **Eight built-in themes**, and you can import your own
- **Works with MIDI controllers**, so you can use real knobs and faders

## Install

1. Download **[LiteMixer-Setup.exe](https://github.com/haneaxal/LiteMixer/raw/download/LiteMixer-Setup.exe)** (version 1.4, 19 MB).
2. Open it, choose where to install, and click Install. You don't need admin rights.
3. Press **Ctrl + Alt + M**, or click the LiteMixer icon next to the clock.

Windows may show a blue "Windows protected your PC" box, because the app isn't code-signed. If you want to continue, click **More info**, then **Run anyway**.

Made for Windows 10 and 11 (64-bit).

## How to use it

| To do this | Do this |
|---|---|
| Open or hide the mixer | Ctrl + Alt + M, or click the tray icon |
| Change a volume | Drag the slider, or use the mouse wheel over it |
| Mute something | Click its speaker button |
| Switch between List and Console | Click the icon left of the gear |
| Change the theme | Gear > Design |
| Change the output or input device | Gear > Audio |
| Change the shortcut | Gear > General |
| Connect a knob or fader | Right-click a channel (needs a MIDI controller) |

<img src="docs/images/settings-general.png" width="320" alt="The General settings">

## Themes

### Viking
A woven knot with a dragon and a snake, burning parchment, and flames as level meters.

<img src="docs/images/viking-console.png" width="760" alt="Viking theme, Console layout">

### Egyptian
A temple gate at nightfall, with cobra columns, a winged sun and scarab sliders.

<img src="docs/images/egyptian-console.png" width="760" alt="Egyptian theme, Console layout">

### Red Pillars
A Chinese palace hall with golden dragons around red pillars.

<img src="docs/images/red-pillars-console.png" width="760" alt="Red Pillars theme, Console layout">

### Cyberpunk
A hologram floating above a projector.

<img src="docs/images/cyberpunk-console.png" width="760" alt="Cyberpunk theme, Console layout">

### Japanese Night
A lacquer gate with cherry blossom under the moon.

<img src="docs/images/japanese-night-console.png" width="760" alt="Japanese Night theme, Console layout">

### Japanese Morning
Gold leaf, ivory silk and a blossom branch in the morning light.

<img src="docs/images/japanese-morning-console.png" width="760" alt="Japanese Morning theme, Console layout">

### Soft
The standard look, and the only theme where you can change every colour.

<img src="docs/images/soft-console.png" width="640" alt="Soft theme, Console layout">

### Kid drawing
Pencil and crayons on notebook paper.

<img src="docs/images/kid-drawing-console.png" width="640" alt="Kid drawing theme, Console layout">

### Make your own

A theme is a text file with pictures next to it. Load it with **Gear > Design > Import theme**. Every setting is explained in the [theme format guide](docs/THEME-FORMAT.md).

## How it works

- **Sound:** LiteMixer uses Windows' own audio system (Core Audio) to list the apps that play sound and set the volume of each one. It doesn't record anything or change the sound itself.
- **Drawing:** the window is drawn once and kept as a picture. After that only the moving parts, such as the level meters, are painted again.
- **Sleeping:** when the mixer is hidden, it frees its pictures and audio objects.
- **Themes:** the built-in themes are stored inside the program. Only the theme in use is loaded.
- **Settings:** these are kept in a small text file at `%APPDATA%\LiteMixer\settings.ini`.

The code is explained in [ARCHITECTURE.md](ARCHITECTURE.md).

## Build it yourself

You need Visual Studio with the C++ desktop tools and the Windows SDK. In PowerShell, in the project folder:

```powershell
cmd /c "$PWD\build.cmd"
```

This makes `LiteMixer.exe` and the installer `dist\LiteMixer-Setup.exe`.

## DIY controller

The [firmware](firmware/LiteMixerController) folder has starter code for a controller with knobs and mute buttons, based on an ESP32-S3. It hasn't been tested on real hardware yet.
