# LiteMixer theme format

`<Theme name>.litetheme` is plain text (UTF-8) with its PNGs next to it. `;` starts a comment. Unknown keys are ignored. Values outside the limits are pulled back **silently**, so check the limits here when something looks wrong.

```ini
[theme]
name = My Theme
author = LiteMixer
description = One line about it
format = 1
preview = preview.png           ; 320 x 160

[colors]                        ; RRGGBB, all eight
background = 141926
panels = 1C2438
accent = F7C65A                 ; selected things, also the tray icon
fills = E0A63A
text = F8EDD6
muted = C4B595
meter = 2BBFAF
warning = FFB347

[style]
surface = flat                  ; flat for picture themes (soft | sketch | flat)
corners = 0.4                   ; 0-3, roundness of parts without a picture
labels = upper                  ; upper | normal
section_colors = FFEFC4         ; heading colours, one or more
title_color = FFE09A
switch_on = E0A63A
glow = 19D8F0                   ; glow behind headings (optional)
glow_size = 4                   ; 1-20

window_shape = frame            ; cut the window to the shape of the art
frame_inner = 90, 38, 24, 38    ; top, right, bottom, left (0-400): the background exists only inside this box.
                                ; Put its edges under the solid middle of the pillars.
                                ; 0, 0, 0, 0 = no background at all (free-floating panels)
title_height = 104              ; 28-140, title area. Content starts at title_height + header + 16
title_align = left              ; left | center
title_x = 20                    ; 0-400
title_y = 80                    ; centre line of the title
back_x = 40                     ; 10-200, centre of the Back button
button_spacing = 42             ; 24-80
buttons_right = 23              ; 0-200, distance from the right edge
buttons_y = 80
side_margin = 76                ; 0-140, room for the pillars, including any overhang of the roof
side_top = 98                   ; 0-300, where the pillars start
side_bottom = 42                ; 0-200, and where they end, measured from the bottom
header = 0                      ; 0-160, extra scenery under the title area
footer = 112                    ; 0-160, room under the content
footer_behind = no              ; yes = the footer goes behind the pillar feet
min_height = 580                ; 0-800, so the frame is never squeezed

background_image = sky.png
background_image_console = wide.png   ; optional, for the wide Console
background_mode = tile          ; tile | stretch | cover
label_gap = 11                  ; 0-40, room between heading and card
card_gap = 8                    ; 0-40
strip_gap = 4                   ; 0-40, between Console strips
meter_thickness = 14            ; 2-40, List
meter_step = 12                 ; 4-40, one step of loudness
meter_thickness_console = 14    ; 3-40
meter_step_console = 12         ; 4-40
meter_frames = 4                ; 1-6 pictures side by side in the lit meter
meter_fps = 5                   ; 1-20

[fonts]
text = Segoe UI                 ; first installed font in the list is used
title = Constantia, Georgia
numbers = Segoe UI Semibold, Segoe UI
scale = 1                       ; 0.6-1.8
title_size = 12                 ; 8-28
label_size = 12                 ; 8-28
bold = yes

[particles]                     ; petals, sparks, dust (optional)
images = a.png, b.png           ; up to 6
area = frame                    ; frame | window (window = also over see-through parts)
count = 8                       ; 1-40
size = 12                       ; 2-60
speed = 20                      ; px per second, negative = upwards
drift = 6                       ; sideways
sway = 14                       ; 0-60
spin = yes
opacity = 80                    ; 0-100
content_opacity = 0             ; over the cards: 0, or very low
fade = path                     ; none | path | twinkle

[skin]
scale = 2                       ; pictures are drawn at half size, so make them 2x
card = card.png
card_slice = 53, 47, 53, 47     ; top, right, bottom, left (or one number): borders in PICTURE pixels that never stretch
card_outset = 11, 8, 11, 8      ; px the picture sticks out of the part, -40 to 80
card_mode = stretch             ; middle: stretch | tile
card_edges = tile               ; the four borders: stretch | tile (tile = whole repeats, for fretwork and knotwork)

[decorations]                   ; up to 40
sun = image:winged_sun.png, front-top-center, 0, 1, 66
;     picture, anchor, x, y, height, opacity 0-100, frames 1-12, own fps 0-20
fire = image:fire.png, front-bottom-fill, 16, -70, 100, 100, 12, 9
```

**Anchors**
- `back-top-left | back-top-right | back-bottom-left | back-bottom-right | back-center`: behind the content, only inside `frame_inner`.
- `front-top-left|center|right`, `front-bottom-left|center|right`: over everything, fixed to the window.
- `front-bottom-fill`: the picture side by side between the pillars (fire, waves).
- `title-left|center|right`, `footer-left|center|right|fill`: for normal windows.
- x and y go from -800 to 800. Height goes up to 600 for back and front ones, 200 for title and footer ones.
- **Only `front-*` decorations can be animated.** Their pictures sit side by side in one PNG.

**Limits:** PNG at most 2048 px per side and 4 MB. A fixed end of the header or footer is always less than half of the picture's width.

### Picture parts for `[skin]`

| Part | What | Notes |
|---|---|---|
| `card` | Panels | Its middle carries text: calm and fully opaque |
| `strip` | Console strip | Uses `card` if missing |
| `tile` | Theme cards on the Design page, 172 x 130 | Slim frame |
| `header`, `footer` | Scenery across the window | `_slice = 0, right, 0, left`, `_mode = tile`. With `window_shape = frame` the header starts at y = 0 and IS the title area |
| `side_left`, `side_right` | Pillars | `_slice = top, 0, bottom, 0`, `_mode = tile` |
| `title_mixer`, `title_settings` | Your own lettering | Natural size, up to about 30 px high |
| `btn_close`, `btn_settings`, `btn_back`, `btn_console`, `btn_list` | Title buttons, each also with `_hot` (mouse on it) | Natural size, may be larger than their cell |
| `button`, `button_hot`, `button_pressed` | Buttons | Must work at 32 x 32. Pressed = muted |
| `section` | Plaque behind headings | Use `_outset`; left outset under about 18 |
| `tabs` | Plate behind the whole Settings tab row | 40 high |
| `tab` | The active tab | About 80 x 40 |
| `plate` | Plate behind the last lines of General | About 95 high |
| `note` | Plate behind the message line on Design | 30 high; uses `plate` if missing |
| `field`, `selected`, `hover` | Input boxes, chosen row, row under the mouse | |
| `separator` | Line between rows | |
| `track`, `fill` | Slider and its filled part | Also turned upright: the left end becomes the bottom |
| `knob`, `fader` | Handles in List and Console | Natural size |
| `switch_on`, `switch_off` | 46 x 26 | |
| `radio_on`, `radio_off` | List dots | |
| `meter_bar`, `meter_bar_off` | One long meter picture, uncovered from the left | The lit one may hold several frames side by side |
| `meter_bar_v`, `meter_bar_v_off` | The same, upright, for the Console | Uncovered from the bottom, about 190 long |
| `meter_off`, `meter_low`, `meter_mid`, `meter_high` | Single meter steps, instead of bars | |
| `icon_speaker(_off)`, `icon_mic(_off)`, `icon_gear`, `icon_close`, `icon_back`, `icon_console`, `icon_list` | Small icons, optional | Bold simple shapes |

### Hand-drawn themes without pictures (like Kid Drawing)
`surface = sketch`, `fill = crayon`, `knob = ball`, `switch_knob = ball | smiley`, `selection = circle`, `paper = plain | ruled | grid`, `ink = RRGGBB`, `ink_width = 0.5-4`, `wobble = 0-3`, `highlight = RRGGBB`. Decorations can be `doodle:sun`, with an optional colour: `doodle:star:F4A31D`. Doodles: sun, cloud, rainbow, grass, star, heart, flower, house, tree, pin.
