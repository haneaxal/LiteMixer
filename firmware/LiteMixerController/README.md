# LiteMixer Controller (ESP32-S3 USB MIDI)

DIY USB MIDI controller for the LiteMixer volume mixer: 4 pots (volume), 4 mute
buttons, 4 mute LEDs driven by LiteMixer's feedback. Firmware: `LiteMixerController.ino`.

## Wiring (defaults, change the arrays at the top of the sketch)

| Part           | Pin(s)            | Wiring                                                        |
|----------------|-------------------|---------------------------------------------------------------|
| Pot 1..4       | GPIO 1, 2, 3, 4   | Outer legs to **3.3V** and **GND**, wiper to the GPIO (ADC1)   |
| Mute button 1..4 | GPIO 5, 6, 7, 8 | One side to the GPIO, other side to **GND** (internal pull-up) |
| Mute LED 1..4  | GPIO 9, 10, 11, 12 | GPIO -> **330 Ω** -> LED anode, LED cathode -> **GND**       |

- Use 10 kΩ linear (B) pots. Never feed pots from 5V: the ADC is 3.3V max.
- Keep pots on ADC1 pins (GPIO 1-10 on the S3).
- Avoid GPIO 0, 3 (strapping on some boards*), 19/20 (USB D-/D+), 45, 46.
  *GPIO 3 is a JTAG strapping pin; it is fine as an analog input on most boards. Move it if your board misbehaves at boot.

## Arduino IDE settings

- Core: **arduino-esp32 3.x** (Boards Manager: "esp32 by Espressif Systems").
- Board: **ESP32S3 Dev Module** (or your specific S3 board).
- **USB Mode: "USB-OTG (TinyUSB)"** (the sketch refuses to compile otherwise).
- USB CDC On Boot: Disabled (recommended; keeps the device a pure MIDI device).
- Upload Mode: "UART0 / Hardware CDC" works; if the native port disappears after
  flashing MIDI firmware, hold **BOOT**, tap **RESET**, release BOOT, then upload.

## Binding in LiteMixer

1. Plug the board into the PC via the **native USB** port. It appears as
   **"LiteMixer Controller"**.
2. LiteMixer: **Settings → MIDI controller** → pick "LiteMixer Controller" as the
   **input** and also as the **feedback output**.
3. In the mixer, right-click a channel → **"Learn fader / knob"** → move the pot.
4. Right-click a channel → **"Learn button (mute)"** → press the button.
5. Toggle mute in LiteMixer or with the button: the matching LED follows.

## MIDI messages (channel 1)

| Control       | Direction       | Message                                      |
|---------------|-----------------|----------------------------------------------|
| Pot 1..4      | Controller → PC | CC 20..23, value 0-127 (absolute)            |
| Button 1..4   | Controller → PC | Note On 36..39 vel 127 on press (toggles mute); Note Off on release |
| Mute LED 1..4 | PC → Controller | Note On 36..39 vel 127 = muted, vel 0 / Note Off = unmuted (CC 36..39 ≥64 / <64 also accepted) |
| Volume feedback | PC → Controller | CC 20..23 – ignored (pots are not motorized) |

Pots are oversampled, low-pass filtered and use hysteresis, and are sent at most
every 5 ms. Buttons are debounced (20 ms). Relative encoders are not used because
LiteMixer only understands absolute values.

## Notes

- Use the S3's **native USB** port (often labelled "USB"/"OTG"), **not** the
  UART bridge port ("COM"/"UART", CH340/CP210x). Only the native port can be a MIDI device.
- The **original ESP32** (non-S2/S3) has no native USB and **cannot** do USB MIDI.
  ESP32-S2 works with the same core API (single-core, fewer pins).
- **Bluetooth MIDI** isn't natively supported for apps like LiteMixer on Windows
  yet (WinMM ports only), so use USB.
- If the port name shows as something else (e.g. "TinyUSB MIDI"), see the comment at
  the `USBMIDI MIDI;` line in the sketch; Windows may also cache old names — remove
  the device in Device Manager and replug.
