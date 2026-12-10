// ============================================================================
//  PONG 
//  C++17 + raylib 5.x        Palette: sky blue / gold yellow / white
//
//  BUILD (needs raylib 5.0 or newer)
//    Windows (MSYS2 UCRT64):  pacman -S mingw-w64-ucrt-x86_64-raylib
//                             g++ pong.cpp -o pong.exe -std=c++17 -O2 -lraylib -lopengl32 -lgdi32 -lwinmm
//    macOS (Homebrew):        brew install raylib
//                             clang++ pong.cpp -o pong -std=c++17 -O2 $(pkg-config --cflags --libs raylib)
//    Linux:                   g++ pong.cpp -o pong -std=c++17 -O2 $(pkg-config --cflags --libs raylib)
//
//  OPTIONAL: drop any .ttf next to the executable and name it font.ttf
//  (Montserrat, Poppins, ...) for a nicer typeface. Otherwise a bold system
//  font is used, falling back to raylib's built-in font.
// ============================================================================
#include "raylib.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <vector>

// ----------------------------------------------------------------------------
//  Constants & palette
// ----------------------------------------------------------------------------
constexpr int   SCREEN_W     = 1280;
constexpr int   SCREEN_H     = 720;
constexpr float TAU_F        = 6.28318530718f;
constexpr float PADDLE_SPEED = 780.f;

static const Color C_SKY      = {135, 206, 235, 255};
static const Color C_GOLD     = {255, 196,  24, 255};
static const Color C_GOLD_LT  = {255, 228, 130, 255};
static const Color C_NAVY_TOP = {  6,  14,  32, 255};
static const Color C_NAVY_BOT = { 14,  40,  80, 255};
static const Color C_PANEL    = { 11,  27,  54, 255};
static const Color C_PANEL_HI = { 22,  56, 104, 255};
static const Color C_INK      = {  7,  17,  36, 255};
static const Color C_ARENA    = {  8,  21,  44, 255};

static const Rectangle ARENA = {40.f, 112.f, 1200.f, 568.f};

// ----------------------------------------------------------------------------
//  Small helpers
// ----------------------------------------------------------------------------
static float Clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float Lerpf(float a, float b, float t)    { return a + (b - a) * t; }

// Frame-rate independent smoothing toward a target.
static float Approach(float cur, float target, float rate, float dt) {
    return cur + (target - cur) * (1.f - expf(-rate * dt));
}

static Color Mix(Color a, Color b, float t) {
    t = Clampf(t, 0.f, 1.f);
    return Color{(unsigned char)Lerpf(a.r, b.r, t), (unsigned char)Lerpf(a.g, b.g, t),
                 (unsigned char)Lerpf(a.b, b.b, t), (unsigned char)Lerpf(a.a, b.a, t)};
}

static float Rand01()                      { return (float)GetRandomValue(0, 10000) / 10000.f; }
static float RandRange(float lo, float hi) { return Lerpf(lo, hi, Rand01()); }

// ----------------------------------------------------------------------------
//  Typography
// ----------------------------------------------------------------------------
static Font gFont;
static bool gFontOwned = false;

static void LoadUiFont() {
    gFont = GetFontDefault();
    const char* candidates[] = {
        "font.ttf", "assets/font.ttf",
        "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf",
        "/System/Library/Fonts/Supplemental/Arial Bold.ttf", "/Library/Fonts/Arial Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
    };
    for (const char* path : candidates) {
        if (!FileExists(path)) continue;
        Font f = LoadFontEx(path, 128, nullptr, 0);
        if (f.texture.id != 0 && f.texture.id != GetFontDefault().texture.id) {
            gFont = f;
            gFontOwned = true;
            break;
        }
    }
    if (gFontOwned) {
        GenTextureMipmaps(&gFont.texture);
        SetTextureFilter(gFont.texture, TEXTURE_FILTER_TRILINEAR);
    } else {
        SetTextureFilter(gFont.texture, TEXTURE_FILTER_BILINEAR);
    }
}

static Vector2 MeasureT(const char* t, float size, float sp = 0.f) { return MeasureTextEx(gFont, t, size, sp); }

static void DrawT(const char* t, float x, float y, float size, Color c, float sp = 0.f) {
    DrawTextEx(gFont, t, Vector2{x, y}, size, sp, c);
}

// Draw text centred on (cx, cy).
static void DrawTC(const char* t, float cx, float cy, float size, Color c, float sp = 0.f) {
    const Vector2 m = MeasureT(t, size, sp);
    DrawTextEx(gFont, t, Vector2{cx - m.x * 0.5f, cy - m.y * 0.5f}, size, sp, c);
}

// ----------------------------------------------------------------------------
//  Rounded shapes with glow
// ----------------------------------------------------------------------------
static void RRect(Rectangle r, float radiusPx, Color c) {
    const float rn = radiusPx / (std::min(r.width, r.height) * 0.5f);
    DrawRectangleRounded(r, Clampf(rn, 0.f, 1.f), 14, c);
}

static void RRectBordered(Rectangle r, float radiusPx, Color fill, Color border, float bw) {
    RRect(r, radiusPx, border);
    RRect(Rectangle{r.x + bw, r.y + bw, r.width - 2.f * bw, r.height - 2.f * bw},
          std::max(0.f, radiusPx - bw), fill);
}

static void RRectGlow(Rectangle r, float radiusPx, Color c, float strength) {
    if (strength <= 0.01f) return;
    for (int i = 5; i >= 1; --i) {
        const float g = (float)i * 5.f;
        RRect(Rectangle{r.x - g, r.y - g, r.width + 2.f * g, r.height + 2.f * g},
              radiusPx + g, Fade(c, strength * 0.055f));
    }
}

// ----------------------------------------------------------------------------
//  Audio (all sounds are synthesised at start-up, no asset files needed)
// ----------------------------------------------------------------------------
static bool  gAudioOk = false;
static Sound sHit, sWall, sScore, sWin, sClick, sSelect;

static Sound Synth(float f0, float f1, float dur, float vol, float harmonic = 0.25f) {
    const int sr = 44100;
    const int n  = (int)(sr * dur);
    short* data  = (short*)MemAlloc((unsigned int)n * sizeof(short));
    float phase  = 0.f;
    for (int i = 0; i < n; ++i) {
        const float t   = (float)i / (float)n;
        const float f   = Lerpf(f0, f1, t);
        phase += TAU_F * f / (float)sr;
        const float env = std::min(1.f, (float)i / (0.004f * sr)) * expf(-4.5f * t);
        const float s   = sinf(phase) + harmonic * sinf(2.f * phase);
        data[i] = (short)(Clampf(s * env * vol, -1.f, 1.f) * 32000.f);
    }
    Wave w;
    w.frameCount = (unsigned int)n;
    w.sampleRate = (unsigned int)sr;
    w.sampleSize = 16;
    w.channels   = 1;
    w.data       = data;
    Sound snd = LoadSoundFromWave(w);
    MemFree(data);
    return snd;
}

static void BuildSounds() {
    sHit    = Synth(520.f, 470.f, 0.10f, 0.55f);
    sWall   = Synth(330.f, 300.f, 0.07f, 0.40f, 0.10f);
    sScore  = Synth(520.f, 180.f, 0.45f, 0.55f, 0.35f);
    sWin    = Synth(300.f, 900.f, 0.70f, 0.50f, 0.30f);
    sClick  = Synth(880.f, 760.f, 0.05f, 0.35f, 0.15f);
    sSelect = Synth(620.f, 700.f, 0.06f, 0.30f, 0.10f);
}

static void Play(Sound s, float pitch = 1.f) {
    if (!gAudioOk) return;
    SetSoundPitch(s, pitch);
    PlaySound(s);
}

// ----------------------------------------------------------------------------
//  Settings & match configuration
// ----------------------------------------------------------------------------
enum class Screen { Main, Setup, Settings, Game };
enum class Mode   { Single, Two };

struct Settings {
    int  volume    = 70;
    bool trail     = true;
    bool particles = true;
    bool shake     = true;
    bool fps       = false;
};

struct MatchCfg {
    Mode mode       = Mode::Single;
    int  difficulty = 1;   // 0..3
    int  speed      = 5;   // 1..10
    int  winIdx     = 1;   // index into WIN_OPTS
};

static Settings gCfg;
static MatchCfg gMatch;

static const int         WIN_OPTS[]    = {3, 5, 7, 10, 15};
static const char*       WIN_LABELS[]  = {"3", "5", "7", "10", "15"};
static const char*       DIFF_LABELS[] = {"EASY", "MEDIUM", "HARD", "INSANE"};
static const char*       DIFF_DESC[]   = {
    "Relaxed opponent - slow and forgiving",
    "Balanced opponent - a fair challenge",
    "Sharp opponent - fast and accurate",
    "Near-perfect opponent - good luck",
};

static float gTime = 0.f;
static bool  gQuit = false;

// ----------------------------------------------------------------------------
//  Immediate-mode UI: buttons, selectors, sliders, toggles
//  Works with mouse and keyboard (Up/Down move, Left/Right adjust, Enter picks)
// ----------------------------------------------------------------------------
static void RowChrome(Rectangle r, float h) {
    RRectGlow(r, 16.f, C_GOLD, h * 0.5f);
    RRectBordered(r, 16.f, Mix(C_PANEL, C_PANEL_HI, h),
                  Mix(Fade(C_SKY, 0.25f), Fade(C_GOLD, 0.95f), h), 2.f);
    RRect(Rectangle{r.x + 12.f, r.y + r.height * 0.5f - 12.f - h * 6.f, 4.f, 24.f + h * 12.f},
          2.f, Fade(C_GOLD, 0.25f + 0.75f * h));
}

struct UIState {
    int   focus = 0, count = 0, prevCount = 1;
    bool  enabled = true, enter = false, left = false, right = false;
    bool  click = false, mouseMoved = false;
    Vector2 mouse = {0.f, 0.f};
    float hov[24] = {};
    float aux[24] = {};

    void Begin(bool en) {
        enabled = en;
        count   = 0;
        mouse   = GetMousePosition();
        const Vector2 md = GetMouseDelta();
        mouseMoved = (fabsf(md.x) + fabsf(md.y)) > 0.5f;
        click = en && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        enter = left = right = false;
        if (!en) return;
        if (IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN) || IsKeyPressed(KEY_S))
            focus = (focus + 1) % prevCount;
        if (IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP) || IsKeyPressed(KEY_W))
            focus = (focus + prevCount - 1) % prevCount;
        enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
        left  = IsKeyPressed(KEY_LEFT)  || IsKeyPressedRepeat(KEY_LEFT)  || IsKeyPressed(KEY_A);
        right = IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT) || IsKeyPressed(KEY_D);
    }

    void End() {
        prevCount = std::max(1, count);
        if (focus >= prevCount) focus = prevCount - 1;
    }

    // Shared bookkeeping for every widget. Returns the widget id.
    int Track(Rectangle r, bool& hovered, bool& focused, float& h) {
        const int id = std::min(count++, 23);
        hovered = enabled && CheckCollisionPointRec(mouse, r);
        if (hovered && mouseMoved) focus = id;
        focused = enabled && focus == id;
        hov[id] = Approach(hov[id], focused ? 1.f : 0.f, 16.f, GetFrameTime());
        h = hov[id];
        return id;
    }

    bool Button(const char* label, Rectangle r, bool primary = false) {
        bool hovered, focused; float h;
        Track(r, hovered, focused, h);
        const bool fired = (focused && enter) || (hovered && click);

        const float grow = h * 5.f;
        const Rectangle b = {r.x - grow, r.y - grow * 0.5f, r.width + grow * 2.f, r.height + grow};
        RRect(Rectangle{b.x, b.y + 6.f, b.width, b.height}, 18.f, Fade(BLACK, 0.35f));
        if (primary) {
            RRectGlow(b, 18.f, C_GOLD, h);
            RRectBordered(b, 18.f, Mix(C_GOLD, C_GOLD_LT, h), Mix(C_GOLD, WHITE, h * 0.6f), 2.f);
            DrawTC(label, b.x + b.width * 0.5f, b.y + b.height * 0.5f, 26.f, C_INK, 4.f);
        } else {
            RRectGlow(b, 18.f, C_SKY, h * 0.8f);
            RRectBordered(b, 18.f, Mix(C_PANEL, C_PANEL_HI, h),
                          Mix(Fade(C_SKY, 0.45f), C_GOLD, h), 2.f);
            DrawTC(label, b.x + b.width * 0.5f, b.y + b.height * 0.5f, 26.f, Mix(WHITE, C_GOLD, h), 4.f);
        }
        if (fired) Play(sClick);
        return fired;
    }

    // "< VALUE >" picker. Returns true when the value changed.
    bool Selector(const char* label, const char* const* opts, int n, int& idx, Rectangle r) {
        bool hovered, focused; float h;
        Track(r, hovered, focused, h);
        const Rectangle aL = {r.x + r.width - 260.f - 70.f, r.y, 70.f, r.height};
        const Rectangle aR = {r.x + r.width - 70.f,         r.y, 70.f, r.height};

        int delta = 0;
        if (focused) {
            if (left) delta = -1;
            if (right || enter) delta = 1;
        }
        if (hovered && click) delta = CheckCollisionPointRec(mouse, aL) ? -1 : 1;
        if (delta != 0) { idx = (idx + delta + n) % n; Play(sSelect); }

        RowChrome(r, h);
        const float cy = r.y + r.height * 0.5f;
        DrawT(label, r.x + 34.f, cy - 12.f, 24.f, Mix(C_SKY, WHITE, h * 0.6f), 3.f);
        const Color arrow = Mix(Fade(WHITE, 0.4f), C_GOLD, h);
        DrawTC("<", aL.x + 35.f, cy, 30.f, arrow, 0.f);
        DrawTC(">", aR.x + 35.f, cy, 30.f, arrow, 0.f);
        DrawTC(opts[idx], (aL.x + aL.width + aR.x) * 0.5f, cy, 28.f, C_GOLD, 3.f);
        return delta != 0;
    }

    bool Slider(const char* label, int& v, int lo, int hi, int step, const char* suffix, Rectangle r) {
        bool hovered, focused; float h;
        const int id = Track(r, hovered, focused, h);
        const Rectangle track = {r.x + r.width * 0.38f, r.y + r.height * 0.5f - 4.f,
                                 r.width * 0.62f - 130.f, 8.f};
        const Rectangle hit = {track.x - 16.f, r.y, track.width + 32.f, r.height};

        const int old = v;
        if (focused) {
            if (left)  v -= step;
            if (right) v += step;
        }
        if (enabled && CheckCollisionPointRec(mouse, hit) && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            focus = id;
            const float t = Clampf((mouse.x - track.x) / track.width, 0.f, 1.f);
            const int   n = (hi - lo) / step;
            v = lo + (int)std::lround(t * (float)n) * step;
        }
        v = std::max(lo, std::min(hi, v));
        const bool changed = (v != old);
        if (changed) Play(sSelect);

        RowChrome(r, h);
        const float cy = r.y + r.height * 0.5f;
        DrawT(label, r.x + 34.f, cy - 12.f, 24.f, Mix(C_SKY, WHITE, h * 0.6f), 3.f);
        RRect(track, 4.f, Fade(WHITE, 0.14f));
        const float k = (hi > lo) ? (float)(v - lo) / (float)(hi - lo) : 0.f;
        RRect(Rectangle{track.x, track.y, std::max(8.f, track.width * k), track.height}, 4.f, C_GOLD);
        const Vector2 knob = {track.x + track.width * k, track.y + 4.f};
        DrawCircleV(knob, 15.f + h * 2.f, Fade(C_GOLD, 0.25f));
        DrawCircleV(knob, 10.f, WHITE);
        DrawTC(TextFormat("%d%s", v, suffix), r.x + r.width - 56.f, cy, 26.f, C_GOLD, 2.f);
        return changed;
    }

    bool Toggle(const char* label, bool& v, Rectangle r) {
        bool hovered, focused; float h;
        const int id = Track(r, hovered, focused, h);
        const bool flip = (focused && (enter || left || right)) || (hovered && click);
        if (flip) { v = !v; Play(sSelect); }
        aux[id] = Approach(aux[id], v ? 1.f : 0.f, 18.f, GetFrameTime());

        RowChrome(r, h);
        const float cy = r.y + r.height * 0.5f;
        DrawT(label, r.x + 34.f, cy - 12.f, 24.f, Mix(C_SKY, WHITE, h * 0.6f), 3.f);
        const Rectangle pill = {r.x + r.width - 112.f, cy - 17.f, 76.f, 34.f};
        RRectBordered(pill, 17.f, Mix(C_PANEL, C_GOLD, aux[id]),
                      Mix(Fade(C_SKY, 0.5f), C_GOLD_LT, aux[id]), 2.f);
        const Vector2 kn = {Lerpf(pill.x + 17.f, pill.x + pill.width - 17.f, aux[id]), pill.y + 17.f};
        DrawCircleV(kn, 11.f, Mix(C_SKY, WHITE, aux[id]));
        return flip;
    }
};

static UIState gUI;

// ----------------------------------------------------------------------------
//  Screen transitions (fade out -> switch -> fade in)
// ----------------------------------------------------------------------------
static Screen gScreen = Screen::Main, gPending = Screen::Main;
static bool   gTransitioning = false;
static float  gFade = 1.f;   // starts black and fades in

static void GoTo(Screen s) {
    if (gTransitioning) return;
    gPending = s;
    gTransitioning = true;
}

// ----------------------------------------------------------------------------
//  Ambient background: gradient, soft glow, drifting motes, attract-mode ball
// ----------------------------------------------------------------------------
struct Mote { float x, y, vy, size, phase; };
static std::vector<Mote> gMotes;

static void InitMotes() {
    for (int i = 0; i < 70; ++i)
        gMotes.push_back(Mote{RandRange(0.f, SCREEN_W), RandRange(0.f, SCREEN_H),
                              RandRange(6.f, 22.f), RandRange(1.2f, 3.2f), RandRange(0.f, TAU_F)});
}

static void UpdateMotes(float dt) {
    for (Mote& m : gMotes) {
        m.y -= m.vy * dt;
        m.phase += dt;
        if (m.y < -10.f) { m.y = SCREEN_H + 10.f; m.x = RandRange(0.f, SCREEN_W); }
    }
}

static void DrawBackground() {
    DrawRectangleGradientV(0, 0, SCREEN_W, SCREEN_H, C_NAVY_TOP, C_NAVY_BOT);
    for (int i = 0; i < 6; ++i)
        DrawCircleV(Vector2{SCREEN_W * 0.5f, SCREEN_H * 1.08f}, 260.f + i * 85.f, Fade(C_SKY, 0.018f));
    int idx = 0;
    for (const Mote& m : gMotes) {
        const float a = 0.10f + 0.22f * (0.5f + 0.5f * sinf(m.phase * 1.3f));
        DrawCircleV(Vector2{m.x, m.y}, m.size, Fade((idx++ % 5 == 0) ? C_GOLD : C_SKY, a));
    }
}

struct Attract {
    Vector2 p = {320.f, 420.f};
    Vector2 v = {340.f, 230.f};
    std::vector<Vector2> trail;
    float timer = 0.f;
};
static Attract gAtt;

static void UpdateAttract(float dt) {
    gAtt.p.x += gAtt.v.x * dt;
    gAtt.p.y += gAtt.v.y * dt;
    if (gAtt.p.x < 24.f)                { gAtt.p.x = 24.f;                gAtt.v.x =  fabsf(gAtt.v.x); }
    if (gAtt.p.x > SCREEN_W - 24.f)     { gAtt.p.x = SCREEN_W - 24.f;     gAtt.v.x = -fabsf(gAtt.v.x); }
    if (gAtt.p.y < 24.f)                { gAtt.p.y = 24.f;                gAtt.v.y =  fabsf(gAtt.v.y); }
    if (gAtt.p.y > SCREEN_H - 24.f)     { gAtt.p.y = SCREEN_H - 24.f;     gAtt.v.y = -fabsf(gAtt.v.y); }
    gAtt.timer += dt;
    while (gAtt.timer > 1.f / 80.f) {
        gAtt.timer -= 1.f / 80.f;
        gAtt.trail.push_back(gAtt.p);
        if (gAtt.trail.size() > 40) gAtt.trail.erase(gAtt.trail.begin());
    }
}

static void DrawAttract() {
    const size_t n = gAtt.trail.size();
    for (size_t i = 0; i < n; ++i) {
        const float k = (float)(i + 1) / (float)n;
        DrawCircleV(gAtt.trail[i], 3.f + 8.f * k, Fade(C_SKY, 0.10f * k));
    }
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 5; i >= 1; --i) DrawCircleV(gAtt.p, 10.f + i * 5.f, Fade(C_GOLD, 0.035f));
    EndBlendMode();
    DrawCircleV(gAtt.p, 10.f, Fade(WHITE, 0.55f));
}

// ----------------------------------------------------------------------------
//  The game itself
// ----------------------------------------------------------------------------
enum class Phase { Serve, Play, Paused, Over };

struct Paddle {
    float x = 0.f, y = 0.f, w = 18.f, h = 120.f, vy = 0.f, flash = 0.f;
    Color color = WHITE;
    float cy() const { return y + h * 0.5f; }
    Rectangle rect() const { return Rectangle{x, y, w, h}; }
};

struct Spark { Vector2 p, v; float life, maxLife, size; Color c; };

// maxSpeed : paddle speed cap (px/s)          reaction : seconds between re-aims
// error    : aim wobble (x paddle half-height) missBase / missPerHit : chance the AI
//            misjudges a return = missBase + missPerHit * (hits in this rally)
struct AIParams { float maxSpeed, reaction, error, missBase, missPerHit; };
static const AIParams AI_TABLE[4] = {
    { 340.f, 0.30f, 0.60f, 0.220f, 0.0150f},   // easy
    { 540.f, 0.17f, 0.50f, 0.090f, 0.0080f},   // medium
    { 780.f, 0.08f, 0.35f, 0.040f, 0.0050f},   // hard
    { 950.f, 0.05f, 0.15f, 0.012f, 0.0025f},   // insane
};

static float KeyAxis(int upKey, int downKey) {
    return (IsKeyDown(downKey) ? 1.f : 0.f) - (IsKeyDown(upKey) ? 1.f : 0.f);
}

struct Game {
    Paddle  L, R;
    Vector2 ball = {0.f, 0.f}, vel = {0.f, 0.f};
    float   ballR = 11.f, speed = 0.f, baseSpeed = 0.f;
    int     scoreL = 0, scoreR = 0, winScore = 5, winner = 0;
    Phase   phase = Phase::Serve, resumePhase = Phase::Serve;
    float   serveTimer = 0.f, overTimer = 0.f;
    int     serveDir = 1, lastCount = 0;
    float   aiTargetY = 0.f, aiTimer = 0.f, aiError = 0.f, aiMissMag = 0.f;
    bool    aiMiss = false;
    int     rally = 0;
    float   shake = 0.f, popL = 0.f, popR = 0.f;
    Color   lastHit = WHITE;
    std::vector<Vector2> trail;
    float   trailTimer = 0.f;
    std::vector<Spark> sparks;

    bool OverlayActive() const { return phase == Phase::Paused || (phase == Phase::Over && overTimer > 1.2f); }

    // ---- setup -------------------------------------------------------------
    void Start() {
        winScore  = WIN_OPTS[gMatch.winIdx];
        baseSpeed = 330.f + 62.f * (float)gMatch.speed;      // 392 .. 950 px/s
        scoreL = scoreR = 0;
        winner = 0;
        overTimer = 0.f;
        L = Paddle();
        R = Paddle();
        L.x = ARENA.x + 26.f;
        R.x = ARENA.x + ARENA.width - 26.f - R.w;
        L.y = R.y = ARENA.y + ARENA.height * 0.5f - L.h * 0.5f;
        L.color = C_SKY;
        R.color = C_GOLD;
        sparks.clear();
        shake = popL = popR = 0.f;
        aiTargetY = ARENA.y + ARENA.height * 0.5f;
        aiTimer = 0.f;
        RerollAIError();
        Serve(GetRandomValue(0, 1) ? 1 : -1);
    }

    // Decide how the AI will handle its next return: a small aim wobble, or (sometimes)
    // a genuine misjudgement that puts the paddle just wide of the ball.
    void RerollAIError() {
        const AIParams& P = AI_TABLE[gMatch.difficulty];
        const float pMiss = Clampf(P.missBase + P.missPerHit * (float)rally, 0.f, 0.85f);
        aiMiss    = Rand01() < pMiss;
        aiMissMag = R.h * 0.5f + ballR + RandRange(14.f, 55.f);
        aiError   = RandRange(-1.f, 1.f) * P.error * R.h * 0.5f;
    }

    void Serve(int dir) {
        ball = Vector2{ARENA.x + ARENA.width * 0.5f, ARENA.y + ARENA.height * 0.5f};
        vel = Vector2{0.f, 0.f};
        speed = baseSpeed;
        serveDir = dir;
        rally = 0;
        phase = Phase::Serve;
        serveTimer = 1.5f;
        lastCount = 4;
        trail.clear();
        lastHit = WHITE;
    }

    void Launch() {
        const float ang = RandRange(-0.5f, 0.5f);
        vel = Vector2{(float)serveDir * cosf(ang) * speed, sinf(ang) * speed};
        phase = Phase::Play;
        if (serveDir > 0) RerollAIError();
    }

    // ---- effects -----------------------------------------------------------
    void Burst(Vector2 p, Vector2 dir, Color c, int n, float spread = 1.f) {
        if (!gCfg.particles) return;
        const float base = atan2f(dir.y, dir.x);
        for (int i = 0; i < n; ++i) {
            const float a = base + RandRange(-0.95f, 0.95f);
            const float s = RandRange(120.f, 460.f) * spread;
            Spark sp;
            sp.p = p;
            sp.v = Vector2{cosf(a) * s, sinf(a) * s};
            sp.life = sp.maxLife = RandRange(0.25f, 0.6f);
            sp.size = RandRange(1.8f, 4.2f);
            sp.c = (i % 3 == 0) ? WHITE : c;
            sparks.push_back(sp);
        }
    }

    void Confetti(int n) {
        if (!gCfg.particles) return;
        const Color cols[3] = {C_SKY, C_GOLD, WHITE};
        for (int i = 0; i < n; ++i) {
            Spark sp;
            sp.p = Vector2{RandRange(ARENA.x, ARENA.x + ARENA.width), ARENA.y + 8.f};
            sp.v = Vector2{RandRange(-120.f, 120.f), RandRange(80.f, 420.f)};
            sp.life = sp.maxLife = RandRange(0.9f, 1.8f);
            sp.size = RandRange(2.5f, 5.5f);
            sp.c = cols[GetRandomValue(0, 2)];
            sparks.push_back(sp);
        }
    }

    void UpdateSparks(float dt) {
        const float f = std::max(0.f, 1.f - 2.2f * dt);
        for (Spark& s : sparks) {
            s.p.x += s.v.x * dt;
            s.p.y += s.v.y * dt;
            s.v.x *= f;
            s.v.y *= f;
            s.life -= dt;
        }
        sparks.erase(std::remove_if(sparks.begin(), sparks.end(),
                                    [](const Spark& s) { return s.life <= 0.f; }),
                     sparks.end());
    }

    // ---- paddles -----------------------------------------------------------
    void Move(Paddle& p, float dt) {
        p.y += p.vy * dt;
        const float top = ARENA.y + 8.f;
        const float bot = ARENA.y + ARENA.height - 8.f - p.h;
        if (p.y < top) { p.y = top; p.vy = 0.f; }
        if (p.y > bot) { p.y = bot; p.vy = 0.f; }
    }

    void ControlHuman(Paddle& p, float axis, float dt) {
        p.vy = Approach(p.vy, axis * PADDLE_SPEED, axis != 0.f ? 16.f : 24.f, dt);
        Move(p, dt);
    }

    // Where the ball will cross x = tx, folding wall bounces.
    float PredictY(float tx) const {
        const float lo = ARENA.y + ballR, hi = ARENA.y + ARENA.height - ballR, span = hi - lo;
        if (vel.x <= 1.f) return ARENA.y + ARENA.height * 0.5f;
        const float t = (tx - ball.x) / vel.x;
        const float y = ball.y + vel.y * t;
        float m = fmodf(y - lo, 2.f * span);
        if (m < 0.f) m += 2.f * span;
        if (m > span) m = 2.f * span - m;
        return lo + m;
    }

    void UpdateAI(float dt) {
        const AIParams& P = AI_TABLE[gMatch.difficulty];
        aiTimer -= dt;
        if (aiTimer <= 0.f) {
            aiTimer = P.reaction;
            if (phase == Phase::Play && vel.x > 0.f) {
                const float pred = PredictY(R.x - ballR);
                float off = aiError;
                if (aiMiss) off = (pred > ARENA.y + ARENA.height * 0.5f ? -1.f : 1.f) * aiMissMag;
                aiTargetY = pred + off;
            } else {
                aiTargetY = Lerpf(aiTargetY, ARENA.y + ARENA.height * 0.5f, 0.6f);
            }
        }
        const float diff = aiTargetY - R.cy();
        const float want = (fabsf(diff) < 6.f) ? 0.f : Clampf(diff * 8.f, -P.maxSpeed, P.maxSpeed);
        R.vy = Approach(R.vy, want, 14.f, dt);
        Move(R, dt);
    }

    // ---- ball --------------------------------------------------------------
    void HitPaddle(Paddle& p, float dir) {
        const float rel = Clampf((ball.y - p.cy()) / (p.h * 0.5f), -1.f, 1.f);
        float ang = rel * 0.92f + Clampf(p.vy / 1800.f, -0.12f, 0.12f);   // aim + a touch of "spin"
        ang = Clampf(ang, -1.05f, 1.05f);
        speed = std::min(speed * 1.03f, baseSpeed * 1.5f);
        vel = Vector2{dir * cosf(ang) * speed, sinf(ang) * speed};
        ball.x = (dir > 0.f) ? p.x + p.w + ballR : p.x - ballR;
        p.flash = 1.f;
        lastHit = p.color;
        shake = std::max(shake, 3.5f);
        Play(sHit, 0.9f + 0.3f * (speed / (baseSpeed * 1.5f)));
        Burst(ball, Vector2{dir, 0.f}, p.color, 14);
        ++rally;
        if (&p == &L) RerollAIError();
    }

    void WallHit(float awayY) {
        Play(sWall);
        Burst(ball, Vector2{0.f, awayY}, Fade(WHITE, 0.9f), 7, 0.6f);
    }

    void ScorePoint(int side) {   // 1 = left player scored, 2 = right player scored
        if (side == 1) { ++scoreL; popL = 1.f; } else { ++scoreR; popR = 1.f; }
        shake = 16.f;
        const float edgeX = (side == 1) ? ARENA.x + ARENA.width - 6.f : ARENA.x + 6.f;
        Burst(Vector2{edgeX, ball.y}, Vector2{(side == 1) ? -1.f : 1.f, 0.f},
              (side == 1) ? C_SKY : C_GOLD, 36, 1.4f);
        if (scoreL >= winScore || scoreR >= winScore) {
            phase = Phase::Over;
            winner = side;
            overTimer = 0.f;
            trail.clear();
            Play(sWin);
            Confetti(110);
        } else {
            Play(sScore);
            Serve(side == 1 ? 1 : -1);
        }
    }

    void StepBall(float dt) {
        const float dist  = sqrtf(vel.x * vel.x + vel.y * vel.y) * dt;
        const int   steps = std::max(1, (int)ceilf(dist / 5.f));   // sub-steps: no tunnelling at high speed
        const float sdt   = dt / (float)steps;
        const float top   = ARENA.y + ballR;
        const float bot   = ARENA.y + ARENA.height - ballR;
        for (int i = 0; i < steps && phase == Phase::Play; ++i) {
            ball.x += vel.x * sdt;
            ball.y += vel.y * sdt;
            if (ball.y < top)      { ball.y = top; vel.y =  fabsf(vel.y); WallHit( 1.f); }
            else if (ball.y > bot) { ball.y = bot; vel.y = -fabsf(vel.y); WallHit(-1.f); }

            if (vel.x < 0.f && ball.x > L.x && CheckCollisionCircleRec(ball, ballR, L.rect())) HitPaddle(L,  1.f);
            else if (vel.x > 0.f && ball.x < R.x + R.w && CheckCollisionCircleRec(ball, ballR, R.rect())) HitPaddle(R, -1.f);

            if (ball.x + ballR < ARENA.x)                     ScorePoint(2);
            else if (ball.x - ballR > ARENA.x + ARENA.width)  ScorePoint(1);
        }
    }

    // ---- per-frame update --------------------------------------------------
    void Update(float dt) {
        const bool pausePressed = IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_P);
        if (phase == Phase::Paused) {
            if (pausePressed) { phase = resumePhase; gUI.focus = 0; }
            return;
        }
        if (phase != Phase::Over && pausePressed) {
            resumePhase = phase;
            phase = Phase::Paused;
            gUI.focus = 0;
            return;
        }

        L.flash = Approach(L.flash, 0.f, 9.f, dt);
        R.flash = Approach(R.flash, 0.f, 9.f, dt);
        shake   = Approach(shake,   0.f, 10.f, dt);
        popL    = Approach(popL,    0.f, 7.f, dt);
        popR    = Approach(popR,    0.f, 7.f, dt);
        UpdateSparks(dt);

        if (phase == Phase::Over) { overTimer += dt; return; }

        // paddles (can move during the serve countdown too)
        float axisL = KeyAxis(KEY_W, KEY_S);
        if (gMatch.mode == Mode::Single) axisL += KeyAxis(KEY_UP, KEY_DOWN);
        ControlHuman(L, Clampf(axisL, -1.f, 1.f), dt);
        if (gMatch.mode == Mode::Two) ControlHuman(R, KeyAxis(KEY_UP, KEY_DOWN), dt);
        else                          UpdateAI(dt);

        if (phase == Phase::Serve) {
            serveTimer -= dt;
            const int n = (int)ceilf(serveTimer / 0.5f);
            if (n != lastCount && n >= 1) { lastCount = n; Play(sSelect, 0.8f + 0.1f * (float)(3 - n)); }
            if (serveTimer <= 0.f) Launch();
        } else {
            if (gCfg.trail) {
                trailTimer += dt;
                while (trailTimer >= 1.f / 90.f) {
                    trailTimer -= 1.f / 90.f;
                    trail.push_back(ball);
                    if (trail.size() > 26) trail.erase(trail.begin());
                }
            } else {
                trail.clear();
            }
            StepBall(dt);
        }
    }

    // ---- drawing -----------------------------------------------------------
    void DrawArena() const {
        const float cx = ARENA.x + ARENA.width * 0.5f;
        const float cy = ARENA.y + ARENA.height * 0.5f;
        RRectGlow(ARENA, 24.f, C_SKY, 0.9f);
        RRectBordered(ARENA, 24.f, C_ARENA, Fade(C_SKY, 0.7f), 2.f);
        // faint team-coloured goal washes
        DrawRectangleGradientH((int)ARENA.x + 10, (int)ARENA.y + 12, 240, (int)ARENA.height - 24,
                               Fade(C_SKY, 0.08f), Fade(C_SKY, 0.f));
        DrawRectangleGradientH((int)(ARENA.x + ARENA.width) - 250, (int)ARENA.y + 12, 240,
                               (int)ARENA.height - 24, Fade(C_GOLD, 0.f), Fade(C_GOLD, 0.08f));
        // centre line + ring
        for (float y = ARENA.y + 18.f; y < ARENA.y + ARENA.height - 18.f; y += 30.f)
            RRect(Rectangle{cx - 2.f, y, 4.f, 16.f}, 2.f, Fade(WHITE, 0.2f));
        DrawRing(Vector2{cx, cy}, 78.f, 80.f, 0.f, 360.f, 72, Fade(WHITE, 0.10f));
        // gold trim
        RRect(Rectangle{cx - 70.f, ARENA.y - 2.f, 140.f, 4.f}, 2.f, C_GOLD);
        RRect(Rectangle{cx - 70.f, ARENA.y + ARENA.height - 2.f, 140.f, 4.f}, 2.f, C_GOLD);
    }

    static void DrawPaddle(const Paddle& p) {
        const Rectangle r = p.rect();
        RRectGlow(r, 9.f, p.color, 0.55f + p.flash * 1.4f);
        RRect(r, 9.f, Mix(p.color, WHITE, p.flash * 0.65f));
        RRect(Rectangle{r.x + 3.f, r.y + 8.f, 4.f, r.height - 16.f}, 2.f, Fade(WHITE, 0.4f));
    }

    void DrawScore(int value, float cx, float cy, float pop, Color c) const {
        const float size = 80.f * (1.f + 0.28f * pop);
        DrawTC(TextFormat("%d", value), cx, cy, size, Fade(c, 0.25f), 0.f);
        DrawTC(TextFormat("%d", value), cx, cy - 1.f, size, Mix(c, WHITE, pop * 0.7f), 0.f);
    }

    void DrawHud() const {
        const float cx = SCREEN_W * 0.5f;
        const bool single = gMatch.mode == Mode::Single;
        char nameR[48];
        if (single) std::snprintf(nameR, sizeof nameR, "AI  -  %s", DIFF_LABELS[gMatch.difficulty]);
        else        std::snprintf(nameR, sizeof nameR, "PLAYER 2");

        DrawT(single ? "YOU" : "PLAYER 1", ARENA.x + 10.f, 28.f, 22.f, C_SKY, 5.f);
        const Vector2 mr = MeasureT(nameR, 22.f, 5.f);
        DrawT(nameR, ARENA.x + ARENA.width - mr.x - 10.f, 28.f, 22.f, C_GOLD, 5.f);

        DrawScore(scoreL, cx - 150.f, 62.f, popL, C_SKY);
        DrawScore(scoreR, cx + 150.f, 62.f, popR, C_GOLD);
        DrawTC(TextFormat("FIRST TO %d", winScore), cx, 62.f, 18.f, Fade(WHITE, 0.55f), 5.f);

        const Color hint = Fade(WHITE, 0.38f);
        DrawT(single ? "W / S   or   UP / DOWN" : "W / S", ARENA.x + 10.f, 692.f, 16.f, hint, 3.f);
        if (!single) {
            const Vector2 m = MeasureT("UP / DOWN", 16.f, 3.f);
            DrawT("UP / DOWN", ARENA.x + ARENA.width - m.x - 10.f, 692.f, 16.f, hint, 3.f);
        }
        DrawTC("ESC / P   PAUSE", cx, 700.f, 16.f, hint, 3.f);
    }

    void DrawPause() {
        const float cx = SCREEN_W * 0.5f;
        DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(C_INK, 0.74f));
        const Rectangle panel = {cx - 250.f, 170.f, 500.f, 380.f};
        RRectGlow(panel, 28.f, C_SKY, 0.8f);
        RRectBordered(panel, 28.f, C_PANEL, Fade(C_SKY, 0.6f), 2.f);
        DrawTC("PAUSED", cx, panel.y + 66.f, 56.f, WHITE, 10.f);
        RRect(Rectangle{cx - 40.f, panel.y + 112.f, 80.f, 4.f}, 2.f, C_GOLD);
        if (gUI.Button("RESUME", Rectangle{cx - 170.f, panel.y + 150.f, 340.f, 60.f}, true)) {
            phase = resumePhase;
            gUI.focus = 0;
        }
        if (gUI.Button("RESTART", Rectangle{cx - 170.f, panel.y + 226.f, 340.f, 56.f})) {
            Start();
            gUI.focus = 0;
        }
        if (gUI.Button("MAIN MENU", Rectangle{cx - 170.f, panel.y + 298.f, 340.f, 56.f})) GoTo(Screen::Main);
    }

    void DrawOver() {
        const float cx = SCREEN_W * 0.5f;
        const float a  = Clampf((overTimer - 0.6f) / 0.6f, 0.f, 1.f);
        if (a <= 0.f) return;
        DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(C_INK, 0.72f * a));
        const bool single = gMatch.mode == Mode::Single;
        const char* title = (winner == 1) ? (single ? "YOU WIN" : "PLAYER 1 WINS")
                                          : (single ? "AI WINS" : "PLAYER 2 WINS");
        const Color tc = (winner == 1) ? C_SKY : C_GOLD;
        const Rectangle panel = {cx - 310.f, 150.f + (1.f - a) * 24.f, 620.f, 420.f};
        RRectGlow(panel, 28.f, tc, 0.8f * a);
        RRectBordered(panel, 28.f, Fade(C_PANEL, a), Fade(tc, 0.85f * a), 2.f);
        DrawTC(title, cx, panel.y + 72.f, 60.f, Fade(tc, a), 6.f);
        DrawTC("FINAL SCORE", cx, panel.y + 140.f, 20.f, Fade(WHITE, 0.55f * a), 8.f);
        DrawTC(TextFormat("%d  -  %d", scoreL, scoreR), cx, panel.y + 205.f, 96.f, Fade(WHITE, a), 4.f);
        if (overTimer > 1.2f) {
            if (gUI.Button("REMATCH", Rectangle{cx - 190.f, panel.y + 270.f, 380.f, 62.f}, true)) {
                Start();
                gUI.focus = 0;
            }
            if (gUI.Button("MAIN MENU", Rectangle{cx - 190.f, panel.y + 344.f, 380.f, 56.f})) GoTo(Screen::Main);
        }
    }

    void Draw() {
        const float cx = SCREEN_W * 0.5f;

        Camera2D cam = {};
        cam.zoom = 1.f;
        if (gCfg.shake && shake > 0.05f) cam.offset = Vector2{RandRange(-shake, shake), RandRange(-shake, shake)};
        BeginMode2D(cam);
        DrawArena();

        // trail + ball sit behind the paddles
        const size_t n = trail.size();
        for (size_t i = 0; i < n; ++i) {
            const float k = (float)(i + 1) / (float)n;
            DrawCircleV(trail[i], ballR * (0.35f + 0.65f * k), Fade(Mix(lastHit, WHITE, 0.35f), 0.30f * k));
        }
        if (phase != Phase::Over) {
            const float r = (phase == Phase::Serve) ? ballR * (1.f + 0.10f * sinf(gTime * 9.f)) : ballR;
            BeginBlendMode(BLEND_ADDITIVE);
            for (int i = 6; i >= 1; --i) DrawCircleV(ball, r + (float)i * 4.5f, Fade(lastHit, 0.055f));
            EndBlendMode();
            DrawCircleV(ball, r, WHITE);
        }
        DrawPaddle(L);
        DrawPaddle(R);

        BeginBlendMode(BLEND_ADDITIVE);
        for (const Spark& s : sparks) {
            const float k = s.life / s.maxLife;
            DrawCircleV(s.p, s.size * (0.4f + 0.6f * k), Fade(s.c, k));
        }
        EndBlendMode();
        EndMode2D();

        DrawHud();

        if (phase == Phase::Serve && serveTimer > 0.f) {
            const int   num    = std::max(1, (int)ceilf(serveTimer / 0.5f));
            const float within = serveTimer - (float)(num - 1) * 0.5f;
            const float f      = Clampf(within / 0.5f, 0.f, 1.f);
            DrawTC(TextFormat("%d", num), cx, ARENA.y + 130.f, 90.f + (1.f - f) * 50.f,
                   Fade(C_GOLD, Clampf(f * 1.8f, 0.f, 1.f)), 0.f);
        }

        if (phase == Phase::Paused) DrawPause();
        else if (phase == Phase::Over) DrawOver();
    }
};

static Game gGame;

// ----------------------------------------------------------------------------
//  Menu screens
// ----------------------------------------------------------------------------
static void DrawHeader(const char* title, const char* sub) {
    const float cx = SCREEN_W * 0.5f;
    DrawTC(sub, cx, 58.f, 18.f, C_SKY, 9.f);
    DrawTC(title, cx, 104.f, 60.f, WHITE, 8.f);
    RRect(Rectangle{cx - 44.f, 148.f, 88.f, 4.f}, 2.f, C_GOLD);
}

static void DrawFooter(const char* text) {
    DrawTC(text, SCREEN_W * 0.5f, 696.f, 15.f, Fade(WHITE, 0.38f), 3.f);
}

static void ScreenMain() {
    const float cx  = SCREEN_W * 0.5f;
    const float bob = sinf(gTime * 1.3f) * 4.f;
    for (int i = 0; i < 5; ++i)
        DrawCircleV(Vector2{cx, 175.f + bob}, 110.f + (float)i * 38.f, Fade(C_SKY, 0.02f));
    DrawTC("PONG", cx, 180.f + bob, 160.f, Fade(C_SKY, 0.30f), 26.f);   // sky-blue echo
    DrawTC("PONG", cx, 172.f + bob, 160.f, C_GOLD, 26.f);

    DrawTC("Adham Edition", cx, 276.f, 22.f, C_SKY, 12.f);
    const float hw = MeasureT("Adham Edition", 22.f, 12.f).x * 0.5f;
    RRect(Rectangle{cx - hw - 130.f, 275.f, 100.f, 2.f}, 1.f, Fade(C_GOLD, 0.8f));
    RRect(Rectangle{cx + hw + 30.f,  275.f, 100.f, 2.f}, 1.f, Fade(C_GOLD, 0.8f));

    const float bw = 440.f, bh = 62.f, bx = cx - bw * 0.5f;
    if (gUI.Button("SINGLE PLAYER", Rectangle{bx, 330.f, bw, bh}, true)) { gMatch.mode = Mode::Single; GoTo(Screen::Setup); }
    if (gUI.Button("TWO PLAYERS",   Rectangle{bx, 408.f, bw, bh}))       { gMatch.mode = Mode::Two;    GoTo(Screen::Setup); }
    if (gUI.Button("SETTINGS",      Rectangle{bx, 486.f, bw, bh}))       GoTo(Screen::Settings);
    if (gUI.Button("QUIT",          Rectangle{bx, 564.f, bw, bh}))       gQuit = true;

    DrawFooter("UP / DOWN  NAVIGATE        ENTER  SELECT        MOUSE  ALSO WORKS");
}

static void ScreenSetup() {
    const float cx     = SCREEN_W * 0.5f;
    const bool  single = gMatch.mode == Mode::Single;
    DrawHeader(single ? "SINGLE PLAYER" : "TWO PLAYERS", "MATCH SETUP");

    const float rw = 720.f, rh = 64.f, gap = 14.f, x = cx - rw * 0.5f;
    float y = 196.f;
    if (single) {
        gUI.Selector("DIFFICULTY", DIFF_LABELS, 4, gMatch.difficulty, Rectangle{x, y, rw, rh});
        y += rh + gap;
    }
    gUI.Slider("BALL SPEED", gMatch.speed, 1, 10, 1, "", Rectangle{x, y, rw, rh});
    y += rh + gap;
    gUI.Selector("FIRST TO", WIN_LABELS, 5, gMatch.winIdx, Rectangle{x, y, rw, rh});
    y += rh + gap;

    if (single) DrawTC(DIFF_DESC[gMatch.difficulty], cx, y + 8.f, 18.f, Fade(WHITE, 0.55f), 2.f);
    else        DrawTC("PLAYER 1:  W / S          PLAYER 2:  UP / DOWN", cx, y + 8.f, 18.f, Fade(WHITE, 0.55f), 2.f);
    y += 38.f;

    if (gUI.Button("START MATCH", Rectangle{x, y, rw, 68.f}, true)) GoTo(Screen::Game);
    y += 68.f + 16.f;
    if (gUI.Button("BACK", Rectangle{x, y, rw, 60.f})) GoTo(Screen::Main);

    DrawFooter("UP / DOWN  MOVE        LEFT / RIGHT  ADJUST        ENTER  SELECT        ESC  BACK");
}

static void ScreenSettings() {
    const float cx = SCREEN_W * 0.5f;
    DrawHeader("SETTINGS", "PREFERENCES");

    const float rw = 720.f, rh = 60.f, gap = 12.f, x = cx - rw * 0.5f;
    float y = 196.f;
    gUI.Slider("VOLUME", gCfg.volume, 0, 100, 10, "%", Rectangle{x, y, rw, rh});   y += rh + gap;
    gUI.Toggle("BALL TRAIL",   gCfg.trail,     Rectangle{x, y, rw, rh});            y += rh + gap;
    gUI.Toggle("PARTICLES",    gCfg.particles, Rectangle{x, y, rw, rh});            y += rh + gap;
    gUI.Toggle("SCREEN SHAKE", gCfg.shake,     Rectangle{x, y, rw, rh});            y += rh + gap;
    gUI.Toggle("SHOW FPS",     gCfg.fps,       Rectangle{x, y, rw, rh});            y += rh + gap + 6.f;
    if (gUI.Button("BACK", Rectangle{x, y, rw, 60.f}, true)) GoTo(Screen::Main);

    DrawFooter("UP / DOWN  MOVE        LEFT / RIGHT  ADJUST        ENTER  TOGGLE        ESC  BACK");
}

static void UpdateTransition(float dt) {
    if (gTransitioning) {
        gFade = std::min(1.f, gFade + dt * 5.5f);
        if (gFade >= 1.f) {
            gScreen = gPending;
            gTransitioning = false;
            gUI.focus = 0;
            gUI.prevCount = 1;
            if (gScreen == Screen::Game) gGame.Start();
        }
    } else if (gFade > 0.f) {
        gFade = std::max(0.f, gFade - dt * 4.5f);
    }
}

// ----------------------------------------------------------------------------
//  Entry point
// ----------------------------------------------------------------------------
int main() {
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    InitWindow(SCREEN_W, SCREEN_H, "PONG - Adham Edition");
    SetExitKey(KEY_NULL);                 // ESC is used for pause/back, not quit
    SetTargetFPS(240);
    SetRandomSeed((unsigned int)std::time(nullptr));

    InitAudioDevice();
    gAudioOk = IsAudioDeviceReady();
    if (gAudioOk) BuildSounds();
    LoadUiFont();
    InitMotes();

    while (!WindowShouldClose() && !gQuit) {
        const float dt = std::min(GetFrameTime(), 1.f / 30.f);
        gTime += dt;
        if (gAudioOk) SetMasterVolume((float)gCfg.volume / 100.f);

        UpdateTransition(dt);
        UpdateMotes(dt);
        UpdateAttract(dt);
        if (gScreen == Screen::Game && !gTransitioning) gGame.Update(dt);

        bool uiOn = !gTransitioning && gFade < 0.5f;
        if (gScreen == Screen::Game) uiOn = uiOn && gGame.OverlayActive();

        BeginDrawing();
        DrawBackground();
        if (gScreen != Screen::Game) DrawAttract();

        gUI.Begin(uiOn);
        switch (gScreen) {
            case Screen::Main:     ScreenMain();     break;
            case Screen::Setup:    ScreenSetup();    break;
            case Screen::Settings: ScreenSettings(); break;
            case Screen::Game:     gGame.Draw();     break;
        }
        gUI.End();

        // ESC / Backspace = back
        if (uiOn && (gScreen == Screen::Setup || gScreen == Screen::Settings) &&
            (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)))
            GoTo(Screen::Main);
        if (uiOn && gScreen == Screen::Game && gGame.phase == Phase::Over && IsKeyPressed(KEY_ESCAPE))
            GoTo(Screen::Main);

        if (gCfg.fps) DrawT(TextFormat("%d FPS", GetFPS()), 14.f, 8.f, 18.f, Fade(C_SKY, 0.85f), 2.f);
        if (gFade > 0.f) DrawRectangle(0, 0, SCREEN_W, SCREEN_H, Fade(C_INK, gFade));
        EndDrawing();
    }

    if (gAudioOk) {
        UnloadSound(sHit);  UnloadSound(sWall);  UnloadSound(sScore);
        UnloadSound(sWin);  UnloadSound(sClick); UnloadSound(sSelect);
    }
    CloseAudioDevice();
    if (gFontOwned) UnloadFont(gFont);
    CloseWindow();
    return 0;
}
