// engine.h - générateur de rythmes de batterie de l'Atelier Rythme, porté du JavaScript (atelier-rythme/index.html).
//
// SPDX-License-Identifier: MIT
//
// Tout est sans allocation dynamique : un motif (Pattern) est un bloc de données fixe que l'on peut copier.
// Ce code tourne dans un fil de calcul séparé, jamais dans le fil audio (il teste ~300 candidats).

#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace atl {

enum Track { KICK = 0, SNARE, CLAP, CHH, OHH, RIM, TOM, PERC, NTR };
constexpr int kMaxBar = 16;               // pas par mesure au maximum (4/4)
constexpr int kMaxBars = 4;
constexpr int kMaxSteps = kMaxBar * kMaxBars;

struct Cell { float v = 0.0f; float p = 1.0f; uint8_t r = 1; };   // vélocité (0 = vide), probabilité, roulement
struct TrackData { Cell c[kMaxSteps]; int len = 32; };              // len < N = piste en polymétrie
struct Pattern
{
    TrackData t[NTR];
    uint8_t ts = 0, bars = 2, style = 0, valid = 0;
};

// ----- mesures -------------------------------------------------------------
struct TimeSig { const char* name; int steps; int groups[4]; int ng; int perQ; int num, den; };
// perQ = pas par noire (le tempo de la MPC est toujours en noires)
static const TimeSig kTS[5] = {
    {"4/4", 16, {4, 4, 4, 4}, 4, 4, 4, 4},
    {"7/8", 14, {4, 4, 6, 0}, 3, 4, 7, 8},
    {"3/4", 12, {4, 4, 4, 0}, 3, 4, 3, 4},
    {"6/8", 12, {6, 6, 0, 0}, 2, 4, 6, 8},
    {"12/8", 12, {3, 3, 3, 3}, 4, 2, 12, 8},
};
constexpr int kNumTS = 5;

struct BarInfo { int n = 16, ng = 4; int w[kMaxBar], grp[kMaxBar], pos[kMaxBar], gsize[kMaxBar], gs[4]; };
inline BarInfo makeInfo(const TimeSig& ts)
{
    BarInfo b; b.n = ts.steps; b.ng = ts.ng; int i = 0;
    for (int gi = 0; gi < ts.ng; ++gi)
    {
        b.gs[gi] = i; const int g = ts.groups[gi];
        for (int p = 0; p < g; ++p, ++i)
        {
            b.w[i] = p == 0 ? (gi == 0 ? 4 : 3) : (g % 2 == 0 && p % 2 == 0) ? 2 : 1;
            b.grp[i] = gi; b.pos[i] = p; b.gsize[i] = g;
        }
    }
    return b;
}

// ----- styles ----------------------------------------------------------------
// Ordre des modèles : KICK, SNARE, CLAP, CHH, OHH, RIM, TOM, PERC (nullptr = absent du style)
struct Style { const char* name; float swing; int swingUnit; int kit; int perc; float ratchet; bool poly; const char* tpl[NTR]; };
enum Kit { K909 = 0, K808, KACOU, KDUSTY, KTECHNO, KBREAK, KDUB, KDUBSTEP, KJAZZ, NKITS };
enum Perc { PCOWBELL = 0, PCONGA, PBELL, PBLIP, PSHAKER, NPERC };
static const Style kStyles[] = {
    {"Libre", 0.00f, 16, K909, PCOWBELL, 0.15f, false, {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr}},
    {"Boom bap", 0.50f, 16, KDUSTY, PSHAKER, 0.0f, false, {"9.....5.8.6.....", "....9.......9...", nullptr, "7.5.7.5.7.5.7.5.", "..............4.", nullptr, nullptr, nullptr}},
    {"Trap", 0.00f, 16, K808, PBLIP, 0.35f, false, {"9......6..8.....", "........9.......", "........9.......", "8686868686868686", nullptr, nullptr, nullptr, nullptr}},
    {"Lo-fi", 0.60f, 16, KDUSTY, PSHAKER, 0.0f, false, {"9......5.7......", "....9.......9...", nullptr, "6.4.6.4.6.4.6.4.", nullptr, "...........3....", nullptr, nullptr}},
    {"House", 0.15f, 16, K909, PCOWBELL, 0.05f, false, {"9...9...9...9...", nullptr, "....9.......9...", "5..45..45..45..4", "..9...9...9...9.", ".......5......5.", nullptr, nullptr}},
    {"Techno", 0.00f, 16, KTECHNO, PBLIP, 0.10f, true, {"9...9...9...9...", nullptr, "....5.......5...", "5.5.5.5.5.5.5.5.", "..8...8...8...8.", "...5..5...5..5..", nullptr, nullptr}},
    {"Drum&bass", 0.00f, 16, KBREAK, PSHAKER, 0.08f, false, {"9.........9.....", "....9.......9...", nullptr, "7.7.7.7.7.7.7.7.", ".............6..", nullptr, nullptr, nullptr}},
    {"Rock", 0.00f, 16, KACOU, PCOWBELL, 0.0f, false, {"9.......9.6.....", "....9.......9...", nullptr, "8.6.8.6.8.6.8.6.", nullptr, nullptr, nullptr, nullptr}},
    {"Funk", 0.10f, 16, KACOU, PCOWBELL, 0.0f, false, {"9..6..7...6..5..", "....9..3.3..9..3", nullptr, "8686868686868686", "......5.........", nullptr, nullptr, nullptr}},
    {"Reggae", 0.35f, 8, KACOU, PCONGA, 0.0f, false, {"........9.......", nullptr, nullptr, "7.5.7.5.7.5.7.5.", "..............5.", "........9.......", nullptr, nullptr}},
    {"Dub", 0.25f, 8, KDUB, PCONGA, 0.0f, false, {"........9.......", nullptr, nullptr, "..6...6...6...6.", nullptr, "........9.......", nullptr, ".............5.."}},
    {"Dubstep", 0.00f, 16, KDUBSTEP, PBLIP, 0.15f, false, {"9.........7.....", "........9.......", "........9.......", "..6...6...6.6..6", nullptr, nullptr, nullptr, "......5.......5."}},
    {"Afrobeat", 0.10f, 16, KACOU, PBELL, 0.0f, false, {"9.....7...9...5.", "...4..6....4.6..", nullptr, "8686868686868686", "..........7.....", nullptr, nullptr, "9.9.9..9.9.9..9."}},
    {"Bossa", 0.00f, 16, KJAZZ, PCONGA, 0.0f, false, {"9..79..79..79..7", nullptr, nullptr, "6464646464646464", nullptr, "9..9..9...9..9..", nullptr, nullptr}},
    {"Jazz", 1.00f, 8, KJAZZ, PBELL, 0.0f, false, {"3.......3.......", "......3.....4...", nullptr, "9...9.7.9...9.7.", nullptr, "....7.......7...", nullptr, nullptr}},
    {"Reggaeton", 0.00f, 16, K808, PBLIP, 0.05f, false, {"9...9...9...9...", "...9..9....9..9.", nullptr, "8.8.8.8.8.8.8.8.", nullptr, nullptr, nullptr, nullptr}},
    {"UK garage", 0.55f, 16, K909, PSHAKER, 0.10f, false, {"9.........7.....", nullptr, "....9.......9...", "..7..37..37..37.", nullptr, "......5......5..", nullptr, nullptr}},
};
constexpr int kNumStyles = (int)(sizeof(kStyles) / sizeof(kStyles[0]));
inline bool hasDrums(const Style& s) { for (int i = 0; i < NTR; ++i) if (s.tpl[i]) return true; return false; }

// ----- hasard ------------------------------------------------------------------
struct Rng
{
    uint32_t s = 0x9e3779b9u;
    void seed(uint32_t x) { s = x ? x : 0x9e3779b9u; }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float f() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + f() * (b - a); }
    int randi(int a, int b) { if (b <= a) return a; int v = a + (int)(f() * (float)(b - a + 1)); return v > b ? b : v; }
    bool chance(float p) { return f() < p; }
};

inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline int imod(int a, int n) { return ((a % n) + n) % n; }
inline Cell hit(float v, float p = 1.0f, uint8_t r = 1) { Cell c; c.v = clampf(v, 0.1f, 1.0f); c.p = p; c.r = r; return c; }
inline Cell empty() { return Cell(); }

inline void euclid(int k, int n, uint8_t* out) { for (int i = 0; i < n; ++i) out[i] = ((i * k) % n) < k ? 1 : 0; }
inline void rotate(uint8_t* a, int n, int r) { uint8_t t[kMaxSteps]; for (int i = 0; i < n; ++i) t[i] = a[imod(i - r, n)]; std::memcpy(a, t, (size_t)n); }

inline float tplW(const char* str, const BarInfo& in, int i)
{
    if (!str) return 0.0f;
    const int g = in.gsize[i], p = in.pos[i], gi = in.grp[i];
    static const int map3[3] = {0, 2, 3};
    int mp = g == 4 ? p : g == 3 ? map3[p] : (int)std::fmin(3.0, std::round(p * 4.0 / g));
    const char ch = str[(gi % 4) * 4 + mp];
    return (ch == 0 || ch == '.') ? 0.0f : (float)(ch - '0') / 9.0f;
}

struct GenCtx
{
    const TimeSig* ts = &kTS[0];
    BarInfo info;
    int tsIdx = 0, bars = 2;
    float c = 0.5f, o = 0.6f;
    const Style* st = &kStyles[0];
    bool styled = false;               // le style a des modèles de batterie
    Rng* rng = nullptr;
    int n() const { return info.n; }
    int N() const { return info.n * bars; }
};
inline GenCtx makeCtx(int tsIdx, int bars, float c, float o, int style, Rng* r)
{
    GenCtx g; g.tsIdx = tsIdx; g.ts = &kTS[tsIdx]; g.info = makeInfo(*g.ts); g.bars = bars; g.c = c; g.o = o;
    g.st = &kStyles[style]; g.styled = hasDrums(*g.st); g.rng = r; return g;
}

inline float velFor(Rng& r, int w, float base) { return clampf(base + (w >= 3 ? 0.1f : w == 2 ? 0.0f : -0.12f) + r.range(-0.06f, 0.06f), 0.2f, 1.0f); }

// Pas d'ancrage de la grosse caisse : le 1, sauf quand le style laisse le 1 vide (one drop → le 3)
inline int kickAnchor(const GenCtx& g)
{
    const char* k = g.st->tpl[KICK];
    if (k && k[0] == '.') for (int i = 0; i < g.info.n; ++i) if (tplW(k, g.info, i) >= 0.95f) return i;
    return 0;
}
// Instruments qui jouent le « backbeat » : caisse claire / clap, ou rimshot si le style n'a ni l'un ni l'autre
inline int backIds(const GenCtx& g, int* ids)
{
    int n = 0; ids[n++] = SNARE; ids[n++] = CLAP;
    if (g.styled && !g.st->tpl[SNARE] && !g.st->tpl[CLAP] && g.st->tpl[RIM]) ids[n++] = RIM;
    return n;
}
inline int backbeats(const BarInfo& in, int* out)
{
    int n = 0;
    for (int i = 1; i < in.ng; i += 2) out[n++] = in.gs[i];
    if (n < 2 && in.ng > 2) { bool dup = false; for (int k = 0; k < n; ++k) if (out[k] == in.gs[in.ng - 1]) dup = true; if (!dup) out[n++] = in.gs[in.ng - 1]; }
    return n;
}

// ---------------------------------------------------------------------------
// Une mesure de base, avant duplication sur la longueur choisie
// ---------------------------------------------------------------------------
struct Bar { Cell c[NTR][kMaxSteps]; int len[NTR]; bool poly[NTR]; };

inline void fromTpl(const char* str, const GenCtx& g, Cell* out)
{
    Rng& r = *g.rng; const int n = g.info.n;
    for (int i = 0; i < n; ++i)
    {
        const float tw = tplW(str, g.info, i);
        if (tw >= 0.95f || (tw > 0 && r.chance(clampf(tw * (1 - g.o * 0.35f) + 0.15f, 0, 1)))) out[i] = hit(0.3f + 0.65f * tw + r.range(-0.06f, 0.06f));
        else if (tw == 0 && r.chance(g.o * 0.04f)) out[i] = hit(r.range(0.4f, 0.7f));
        else out[i] = empty();
    }
}

inline int weighted(Rng& r, const float* w, int n)
{
    float t = 0; for (int i = 0; i < n; ++i) t += w[i] > 0 ? w[i] : 0;
    float x = r.f() * t;
    for (int i = 0; i < n; ++i) { x -= w[i] > 0 ? w[i] : 0; if (x <= 0) return i; }
    return n - 1;
}

enum Mode { M_TPL, M_GEN, M_NONE };
inline Mode trackMode(const GenCtx& g, int id)
{
    Rng& r = *g.rng;
    if (!g.styled) return M_GEN;
    if (g.st->tpl[id]) return r.chance(1 - g.o * 0.6f) ? M_TPL : M_GEN;
    return r.chance(1 - g.o * 0.7f) ? M_NONE : M_GEN;
}

inline void genBar(const GenCtx& g, Bar& B)
{
    Rng& r = *g.rng; const BarInfo& in = g.info; const int n = in.n; const int* w = in.w; const float c = g.c, o = g.o;
    for (int t = 0; t < NTR; ++t) { B.len[t] = n; B.poly[t] = false; for (int i = 0; i < kMaxSteps; ++i) B.c[t][i] = empty(); }
    uint8_t e[kMaxSteps];
    // --- grosse caisse
    Mode m = trackMode(g, KICK);
    if (m == M_TPL) fromTpl(g.st->tpl[KICK], g, B.c[KICK]);
    else if (m == M_GEN)
    {
        Cell* k = B.c[KICK];
        if (r.chance(0.4f))
        {
            euclid(r.randi(2, 3 + (int)std::lround(c * 3)), n, e); rotate(e, n, r.randi(0, n - 1));
            for (int i = 0; i < n; ++i) if (e[i]) k[i] = hit(velFor(r, w[i], 0.82f));
        }
        else
        {
            // motif d'une demi-mesure, répété, puis une seule variation : original mais lisible
            const int half = in.ng % 2 == 0 ? in.gs[in.ng / 2] : n;
            for (int i = 0; i < half; ++i)
            {
                const float pr = w[i] >= 4 ? 1.0f : w[i] == 3 ? 0.22f + 0.15f * (1 - o) : w[i] == 2 ? 0.18f + 0.25f * c : 0.05f + 0.2f * c * (0.4f + o);
                if (r.chance(pr)) k[i] = hit(velFor(r, w[i], 0.82f));
            }
            if (half < n)
            {
                for (int i = half; i < n; ++i) if (k[i - half].v > 0) k[i] = hit(velFor(r, w[i], 0.8f));
                if (r.chance(0.65f))
                {
                    int cand[kMaxBar], nc = 0; for (int i = half; i < n; ++i) if (w[i] <= 2) cand[nc++] = i;
                    if (nc) { const int i = cand[r.randi(0, nc - 1)]; k[i] = k[i].v > 0 ? empty() : hit(velFor(r, w[i], 0.75f)); }
                }
            }
        }
    }
    const int anc = kickAnchor(g);
    if (anc != 0 && m != M_NONE && r.chance(1 - o * 0.5f)) B.c[KICK][0] = empty();
    B.c[KICK][anc] = hit(0.95f);
    // --- caisse claire
    m = trackMode(g, SNARE);
    int backs[4]; const int nb = backbeats(in, backs);
    if (m == M_TPL) fromTpl(g.st->tpl[SNARE], g, B.c[SNARE]);
    else if (m == M_GEN)
    {
        const float wt[5] = {(1 - o) * 2 + 0.3f, 0.45f, o * 1.6f, o * 0.8f, 0.35f + o * 0.5f};
        const int how = weighted(r, wt, 5);
        int pos[kMaxBar], np = 0;
        if (how == 0) { for (int k = 0; k < nb; ++k) pos[np++] = backs[k]; }
        else if (how == 1) pos[np++] = in.gs[in.ng / 2];
        else if (how == 2) { for (int k = 0; k < nb; ++k) pos[np++] = backs[k]; static const int d[5] = {-1, 1, 2, -2, 3}; const int j = r.randi(0, np - 1); pos[j] = imod(pos[j] + d[r.randi(0, 4)], n); }
        else if (how == 3) { euclid(r.randi(2, 3), n, e); rotate(e, n, r.randi(1, n - 1)); for (int i = 1; i < n; ++i) if (e[i]) pos[np++] = i; }
        else
        {
            for (int k = 0; k < nb; ++k) pos[np++] = backs[k];
            int cand[kMaxBar], nc = 0;
            for (int i = 1; i < n; ++i) { if (w[i] > 2) continue; bool in2 = false; for (int k = 0; k < np; ++k) if (pos[k] == i) in2 = true; if (!in2) cand[nc++] = i; }
            if (nc) pos[np++] = cand[r.randi(0, nc - 1)];
        }
        for (int k = 0; k < np; ++k) if (pos[k] > 0) B.c[SNARE][pos[k]] = hit(velFor(r, w[pos[k]], 0.88f));
    }
    if (m != M_NONE)
    {
        // ghost notes collées aux coups principaux, répétées d'une demi-mesure à l'autre
        const int ng = (int)std::lround(r.range(0, c * 4.5f)); Cell* sn = B.c[SNARE]; const int half = n % 2 == 0 ? n / 2 : 0;
        int mains[kMaxBar], nm = 0; for (int i = 0; i < n; ++i) if (sn[i].v > 0.5f) mains[nm++] = i;
        for (int q = 0; q < ng; ++q)
        {
            int near[3 * kMaxBar], nn = 0, weak[kMaxBar], nw = 0;
            static const int dd[3] = {-1, 1, -2};
            for (int a = 0; a < nm; ++a) for (int d = 0; d < 3; ++d) { const int i = imod(mains[a] + dd[d], n); if (sn[i].v == 0 && w[i] <= 2) near[nn++] = i; }
            for (int i = 0; i < n; ++i) if (w[i] <= 1 && sn[i].v == 0) weak[nw++] = i;
            const bool useNear = nn && r.chance(0.75f);
            if (!(useNear ? nn : nw)) continue;
            const int i = useNear ? near[r.randi(0, nn - 1)] : weak[r.randi(0, nw - 1)];
            sn[i] = hit(r.range(0.18f, 0.32f));
            if (half && r.chance(0.6f)) { const int j = (i + half) % n; if (sn[j].v == 0) sn[j] = hit(r.range(0.18f, 0.32f)); }
        }
    }
    // --- clap
    m = trackMode(g, CLAP);
    if (m == M_TPL) fromTpl(g.st->tpl[CLAP], g, B.c[CLAP]);
    else if (m == M_GEN)
    {
        const float x = r.f();
        if (x < 0.35f) { for (int i = 0; i < n; ++i) if (B.c[SNARE][i].v > 0.5f) B.c[CLAP][i] = hit(B.c[SNARE][i].v * 0.9f); }
        else if (x < 0.35f + o * 0.35f)
        {
            int cand[kMaxBar], nc = 0; for (int i = 1; i < n; ++i) if (w[i] <= 2 && B.c[SNARE][i].v == 0) cand[nc++] = i;
            const int half = n % 2 == 0 ? n / 2 : 0;
            for (int q = r.randi(1, 2); q > 0 && nc; --q)
            {
                const int k = r.randi(0, nc - 1), i = cand[k]; cand[k] = cand[--nc];
                B.c[CLAP][i] = hit(r.range(0.5f, 0.8f)); if (half && r.chance(0.5f)) B.c[CLAP][(i + half) % n] = hit(r.range(0.5f, 0.75f));
            }
        }
    }
    // --- charley fermé
    m = trackMode(g, CHH);
    if (m == M_TPL) fromTpl(g.st->tpl[CHH], g, B.c[CHH]);
    else if (m == M_GEN)
    {
        const float wt[5] = {(1 - o) * 1.5f + 0.2f, c * 1.2f, o * 1.5f, 0.5f, c * o + 0.3f};
        const int how = weighted(r, wt, 5);
        euclid(r.randi((int)std::lround(n * 0.3), (int)std::lround(n * 0.75)), n, e); rotate(e, n, r.randi(0, n - 1));
        // « clairsemé » : un petit masque de 4 ou 8 pas répété → irrégulier dedans, mais périodique
        int P = n; for (int cand : {8, 4, in.gsize[0]}) if (n % cand == 0) { P = cand; break; }
        bool mask[kMaxBar]; for (int i = 0; i < P; ++i) mask[i] = i == 0 || r.chance(0.7f);
        for (int i = 0; i < n; ++i)
        {
            const bool on = how == 0 ? (g.ts->perQ == 2 || in.pos[i] % 2 == 0) : how == 1 ? true : how == 3 ? w[i] == 2 : how == 4 ? mask[i % P] : e[i] != 0;
            if (on) B.c[CHH][i] = hit((w[i] >= 3 ? 0.78f : w[i] == 2 ? 0.6f : 0.44f) + r.range(-0.07f, 0.07f));
        }
        if (r.chance(o * 0.5f)) { uint8_t acc[8]; euclid(3, 8, acc); for (int i = 0; i < n; ++i) if (B.c[CHH][i].v > 0 && acc[i % 8]) B.c[CHH][i].v = clampf(B.c[CHH][i].v + 0.25f, 0, 1); }
    }
    const float rp = 0.02f + c * o * 0.12f + g.st->ratchet * 0.3f;
    // roulements : juste avant un temps (ils « lancent » le temps suivant), 2 au plus par mesure
    { int nr = 0; static const uint8_t rr[4] = {2, 2, 3, 4};
      for (int i = 0; i < n; ++i) if (B.c[CHH][i].v > 0 && nr < 2 && w[(i + 1) % n] >= 2 && r.chance(rp * 1.6f)) { B.c[CHH][i].r = rr[r.randi(0, 3)]; ++nr; } }
    // --- charley ouvert
    m = trackMode(g, OHH);
    if (m == M_TPL) fromTpl(g.st->tpl[OHH], g, B.c[OHH]);
    else if (m == M_GEN)
    {
        const float wt[3] = {1 - c * 0.5f, 0.6f, c * 0.6f + o * 0.3f};
        const int cnt = weighted(r, wt, 3);
        int offs[kMaxBar], no = 0; for (int i = 0; i < n; ++i) if (w[i] == 2 || in.pos[i] == in.gsize[i] - 1) offs[no++] = i;
        for (int q = 0; q < cnt && no; ++q) { const int k = r.randi(0, no - 1); B.c[OHH][offs[k]] = hit(r.range(0.55f, 0.7f)); offs[k] = offs[--no]; }
    }
    for (int i = 0; i < n; ++i) if (B.c[OHH][i].v > 0) B.c[CHH][i] = empty();
    // --- rimshot / percu (polymétrie possible)
    for (int id : {RIM, PERC})
    {
        m = trackMode(g, id);
        if (m == M_TPL) fromTpl(g.st->tpl[id], g, B.c[id]);
        else if (m == M_GEN && r.chance(id == RIM ? 0.25f + o * 0.45f : 0.2f + o * 0.5f))
        {
            int L = n;
            if (r.chance(o * (id == PERC ? 0.6f : 0.45f)))
            {
                static const int cp[8] = {3, 5, 6, 7, 9, 10, 12, 14}, cr[5] = {3, 5, 6, 7, 10};
                const int* ch = id == PERC ? cp : cr; const int nch = id == PERC ? 8 : 5; int ok[8], nok = 0;
                for (int k = 0; k < nch; ++k) if (ch[k] < n * g.bars) ok[nok++] = ch[k];
                if (nok) L = ok[r.randi(0, nok - 1)];
            }
            const int hi = (int)std::fmax(2, std::fmin(5, L - 1));
            euclid(r.randi(2, hi), L, e); rotate(e, L, r.randi(0, L - 1));
            for (int i = 0; i < L; ++i) B.c[id][i] = e[i] ? hit(r.range(0.5f, 0.72f)) : empty();
            B.len[id] = L; B.poly[id] = L != n;
        }
    }
    // --- toms (rares dans la mesure de base)
    m = trackMode(g, TOM);
    if (m == M_TPL) fromTpl(g.st->tpl[TOM], g, B.c[TOM]);
    else if (m == M_GEN && r.chance(o * 0.2f)) { int weak[kMaxBar], nw = 0; for (int i = 0; i < n; ++i) if (w[i] <= 2) weak[nw++] = i; if (nw) B.c[TOM][weak[r.randi(0, nw - 1)]] = hit(0.7f); }
}

// ---------------------------------------------------------------------------
// Fills, mesures suivantes
// ---------------------------------------------------------------------------
enum FillType { F_ROLL = 0, F_TOMS, F_KS, F_BREAK, F_RATCHET, NFILL };
inline int addFill(Pattern& D, int off, const GenCtx& g, int type = -1)
{
    Rng& r = *g.rng; const BarInfo& in = g.info; const int n = in.n, N = g.N();
    const int from = (g.c > 0.7f && in.ng > 2) ? in.gs[in.ng - 2] : in.gs[in.ng - 1];
    if (type < 0) type = r.randi(0, NFILL - 1);
    auto set = [&](int id, int i, Cell cell) { if (D.t[id].len == N) D.t[id].c[off + i] = cell; };
    for (int i = from; i < n; ++i)
    {
        const float t = (float)(i - from) / (float)std::max(1, n - from);
        if (type == F_ROLL) { if (r.chance(0.75f)) set(SNARE, i, hit(0.4f + 0.55f * t)); if (r.chance(0.5f)) set(CHH, i, empty()); }
        else if (type == F_TOMS) { if (r.chance(0.7f)) set(TOM, i, hit(0.7f + 0.25f * t)); set(CHH, i, empty()); }
        else if (type == F_KS) set(i % 2 ? SNARE : KICK, i, hit(0.6f + 0.3f * t));
        else if (type == F_BREAK) { for (int k = 0; k < NTR; ++k) set(k, i, empty()); if (i == n - 1) set(SNARE, i, hit(0.95f)); if (i == from) set(KICK, i, hit(0.9f)); }
        else if (type == F_RATCHET) { if (in.w[i] >= 2) set(SNARE, i, hit(0.55f + 0.4f * t, 1, 3)); }
    }
    return type;
}

inline void varyBars(Pattern& D, const GenCtx& g)
{
    Rng& r = *g.rng; const BarInfo& in = g.info; const int n = in.n, N = g.N();
    for (int bi = 1; bi < g.bars; ++bi)
    {
        const int off = bi * n, gs = in.gs[in.ng - 1];
        if (bi % 2 == 1 && r.chance(0.45f + g.c * 0.3f) && D.t[KICK].len == N)
        {
            for (int i = gs; i < n; ++i) D.t[KICK].c[off + i] = empty();
            for (int q = r.randi(1, 2); q > 0; --q) D.t[KICK].c[off + r.randi(gs, n - 1)] = hit(r.range(0.65f, 0.85f));
        }
        if (r.chance(g.c * 0.5f))
        {
            int weak[kMaxBar], nw = 0; for (int i = 0; i < n; ++i) if (in.w[i] <= 1) weak[nw++] = i;
            if (nw) { const int i = weak[r.randi(0, nw - 1)]; Cell& x = D.t[SNARE].c[off + i]; x = x.v > 0 ? empty() : hit(r.range(0.18f, 0.3f)); }
        }
    }
    if ((g.bars >= 2 && r.chance(0.15f + g.c * 0.55f)) || (g.bars == 1 && r.chance(g.c * 0.15f))) addFill(D, (g.bars - 1) * n, g);
}

inline void expandBars(const Bar& B, const GenCtx& g, Pattern& D)
{
    const int n = g.info.n, N = g.N();
    for (int t = 0; t < NTR; ++t)
    {
        const int bl = B.poly[t] ? B.len[t] : n;
        for (int i = 0; i < kMaxSteps; ++i) D.t[t].c[i] = i < N ? B.c[t][i % bl] : empty();
        D.t[t].len = B.poly[t] ? B.len[t] : N;
    }
    D.ts = (uint8_t)g.tsIdx; D.bars = (uint8_t)g.bars; D.valid = 1;
    varyBars(D, g);
}

// ---------------------------------------------------------------------------
// Évaluation : groove, syncope, clichés, cohérence
// ---------------------------------------------------------------------------
inline void onArr(const Pattern& D, int id, float thr, int off, int n, uint8_t* a)
{
    const TrackData& t = D.t[id];
    for (int i = 0; i < n; ++i) { const Cell& x = t.c[(off + i) % t.len]; a[i] = x.v >= thr ? 1 : 0; }
}
inline float jaccard(const uint8_t* a, const uint8_t* b, int n)
{
    int in = 0, un = 0; for (int k = 0; k < n; ++k) { if (a[k] && b[k]) ++in; if (a[k] || b[k]) ++un; }
    return un ? (float)in / (float)un : 1.0f;
}
inline float syncopation(const uint8_t* on, const int* w, int n)
{
    float sc = 0; int cnt = 0;
    for (int i = 0; i < n; ++i)
    {
        if (!on[i]) continue; ++cnt; if (w[i] >= 3) continue;
        for (int j = 1; j < n; ++j) { const int k = (i + j) % n; if (w[k] > w[i]) { if (!on[k]) sc += (float)(w[k] - w[i]); break; } }
    }
    return cnt ? clampf(sc / (float)(cnt * 2), 0, 1) : 0.0f;
}
struct Cliche { const char* k; const char* s; const char* h; };
static const Cliche kCliches[6] = {
    {"9.......9.......", "....9.......9...", "9.9.9.9.9.9.9.9."},
    {"9.....9.9.......", "....9.......9...", "9.9.9.9.9.9.9.9."},
    {"9...9...9...9...", "....9.......9...", "..9...9...9...9."},
    {"9......9.9......", "....9.......9...", "9.9.9.9.9.9.9.9."},
    {"9.........9.....", "........9.......", "9999999999999999"},
    {"9...9...9...9...", "....9.......9...", "9999999999999999"},
};
inline float clicheSim(const Pattern& D, const BarInfo& in)
{
    if (in.n != 16) return 0.2f;
    uint8_t C[16], O[16], K[16], Sn[16], H[16];
    onArr(D, CLAP, 0.45f, 0, 16, C); onArr(D, OHH, 0.1f, 0, 16, O); onArr(D, KICK, 0.45f, 0, 16, K);
    onArr(D, SNARE, 0.45f, 0, 16, Sn); onArr(D, CHH, 0.1f, 0, 16, H);
    for (int i = 0; i < 16; ++i) { Sn[i] = Sn[i] || C[i]; H[i] = H[i] || O[i]; }
    float best = 0;
    for (const Cliche& cl : kCliches)
    {
        uint8_t a[16], b[16], h[16];
        for (int i = 0; i < 16; ++i) { a[i] = cl.k[i] != '.'; b[i] = cl.s[i] != '.'; h[i] = cl.h[i] != '.'; }
        const float s = 0.45f * jaccard(K, a, 16) + 0.35f * jaccard(Sn, b, 16) + 0.2f * jaccard(H, h, 16);
        if (s > best) best = s;
    }
    return best;
}

// Cohérence (0..1) : motif répété, charley régulier, pas d'entassement, une seule piste chargée,
// surprises dosées par l'originalité, mesures de la même famille.
inline float coherence(const Pattern& D, const GenCtx& g)
{
    const BarInfo& in = g.info; const int n = in.n, N = g.N(); const int* w = in.w;
    int bid[3]; const int nbid = backIds(g, bid);
    auto code = [&](int off, uint8_t* cd) {
        uint8_t K[kMaxBar], Bs[kMaxBar]; onArr(D, KICK, 0.45f, off, n, K); std::memset(Bs, 0, sizeof(Bs));
        for (int k = 0; k < nbid; ++k) { uint8_t a[kMaxBar]; onArr(D, bid[k], 0.45f, off, n, a); for (int i = 0; i < n; ++i) Bs[i] |= a[i]; }
        for (int i = 0; i < n; ++i) cd[i] = (uint8_t)(K[i] + 2 * Bs[i]);
    };
    auto simCode = [](const uint8_t* a, const uint8_t* b, int len) { int m = 0, u = 0; for (int i = 0; i < len; ++i) if (a[i] || b[i]) { ++u; if (a[i] == b[i]) ++m; } return u ? (float)m / (float)u : 0.5f; };
    uint8_t cd[kMaxBar]; code(0, cd);
    // 1. répétition du motif
    float repV = 0;
    for (int a = 0; a < in.ng; ++a)
    {
        const int sa = in.gs[a], la = (a + 1 < in.ng ? in.gs[a + 1] : n) - sa; float best = 0;
        for (int b = 0; b < in.ng; ++b) { if (b == a) continue; const int sb = in.gs[b], lb = (b + 1 < in.ng ? in.gs[b + 1] : n) - sb; if (lb == la) best = std::fmax(best, simCode(cd + sa, cd + sb, la)); }
        repV += best;
    }
    repV /= (float)in.ng;
    if (in.ng % 2 == 0) { const int h = in.gs[in.ng / 2]; if (h * 2 == n) repV = std::fmax(repV, simCode(cd, cd + h, h)); }
    const float rep = clampf(repV / 0.5f, 0, 1);
    // 2. régularité du charley
    uint8_t H[kMaxBar], O[kMaxBar]; onArr(D, CHH, 0.1f, 0, n, H); onArr(D, OHH, 0.1f, 0, n, O); int hc = 0;
    for (int i = 0; i < n; ++i) { H[i] |= O[i]; hc += H[i]; }
    float hat = 0.7f;
    if (hc)
    {
        float reg = 0; const int lags[5] = {2, 3, 4, in.gsize[0], n % 2 == 0 ? n / 2 : -1};
        for (int L : lags) { if (L <= 0 || L >= n) continue; int m = 0; for (int i = 0; i < n; ++i) if (H[i] == H[(i + L) % n]) ++m; reg = std::fmax(reg, (float)m / (float)n); }
        hat = clampf((reg - 0.6f) / 0.35f, 0, 1);
    }
    // 3. entassement
    uint8_t K[kMaxBar], Sn[kMaxBar]; onArr(D, KICK, 0.45f, 0, n, K); onArr(D, SNARE, 0.45f, 0, n, Sn);
    int runs = 0; for (const uint8_t* A : {K, Sn}) for (int i = 0; i + 2 < n; ++i) if (A[i] && A[i + 1] && A[i + 2]) ++runs;
    uint8_t all[NTR][kMaxBar]; for (int t = 0; t < NTR; ++t) onArr(D, t, 0.4f, 0, n, all[t]);
    int piles = 0; for (int i = 1; i < n; ++i) { int s = 0; for (int t = 0; t < NTR; ++t) s += all[t][i]; if (s >= 4) ++piles; }
    const float cl = clampf(1 - 0.4f * runs - 0.15f * piles, 0, 1);
    // 4. pistes chargées
    int busy = 0; for (int t = 0; t < NTR; ++t) { uint8_t a[kMaxBar]; onArr(D, t, 0.1f, 0, n, a); int s = 0; for (int i = 0; i < n; ++i) s += a[i]; if ((float)s / (float)n > 0.45f) ++busy; }
    const float layers = busy <= 1 ? 1.0f : busy == 2 ? 0.6f : 0.2f;
    // 5. budget de surprises
    int backs[4]; const int nb = backbeats(in, backs);
    auto isBack = [&](int i) { for (int k = 0; k < nb; ++k) if (backs[k] == i) return true; return false; };
    auto isGs = [&](int i) { for (int k = 0; k < in.ng; ++k) if (in.gs[k] == i) return true; return false; };
    int snareOdd = 0, kickWeak = 0; for (int i = 0; i < n; ++i) { if (Sn[i] && !isBack(i) && !isGs(i)) ++snareOdd; if (K[i] && w[i] == 1) ++kickWeak; }
    int poly = 0, ratch = 0, probs = 0;
    for (int t = 0; t < NTR; ++t)
    {
        const TrackData& td = D.t[t];
        if (td.len != N) { for (int i = 0; i < td.len; ++i) if (td.c[i].v > 0) { ++poly; break; } }
        for (int i = 0; i < std::min(n, td.len); ++i) { if (td.c[i].v > 0 && td.c[i].r > 1) ++ratch; if (td.c[i].v > 0 && td.c[i].p < 1) ++probs; }
    }
    uint8_t snAll[kMaxBar]; onArr(D, SNARE, 0.1f, 0, n, snAll); int ghosts = 0; for (int i = 0; i < n; ++i) if (snAll[i] && !Sn[i]) ++ghosts;
    const float surprises = snareOdd + kickWeak * 0.5f + poly + std::fmax(0, ratch - 2) * 0.5f + std::fmax(0, probs - 3) * 0.3f + std::fmax(0, ghosts - 4) * 0.3f;
    const float bud = clampf(1 - std::fmax(0.0f, surprises - (0.8f + g.o * 3.2f + g.c * 1.2f)) * 0.3f, 0, 1);
    // 6. mesures suivantes (hors dernier temps : zone de variation / fill)
    float bars = 1;
    if (g.bars > 1)
    {
        const int lim = in.gs[in.ng - 1]; float t = 0;
        for (int b = 1; b < g.bars; ++b) { uint8_t cb[kMaxBar]; code(b * n, cb); t += simCode(cd, cb, lim); }
        bars = clampf((t / (float)(g.bars - 1) - 0.45f) / 0.4f, 0, 1);
    }
    return 0.25f * rep + 0.2f * hat + 0.15f * cl + 0.1f * layers + 0.15f * bud + 0.15f * bars;
}

inline float scoreDrums(const Pattern& D, const GenCtx& g)
{
    const BarInfo& in = g.info; const int n = in.n; const int* w = in.w; const float c = g.c, o = g.o; float s = 0;
    int bid[3]; const int nbid = backIds(g, bid);
    uint8_t K[kMaxBar], Sn[kMaxBar], H[kMaxBar], O[kMaxBar];
    onArr(D, KICK, 0.45f, 0, n, K); onArr(D, CHH, 0.1f, 0, n, H); onArr(D, OHH, 0.1f, 0, n, O); std::memset(Sn, 0, sizeof(Sn));
    for (int k = 0; k < nbid; ++k) { uint8_t a[kMaxBar]; onArr(D, bid[k], 0.45f, 0, n, a); for (int i = 0; i < n; ++i) Sn[i] |= a[i]; }
    for (int i = 0; i < n; ++i) H[i] |= O[i];
    if (!K[kickAnchor(g)]) s -= 3;
    int kc = 0, sc = 0, hc = 0; for (int i = 0; i < n; ++i) { kc += K[i]; sc += Sn[i]; hc += H[i]; }
    const int kmax = (int)std::lround((3 + c * 3.5f) * n / 16.0f + 0.4f);
    if (kc < 2) s -= 2; if (kc > kmax) s -= (float)(kc - kmax);
    if (sc < 1) s -= 4; if (sc > 2 + c * 3) s -= (sc - 2 - c * 3) * 0.8f;
    auto layered = [&](int i) {
        if (!g.styled || tplW(g.st->tpl[KICK], in, i) < 0.5f) return false;
        for (int k = 0; k < nbid; ++k) if (tplW(g.st->tpl[bid[k]], in, i) >= 0.5f) return true;
        return false;
    };
    for (int i = 1; i < n; ++i) if (K[i] && Sn[i] && !layered(i)) s -= 1.2f;
    uint8_t both[kMaxBar]; for (int i = 0; i < n; ++i) both[i] = K[i] || Sn[i];
    const float syn = syncopation(both, w, n); float target = 0.08f + 0.4f * c + 0.15f * o;
    if (g.styled)
    {
        uint8_t tb[kMaxBar];
        for (int i = 0; i < n; ++i) { tb[i] = tplW(g.st->tpl[KICK], in, i) >= 0.5f; for (int k = 0; k < nbid; ++k) if (tplW(g.st->tpl[bid[k]], in, i) >= 0.5f) tb[i] = 1; }
        const float ts = syncopation(tb, w, n); target = ts + (target - ts) * (o * 0.7f);
    }
    s -= std::fabs(syn - target) * 6;
    for (int gi = 0; gi < in.ng; ++gi)
    {
        const int a = in.gs[gi], b = gi + 1 < in.ng ? in.gs[gi + 1] : n; bool any = false;
        for (int i = a; i < b; ++i) if (K[i] || Sn[i] || H[i]) any = true;
        if (!any) s -= 1.5f * (1 - o * 0.5f);
    }
    if (hc < in.ng) s -= (float)(in.ng - hc) * 0.3f * (1 - o * 0.5f);
    int alt = 0, last = -1; for (int i = 0; i < n; ++i) { const int e = K[i] ? 0 : Sn[i] ? 1 : -1; if (e >= 0) { if (last >= 0 && last != e) ++alt; last = e; } }
    s += (float)std::min(alt, 4) * 0.25f;
    const float cl = clicheSim(D, in), allowed = 1 - o * 0.55f;
    if (cl > allowed) s -= (cl - allowed) * (g.styled ? 10 * o : 10.0f);
    if (o < 0.3f && cl < 0.5f) s -= (0.5f - cl) * 3;
    if (g.styled)
    {
        uint8_t tk[kMaxBar], tB[kMaxBar];
        for (int i = 0; i < n; ++i) { tk[i] = tplW(g.st->tpl[KICK], in, i) >= 0.5f; tB[i] = 0; for (int k = 0; k < nbid; ++k) if (tplW(g.st->tpl[bid[k]], in, i) >= 0.5f) tB[i] = 1; }
        const float sim = 0.5f * jaccard(K, tk, n) + 0.5f * jaccard(Sn, tB, n);
        s += sim * 5 * (1 - o * 0.5f);
    }
    const float co = coherence(D, g);
    s += (co - 0.75f) * 12; if (co < 0.55f) s -= 3;
    return s + g.rng->range(0, 0.8f);
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
inline bool isAnchor(const GenCtx& g, int id, int i) { return id == KICK && i % g.info.n == kickAnchor(g); }

// Nouveau rythme : ~300 candidats, on garde le mieux noté
inline void generate(const GenCtx& g, Pattern& out, Pattern& scratch, int tries = 300)
{
    Bar B; float best = -1e9f;
    for (int k = 0; k < tries; ++k)
    {
        genBar(g, B); expandBars(B, g, scratch);
        const float sc = scoreDrums(scratch, g);
        if (sc > best) { best = sc; out = scratch; }
    }
}

inline void mutateOnce(Pattern& D, const GenCtx& g, int changes)
{
    Rng& r = *g.rng; const int n = g.info.n; const int half = n % 2 == 0 ? n / 2 : 0;
    static const float tw[NTR] = {2, 1.2f, 0.6f, 2, 0.5f, 1, 0.3f, 1};
    for (int q = 0; q < changes; ++q)
    {
        const int id = weighted(r, tw, NTR); TrackData& tr = D.t[id]; const int L = tr.len; const float x = r.f();
        int on[kMaxSteps], non = 0; for (int i = 0; i < L; ++i) if (tr.c[i].v > 0 && !isAnchor(g, id, i)) on[non++] = i;
        int edited[2], ne = 0;
        if (x < 0.4f || !non)
        {
            int off[kMaxSteps]; float ow[kMaxSteps]; int nof = 0;
            for (int i = 0; i < L; ++i) if (tr.c[i].v == 0) { off[nof] = i; ow[nof++] = g.info.w[i % n] <= 2 ? 2.0f : 1.0f; }
            if (nof) { const int i = off[weighted(r, ow, nof)]; tr.c[i] = hit(velFor(r, g.info.w[i % n], id == SNARE && r.chance(0.5f) ? 0.3f : 0.75f)); edited[ne++] = i; }
        }
        else if (x < 0.7f)
        {
            const int i = on[r.randi(0, non - 1)], j = imod(i + (r.chance(0.5f) ? -1 : 1), L);
            if (tr.c[j].v == 0 && !isAnchor(g, id, j)) { tr.c[j] = tr.c[i]; tr.c[i] = empty(); edited[ne++] = i; edited[ne++] = j; }
        }
        else { const int i = on[r.randi(0, non - 1)]; tr.c[i] = empty(); edited[ne++] = i; }
        if (half && L == g.N() && r.chance(0.5f))
            for (int k = 0; k < ne; ++k) { const int i = edited[k]; const int j = (i / n) * n + (i % n + half) % n; if (!isAnchor(g, id, j % n)) tr.c[j] = tr.c[i]; }
    }
}
inline int hitCount(const Pattern& D)
{
    int h = 0; for (int t = 0; t < NTR; ++t) for (int i = 0; i < D.t[t].len; ++i) if (D.t[t].c[i].v > 0) ++h;
    return h;
}
// Muter : plusieurs essais, on garde le plus groovy et cohérent
inline void mutate(Pattern& D, const GenCtx& g, Pattern& scratch, Pattern& best, int tries = 30)
{
    const int changes = std::max(2, (int)std::lround(hitCount(D) * 0.12));
    float bs = -1e9f;
    for (int k = 0; k < tries; ++k) { scratch = D; mutateOnce(scratch, g, changes); const float s = scoreDrums(scratch, g); if (s > bs) { bs = s; best = scratch; } }
    D = best;
}
// Rendre cohérent : petites retouches gardées seulement si la cohérence monte, sans devenir cliché
inline float makeCoherent(Pattern& D, const GenCtx& g, Pattern& cand)
{
    Rng& r = *g.rng; const int n = g.info.n, N = g.N();
    float best = coherence(D, g); const float clLimit = std::fmax(clicheSim(D, g.info), 1 - g.o * 0.55f);
    const int anc = kickAnchor(g);
    for (int it = 0; it < 500 && best < 0.93f; ++it)
    {
        cand = D; const int id = r.randi(0, NTR - 1); TrackData& tr = cand.t[id]; const int L = tr.len; const float op = r.f();
        if (op < 0.3f && L == N && n % 2 == 0)
        {
            const int h = n / 2, b = r.randi(0, g.bars - 1) * n; const bool fromFirst = r.chance(0.5f);
            for (int i = 0; i < h; ++i) { const int dst = fromFirst ? i + h : i, src = fromFirst ? i : i + h; if (!isAnchor(g, id, dst)) tr.c[b + dst] = tr.c[b + src]; }
        }
        else if (op < 0.45f && L == N && g.bars > 1)
        {
            const int b = r.randi(1, g.bars - 1), lim = g.info.gs[g.info.ng - 1];
            for (int i = 0; i < lim; ++i) tr.c[b * n + i] = tr.c[i];
        }
        else if (op < 0.6f && id == CHH)
        {
            int ps[3], np = 0; for (int P : {2, 4, 8}) if (n % P == 0) ps[np++] = P;
            if (!np) continue; const int P = ps[r.randi(0, np - 1)];
            for (int i = P; i < L; ++i) tr.c[i] = tr.c[i % P];
        }
        else if (op < 0.8f)
        {
            const int i = r.randi(0, L - 1); if (isAnchor(g, id, i)) continue;
            tr.c[i] = tr.c[i].v > 0 ? empty() : hit(velFor(r, g.info.w[i % n], 0.75f));
        }
        else
        {
            int on[kMaxSteps], non = 0; for (int i = 0; i < L; ++i) if (tr.c[i].v > 0 && !isAnchor(g, id, i)) on[non++] = i;
            if (!non) continue; const int i = on[r.randi(0, non - 1)], j = imod(i + (r.chance(0.5f) ? -1 : 1), L);
            if (tr.c[j].v > 0 || isAnchor(g, id, j)) continue; tr.c[j] = tr.c[i]; tr.c[i] = empty();
        }
        const float co = coherence(cand, g);
        if (co > best + 0.01f && clicheSim(cand, g.info) <= clLimit + 0.02f && cand.t[KICK].c[anc].v > 0) { D = cand; best = co; }
    }
    return best;
}
inline void addGhosts(Pattern& D, const GenCtx& g)
{
    Rng& r = *g.rng; const int N = g.N(), n = g.info.n; TrackData& sn = D.t[SNARE]; int added = 0;
    static const int dd[3] = {-1, 1, -3};
    for (int i = 0; i < N; ++i) if (sn.c[i].v > 0.5f) for (int d : dd) { const int j = imod(i + d, N); if (sn.c[j].v == 0 && r.chance(0.45f)) { sn.c[j] = hit(r.range(0.18f, 0.3f)); ++added; } }
    if (!added) { int weak[kMaxSteps], nw = 0; for (int i = 0; i < N; ++i) if (g.info.w[i % n] <= 1 && sn.c[i].v == 0) weak[nw++] = i; for (int q = 0; q < 3 && nw; ++q) sn.c[weak[r.randi(0, nw - 1)]] = hit(r.range(0.18f, 0.3f)); }
}
inline int syncopate(Pattern& D, const GenCtx& g)
{
    Rng& r = *g.rng; const int n = g.info.n; int moved = 0;
    for (int id : {KICK, SNARE, CLAP, CHH})
    {
        TrackData& tr = D.t[id];
        for (int i = 1; i < tr.len; ++i) if (tr.c[i].v > 0.5f && g.info.w[i % n] >= 2 && tr.c[i - 1].v == 0 && !isAnchor(g, id, i) && r.chance(id == CHH ? 0.2f : 0.5f)) { tr.c[i - 1] = tr.c[i]; tr.c[i] = empty(); ++moved; }
    }
    return moved;
}
inline void simplify(Pattern& D, const GenCtx& g)
{
    Rng& r = *g.rng; const int n = g.info.n;
    for (int id = 0; id < NTR; ++id) for (int i = 0; i < D.t[id].len; ++i)
    {
        Cell& c = D.t[id].c[i];
        if (c.v > 0 && (c.v < 0.4f || (g.info.w[i % n] == 1 && r.chance(0.4f)))) { if (!isAnchor(g, id, i)) c = empty(); }
        else { c.r = 1; c.p = 1; }
    }
}
inline void vary(Pattern& D, const GenCtx& g)
{
    const int n = g.info.n, N = g.N();
    for (int id = 0; id < NTR; ++id) { TrackData& tr = D.t[id]; if (tr.len != N) continue; for (int i = n; i < N; ++i) tr.c[i] = tr.c[i % n]; }
    varyBars(D, g);
}

} // namespace atl
