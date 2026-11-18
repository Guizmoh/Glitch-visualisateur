// drums.h - les sons de batterie de l'Atelier Rythme (synthèse, portée des kits Web Audio de l'appli web).
//
// SPDX-License-Identifier: MIT
//
// Une voix par piste, redéclenchée à chaque coup. Tout est calculé au déclenchement (coefficients de
// filtres, enveloppes) pour que le rendu par échantillon reste léger sur les MPC 32 bits.

#pragma once
#include <cmath>
#include <cstdint>
#include "dsp/biquad.h"
#include "dsp/noise.h"
#include "engine.h"

namespace atl {

struct KitDef
{
    const char* name;
    float kf0, kf1, kpd, kd, kclick, kdist;   // grosse caisse : fréquence départ/arrivée, durée de la chute de hauteur, déclin, clic, saturation
    float stone, snoise, snd, shp;            // caisse claire : ton (0 = balais), bruit, déclin du bruit, passe-haut
    float hd, hod, hmetal, hhp;               // charleys : déclin fermé / ouvert, part métallique, passe-haut
};
static const KitDef kKits[NKITS] = {
    {"909",        170, 48, 0.05f,  0.45f, 0.5f, 0.0f,  190, 0.8f, 0.18f, 900,  0.05f,  0.35f, 0.7f, 7000},
    {"808",        120, 44, 0.14f,  1.2f,  0.1f, 0.35f, 230, 0.6f, 0.14f, 1400, 0.04f,  0.45f, 1.0f, 8000},
    {"Acoustique", 120, 55, 0.04f,  0.35f, 0.8f, 0.0f,  200, 1.0f, 0.22f, 700,  0.06f,  0.5f,  0.4f, 6500},
    {"Poussiere",  110, 50, 0.06f,  0.42f, 0.4f, 0.15f, 180, 0.9f, 0.2f,  600,  0.05f,  0.35f, 0.3f, 5000},
    {"Techno",     210, 50, 0.04f,  0.5f,  0.6f, 0.5f,  210, 0.7f, 0.16f, 1200, 0.03f,  0.3f,  1.0f, 8000},
    {"Breakbeat",  130, 58, 0.035f, 0.3f,  0.9f, 0.1f,  245, 1.0f, 0.17f, 900,  0.045f, 0.4f,  0.5f, 7000},
    {"Dub",        100, 42, 0.08f,  0.6f,  0.2f, 0.1f,  170, 0.7f, 0.3f,  900,  0.05f,  0.4f,  0.3f, 6000},
    {"Dubstep",    160, 44, 0.06f,  0.55f, 0.7f, 0.35f, 210, 1.0f, 0.32f, 450,  0.04f,  0.3f,  0.8f, 7500},
    {"Jazz",       95,  55, 0.05f,  0.3f,  0.3f, 0.0f,  0,   1.0f, 0.26f, 2200, 0.45f,  0.9f,  0.9f, 5000},
};
static const char* const kPercNames[NPERC] = {"Cloche", "Conga", "Agogo", "Blip", "Shaker"};

// Enveloppe exponentielle « vers un niveau en t secondes » (comme exponentialRampToValueAtTime)
struct ExpEnv
{
    float v = 0, k = 1;
    void start(float from, float to, float seconds, float sr)
    {
        v = from; if (from <= 0) { v = 0; k = 0; return; }
        const float n = std::fmax(1.0f, seconds * sr); k = std::pow(std::fmax(to, 1e-6f) / from, 1.0f / n);
    }
    void release(float seconds, float sr) { k = std::exp(-1.0f / std::fmax(1.0f, seconds * sr)); }
    float next() { const float o = v; v *= k; return o; }
};
// Glissement de fréquence exponentiel de f0 vers f1 en t secondes, puis tenue
struct ExpGlide
{
    float f = 100, k = 1, target = 100; bool down = true;
    void start(float f0, float f1, float seconds, float sr) { f = f0; target = f1; down = f1 < f0; k = std::pow(f1 / f0, 1.0f / std::fmax(1.0f, seconds * sr)); }
    float next() { const float o = f; f *= k; if (down ? f < target : f > target) { f = target; k = 1; } return o; }
};

inline float shapeTanh(float x, float K, float norm) { return std::tanh(K * x) * norm; }

struct DrumVoice
{
    int id = KICK; float sr = 44100;
    bool active = false; int age = 0, life = 0;
    float vel = 1;
    // éléments réutilisés selon l'instrument
    float ph[6] = {0, 0, 0, 0, 0, 0}, inc[6] = {0, 0, 0, 0, 0, 0}, og[6] = {0, 0, 0, 0, 0, 0};
    ExpEnv amp, amp2; ExpGlide glide; float bodyPh = 0;
    mpc::dsp::Biquad f1, f2, nf;
    mpc::dsp::WhiteNoise noise;
    float distK = 0, distN = 1, mGain = 0, nGain = 0;
    int kind = 0;                                        // variante (percu)
    bool tail = false;                                   // clap : queue démarrée

    void init(int track, float sampleRate, uint32_t seed) { id = track; sr = sampleRate; noise = mpc::dsp::WhiteNoise(seed); }
    void kill() { active = false; }
    void choke() { if (active) { amp.release(0.008f, sr); amp2.release(0.008f, sr); } }

    void trigger(const KitDef& k, int perc, float v, int posInBar, int barSteps)
    {
        using mpc::dsp::BiquadCoeffs;
        active = true; age = 0; vel = v; tail = false; f1.reset(); f2.reset(); nf.reset();
        for (int i = 0; i < 6; ++i) { ph[i] = 0; og[i] = 0; }
        switch (id)
        {
            case KICK:
                glide.start(k.kf0, k.kf1, k.kpd, sr); amp.start(v, 0.001f, k.kd, sr);
                distK = k.kdist > 0 ? k.kdist * 50 + 1 : 0; distN = distK > 0 ? 1.0f / std::tanh(distK) : 1;
                amp2.start(v * k.kclick * 0.35f, 0.0005f, 0.015f, sr); nf.setCoeffs(BiquadCoeffs::highpass(sr, 2500, 1.0f));
                life = (int)((k.kd + 0.05f) * sr); break;
            case SNARE:
                amp.start(v * 0.55f * k.snoise, 0.0005f, k.snd, sr); nf.setCoeffs(BiquadCoeffs::highpass(sr, k.shp, 1.0f));
                if (k.stone > 0) { glide.start(k.stone, k.stone * 0.7f, 0.05f, sr); amp2.start(v * 0.5f, 0.001f, 0.11f, sr); } else amp2.start(0, 0, 1, sr);
                life = (int)((std::fmax(k.snd, 0.11f) + 0.02f) * sr); break;
            case CLAP:
                nf.setCoeffs(BiquadCoeffs::bandpass(sr, 1150, 0.9f)); life = (int)(0.25f * sr); break;
            case CHH: case OHH:
            {
                const float d = id == CHH ? k.hd : k.hod, gm = v * 0.32f;
                static const float ratios[6] = {2, 3, 4.16f, 5.43f, 6.79f, 8.21f};
                for (int i = 0; i < 6; ++i) inc[i] = 40.0f * ratios[i] * 2.1f / sr;
                f1.setCoeffs(BiquadCoeffs::bandpass(sr, 10000, 0.8f)); f2.setCoeffs(BiquadCoeffs::highpass(sr, k.hhp, 1.0f)); nf.setCoeffs(BiquadCoeffs::highpass(sr, k.hhp, 1.0f));
                mGain = gm * k.hmetal; nGain = gm * (1 - k.hmetal * 0.6f);
                amp.start(1.0f, 0.0005f / std::fmax(gm, 1e-4f), d, sr); amp2 = amp;
                life = (int)((d + 0.02f) * sr); break;
            }
            case RIM:
                inc[0] = 1700.0f / sr; f1.setCoeffs(BiquadCoeffs::bandpass(sr, 1900, 3.0f)); amp.start(v * 0.5f, 0.001f, 0.035f, sr);
                nf.setCoeffs(BiquadCoeffs::highpass(sr, 4000, 1.0f)); amp2.start(v * 0.2f, 0.0005f, 0.02f, sr);
                life = (int)(0.05f * sr); break;
            case TOM:
            {
                const float f0 = 200.0f * (1.35f - 0.55f * (float)posInBar / (float)std::max(1, barSteps));
                glide.start(f0, f0 * 0.72f, 0.22f, sr); amp.start(v * 0.8f, 0.001f, 0.35f, sr);
                nf.setCoeffs(BiquadCoeffs::lowpass(sr, 3000, 1.0f)); amp2.start(v * 0.1f, 0.0005f, 0.03f, sr);
                life = (int)(0.37f * sr); break;
            }
            case PERC:
                kind = perc;
                if (perc == PCOWBELL) { inc[0] = 540.0f / sr; inc[1] = 800.0f / sr; f1.setCoeffs(BiquadCoeffs::bandpass(sr, 2640, 1.0f)); amp.start(v * 0.3f, 0.001f, 0.28f, sr); life = (int)(0.3f * sr); }
                else if (perc == PCONGA) { glide.start(340, 290, 0.1f, sr); amp.start(v * 0.6f, 0.001f, 0.22f, sr); life = (int)(0.25f * sr); }
                else if (perc == PBELL) { const float m = posInBar % 4 == 0 ? 1.0f : 1.12f; inc[0] = 880.0f * m / sr; inc[1] = 1320.0f * 1.01f * m / sr; amp.start(v * 0.3f, 0.001f, 0.4f, sr); life = (int)(0.45f * sr); }
                else if (perc == PBLIP) { glide.start(1500, 500, 0.05f, sr); amp.start(v * 0.4f, 0.001f, 0.07f, sr); life = (int)(0.09f * sr); }
                else { nf.setCoeffs(BiquadCoeffs::bandpass(sr, 6500, 1.5f)); amp.start(v * 0.35f, 0.0005f, 0.07f, sr); life = (int)(0.09f * sr); }
                break;
        }
    }

    static float tri(float p) { return p < 0.5f ? 4 * p - 1 : 3 - 4 * p; }
    static float sq(float p) { return p < 0.5f ? 1.0f : -1.0f; }
    static float wrap(float p) { return p >= 1.0f ? p - 1.0f : p; }

    float process()
    {
        if (!active) return 0;
        float y = 0; const float tp = 6.2831853f;
        switch (id)
        {
            case KICK:
            {
                const float f = glide.next(); ph[0] = wrap(ph[0] + f / sr);
                float s = std::sin(tp * ph[0]) * amp.next();
                if (distK > 0) s = shapeTanh(s, distK, distN);
                y = s + nf.process(noise.process()) * amp2.next(); break;
            }
            case SNARE:
            {
                y = nf.process(noise.process()) * amp.next();
                if (amp2.v > 0) { const float f = glide.next(); bodyPh = wrap(bodyPh + f / sr); y += tri(bodyPh) * amp2.next(); }
                break;
            }
            case CLAP:
            {
                // trois claquements rapprochés puis une queue
                const float t = (float)age / sr; float e;
                if (t < 0.03f) { const float d = t >= 0.022f ? 0.022f : t >= 0.011f ? 0.011f : 0.0f; e = vel * (0.1f + 0.6f * std::exp(-(t - d) / 0.004f)); }
                else { if (!tail) { amp.start(vel * 0.55f, 0.001f, 0.19f, sr); tail = true; } e = amp.next(); }
                y = nf.process(noise.process()) * e; break;
            }
            case CHH: case OHH:
            {
                float m = 0; for (int i = 0; i < 6; ++i) { ph[i] = wrap(ph[i] + inc[i]); m += sq(ph[i]); }
                m = f2.process(f1.process(m * 0.25f));
                const float e = amp.next(); amp2.next();
                y = (m * mGain + nf.process(noise.process()) * nGain) * e; break;
            }
            case RIM:
            {
                ph[0] = wrap(ph[0] + inc[0]);
                y = f1.process(sq(ph[0])) * amp.next() + nf.process(noise.process()) * amp2.next(); break;
            }
            case TOM:
            {
                const float f = glide.next(); ph[0] = wrap(ph[0] + f / sr);
                y = std::sin(tp * ph[0]) * amp.next() + nf.process(noise.process()) * amp2.next(); break;
            }
            case PERC:
            {
                if (kind == PCOWBELL) { ph[0] = wrap(ph[0] + inc[0]); ph[1] = wrap(ph[1] + inc[1]); y = f1.process(sq(ph[0]) + sq(ph[1])) * amp.next(); }
                else if (kind == PBELL) { ph[0] = wrap(ph[0] + inc[0]); ph[1] = wrap(ph[1] + inc[1]); y = (std::sin(tp * ph[0]) + 0.3f * std::sin(tp * ph[1])) * amp.next(); }
                else if (kind == PSHAKER) y = nf.process(noise.process()) * amp.next();
                else { const float f = glide.next(); ph[0] = wrap(ph[0] + f / sr); y = std::sin(tp * ph[0]) * amp.next(); }
                break;
            }
        }
        if (++age >= life) active = false;
        return y;
    }
};

} // namespace atl
