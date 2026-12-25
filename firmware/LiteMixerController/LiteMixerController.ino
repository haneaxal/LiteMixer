/*
  LiteMixer Controller - DIY USB MIDI controller for the LiteMixer volume mixer
  ---------------------------------------------------------------------------
  Target : ESP32-S3 (native USB), Arduino IDE, arduino-esp32 core 3.x
  Board  : "ESP32S3 Dev Module" (or your S3 board)
  Tools  : USB Mode = "USB-OTG (TinyUSB)"

  What it does
    - Potentiometers -> absolute Control Change (CC 20..23, MIDI channel 1).
      Oversampled + low-pass filtered + hysteresis, rate-limited to ~5 ms.
    - Mute buttons   -> Note On (vel 127) on press, Note Off on release
      (notes 36..39). LiteMixer toggles mute on Note On with velocity > 0.
    - Mute LEDs      <- feedback from LiteMixer: Note On vel 127 = muted,
      Note On vel 0 / Note Off = unmuted. CC 127/0 on the button note number
      is accepted too (in case the mute was learned as a CC).
    - Incoming CC for the pot controllers (volume feedback) is ignored,
      because plain potentiometers cannot move.

  LiteMixer does NOT support relative encoders, so everything sent here is
  absolute (0..127).
*/

#if ARDUINO_USB_MODE
#error "Set Tools > USB Mode to 'USB-OTG (TinyUSB)'. USB MIDI needs TinyUSB (native USB OTG)."
#endif

#include <Arduino.h>
#include "USB.h"
#include "USBMIDI.h"

// ============================================================================
//  USER CONFIGURATION
// ============================================================================

// MIDI channel used for everything (1..16, 1-based as in the USBMIDI API).
static const uint8_t MIDI_CHANNEL = 1;

// --- Potentiometers (use ADC1 pins on the S3: GPIO1..GPIO10) ---------------
static const uint8_t POT_PINS[] = {1, 2, 3, 4};
static const uint8_t POT_CCS[]  = {20, 21, 22, 23};

// --- Mute buttons (wired from pin to GND, internal pull-up) -----------------
static const uint8_t BTN_PINS[]  = {5, 6, 7, 8};
static const uint8_t BTN_NOTES[] = {36, 37, 38, 39};

// --- Mute LEDs (pin -> 330 ohm -> LED anode, LED cathode -> GND) ------------
// LED i belongs to button i (same note). Set LED_ACTIVE_HIGH false if you wire
// LEDs to 3.3V and sink current into the pin.
static const uint8_t LED_PINS[] = {9, 10, 11, 12};
static const bool    LED_ACTIVE_HIGH = true;

// --- Pot filtering -----------------------------------------------------------
static const uint8_t  POT_OVERSAMPLE     = 16;   // raw ADC reads averaged per scan
static const uint8_t  POT_EMA_SHIFT      = 2;    // EMA weight = 1/4 (bigger = smoother/slower)
static const uint16_t POT_HYSTERESIS     = 12;   // extra ADC counts past a 7-bit step edge
static const uint16_t POT_ADC_MIN        = 40;   // raw value treated as 0   (ESP32 ADC end non-linearity)
static const uint16_t POT_ADC_MAX        = 4050; // raw value treated as max
static const uint32_t POT_SCAN_INTERVAL_MS = 5;  // rate limit for pot scans / sends
static const bool     POT_INVERT         = false;// true if your pot is wired "backwards"

// --- Buttons -----------------------------------------------------------------
static const uint32_t BTN_DEBOUNCE_MS = 20;

// --- Startup -----------------------------------------------------------------
// Wait this long after USB start before sending initial pot positions, so the
// host has time to enumerate the device (messages sent earlier are lost).
static const uint32_t STARTUP_SEND_DELAY_MS = 1500;

// ============================================================================
//  END OF CONFIGURATION
// ============================================================================

static const uint8_t NUM_POTS = sizeof(POT_PINS) / sizeof(POT_PINS[0]);
static const uint8_t NUM_BTNS = sizeof(BTN_PINS) / sizeof(BTN_PINS[0]);
static const uint8_t NUM_LEDS = sizeof(LED_PINS) / sizeof(LED_PINS[0]);

static_assert(sizeof(POT_CCS) == sizeof(POT_PINS), "POT_PINS and POT_CCS must have the same length");
static_assert(sizeof(BTN_NOTES) == sizeof(BTN_PINS), "BTN_PINS and BTN_NOTES must have the same length");
static_assert(NUM_LEDS <= NUM_BTNS, "Each LED is tied to a button/note; need NUM_LEDS <= NUM_BTNS");

// USB MIDI device.
// NOTE: newer 3.x cores also offer a constructor USBMIDI MIDI("name") that sets
// the MIDI interface/port name. If your core has it, you may use:
//   USBMIDI MIDI("LiteMixer Controller");
// The default constructor below works on all 3.x versions; the device name is
// set via USB.productName() in setup().
USBMIDI MIDI;

// ---------------------------------------------------------------------------
//  State
// ---------------------------------------------------------------------------
struct PotState {
  uint32_t filtered;   // EMA-filtered ADC value, scaled by 2^POT_EMA_SHIFT
  bool     primed;     // EMA initialised
  int16_t  sent;       // last sent 7-bit value (-1 = never sent)
};

struct BtnState {
  bool     stable;      // debounced level (true = pressed)
  bool     lastRaw;     // last raw reading
  uint32_t changedAt;   // millis() of last raw change
};

static PotState pots[NUM_POTS];
static BtnState btns[NUM_BTNS];
static uint32_t lastPotScan = 0;
static uint32_t usbStartedAt = 0;

// ---------------------------------------------------------------------------
//  LEDs
// ---------------------------------------------------------------------------
static void setLed(uint8_t idx, bool on) {
  if (idx >= NUM_LEDS) return;
  digitalWrite(LED_PINS[idx], (on == LED_ACTIVE_HIGH) ? HIGH : LOW);
}

// Find the button/LED index that owns a given note number, or -1.
static int indexForNote(uint8_t note) {
  for (uint8_t i = 0; i < NUM_BTNS; i++) {
    if (BTN_NOTES[i] == note) return i;
  }
  return -1;
}

// ---------------------------------------------------------------------------
//  Potentiometers
// ---------------------------------------------------------------------------
static uint16_t readPotRaw(uint8_t pin) {
  uint32_t sum = 0;
  for (uint8_t s = 0; s < POT_OVERSAMPLE; s++) {
    sum += analogRead(pin);   // 12-bit: 0..4095
  }
  return (uint16_t)(sum / POT_OVERSAMPLE);
}

// Map a filtered raw ADC value (0..4095) to a 0..4095 "span" honoring the
// calibrated end points and optional inversion.
static uint16_t normalize(uint16_t raw) {
  if (raw <= POT_ADC_MIN) raw = POT_ADC_MIN;
  if (raw >= POT_ADC_MAX) raw = POT_ADC_MAX;
  uint32_t v = (uint32_t)(raw - POT_ADC_MIN) * 4095UL / (POT_ADC_MAX - POT_ADC_MIN);
  if (POT_INVERT) v = 4095 - v;
  return (uint16_t)v;
}

static void scanPots(bool allowSend) {
  for (uint8_t i = 0; i < NUM_POTS; i++) {
    uint16_t raw = readPotRaw(POT_PINS[i]);

    // Exponential moving average (fixed point).
    PotState &p = pots[i];
    if (!p.primed) {
      p.filtered = (uint32_t)raw << POT_EMA_SHIFT;
      p.primed = true;
    } else {
      p.filtered = p.filtered - (p.filtered >> POT_EMA_SHIFT) + raw;
    }
    uint16_t value12 = normalize((uint16_t)(p.filtered >> POT_EMA_SHIFT));

    // 4096 counts / 128 steps = 32 counts per 7-bit step.
    int16_t candidate = value12 >> 5;   // 0..127

    if (p.sent < 0) {
      // First value: send as soon as allowed.
      if (allowSend) {
        MIDI.controlChange(POT_CCS[i], (uint8_t)candidate, MIDI_CHANNEL);
        p.sent = candidate;
      }
      continue;
    }

    if (candidate == p.sent) continue;

    // Hysteresis / deadband: the filtered value must move beyond the edge of
    // the currently sent step by POT_HYSTERESIS counts before we accept a new
    // value. This stops a pot that sits on a step boundary from flickering.
    int32_t center   = (int32_t)p.sent * 32 + 16;          // middle of current step
    int32_t distance = (int32_t)value12 - center;
    if (distance < 0) distance = -distance;
    // (0 and 127 stay reachable: normalize() clamps the ends to 0 / 4095,
    //  which is always further than 16 + POT_HYSTERESIS from steps 1 / 126.)
    if (distance > (16 + (int32_t)POT_HYSTERESIS)) {
      if (allowSend) {
        MIDI.controlChange(POT_CCS[i], (uint8_t)candidate, MIDI_CHANNEL);
        p.sent = candidate;
      }
    }
  }
}

// ---------------------------------------------------------------------------
//  Buttons
// ---------------------------------------------------------------------------
static void scanButtons() {
  uint32_t now = millis();
  for (uint8_t i = 0; i < NUM_BTNS; i++) {
    bool raw = (digitalRead(BTN_PINS[i]) == LOW);   // pull-up: pressed = LOW
    BtnState &b = btns[i];

    if (raw != b.lastRaw) {
      b.lastRaw = raw;
      b.changedAt = now;
    }

    if (raw != b.stable && (now - b.changedAt) >= BTN_DEBOUNCE_MS) {
      b.stable = raw;
      if (b.stable) {
        MIDI.noteOn(BTN_NOTES[i], 127, MIDI_CHANNEL);   // LiteMixer toggles mute here
      } else {
        MIDI.noteOff(BTN_NOTES[i], 0, MIDI_CHANNEL);    // ignored by LiteMixer, harmless
      }
    }
  }
}

// ---------------------------------------------------------------------------
//  Incoming MIDI (feedback from LiteMixer)
// ---------------------------------------------------------------------------
// USB-MIDI 1.0 event packet: header = (cable << 4) | CIN, then 3 MIDI bytes.
// midiEventPacket_t fields in arduino-esp32 3.x: header, byte1, byte2, byte3.
static void handleIncomingMidi() {
  midiEventPacket_t pkt;
  while (MIDI.readPacket(&pkt)) {
    uint8_t status  = pkt.byte1 & 0xF0;
    uint8_t channel = (pkt.byte1 & 0x0F) + 1;   // to 1-based
    uint8_t data1   = pkt.byte2;
    uint8_t data2   = pkt.byte3;

    if (channel != MIDI_CHANNEL) continue;

    switch (status) {
      case 0x90: {   // Note On: vel > 0 = muted, vel 0 = unmuted
        int idx = indexForNote(data1);
        if (idx >= 0) setLed((uint8_t)idx, data2 > 0);
        break;
      }
      case 0x80: {   // Note Off = unmuted
        int idx = indexForNote(data1);
        if (idx >= 0) setLed((uint8_t)idx, false);
        break;
      }
      case 0xB0: {   // Control Change
        // Mute learned as CC on the button's number: >=64 = muted.
        int idx = indexForNote(data1);
        if (idx >= 0) {
          setLed((uint8_t)idx, data2 >= 64);
        }
        // CC on a pot number is volume feedback -> ignored (non-motorized pots).
        break;
      }
      default:
        // Pitch bend and everything else: ignored.
        break;
    }
  }
}

// ---------------------------------------------------------------------------
//  Setup / loop
// ---------------------------------------------------------------------------
void setup() {
  // ADC: 12-bit, full 0..~3.1 V range.
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  for (uint8_t i = 0; i < NUM_POTS; i++) {
    pinMode(POT_PINS[i], INPUT);
    pots[i] = {0, false, -1};
  }
  for (uint8_t i = 0; i < NUM_BTNS; i++) {
    pinMode(BTN_PINS[i], INPUT_PULLUP);
    bool pressed = (digitalRead(BTN_PINS[i]) == LOW);
    btns[i] = {pressed, pressed, 0};   // don't send a note for a button held at boot
  }
  for (uint8_t i = 0; i < NUM_LEDS; i++) {
    pinMode(LED_PINS[i], OUTPUT);
    setLed(i, false);
  }

  // Short LED self-test so you can see the wiring works.
  for (uint8_t i = 0; i < NUM_LEDS; i++) { setLed(i, true); delay(80); setLed(i, false); }

  // USB identity. The product name is what Windows normally shows as the
  // MIDI port name ("LiteMixer Controller").
  USB.productName("LiteMixer Controller");
  USB.manufacturerName("DIY");

  MIDI.begin();
  USB.begin();
  usbStartedAt = millis();
}

void loop() {
  uint32_t now = millis();

  handleIncomingMidi();
  scanButtons();

  if (now - lastPotScan >= POT_SCAN_INTERVAL_MS) {
    lastPotScan = now;
    // Keep filtering from boot, but hold back sends until the host is ready.
    bool allowSend = (now - usbStartedAt) >= STARTUP_SEND_DELAY_MS;
    scanPots(allowSend);
  }
}
