// =============================================================================
//  view_mixer.cpp — the mixer page, in its two layouts
// =============================================================================
//  List layout     cards of rows; each row = icon, name, mute, horizontal slider, meter
//  Console layout  side-by-side strips; each strip = icon, name, value,
//                  vertical fader + meter, mute button at the bottom
//
//  Both show "MASTER" (output + microphone) first, then "APPS".
//  Right-click on any row/strip opens the MIDI learn menu (see input.cpp).
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// List layout
// -----------------------------------------------------------------------------
// One 72px row:
//   [icon] Name ................ [MIDI] [mute]
//          ======o----------------       75%
//          ▮▮▮▮▮▮▮▯▯▯▯▯▯▯ (meter)
static void ListRow(Graphics* g, Channel& c, float x, float ry, float w, float hr) {
    AddHit(x, ry, w, hr, H_ROW, 0, c.key);
    bool learning = gLearnKey == c.key;
    ChannelIcon(g, c, x + Px(16), ry + Px(12), Px(26));
    float btn = Px(32), bx = x + w - Px(16) - btn;
    float chip = MidiChip(g, c.key, bx - Px(8), ry + Px(12) + FH(fName) / 2);
    Text(g, learning ? LearnHint() : c.name, fName, learning ? C_ACCENT : C_TEXT, x + Px(56), ry + Px(12),
         bx - Px(12) - chip - (x + Px(56)));
    MuteBtn(g, &c, bx, ry + Px(8), btn);
    float sx = x + Px(56), sw = w - Px(56) - Px(72);
    Slider(g, &c, sx, ry + Px(38), sw, Px(22));
    ValueText(g, &c, x + w - Px(18), ry + Px(49));
    Meter(g, &c, sx, ry + Px(62), sw, Px(T.meterH));          // themes may make the meter thicker
    LearnOutline(g, c.key, RectF(x + Px(3), ry + Px(3), w - Px(6), hr - Px(6)));
}
// A card holding several rows, or a "Nothing is playing" message.
static float RowsCard(Graphics* g, std::vector<Channel*> chans, float x, float y, float w) {
    if (chans.empty()) {
        float h = Px(64);
        Card(g, x, y, w, h);
        Text(g, L"Nothing is playing right now", fSub, C_MUTED, x + w / 2, y + h / 2 - FH(fSub) / 2, w - Px(32), false, true);
        return y + h;
    }
    float hr = Px(68 + T.meterH), h = hr * chans.size();       // 72 with the normal 4px meter
    Card(g, x, y, w, h);
    for (size_t i = 0; i < chans.size(); i++) {
        if (i) Sep(g, x, y + i * hr, w);
        ListRow(g, *chans[i], x, y + i * hr, w, hr);
    }
    return y + h;
}
float DrawList(Graphics* g, float x, float y, float w) {
    y = Section(g, L"MASTER", x, y);
    y = RowsCard(g, { &A.out, &A.in }, x, y, w) + Px(20 + T.cardGap);
    y = Section(g, L"APPS", x, y);
    std::vector<Channel*> apps; for (auto& a : A.apps) apps.push_back(&a);
    return RowsCard(g, apps, x, y, w);
}

// -----------------------------------------------------------------------------
// Console layout (vertical faders)
// -----------------------------------------------------------------------------
static const float STRIP_H = 400, STRIP_GAP = 12;   // design pixels
static float StripW() { return 79 + T.meterV; }       // 86 with the normal 7px meter

// One channel strip, top to bottom: icon, name, MIDI/LEARN chip, value,
// fader + meter side by side, mute button.
static void Strip(Graphics* g, Channel& c, float x, float y, float w, float h) {
    AddHit(x, y, w, h, H_ROW, 0, c.key);
    if (g && Skin(L"strip")) DrawNine(*g, L"strip", RectF(x, y, w, h));     // themes may give strips their own picture
    else Card(g, x, y, w, h);
    bool learning = gLearnKey == c.key;
    float is = Px(28);
    ChannelIcon(g, c, x + (w - is) / 2, y + Px(14), is);
    Text(g, c.name, fSub, learning ? C_ACCENT : C_TEXT, x + w / 2, y + Px(50), w - Px(12), false, true);
    float cy = y + Px(80);
    if (learning) { float cw = Chip(nullptr, L"LEARN", 0, 0); Chip(g, L"LEARN", x + (w - cw) / 2, cy); }
    else if (HasMidi(c.key)) { float cw = Chip(nullptr, L"MIDI", 0, 0); Chip(g, L"MIDI", x + (w - cw) / 2, cy); }
    if (g) Text(g, ValueStr(&c), fVal, c.mute ? C_MUTED : C_TEXT, x + w / 2, y + Px(98), w, false, true);
    float fy0 = y + Px(124), fy1 = y + h - Px(68);      // fader area
    SliderV(g, &c, x + Px(8), fy0, w - Px(27 + T.meterV), fy1 - fy0);
    MeterV(g, &c, x + w - Px(15 + T.meterV), fy0 + Px(9), Px(T.meterV), fy1 - fy0 - Px(18));
    MuteBtn(g, &c, x + (w - Px(38)) / 2, y + h - Px(54), Px(38));
    LearnOutline(g, c.key, RectF(x + Px(2), y + Px(2), w - Px(4), h - Px(4)));
}
// Draws all strips left to right. Returns the bottom-right corner of the content,
// which tells the window how wide it needs to be.
PointF DrawConsole(Graphics* g, float x, float y) {
    float sw = Px(StripW()), sh = Px(STRIP_H), gap = Px(STRIP_GAP + T.stripGap);
    Section(g, L"MASTER", x, y);
    float sy = y + Px(24 + T.labelGap), cx = x;
    Strip(g, A.out, cx, sy, sw, sh); cx += sw + gap;
    Strip(g, A.in, cx, sy, sw, sh); cx += sw + Px(28 + T.stripGap);     // wider gap before the apps
    Section(g, L"APPS", cx, y);
    if (A.apps.empty()) {
        float ew = Px(170);
        Card(g, cx, sy, ew, sh);
        Text(g, L"Nothing is playing", fSub, C_MUTED, cx + ew / 2, sy + sh / 2 - FH(fSub) / 2, ew - Px(16), false, true);
        cx += ew;
    } else {
        for (auto& a : A.apps) { Strip(g, a, cx, sy, sw, sh); cx += sw + gap; }
        cx -= gap;
    }
    return PointF(cx, sy + sh);
}
