// =============================================================================
//  style.cpp — drawing in the current theme's style
// =============================================================================
//  The original "soft" (neumorphic) look lives in draw.cpp / widgets.cpp.
//  This file adds the other two surface styles a theme can choose:
//
//    sketch  hand-drawn: wobbly double pencil lines, crayon scribble fills,
//            marker circles, coloured balls, smiley switches, doodles
//            (the "Kid drawing" theme)
//    flat    plain fills and 1px lines, no shadows
//
//  Hand-drawn lines must not jump around every time the window repaints, so
//  their "randomness" comes from a hash of their position: the same line is
//  always drawn the same way.
//
//  Contents
//    1. Helpers (pseudo-random, colours)
//    2. Sketch primitives: line, box, rounded shape, marker circle, crayon, ball
//    3. Doodles (sun, cloud, rainbow, star, heart, flower, grass, house, tree, pin)
//    4. Styled widget parts (boxes, tracks, knobs, switches, meters, swatches)
//    5. Window background, decorations, theme thumbnails
// =============================================================================
#include "app.h"

// -----------------------------------------------------------------------------
// 1. Helpers
// -----------------------------------------------------------------------------
// Stable pseudo-random number in -1..1 for the given integers.
static float Hash(int a, int b, int c) {
    unsigned h = (unsigned)a * 374761393u + (unsigned)b * 668265263u + (unsigned)c * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16;
    return (h & 0xFFFF) / 32767.5f - 1.f;
}
static Color WithA(Color c, BYTE a) { return Color(a, c.GetR(), c.GetG(), c.GetB()); }
static const Color BLACK(255, 0, 0, 0);

Color Ink(BYTE a) { Color k = T.hasInk ? RGBc(T.ink) : C_TEXT; return WithA(k, a); }
Color Highlight() { return T.hasHighlight ? RGBc(T.highlight) : C_ACTIVE; }
static float InkW() { return std::max(1.f, Px(T.inkWidth)); }
static int Seed(RectF r) { return (int)(r.X * 3) + (int)(r.Y * 7) * 31 + (int)r.Width * 17; }

// -----------------------------------------------------------------------------
// 2. Sketch primitives
// -----------------------------------------------------------------------------
// A pencil line: slightly curved, a little shaky, overshooting its ends.
void SketchLine(Graphics& g, PointF a, PointF b, Color c, float w, int salt) {
    float dx = b.X - a.X, dy = b.Y - a.Y, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.5f) return;
    float ux = dx / len, uy = dy / len, nx = -uy, ny = ux;
    int seed = (int)a.X * 7 + (int)a.Y * 13 + (int)b.X * 3 + (int)b.Y * 5 + salt * 101;
    float amp = std::min(Px(1.1f) * T.wobble, len * 0.04f);
    float over = std::min(Px(2.5f), len * 0.05f) * T.wobble;
    float o0 = over * (0.3f + 0.7f * fabsf(Hash(seed, 1, 0))), o1 = over * (0.3f + 0.7f * fabsf(Hash(seed, 2, 0)));
    int n = std::max(2, (int)(len / Px(26)) + 1);
    std::vector<PointF> p(n + 1);
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n, along = -o0 + t * (len + o0 + o1);
        float off = Hash(seed, i, 3) * amp * ((i == 0 || i == n) ? 0.4f : 1.f);
        p[i] = PointF(a.X + ux * along + nx * off, a.Y + uy * along + ny * off);
    }
    Pen pen(c, w); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound); pen.SetLineJoin(LineJoinRound);
    g.DrawCurve(&pen, p.data(), n + 1, 0.5f);
}
// A pencil rectangle: two passes of four shaky lines (like going over it twice).
void SketchBox(Graphics& g, RectF r, Color c, float w, int salt, bool onePass) {
    if (w <= 0) w = InkW();
    for (int pass = 0; pass < (onePass ? 1 : 2); pass++) {
        Color pc = pass ? WithA(c, (BYTE)(c.GetA() * 0.45f)) : c;
        float pw = pass ? w * 0.8f : w, j = pass ? Px(0.8f) * T.wobble : 0;
        int s = salt + pass * 17;
        float x0 = r.X + j * Hash(s, 1, 9), y0 = r.Y + j * Hash(s, 2, 9);
        float x1 = r.X + r.Width + j * Hash(s, 3, 9), y1 = r.Y + r.Height + j * Hash(s, 4, 9);
        SketchLine(g, { x0, y0 }, { x1, y0 }, pc, pw, s + 1);
        SketchLine(g, { x1, y0 }, { x1, y1 }, pc, pw, s + 2);
        SketchLine(g, { x1, y1 }, { x0, y1 }, pc, pw, s + 3);
        SketchLine(g, { x0, y1 }, { x0, y0 }, pc, pw, s + 4);
    }
}
// A shaky closed outline of a rounded rectangle (pills, circles).
void SketchRound(Graphics& g, RectF r, float rad, Color c, float w, int salt) {
    if (w <= 0) w = InkW();
    GraphicsPath p; RoundPath(p, r, rad); p.Flatten(nullptr, 0.5f);
    int cnt = p.GetPointCount(); if (cnt < 3) return;
    std::vector<PointF> all(cnt); p.GetPathPoints(all.data(), cnt);
    float perim = 2 * (r.Width + r.Height);
    int want = std::min(80, std::max(10, (int)(perim / Px(10))));
    int step = std::max(1, cnt / want);
    float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, amp = Px(0.8f) * T.wobble;
    for (int pass = 0; pass < 2; pass++) {
        std::vector<PointF> q;
        for (int i = 0; i < cnt; i += step) {
            float dx = all[i].X - cx, dy = all[i].Y - cy, d = sqrtf(dx * dx + dy * dy) + 0.001f;
            float o = Hash(salt + pass * 7, i, 5) * amp;
            q.push_back(PointF(all[i].X + dx / d * o, all[i].Y + dy / d * o));
        }
        Pen pen(pass ? WithA(c, (BYTE)(c.GetA() * 0.45f)) : c, pass ? w * 0.8f : w);
        pen.SetLineJoin(LineJoinRound);
        if (q.size() >= 3) g.DrawClosedCurve(&pen, q.data(), (INT)q.size(), 0.5f);
    }
}
// A felt-tip loop drawn around something chosen (doesn't quite close, like by hand).
void MarkerCircle(Graphics& g, RectF r, Color c, int salt) {
    float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, rx = r.Width / 2 + Px(5), ry = r.Height / 2 + Px(4);
    const int N = 22; std::vector<PointF> p;
    float a0 = -2.0f + Hash(salt, 1, 1) * 0.3f;
    for (int i = 0; i <= N; i++) {
        float t = (float)i / N, a = a0 + t * 6.283f * 1.08f;
        float k = 1.f + 0.05f * (t - 0.5f) + Hash(salt, i, 2) * 0.025f * T.wobble;
        p.push_back(PointF(cx + cosf(a) * rx * k, cy + sinf(a) * ry * k));
    }
    Pen pen(WithA(c, 230), Px(1.8f)); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    g.DrawCurve(&pen, p.data(), (INT)p.size(), 0.5f);
}
// Crayon scribble: a dense zig-zag across the shorter side of the area.
void Crayon(Graphics& g, RectF r, Color c, float strength, int salt) {
    if (r.Width < 1 || r.Height < 1) return;
    bool vert = r.Height > r.Width * 1.5f;               // scribble along the long side
    float lenA = vert ? r.Height : r.Width, lenB = vert ? r.Width : r.Height;
    float sp = Px(2.2f), jit = std::min(Px(1.2f), lenB * 0.2f);
    if (!salt) salt = Seed(r);
    { SolidBrush wax(WithA(c, (BYTE)std::min(255.f, 85.f * strength)));      // soft wax under the strokes
      g.FillRectangle(&wax, r.X + jit * 0.5f, r.Y + jit * 0.5f, r.Width - jit, r.Height - jit); }
    if (lenB < Px(9)) sp = Px(1.4f);                     // thin strips: denser strokes
    for (int pass = 0; pass < 2; pass++) {
        std::vector<PointF> pts;
        int n = (int)(lenA / sp) + 2;
        for (int i = 0; i < n; i++) {
            float a = std::min(lenA, i * sp + pass * sp * 0.5f + Hash(salt + pass, i, 1) * sp * 0.3f);
            bool farSide = (i + pass) % 2 == 1;
            float b = farSide ? lenB - jit * (0.2f + 0.8f * fabsf(Hash(salt, i, 2))) : jit * (0.2f + 0.8f * fabsf(Hash(salt, i, 3)));
            pts.push_back(vert ? PointF(r.X + b, r.Y + a) : PointF(r.X + a, r.Y + b));
        }
        Pen pen(WithA(c, (BYTE)std::min(255.f, (pass ? 95.f : 175.f) * strength)), pass ? Px(1.2f) : Px(1.7f));
        pen.SetLineJoin(LineJoinRound);
        if (pts.size() >= 2) g.DrawLines(&pen, pts.data(), (INT)pts.size());
    }
}
// A shiny coloured ball (slider knobs, EQ dots, push-pins).
void Ball(Graphics& g, float cx, float cy, float r, Color c) {
    SolidBrush b(c); g.FillEllipse(&b, cx - r, cy - r, 2 * r, 2 * r);
    Pen p(Mix(c, BLACK, 0.35f), std::max(1.f, Px(1.2f))); g.DrawEllipse(&p, cx - r, cy - r, 2 * r, 2 * r);
    SolidBrush hl(Color(150, 255, 255, 255)); g.FillEllipse(&hl, cx - r * 0.55f, cy - r * 0.62f, r * 0.62f, r * 0.45f);
}
// Hand-drawn wavy underline (active tab).
void WavyLine(Graphics& g, float x0, float x1, float y, Color c, float w) {
    std::vector<PointF> p;
    for (float x = x0; x <= x1; x += Px(1.5f)) p.push_back(PointF(x, y + sinf((x - x0) / Px(9) * 6.283f) * Px(1.6f)));
    if (p.size() < 2) return;
    Pen pen(c, w); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound); pen.SetLineJoin(LineJoinRound);
    g.DrawLines(&pen, p.data(), (INT)p.size());
}
// The little face used as a switch handle.
void Smiley(Graphics& g, float cx, float cy, float r) {
    RectF f(cx - r, cy - r, 2 * r, 2 * r);
    SolidBrush skin(Color(255, 248, 215, 176)); g.FillEllipse(&skin, f);
    Pen hair(Color(255, 139, 90, 43), std::max(1.f, Px(1.6f)));
    g.DrawArc(&hair, cx - r * 0.85f, cy - r * 0.95f, r * 1.7f, r * 1.4f, 200, 140);
    SketchRound(g, f, r, Ink(220), std::max(1.f, Px(1.1f)), (int)cx);
    SolidBrush eye(Ink(235));
    float e = std::max(1.2f, r * 0.13f);
    g.FillEllipse(&eye, cx - r * 0.36f - e, cy - r * 0.12f - e, 2 * e, 2 * e);
    g.FillEllipse(&eye, cx + r * 0.36f - e, cy - r * 0.12f - e, 2 * e, 2 * e);
    Pen smile(Ink(235), std::max(1.f, Px(1.2f))); smile.SetStartCap(LineCapRound); smile.SetEndCap(LineCapRound);
    g.DrawArc(&smile, cx - r * 0.45f, cy - r * 0.35f, r * 0.9f, r * 0.85f, 30, 120);
}

// -----------------------------------------------------------------------------
// 3. Doodles — little crayon drawings a theme can place on the window
// -----------------------------------------------------------------------------
static Color C(DWORD v) { return RGBc(v); }
static void FillCrayonPath(Graphics& g, GraphicsPath& p, Color c, float strength = 1.2f) {
    Region old; g.GetClip(&old);
    g.SetClip(&p, CombineModeIntersect);
    RectF b; p.GetBounds(&b);
    Crayon(g, b, c, strength, (int)b.X + (int)b.Y * 3);
    g.SetClip(&old, CombineModeReplace);
}
static void CrayonCircle(Graphics& g, float cx, float cy, float r, Color fill, Color line) {
    GraphicsPath p; p.AddEllipse(cx - r, cy - r, 2 * r, 2 * r);
    SolidBrush soft(WithA(fill, 70)); g.FillPath(&soft, &p);
    FillCrayonPath(g, p, fill);
    SketchRound(g, RectF(cx - r, cy - r, 2 * r, 2 * r), r, line, std::max(1.f, Px(1.1f)), (int)(cx + cy));
}
float DoodleAspect(const std::wstring& n) {
    if (n == L"cloud") return 1.7f;
    if (n == L"rainbow") return 1.8f;
    if (n == L"grass") return 4.f;
    if (n == L"sun" || n == L"star" || n == L"heart" || n == L"flower" || n == L"house" || n == L"tree" || n == L"pin") return 1.f;
    return 0;
}
void Doodle(Graphics& g, const std::wstring& n, RectF b, const Color* col) {
    float s = std::min(b.Width, b.Height), cx = b.X + b.Width / 2, cy = b.Y + b.Height / 2;
    float lw = std::max(1.f, Px(1.1f));
    if (n == L"sun") {
        float R = s * 0.28f;
        Color ray = col ? *col : C(0xF4A31D);
        for (int i = 0; i < 10; i++) {
            float a = i * 0.6283f + 0.2f;
            SketchLine(g, { cx + cosf(a) * R * 1.3f, cy + sinf(a) * R * 1.3f }, { cx + cosf(a) * R * 1.72f, cy + sinf(a) * R * 1.72f }, ray, Px(1.5f), i);
        }
        CrayonCircle(g, cx, cy, R, C(0xF9C846), ray);
        SolidBrush eye(C(0x8B5A2B));
        float e = std::max(1.f, R * 0.1f);
        g.FillEllipse(&eye, cx - R * 0.35f - e, cy - R * 0.2f - e, 2 * e, 2 * e);
        g.FillEllipse(&eye, cx + R * 0.35f - e, cy - R * 0.2f - e, 2 * e, 2 * e);
        Pen sm(C(0x8B5A2B), lw); g.DrawArc(&sm, cx - R * 0.45f, cy - R * 0.3f, R * 0.9f, R * 0.8f, 30, 120);
    } else if (n == L"cloud") {
        Color fill = col ? *col : C(0xBFD9F2), line = Mix(fill, BLACK, 0.35f);
        float h = b.Height, w = b.Width;
        CrayonCircle(g, b.X + w * 0.30f, b.Y + h * 0.62f, h * 0.30f, fill, line);
        CrayonCircle(g, b.X + w * 0.72f, b.Y + h * 0.62f, h * 0.28f, fill, line);
        CrayonCircle(g, b.X + w * 0.52f, b.Y + h * 0.45f, h * 0.38f, fill, line);
    } else if (n == L"rainbow") {
        DWORD cs[6] = { 0xE5383B, 0xF4842D, 0xF9C846, 0x3FA65A, 0x2F7FD8, 0x7B4FD6 };
        float R = std::min(b.Width / 2, b.Height) * 0.95f, step = R / 9.f;
        for (int i = 0; i < 6; i++) {
            float r = R - i * step - step / 2;
            Pen p(WithA(C(cs[i]), 200), step * 0.95f);
            g.DrawArc(&p, cx - r, b.Y + b.Height - r, 2 * r, 2 * r, 180, 180);
        }
    } else if (n == L"star") {
        Color fill = col ? *col : C(0xF9C846);
        PointF pts[10];
        for (int i = 0; i < 10; i++) {
            float a = -1.5708f + i * 0.6283f, r = (i % 2 ? 0.2f : 0.48f) * s;
            pts[i] = PointF(cx + cosf(a) * r, cy + sinf(a) * r);
        }
        GraphicsPath p; p.AddPolygon(pts, 10);
        SolidBrush soft(WithA(fill, 120)); g.FillPath(&soft, &p);
        FillCrayonPath(g, p, fill);
        Pen o(Mix(fill, BLACK, 0.4f), lw); o.SetLineJoin(LineJoinRound); g.DrawPath(&o, &p);
    } else if (n == L"heart") {
        Color fill = col ? *col : C(0xE5383B);
        GraphicsPath p;
        p.AddBezier(cx, b.Y + s * 0.92f, b.X + s * -0.05f, b.Y + s * 0.45f, b.X + s * 0.18f, b.Y + s * 0.0f, cx, b.Y + s * 0.28f);
        p.AddBezier(cx, b.Y + s * 0.28f, b.X + s * 0.82f, b.Y + s * 0.0f, b.X + s * 1.05f, b.Y + s * 0.45f, cx, b.Y + s * 0.92f);
        p.CloseFigure();
        SolidBrush soft(WithA(fill, 110)); g.FillPath(&soft, &p);
        FillCrayonPath(g, p, fill);
        Pen o(Mix(fill, BLACK, 0.4f), lw); g.DrawPath(&o, &p);
    } else if (n == L"flower") {
        Color petal = col ? *col : C(0xF28AB3);
        SketchLine(g, { cx, b.Y + s * 0.42f }, { cx, b.Y + s }, C(0x3FA65A), Px(1.6f), 3);
        float pr = s * 0.13f, d = s * 0.17f, fy = b.Y + s * 0.3f;
        for (int i = 0; i < 5; i++) {
            float a = -1.5708f + i * 1.2566f;
            CrayonCircle(g, cx + cosf(a) * d, fy + sinf(a) * d, pr, petal, Mix(petal, BLACK, 0.35f));
        }
        CrayonCircle(g, cx, fy, pr * 0.8f, C(0xF9C846), C(0xC08A00));
    } else if (n == L"grass") {
        DWORD gc[3] = { 0x3FA65A, 0x6BBF59, 0x2E8B47 };
        int i = 0;
        for (float x = b.X; x < b.X + b.Width; x += Px(3.2f), i++) {
            float h = b.Height * (0.45f + 0.55f * fabsf(Hash(i, 7, 7)));
            float lean = Hash(i, 8, 8) * Px(3);
            Pen p(WithA(col ? Mix(*col, BLACK, (i % 3) * 0.12f) : C(gc[i % 3]), 220), Px(1.5f)); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
            g.DrawLine(&p, x, b.Y + b.Height, x + lean, b.Y + b.Height - h);
        }
    } else if (n == L"house") {
        Color wall = col ? *col : C(0xF4A35D);
        RectF body(b.X + s * 0.17f, b.Y + s * 0.47f, s * 0.66f, s * 0.53f);
        GraphicsPath bp; bp.AddRectangle(body); FillCrayonPath(g, bp, wall);
        SketchBox(g, body, Ink(220), lw, 11, true);
        PointF roof[3] = { { b.X + s * 0.08f, b.Y + s * 0.5f }, { cx, b.Y + s * 0.12f }, { b.X + s * 0.92f, b.Y + s * 0.5f } };
        GraphicsPath rp; rp.AddPolygon(roof, 3); FillCrayonPath(g, rp, C(0xE5383B));
        SketchLine(g, roof[0], roof[1], Ink(220), lw, 12); SketchLine(g, roof[1], roof[2], Ink(220), lw, 13);
        RectF door(cx - s * 0.08f, b.Y + s * 0.7f, s * 0.16f, s * 0.3f);
        GraphicsPath dp; dp.AddRectangle(door); FillCrayonPath(g, dp, C(0x8B5A2B));
        RectF win(b.X + s * 0.25f, b.Y + s * 0.58f, s * 0.13f, s * 0.12f);
        GraphicsPath wp; wp.AddRectangle(win); FillCrayonPath(g, wp, C(0x7FC4F2));
        SketchBox(g, win, Ink(200), lw * 0.8f, 14, true);
    } else if (n == L"tree") {
        RectF trunk(cx - s * 0.07f, b.Y + s * 0.55f, s * 0.14f, s * 0.45f);
        GraphicsPath tp; tp.AddRectangle(trunk); FillCrayonPath(g, tp, C(0x8B5A2B));
        Color leaf = col ? *col : C(0x3FA65A);
        CrayonCircle(g, cx, b.Y + s * 0.34f, s * 0.32f, leaf, Mix(leaf, BLACK, 0.35f));
    } else if (n == L"pin") {
        Ball(g, cx, cy, s * 0.4f, col ? *col : C(0xE5383B));
    }
}

// -----------------------------------------------------------------------------
// 4a. Picture skins ([skin] section): frames, bars, centred pictures, glow text
// -----------------------------------------------------------------------------
//  Skin pictures are usually made at 2x ("scale = 2") so they stay sharp on
//  high-DPI screens: k = how many screen pixels one picture pixel becomes.
static float SkinK() { return S / T.skinScale; }
static bool gOpaque = true;      // set by Attrs(): the next Piece() may be copied without attributes (faster)
static void Attrs(ImageAttributes& ia, float opacity) {
    ia.SetWrapMode(WrapModeTileFlipXY);          // no grey seams at the piece edges
    gOpaque = opacity >= 0.999f;
    if (opacity < 0.999f) {
        ColorMatrix m = { 1,0,0,0,0, 0,1,0,0,0, 0,0,1,0,0, 0,0,0,opacity,0, 0,0,0,0,1 };
        ia.SetColorMatrix(&m);
    }
}
// Pieces of theme pictures, already resized for the screen. Resizing smoothly is slow and
// happens for every frame, pillar and plaque, so each result is kept (until the pictures are
// released, i.e. the window is hidden) and simply copied on the next redraws.
// Cutting the piece out first also stops smoothing from mixing in its neighbours (thin seams).
struct CutKey { Bitmap* img; int x, y, w, h, dw, dh; bool operator<(const CutKey& o) const {
    return std::tie(img, x, y, w, h, dw, dh) < std::tie(o.img, o.x, o.y, o.w, o.h, o.dw, o.dh); } };
static std::map<CutKey, Bitmap*> gCuts; static size_t gCutPx;
static std::map<std::wstring, Bitmap*> gGlows;     // glowing words (see GlowSpaced)
void ReleaseCuts() {
    for (auto& kv : gCuts) delete kv.second; gCuts.clear(); gCutPx = 0;
    for (auto& kv : gGlows) delete kv.second; gGlows.clear();
}
static Bitmap* CutOut(Bitmap* img, float sx, float sy, float sw, float sh, int dw, int dh) {
    int x = (int)lroundf(sx), y = (int)lroundf(sy), w = std::max(1, (int)lroundf(sw)), h = std::max(1, (int)lroundf(sh));
    CutKey k{ img, x, y, w, h, dw, dh };
    auto it = gCuts.find(k);
    if (it != gCuts.end()) return it->second;
    if (gCuts.size() > 600 || gCutPx > 12u * 1000 * 1000) ReleaseCuts();
    Bitmap* b = img->Clone(x, y, w, h, PixelFormat32bppPARGB);
    if (!b || b->GetLastStatus() != Ok) { delete b; return nullptr; }
    if (dw != w || dh != h) {
        Bitmap* r = new Bitmap(dw, dh, PixelFormat32bppPARGB);
        { Graphics g(r); ImageAttributes ia; ia.SetWrapMode(WrapModeTileFlipXY);
          g.SetCompositingMode(CompositingModeSourceCopy);
          g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
          g.DrawImage(b, RectF(0, 0, (float)dw, (float)dh), 0, 0, (float)w, (float)h, UnitPixel, &ia); }
        delete b; b = r;
    }
    gCutPx += (size_t)dw * dh;
    return gCuts[k] = b;
}
static bool Whole(float v) { return fabsf(v - roundf(v)) < 0.01f; }
static void Piece(Graphics& g, Bitmap* img, ImageAttributes& ia, float dx, float dy, float dw, float dh,
                  float sx, float sy, float sw, float sh) {
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    Matrix m; g.GetTransform(&m);
    bool copy = m.IsIdentity() && Whole(dx) && Whole(dy) && Whole(dw) && Whole(dh);
    Bitmap* cut = copy ? CutOut(img, sx, sy, sw, sh, (int)lroundf(dw), (int)lroundf(dh))
                       : CutOut(img, sx, sy, sw, sh, std::max(1, (int)lroundf(sw)), std::max(1, (int)lroundf(sh)));
    if (!cut) return;
    InterpolationMode im = g.GetInterpolationMode();
    if (copy) g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    if (copy && gOpaque) g.DrawImage(cut, (INT)lroundf(dx), (INT)lroundf(dy), (INT)cut->GetWidth(), (INT)cut->GetHeight());
    else g.DrawImage(cut, RectF(dx, dy, dw, dh), 0, 0, (float)cut->GetWidth(), (float)cut->GetHeight(), UnitPixel, &ia);
    g.SetInterpolationMode(im);
}
// A whole picture resized into d (snapped to whole pixels).
static void Whole(Graphics& g, Bitmap* img, RectF d, float opacity) {
    ImageAttributes ia; Attrs(ia, opacity);
    PixelOffsetMode pom = g.GetPixelOffsetMode(); g.SetPixelOffsetMode(PixelOffsetModeHalf);
    float x = roundf(d.X), y = roundf(d.Y);
    Piece(g, img, ia, x, y, std::max(1.f, roundf(d.X + d.Width) - x), std::max(1.f, roundf(d.Y + d.Height) - y), 0, 0, (float)img->GetWidth(), (float)img->GetHeight());
    g.SetPixelOffsetMode(pom);
}
// Fills `area` with a repeated part of the picture (wood grain, paper...).
static void TileArea(Graphics& g, Bitmap* img, RectF src, RectF area, float k, PointF origin) {
    if (area.Width <= 0 || area.Height <= 0 || src.Width < 1 || src.Height < 1) return;
    Bitmap* tile = CutOut(img, src.X, src.Y, src.Width, src.Height, std::max(1, (int)lroundf(src.Width * k)), std::max(1, (int)lroundf(src.Height * k)));
    if (!tile) return;
    // plain copies side by side: much faster than a TextureBrush
    int tw = tile->GetWidth(), th = tile->GetHeight(), x0 = (int)lroundf(origin.X), y0 = (int)lroundf(origin.Y);
    Region old; g.GetClip(&old); g.SetClip(area, CombineModeIntersect);
    InterpolationMode im = g.GetInterpolationMode(); g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    for (int y = y0; y < area.Y + area.Height; y += th)
        for (int x = x0; x < area.X + area.Width; x += tw)
            if (x + tw > area.X && y + th > area.Y) g.DrawImage(tile, x, y, tw, th);
    g.SetInterpolationMode(im);
    g.SetClip(&old, CombineModeReplace);
}// One strip of a frame: stretched, or repeated a whole number of times ("round").
static void Strip3(Graphics& g, Bitmap* img, ImageAttributes& ia, RectF d, RectF s, bool horizontal, bool repeat, float k) {
    if (d.Width <= 0 || d.Height <= 0 || s.Width <= 0 || s.Height <= 0) return;
    int n = 1;
    if (repeat) n = std::max(1, (int)lroundf(horizontal ? d.Width / (s.Width * k) : d.Height / (s.Height * k)));
    for (int i = 0; i < n; i++) {       // whole-pixel joints, so no seams show between repeats
        if (horizontal) { float a = floorf(d.Width * i / n), b = i + 1 == n ? d.Width : floorf(d.Width * (i + 1) / n); Piece(g, img, ia, d.X + a, d.Y, b - a, d.Height, s.X, s.Y, s.Width, s.Height); }
        else { float a = floorf(d.Height * i / n), b = i + 1 == n ? d.Height : floorf(d.Height * (i + 1) / n); Piece(g, img, ia, d.X, d.Y + a, d.Width, b - a, s.X, s.Y, s.Width, s.Height); }
    }
}
// 9-slice: corners keep their size, edges stretch or repeat, the middle stretches or tiles.
// The four border widths may differ (a tall roof on top, thin sides...).
void DrawNine(Graphics& g, const wchar_t* part, RectF r, float opacity) {
    const SkinImg* s = Skin(part); Bitmap* img = SkinBitmap(part);
    if (!s || !img) return;
    float W = (float)img->GetWidth(), H = (float)img->GetHeight(), k = SkinK();
    r = RectF(r.X - Px(s->out[3]), r.Y - Px(s->out[0]), r.Width + Px(s->out[1] + s->out[3]), r.Height + Px(s->out[0] + s->out[2]));
    r = RectF(floorf(r.X), floorf(r.Y), ceilf(r.Width), ceilf(r.Height));
    ImageAttributes ia; Attrs(ia, opacity);
    PixelOffsetMode pom = g.GetPixelOffsetMode(); InterpolationMode im = g.GetInterpolationMode();
    g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    if (!s->Sliced()) {
        if (s->tile) TileArea(g, img, RectF(0, 0, W, H), r, k, PointF(r.X, r.Y));
        else Piece(g, img, ia, r.X, r.Y, r.Width, r.Height, 0, 0, W, H);
    } else {
        // borders in the picture (t, r, b, l), kept inside the picture...
        float st = std::min(s->s[0], H - 2), sb = std::min(s->s[2], H - 1 - st), sl = std::min(s->s[3], W - 2), sr = std::min(s->s[1], W - 1 - sl);
        // ...and on screen, shrunk together if the part is smaller than its frame
        float fv = std::min(1.f, r.Height / std::max(1.f, (st + sb) * k)), fh = std::min(1.f, r.Width / std::max(1.f, (sl + sr) * k));
        float f = std::min(fv, fh);
        float dt = floorf(st * k * f), db = floorf(sb * k * f), dl = floorf(sl * k * f), dr = floorf(sr * k * f);
        float x1 = r.X + dl, x2 = r.X + r.Width - dr, y1 = r.Y + dt, y2 = r.Y + r.Height - db;
        float mw = x2 - x1, mh = y2 - y1, sm = W - sl - sr, smh = H - st - sb;
        if (s->tile) TileArea(g, img, RectF(sl, st, sm, smh), RectF(x1, y1, mw, mh), k, PointF(x1, y1));
        else Piece(g, img, ia, x1, y1, mw, mh, sl, st, sm, smh);
        Strip3(g, img, ia, RectF(x1, r.Y, mw, dt), RectF(sl, 0, sm, st), true, s->edges, k * f);        // top
        Strip3(g, img, ia, RectF(x1, y2, mw, db), RectF(sl, H - sb, sm, sb), true, s->edges, k * f);    // bottom
        Strip3(g, img, ia, RectF(r.X, y1, dl, mh), RectF(0, st, sl, smh), false, s->edges, k * f);      // left
        Strip3(g, img, ia, RectF(x2, y1, dr, mh), RectF(W - sr, st, sr, smh), false, s->edges, k * f);  // right
        Piece(g, img, ia, r.X, r.Y, dl, dt, 0, 0, sl, st);                                              // corners
        Piece(g, img, ia, x2, r.Y, dr, dt, W - sr, 0, sr, st);
        Piece(g, img, ia, r.X, y2, dl, db, 0, H - sb, sl, sb);
        Piece(g, img, ia, x2, y2, dr, db, W - sr, H - sb, sr, sb);
    }
    g.SetPixelOffsetMode(pom); g.SetInterpolationMode(im);
}
// 3-slice along x inside `d`, using the part of the picture given by `src`.
static void Bar3(Graphics& g, Bitmap* img, ImageAttributes& ia, RectF d, RectF src, float sl, float sr, bool tile, float k) {
    sl = std::min(sl, src.Width / 2 - 1); sr = std::min(sr, src.Width / 2 - 1);
    if (sl < 0) sl = 0; if (sr < 0) sr = 0;
    float f = std::min(1.f, d.Width / std::max(1.f, (sl + sr) * k)), dl = floorf(sl * k * f), dr = floorf(sr * k * f);
    Strip3(g, img, ia, RectF(d.X + dl, d.Y, d.Width - dl - dr, d.Height), RectF(src.X + sl, src.Y, src.Width - sl - sr, src.Height), true, tile, k);
    Piece(g, img, ia, d.X, d.Y, dl, d.Height, src.X, src.Y, sl, src.Height);
    Piece(g, img, ia, d.X + d.Width - dr, d.Y, dr, d.Height, src.X + src.Width - sr, src.Y, sr, src.Height);
}
// 3-slice bar (slider track / fill): ends keep their size, the middle stretches.
// Thickness = the picture's own height. Vertical bars are the same picture turned
// so that its LEFT end is at the BOTTOM.
void DrawBar(Graphics& g, const wchar_t* part, RectF r, bool vertical, float opacity) {
    const SkinImg* s = Skin(part); Bitmap* img = SkinBitmap(part);
    if (!s || !img) return;
    float W = (float)img->GetWidth(), H = (float)img->GetHeight(), k = SkinK();
    float len = vertical ? r.Height : r.Width, th = H * k;
    if (len < 1) return;
    GraphicsState st = g.Save();
    g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.TranslateTransform(r.X + r.Width / 2, r.Y + r.Height / 2);
    if (vertical) g.RotateTransform(-90);
    ImageAttributes ia; Attrs(ia, opacity);
    Bar3(g, img, ia, RectF(-len / 2, -th / 2, len, th), RectF(0, 0, W, H), s->s[3], s->s[1], s->tile, k);
    g.Restore(st);
}
// Pillar: top (capital) and bottom (base) keep their size, the shaft stretches or repeats.
// Width = the picture's own width, centred in r.
void DrawColumn(Graphics& g, const wchar_t* part, RectF r) {
    const SkinImg* s = Skin(part); Bitmap* img = SkinBitmap(part);
    if (!s || !img) return;
    float W = (float)img->GetWidth(), H = (float)img->GetHeight(), k = SkinK(), w = W * k, x = floorf(r.X + (r.Width - w) / 2);
    float st = std::min(s->s[0], H - 2), sb = std::min(s->s[2], H - 1 - st);
    float f = std::min(1.f, r.Height / std::max(1.f, (st + sb) * k)), dt = floorf(st * k * f), db = floorf(sb * k * f);
    PixelOffsetMode pom = g.GetPixelOffsetMode(); InterpolationMode im = g.GetInterpolationMode();
    g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    ImageAttributes ia; Attrs(ia, 1);
    Strip3(g, img, ia, RectF(x, r.Y + dt, w, r.Height - dt - db), RectF(0, st, W, H - st - sb), false, s->tile, k);
    Piece(g, img, ia, x, r.Y, w, dt, 0, 0, W, st);
    Piece(g, img, ia, x, r.Y + r.Height - db, w, db, 0, H - sb, W, sb);
    g.SetPixelOffsetMode(pom); g.SetInterpolationMode(im);
}
// Header / footer scene: as wide as the window, natural height. y = its top (or bottom) edge.
void DrawWide(Graphics& g, const wchar_t* part, float x, float y, float w, bool bottom) {
    const SkinImg* s = Skin(part); Bitmap* img = SkinBitmap(part);
    if (!s || !img) return;
    float W = (float)img->GetWidth(), H = (float)img->GetHeight(), k = SkinK(), h = H * k;
    PixelOffsetMode pom = g.GetPixelOffsetMode(); InterpolationMode im = g.GetInterpolationMode();
    g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    ImageAttributes ia; Attrs(ia, 1);
    RectF d(x, floorf(bottom ? y - h : y), w, ceilf(h));
    Bar3(g, img, ia, d, RectF(0, 0, W, H), s->s[3], s->s[1], s->tile, k);
    g.SetPixelOffsetMode(pom); g.SetInterpolationMode(im);
}
// A picture at its natural size, centred (knobs, faders, switches).
void DrawSkinCentered(Graphics& g, const wchar_t* part, float cx, float cy, float opacity) {
    Bitmap* img = SkinBitmap(part); if (!img) return;
    float k = SkinK(), w = img->GetWidth() * k, h = img->GetHeight() * k;
    ImageAttributes ia; Attrs(ia, opacity);
    InterpolationMode im = g.GetInterpolationMode(); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    w = std::max(1.f, roundf(w)); h = std::max(1.f, roundf(h));       // whole pixels: sharp, and quick to copy
    Piece(g, img, ia, roundf(cx - w / 2), roundf(cy - h / 2), w, h, 0, 0, (float)img->GetWidth(), (float)img->GetHeight());
    g.SetInterpolationMode(im);
}
// Picture fitted inside r, keeping its shape (meter segments, radio dots).
// frame / frames: the picture holds several animation frames side by side.
static void DrawSkinFit(Graphics& g, Bitmap* img, RectF r, int frame = 0, int frames = 1) {
    float fw = floorf((float)img->GetWidth() / frames);
    float a = fw / img->GetHeight(), w = r.Width, h = r.Height;
    if (w / h > a) w = h * a; else h = w / a;
    ImageAttributes ia; Attrs(ia, 1);
    InterpolationMode im = g.GetInterpolationMode(); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    w = std::max(1.f, roundf(w)); h = std::max(1.f, roundf(h));
    Piece(g, img, ia, roundf(r.X + (r.Width - w) / 2), roundf(r.Y + (r.Height - h) / 2), w, h, fw * (frame % frames), 0, fw, (float)img->GetHeight());
    g.SetInterpolationMode(im);
}
// Letter-spaced text with the theme's neon/lamp glow behind it (glow = RRGGBB).
float GlowSpaced(Graphics* g, const std::wstring& s, Font* f, Color c, float x, float y, float sp) {
    if (g && T.hasGlow && !s.empty()) {
      // The glow is slow to draw, so each word's glow is drawn once and kept as a picture.
      float gm = Px(T.glowSize) + 2;                     // margin around the word
      wchar_t kb[96]; swprintf_s(kb, L"|%p|%.1f|%06X|%.1f|%.2f", (void*)f, f->GetSize(), (unsigned)T.glow, T.glowSize, S);
      Bitmap*& gb = gGlows[s + kb];
      if (!gb) {
        float gw = Spaced(nullptr, s, f, c, 0, 0, sp) + 2 * gm + Px(4), gh = FH(f) * 1.2f + 2 * gm;
        gb = new Bitmap((INT)ceilf(gw), (INT)ceilf(gh), PixelFormat32bppPARGB);
        Graphics gg(gb); gg.SetSmoothingMode(SmoothingModeAntiAlias); gg.SetPixelOffsetMode(PixelOffsetModeHalf);
        GraphicsPath p;
        FontFamily fam; f->GetFamily(&fam);
        StringFormat sf(StringFormat::GenericTypographic());
        sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
        float cx = gm;
        for (wchar_t ch : s) {
            wchar_t t[2] = { ch, 0 };
            RectF bb; gMG->MeasureString(t, 1, f, PointF(0, 0), &sf, &bb);
            p.AddString(t, 1, &fam, f->GetStyle(), f->GetSize(), PointF(cx, gm), &sf);
            cx += bb.Width + sp;
        }
        Color gc = RGBc(T.glow);
        float gs = Px(T.glowSize);
        const float wid[3] = { 1.f, 0.6f, 0.3f }; const BYTE al[3] = { 28, 45, 70 };
        for (int i = 0; i < 3; i++) {
            Pen pen(WithA(gc, al[i]), gs * wid[i]); pen.SetLineJoin(LineJoinRound);
            gg.DrawPath(&pen, &p);
        }
      }
      g->DrawImage(gb, (INT)lroundf(x - gm), (INT)lroundf(y - gm), (INT)gb->GetWidth(), (INT)gb->GetHeight());
    }
    return Spaced(g, s, f, c, x, y, sp);
}

// -----------------------------------------------------------------------------
// 4b. Styled widget parts (used by widgets.cpp when the theme isn't "soft")
// -----------------------------------------------------------------------------
static float Rad(float rad) { return rad * T.corners; }

void StyleBox(Graphics& g, RectF r, float rad, int kind) {
    // Picture skins first (any surface)
    static const wchar_t* PART[] = { L"card", L"button", L"button_hot", L"button_pressed", L"field", L"selected", L"hover" };
    if (!T.skin.empty()) {
        if (Skin(PART[kind])) { DrawNine(g, PART[kind], r); return; }
        if ((kind == SF_BUTTON_HOT || kind == SF_PRESSED) && Skin(L"button")) {   // derive from "button"
            DrawNine(g, L"button", r);
            FillRound(g, r, Rad(rad > 0 ? rad : 0), kind == SF_BUTTON_HOT ? Color(36, 255, 255, 255) : Color(70, 0, 0, 0));
            return;
        }
    }
    if (Sketch()) {
        int s = Seed(r);
        switch (kind) {
        case SF_BUTTON_HOT: Crayon(g, r, Highlight(), 0.55f, s); break;
        case SF_PRESSED:    Crayon(g, r, Mix(C_BG, C_ACCENT, 0.55f), 0.8f, s); break;
        case SF_SELECTED:   Crayon(g, r, Highlight(), 1.f, s); break;
        case SF_HOVER:      Crayon(g, r, Highlight(), 0.4f, s); return;   // no outline
        }
        if (kind == SF_SELECTED && rad < 0) return;      // highlight only
        SketchBox(g, r, Ink(kind == SF_FIELD ? 170 : 230), kind == SF_FIELD ? InkW() * 0.8f : InkW(), s);
        return;
    }
    // flat
    float rr = Rad(rad);
    Color fill = C_PANEL, line = C_SEP;
    switch (kind) {
    case SF_BUTTON_HOT: fill = C_ACTIVE; break;
    case SF_PRESSED:    fill = Mix(C_BG, C_ACCENT, 0.18f); line = C_ACCENT; break;
    case SF_FIELD:      fill = C_INSET; line = Color(0, 0, 0, 0); break;
    case SF_SELECTED:   fill = Mix(C_BG, C_ACCENT, 0.14f); line = Mix(C_BG, C_ACCENT, 0.5f); break;
    case SF_HOVER:      fill = C_ACTIVE; line = Color(0, 0, 0, 0); break;
    }
    FillRound(g, r, rr, fill);
    if (line.GetA()) { GraphicsPath p; RoundPath(p, r, rr); Pen pen(line, 1); g.DrawPath(&pen, &p); }
}
void StyleTrack(Graphics& g, RectF r) {
    if (Skin(L"track")) { DrawBar(g, L"track", r, r.Height > r.Width); return; }
    if (Sketch()) {
        bool vert = r.Height > r.Width;
        PointF a = vert ? PointF(r.X + r.Width / 2, r.Y) : PointF(r.X, r.Y + r.Height / 2);
        PointF b = vert ? PointF(r.X + r.Width / 2, r.Y + r.Height) : PointF(r.X + r.Width, r.Y + r.Height / 2);
        SketchLine(g, a, b, Ink(220), InkW(), Seed(r));
        SketchLine(g, a, b, Ink(110), InkW() * 0.8f, Seed(r) + 5);
        return;
    }
    FillRound(g, r, std::min(r.Width, r.Height) / 2 * T.corners, C_INSET);
}
void StyleFill(Graphics& g, RectF r, float rad, Color c) {
    if (Skin(L"fill")) { DrawBar(g, L"fill", r, r.Height > r.Width, c.GetValue() == C_OFF.GetValue() ? 0.35f : 1.f); return; }
    if (T.fill == FILL_CRAYON) { Crayon(g, r, c, 1.1f); return; }
    FillRound(g, r, Rad(rad), c);
}
void StyleKnob(Graphics& g, float cx, float cy, float r, bool active) {
    if (Skin(L"knob")) { DrawSkinCentered(g, L"knob", cx, cy, active ? 1.f : 0.6f); return; }
    if (T.knob == KNOB_BALL) { Ball(g, cx, cy, r * 0.9f, active ? C_FILL : C_MUTED); return; }
    if (Flat()) {
        SolidBrush b(C_PANEL); g.FillEllipse(&b, cx - r, cy - r, 2 * r, 2 * r);
        Pen p(C_SEP, 1); g.DrawEllipse(&p, cx - r, cy - r, 2 * r, 2 * r);
    } else Knob(g, RectF(cx - r, cy - r, 2 * r, 2 * r), r);
    float dr = Px(3); SolidBrush db(active ? C_ACCENT : C_MUTED);
    g.FillEllipse(&db, cx - dr, cy - dr, 2 * dr, 2 * dr);
}
void StyleKnobV(Graphics& g, RectF kb, bool active) {
    float cx = kb.X + kb.Width / 2, cy = kb.Y + kb.Height / 2;
    if (Skin(L"fader")) { DrawSkinCentered(g, L"fader", cx, cy, active ? 1.f : 0.6f); return; }
    if (Skin(L"knob")) { DrawSkinCentered(g, L"knob", cx, cy, active ? 1.f : 0.6f); return; }
    if (T.knob == KNOB_BALL) { Ball(g, cx, cy, kb.Height * 0.55f, active ? C_FILL : C_MUTED); return; }
    if (Flat()) {
        FillRound(g, kb, Rad(Px(5)), C_PANEL);
        GraphicsPath p; RoundPath(p, kb, Rad(Px(5))); Pen pen(C_SEP, 1); g.DrawPath(&pen, &p);
    } else Knob(g, kb, Px(5));
    SolidBrush lb(active ? C_ACCENT : C_MUTED);
    g.FillRectangle(&lb, cx - Px(8), cy - Px(1), Px(16), Px(2));
}
void StyleSwitch(Graphics& g, float x, float y, bool on) {
    if (Skin(on ? L"switch_on" : L"switch_off")) { DrawSkinCentered(g, on ? L"switch_on" : L"switch_off", x + Px(29), y + Px(16)); return; }
    RectF r(x, y, Px(58), Px(32));
    Color onC = T.hasSwitchOn ? RGBc(T.switchOn) : C_ACCENT;
    float kr = Px(12), kx = on ? r.X + r.Width - Px(4) - kr : r.X + Px(4) + kr, ky = r.Y + r.Height / 2;
    if (Sketch()) {
        RectF pill(r.X + Px(1), r.Y + Px(2), r.Width - Px(2), r.Height - Px(4));
        if (on) {
            GraphicsPath p; RoundPath(p, pill, pill.Height / 2);
            Region old; g.GetClip(&old); g.SetClip(&p, CombineModeIntersect);
            Crayon(g, pill, onC, 1.2f, (int)x);
            g.SetClip(&old, CombineModeReplace);
        }
        SketchRound(g, pill, pill.Height / 2, Ink(230), InkW(), (int)x + (int)y);
    } else {
        FillRound(g, r, Rad(Px(16)), on ? onC : C_INSET);
    }
    if (T.switchKnob == SWK_SMILEY) Smiley(g, kx, ky, Px(11));
    else if (T.switchKnob == SWK_BALL) Ball(g, kx, ky, Px(10), on ? C_PANEL : C_MUTED);
    else if (Flat()) {
        SolidBrush b(C_PANEL); g.FillEllipse(&b, kx - Px(11), ky - Px(11), Px(22), Px(22));
        Pen p(C_SEP, 1); g.DrawEllipse(&p, kx - Px(11), ky - Px(11), Px(22), Px(22));
    } else Knob(g, RectF(kx - Px(11), ky - Px(11), Px(22), Px(22)), Px(7));
}
// Which meter picture a segment uses: off, or low / mid / high by its colour zone.
static Bitmap* MeterImg(bool lit, Color c) {
    if (T.skin.empty()) return nullptr;
    if (!lit) return SkinBitmap(L"meter_off");
    const wchar_t* order[3] = { L"meter_low", L"meter_mid", L"meter_high" };
    int z = c.GetValue() == C_GREEN.GetValue() ? 0 : c.GetValue() == C_FILL.GetValue() ? 1 : 2;
    for (int i = z; i >= 0; i--) if (Bitmap* b = SkinBitmap(order[i])) return b;     // fall back to a lower zone
    for (int i = z + 1; i < 3; i++) if (Bitmap* b = SkinBitmap(order[i])) return b;
    return nullptr;
}
bool HasMeterSkin() { return Skin(L"meter_low") || Skin(L"meter_mid") || Skin(L"meter_high"); }
bool HasMeterBar(bool vertical) { return Skin(vertical ? L"meter_bar_v" : L"meter_bar") != nullptr; }
// One long picture for the whole meter (a flame, a dragon, a waveform). The lit version is
// uncovered from the quiet end as the sound gets louder. It is scaled to the meter thickness;
// its middle repeats if meter_bar_mode = tile. The vertical one is drawn upright (low = bottom).
void StyleMeterBar(Graphics& g, RectF r, bool vertical, bool lit, int frame) {
    const wchar_t* part = vertical ? (lit ? L"meter_bar_v" : L"meter_bar_v_off") : (lit ? L"meter_bar" : L"meter_bar_off");
    const SkinImg* s = Skin(part); Bitmap* img = SkinBitmap(part);
    if (!s || !img) return;
    int frames = lit ? T.meterFrames : 1;
    float W = floorf((float)img->GetWidth() / frames), H = (float)img->GetHeight();
    RectF src(W * (frame % frames), 0, W, H);
    PixelOffsetMode pom = g.GetPixelOffsetMode(); InterpolationMode im = g.GetInterpolationMode();
    g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    ImageAttributes ia; Attrs(ia, 1);
    if (!vertical) Bar3(g, img, ia, r, src, s->s[3], s->s[1], s->tile, r.Height / H);
    else {
        float k = r.Width / W, st = std::min(s->s[0], H - 2), sb = std::min(s->s[2], H - 1 - st), dt = floorf(st * k), db = floorf(sb * k);
        Strip3(g, img, ia, RectF(r.X, r.Y + dt, r.Width, r.Height - dt - db), RectF(src.X, st, W, H - st - sb), false, s->tile, k);
        Piece(g, img, ia, r.X, r.Y, r.Width, dt, src.X, 0, W, st);
        Piece(g, img, ia, r.X, r.Y + r.Height - db, r.Width, db, src.X, H - sb, W, sb);
    }
    g.SetPixelOffsetMode(pom); g.SetInterpolationMode(im);
}
void StyleMeterSeg(Graphics& g, RectF r, bool lit, Color c, int frame) {
    if (Bitmap* img = MeterImg(lit, c)) { DrawSkinFit(g, img, r, frame, lit ? T.meterFrames : 1); return; }
    if (Sketch()) {
        if (lit) Crayon(g, r, c, 1.3f, Seed(r));
        SketchBox(g, r, Ink(lit ? 190 : 100), std::max(0.8f, Px(0.9f)), Seed(r), true);
        return;
    }
    FillRound(g, r, Px(1.5f) * T.corners, lit ? c : C_OFF);
}
void StyleSwatch(Graphics& g, RectF r, Color c) {
    if (Sketch()) {
        GraphicsPath p; p.AddEllipse(r);
        SolidBrush b(WithA(c, 215)); g.FillPath(&b, &p);
        FillCrayonPath(g, p, Mix(c, BLACK, 0.15f), 0.9f);
        SketchRound(g, r, r.Width / 2, Ink(220), std::max(1.f, Px(1.1f)), Seed(r));
        return;
    }
    SolidBrush b(c); g.FillEllipse(&b, r);
    Pen p(C_SEP, 1); g.DrawEllipse(&p, r);
}
void StyleRadio(Graphics& g, float cx, float cy, float r, bool on) {
    RectF c(cx - r, cy - r, 2 * r, 2 * r);
    if (SkinBitmap(on ? L"radio_on" : L"radio_off")) { DrawSkinCentered(g, on ? L"radio_on" : L"radio_off", cx, cy); return; }
    if (Sketch()) {
        SketchRound(g, c, r, Ink(220), InkW() * 0.9f, (int)cx + (int)cy);
        if (on) { GraphicsPath p; p.AddEllipse(cx - r * 0.55f, cy - r * 0.55f, r * 1.1f, r * 1.1f); SolidBrush b(WithA(C_ACCENT, 150)); g.FillPath(&b, &p); FillCrayonPath(g, p, C_ACCENT); }
        return;
    }
    Pen p(C_SEP, 1.5f); g.DrawEllipse(&p, c);
    if (on) { SolidBrush b(C_ACCENT); g.FillEllipse(&b, cx - Px(4.5f), cy - Px(4.5f), Px(9), Px(9)); }
}

// -----------------------------------------------------------------------------
// 5. Background, decorations, thumbnails
// -----------------------------------------------------------------------------
void DrawBackground(Graphics& g, float w, float h) {
    if (T.shaped) {     // the background only exists inside the frame
        RectF in(floorf(Px(T.inner[3])), floorf(Px(T.inner[0])), 0, 0);
        in.Width = ceilf(w - Px(T.inner[1])) - in.X; in.Height = ceilf(h - Px(T.inner[2])) - in.Y;
        g.SetClip(in);
        if (T.bgImage.empty() || ThemeImage(T.dir, T.bgImage)) { SolidBrush b(C_BG); if (T.inner[0] + T.inner[1] + T.inner[2] + T.inner[3] > 0) g.FillRectangle(&b, in); }
    }
    bool console = gView == V_MIXER && cfg.layout == L_CONSOLE;
    if (Bitmap* img = ThemeImage(T.dir, console && !T.bgWide.empty() ? T.bgWide : T.bgImage)) {
        float iw = (float)img->GetWidth(), ih = (float)img->GetHeight();
        if (T.bgMode == 0) TileArea(g, img, RectF(0, 0, iw, ih), RectF(0, 0, w, h), SkinK(), PointF(0, 0));
        else {
            RectF s(0, 0, iw, ih);
            if (T.bgMode == 2) {      // cover: fill the window, keep the shape, crop
                float k = std::max(w / iw, h / ih);
                s = RectF(floorf((iw - w / k) / 2), 0, floorf(w / k), floorf(h / k));
            }
            ImageAttributes ia; Attrs(ia, 1);
            PixelOffsetMode pom = g.GetPixelOffsetMode(); g.SetPixelOffsetMode(PixelOffsetModeHalf);
            Piece(g, img, ia, 0, 0, ceilf(w), ceilf(h), s.X, s.Y, s.Width, s.Height);
            g.SetPixelOffsetMode(pom);
        }
    }
    // decorations that sit behind the content (big branches, watermarks...)
    float top = TitleH();
    for (auto& d : T.decos) {
        if (d.anchor < A_BACK_TOP_LEFT || d.anchor > A_BACK_CENTER || !d.image) continue;
        Bitmap* img = ThemeImage(T.dir, d.what); if (!img) continue;
        float dh = Px(d.size), dw = dh * img->GetWidth() / img->GetHeight(), x, y;
        switch (d.anchor) {
        case A_BACK_TOP_LEFT:     x = 0;      y = top; break;
        case A_BACK_TOP_RIGHT:    x = w - dw; y = top; break;
        case A_BACK_BOTTOM_LEFT:  x = 0;      y = h - dh; break;
        case A_BACK_BOTTOM_RIGHT: x = w - dw; y = h - dh; break;
        default:                  x = (w - dw) / 2; y = top + (h - top - dh) / 2; break;
        }
        Whole(g, img, RectF(x + Px(d.x), y + Px(d.y), dw, dh), d.opacity);
    }
    if (T.paper == PAPER_RULED) {
        Pen p(Mix(C_BG, RGBc(0x2F7FD8), 0.16f), 1);
        for (float y = Px(60); y < h; y += Px(26)) g.DrawLine(&p, 0.f, y, w, y);
    } else if (T.paper == PAPER_GRID) {
        Pen p(WithA(Ink(), 28), 1);
        for (float y = Px(18); y < h; y += Px(18)) g.DrawLine(&p, 0.f, y, w, y);
        for (float x = Px(18); x < w; x += Px(18)) g.DrawLine(&p, x, 0.f, x, h);
    }
}
// The theme's scenery, drawn over the content and fixed to the window (it does not scroll):
// pillars on both sides, a header under the title bar, a footer at the bottom, front stickers.
void DrawFrame(Graphics& g, float w, float h) {
    float top = TitleH(), st = T.sideTop >= 0 ? Px(T.sideTop) : top, sh = h - Px(T.sideBottom) - st;
    if (T.footerBehind) DrawWide(g, L"footer", 0, h, w, true);
    if (Skin(L"side_left"))  DrawColumn(g, L"side_left", RectF(0, st, Px(T.side), sh));
    if (Skin(L"side_right")) DrawColumn(g, L"side_right", RectF(w - Px(T.side), st, Px(T.side), sh));
    if (!T.footerBehind) DrawWide(g, L"footer", 0, h, w, true);
    DrawWide(g, L"header", 0, T.shaped ? 0 : top, w, false);         // shaped windows: the header IS the title area
    InterpolationMode im = g.GetInterpolationMode(); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    for (auto& d : T.decos) {
        if (d.anchor < A_FRONT_TOP_LEFT || !d.image || d.frames > 1 || d.anchor == A_FRONT_BOTTOM_FILL) continue;
        Bitmap* img = ThemeImage(T.dir, d.what); if (!img) continue;
        float dh = Px(d.size), dw = dh * img->GetWidth() / img->GetHeight();
        int col = (d.anchor - A_FRONT_TOP_LEFT) % 3; bool bottom = d.anchor >= A_FRONT_BOTTOM_LEFT;
        float x = col == 0 ? 0 : col == 1 ? (w - dw) / 2 : w - dw, y = bottom ? h - dh : T.shaped ? 0 : top;
        Whole(g, img, RectF(x + Px(d.x), y + Px(d.y), dw, dh), d.opacity);
    }
    g.SetInterpolationMode(im);
}
// Animated stickers (hearth fire, lanterns, flickering neon): drawn on every frame, over the cache.
// When animation is off, their first picture is shown.
bool AnimDecos() { for (auto& d : T.decos) if (d.image && d.anchor >= A_FRONT_TOP_LEFT && (d.frames > 1 || d.anchor == A_FRONT_BOTTOM_FILL)) return true; return false; }
void DrawAnimDecos(Graphics& g, float w, float h, float t) {
    float top = TitleH(), side = Px(T.side); int di = 0;
    for (auto& d : T.decos) {
        di++;
        if (!d.image || d.anchor < A_FRONT_TOP_LEFT || (d.frames <= 1 && d.anchor != A_FRONT_BOTTOM_FILL)) continue;
        Bitmap* img = ThemeImage(T.dir, d.what); if (!img) continue;
        float fw = floorf((float)img->GetWidth() / d.frames), fh = (float)img->GetHeight(), dh = roundf(Px(d.size)), dw = roundf(dh * fw / fh);
        if (dw < 1 || dh < 1) continue;
        int fr = d.frames > 1 && Animated() ? (int)(t * (d.fps > 0 ? d.fps : T.meterFps) + di * 2.7f) % d.frames : 0;
        ImageAttributes ia; Attrs(ia, d.opacity);
        PixelOffsetMode pom = g.GetPixelOffsetMode(); g.SetPixelOffsetMode(PixelOffsetModeHalf);
        if (d.anchor == A_FRONT_BOTTOM_FILL) {      // side by side, a whole number of times
            float x0 = floorf(side + Px(d.x)), x1 = ceilf(w - side - Px(d.x)), y = roundf(h - dh + Px(d.y));
            int n = std::max(1, (int)lroundf((x1 - x0) / dw));
            for (int i = 0; i < n; i++) {
                float a = floorf((x1 - x0) * i / n), b = floorf((x1 - x0) * (i + 1) / n);
                Piece(g, img, ia, x0 + a, y, b - a, dh, fw * ((fr + i * 2) % d.frames), 0, fw, fh);
            }
        } else {
            int col = (d.anchor - A_FRONT_TOP_LEFT) % 3; bool bottom = d.anchor >= A_FRONT_BOTTOM_LEFT;
            float x = col == 0 ? 0 : col == 1 ? (w - dw) / 2 : w - dw, y = bottom ? h - dh : T.shaped ? 0 : top;
            Piece(g, img, ia, roundf(x + Px(d.x)), roundf(y + Px(d.y)), dw, dh, fw * fr, 0, fw, fh);
        }
        g.SetPixelOffsetMode(pom);
    }
}
// Is there anything that moves, and is it allowed to? (LiteMixer's own switch, and Windows'
// "Animation effects" accessibility option.)
bool ThemeMoves() {
    if (!T.part.images.empty() || T.meterFrames > 1) return true;
    for (auto& d : T.decos) if (d.frames > 1) return true;
    return false;
}
bool Animated() {
    if (!ThemeMoves() || !cfg.animate) return false;
    BOOL on = TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on != FALSE;
}
// Petals, embers, sand... Every particle's path is a formula of the time, so nothing has to
// be stored and a snapshot at a given second always looks the same.
void DrawParticles(Graphics& g, float w, float h, float t) {
    const Particles& p = T.part;
    if (p.images.empty()) return;
    float top = TitleH(), H = h - top, m = Px(p.size) * 1.5f;       // m: they leave completely before coming back
    float bw = w + 2 * m, bh = H + 2 * m;
    g.SetClip(RectF(0, top, w, H));
    g.SetInterpolationMode(InterpolationModeBilinear);
    for (int i = 0; i < p.count; i++) {
        Bitmap* img = ThemeImage(T.dir, p.images[i % p.images.size()]); if (!img) continue;
        float r1 = (Hash(i, 1, 41) + 1) / 2, r2 = (Hash(i, 2, 43) + 1) / 2, r3 = (Hash(i, 3, 47) + 1) / 2, r4 = Hash(i, 4, 53);
        float sp = 0.65f + 0.7f * r3, sz = Px(p.size) * (0.6f + 0.7f * r2);
        float ph = 6.2832f * r1;
        float x = r1 * bw + Px(p.drift) * sp * t + Px(p.sway) * sinf(t * (0.5f + 0.5f * r2) + ph);
        float y = (i + 0.5f * r2) / p.count * bh + Px(p.speed) * sp * t;
        x = fmodf(fmodf(x, bw) + bw, bw) - m; y = fmodf(fmodf(y, bh) + bh, bh) - m;
        float a = p.opacity;
        if (p.fade == PF_PATH) { float go = (y + m) / bh; if (p.speed < 0) go = 1 - go; a *= std::min(1.f, go * 6) * std::max(0.f, 1 - go); }
        if (p.fade == PF_TWINKLE) a *= powf(0.5f + 0.5f * sinf(t * (1.f + 1.5f * r3) + ph), 2);
        float side = Px(T.side + 10);
        if (x > side && x < w - side && y > top + Px(T.header) - top && y < H - Px(T.footer)) a *= p.content;   // keep text readable
        if (a < 0.02f) continue;
        float ih = sz, iw = sz * img->GetWidth() / img->GetHeight();
        GraphicsState st = g.Save();
        g.TranslateTransform(x, y + top);
        if (p.spin) { g.RotateTransform(r4 * 180 + t * 40 * r4); g.ScaleTransform(1, 0.55f + 0.45f * cosf(t * (0.8f + r2) + ph)); }
        ImageAttributes ia; Attrs(ia, a);
        g.DrawImage(img, RectF(-iw / 2, -ih / 2, iw, ih), 0, 0, (float)img->GetWidth(), (float)img->GetHeight(), UnitPixel, &ia);
        g.Restore(st);
    }
    g.ResetClip();
}
// title = true: decorations of the title bar (area = the bar);
// otherwise the footer ones (area = the strip under the content).
void DrawDecos(Graphics& g, bool title, RectF area, float titleEnd, float rightLimit) {
    for (auto& d : T.decos) {
        if (d.anchor >= A_BACK_TOP_LEFT) continue;       // drawn by DrawBackground
        bool isTitle = d.anchor <= A_TITLE_RIGHT;
        if (isTitle != title) continue;
        Bitmap* img = d.image ? ThemeImage(T.dir, d.what) : nullptr;
        if (d.image && !img) continue;
        float h = Px(d.size), aspect = img ? (float)img->GetWidth() / img->GetHeight() : DoodleAspect(d.what), w = h * aspect;
        float x = 0, y;
        if (title) {
            y = area.Y + area.Height / 2 - h / 2 + Px(d.y);
            if (d.anchor == A_TITLE_LEFT) x = titleEnd + Px(10) + Px(d.x);
            else if (d.anchor == A_TITLE_CENTER) x = area.X + area.Width / 2 - w / 2 + Px(d.x);
            else x = rightLimit - w - Px(6) + Px(d.x);
        } else {
            y = area.Y + area.Height - h + Px(d.y);
            switch (d.anchor) {
            case A_FOOTER_LEFT:   x = area.X + Px(d.x); break;
            case A_FOOTER_CENTER: x = area.X + area.Width / 2 - w / 2 + Px(d.x); break;
            case A_FOOTER_RIGHT:  x = area.X + area.Width - w + Px(d.x); break;
            default:              x = area.X + Px(d.x); w = area.Width - 2 * Px(d.x); break;   // fill
            }
        }
        RectF box(x, y, w, h);
        if (img) {
            ImageAttributes ia; Attrs(ia, d.opacity);
            InterpolationMode im = g.GetInterpolationMode(); g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.DrawImage(img, box, 0, 0, (float)img->GetWidth(), (float)img->GetHeight(), UnitPixel, &ia);
            g.SetInterpolationMode(im);
        }
        else { Color c = RGBc(d.color); Doodle(g, d.what, box, d.hasColor ? &c : nullptr); }
    }
}
// Small picture of a theme for the theme picker: its preview image if it has
// one, otherwise a mini mixer drawn in its colours and surface style.
void ThemeThumb(Graphics& g, const Theme& t, RectF r) {
    Region old; g.GetClip(&old); g.SetClip(r, CombineModeIntersect);
    if (Bitmap* img = ThemeImage(t.dir, t.preview)) { g.DrawImage(img, r); g.SetClip(&old, CombineModeReplace); return; }
    Color bg = RGBc(t.colors[0]), panel = RGBc(t.colors[1]), acc = RGBc(t.colors[2]), fill = RGBc(t.colors[3]),
          text = RGBc(t.colors[4]), meter = RGBc(t.colors[6]), ink = t.hasInk ? RGBc(t.ink) : text;
    SolidBrush bb(bg); g.FillRectangle(&bb, r);
    RectF p(r.X + Px(7), r.Y + Px(7), r.Width - Px(14), r.Height - Px(14));
    if (t.surface == SURF_SOFT) {
        SoftShadow(g, p, Px(6), Px(2), Px(5), Mix(bg, text, 0.3f));
        SoftShadow(g, p, Px(6), -Px(2), Px(5), Lum(bg) > 0.3f ? C_WHITE : Mix(bg, C_WHITE, 0.1f));
        FillRound(g, p, Px(6), bg);
    } else if (t.surface == SURF_SKETCH) SketchBox(g, p, ink, Px(1.1f), (int)r.X);
    else { FillRound(g, p, Px(4) * t.corners, panel); GraphicsPath gp; RoundPath(gp, p, Px(4) * t.corners); Pen pn(Mix(panel, text, 0.15f), 1); g.DrawPath(&pn, &gp); }
    float vals[2] = { 0.62f, 0.38f };
    for (int i = 0; i < 2; i++) {
        float y = p.Y + p.Height * (0.33f + 0.34f * i), x0 = p.X + Px(8), x1 = p.X + p.Width - Px(8), fx = x0 + (x1 - x0) * vals[i];
        if (t.surface == SURF_SKETCH) {
            SketchLine(g, { x0, y }, { x1, y }, ink, Px(1.1f), i + (int)r.X);
            Crayon(g, RectF(x0, y - Px(2), fx - x0, Px(4)), fill, 1.1f, i + 3);
            Ball(g, fx, y, Px(4.5f), fill);
        } else {
            FillRound(g, RectF(x0, y - Px(2), x1 - x0, Px(4)), Px(2), Mix(bg, text, 0.12f));
            FillRound(g, RectF(x0, y - Px(2), fx - x0, Px(4)), Px(2), fill);
            SolidBrush kb(t.surface == SURF_FLAT ? panel : Mix(bg, C_WHITE, 0.5f)); g.FillEllipse(&kb, fx - Px(4.5f), y - Px(4.5f), Px(9), Px(9));
            SolidBrush db(acc); g.FillEllipse(&db, fx - Px(1.5f), y - Px(1.5f), Px(3), Px(3));
        }
    }
    // tiny meter
    for (int i = 0; i < 6; i++) {
        RectF seg(p.X + Px(8) + i * Px(6), p.Y + p.Height - Px(9), Px(4), Px(3));
        SolidBrush mb(i < 4 ? meter : Mix(bg, text, 0.15f)); g.FillRectangle(&mb, seg);
    }
    g.SetClip(&old, CombineModeReplace);
}
