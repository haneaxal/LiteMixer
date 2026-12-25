# How LiteMixer works

A tiny Windows mixer that lives in the tray. It's plain C++ using Windows' built-in libraries, with no frameworks and no DLLs to ship.

## The files

| File | What it does |
|---|---|
| `src/main.cpp` | **Start here.** Program start-up (`wWinMain`) and `WndProc`, which receives every Windows message: mouse, keys, timers, tray clicks. |
| `src/app.h` | The shared header. Lists every type, global and function, and which file each lives in. |
| `src/app.cpp` | Tray icon, global shortcut, showing and hiding the window. |
| `src/window.cpp` | UI state, drawing the window, sizing and placing it. |
| `src/input.cpp` | What each click and drag does (`OnClick`), the right-click MIDI menu, and the 30 fps timer. |
| `src/view_mixer.cpp` | The mixer page: **List** layout (rows) and **Console** layout (vertical faders). |
| `src/view_settings.cpp` | Settings page: **General** and **Audio** tabs. |
| `src/view_design.cpp` | Settings page: **Design** tab (theme cards, Import/Export, presets, colour wheel, hex field). |
| `src/theme.cpp` | Themes: reads `.litetheme` files, switches theme, import / export / remove. |
| `src/style.cpp` | Drawing in a theme's style: pencil lines, crayon fills, marker circles, doodles, flat panels. |
| `themes/<id>/` | The built-in themes: one folder each, with `theme.litetheme` and its pictures. All of it is compiled into the exe. |
| `res/make_themes_rc.cmd` | Lists every file in `themes/` for the compiler. `build.cmd` runs it. |
| `src/widgets.cpp` | Reusable pieces: card, slider, fader, mute button, switch, meter… |
| `src/draw.cpp` | Fonts and low-level drawing: rounded shapes, soft shadows, text, icons. |
| `src/palette.cpp` | The 8 editable colours, the presets, and the colours derived from them. |
| `src/audio.cpp` | Windows Core Audio: devices, per-app volume, switching the default device. |
| `src/midi.cpp` | MIDI controller: open devices, learn, react to faders/buttons, send feedback. |
| `src/settings.cpp` | Load and save `%APPDATA%\LiteMixer\settings.ini`, plus "Start with Windows". |
| `build.cmd` | Builds `LiteMixer.exe`. |
| `firmware/` | Starter code for the ESP32 controller. |

## The main ideas

**1. One window, drawn by hand.**
There are no Windows buttons or controls. Every frame is painted with GDI+ (Windows' 2D drawing library), so the app can look exactly as designed.

**2. Hits.**
While drawing, each clickable thing records its rectangle with `AddHit(x, y, w, h, kind)`. When you click, `HitAt(x, y)` finds what is under the mouse, and `OnClick` in `input.cpp` has one `case` per kind (`H_MUTE`, `H_SLIDER`, `H_TAB` …).

**3. Measure, then draw.**
Every drawing function takes `Graphics* g`. When `g` is `nullptr` nothing is painted, but sizes and hits are still calculated. That's how the window knows how tall to be before drawing (`Relayout` in `window.cpp`). It's also why the settings cards run their contents twice (`CardOf`).

**4. Draw once, then only the meters.**
The whole window is drawn into an off-screen picture (the *cache*) and only redrawn when something changes. Level meters move 30 times a second, so they're painted separately on top (`PaintMeters`). That's why CPU use is near zero.

**5. Sleep when hidden.**
When the window hides, all audio objects and the cache are freed and Windows is asked to trim memory. That's about 2.6 MB in the tray.

**6. Channels.**
A `Channel` is one strip: `"out"` (Master), `"in"` (Microphone), or `"app:<exe name>"` (one program). That key is also what MIDI mappings are saved under.

**7. Colours.**
The user edits 8 colours, and only in the Soft theme (`ColorsEditable()`); every other theme always uses its own. `ApplyPalette()` derives every shadow, border and knob colour from them, which is why one change recolours the whole app.

**8. Themes.**
A theme (`T`, in `theme.cpp`) picks the *surface* style — `soft` (the original shadows), `sketch` (hand-drawn) or `flat` — plus fonts, knob/switch shapes, paper and decorations. Widgets ask `Soft()` / `Sketch()` / `Flat()` and call the `Style…` functions in `style.cpp`. `Raised()` and `Inset()` already hand off to `StyleBox()`, so most of the UI follows the theme automatically. Themes can also replace any part with a picture (`[skin]`, drawn by `DrawNine`), and can cut the window to the shape of their frame (`window_shape = frame`, `ComposeFrame` in `window.cpp`). The full format is in `docs/THEME-FORMAT.md`.

**9. Built-in themes.**
Pictures of a built-in theme are read straight out of the exe (`BuiltinFile` + `BytesStream` in `theme.cpp`), so nothing is unpacked to disk, and only the theme in use takes memory. To add one: put it in `themes/<id>/`, add `<id>` to `BUILTIN` in `theme.cpp`, and build.

## What happens when…

| You do this | The code path |
|---|---|
| Press the shortcut | `WndProc` `WM_HOTKEY` → `Toggle()` → `ShowMixer()` → `Refresh()` (audio) → `Relayout()` → `WM_PAINT` |
| Drag a slider | `WM_LBUTTONDOWN` → `OnClick` `H_SLIDER` → `DragTo()` → `Channel::SetVol()` → `Redraw()` |
| Move a MIDI fader | `MidiProc` (MIDI thread) → posts `WM_APP_MIDI` → `OnMidi()` → `SetVol()` |
| Pick a colour | `OnClick` `H_WHEEL` → `DragTo()` → `SetSelColor()` → `ApplyPalette()`; on release → `CommitPalette()` (save + icon) |
| Pick a theme | Design tab → `OnClick` `H_THEME` → `UseTheme()` (colours + fonts) → `MakeFonts()` → `CommitPalette()` (saves) |
| Import a theme | `H_IMPORTTHEME` → `ImportThemeDialog()` → `ImportTheme()` copies it to `%APPDATA%\LiteMixer\themes\` and switches |
| Change output device | Audio tab → `OnClick` `H_DEVPICK` → `SetDefaultDev()` → `RefreshAndLayout()` |

## Building

Quit LiteMixer from the tray first (a running exe can't be overwritten), then run:

```powershell
cmd /c "$PWD\build.cmd"
```

To render a screen to an image without opening the window (handy after a design change):

```powershell
.\LiteMixer.exe --snapshot "$PWD\preview.png" console
```

The views are `list`, `console`, `general`, `audio`, `design` and `dark`.
