// AtelierRythme.cpp - l'Atelier Rythme en instrument pour MPC (MPC OS 3.10.1+, Gen 1 et Gen 2).
//
// SPDX-License-Identifier: MIT
//
// Ce que fait le plugin :
//   * génère des rythmes de batterie originaux mais cohérents (même moteur que l'appli web),
//     dans 17 styles, 5 mesures, 1/2/4 mesures, avec 8 patterns mémorisés (A à H) ;
//   * les joue avec ses propres sons de batterie (9 kits), calé sur le tempo et le transport de la MPC ;
//   * pads : notes 36-43 = les 8 instruments, notes 44-51 = patterns A à H (changement à la mesure) ;
//   * écran : une grille 8 pistes x 16 pas modifiable au doigt, des boutons d'action ;
//   * « Export MIDI » écrit le pattern en fichier .mid sur la clé / carte, pour le jouer avec tes samples.
//
// La MPC ne transmet pas le MIDI qui sort d'un plugin : le plugin produit donc son propre son.
//
// Fils d'exécution :
//   * audio (process) : lit une copie des patterns, déclenche les voix ; ni allocation, ni verrou ;
//   * calcul (worker) : génère / transforme les patterns, met la grille de l'écran à jour, écrit les .mid ;
//   * interface (host) : paramètres, sauvegarde. Le modèle des patterns est protégé par un mutex entre
//     calcul et interface ; l'audio reçoit ses copies par un triple tampon sans verrou.

#include "mpc_plugin.h"
#include "mpc_resources.h"
#include "dsp/math.h"
#include "dsp/biquad.h"
#include "engine.h"
#include "drums.h"

#include <atomic>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <sys/stat.h>

using namespace atl;

namespace {

constexpr int kSlots = 8;
struct Bank { Pattern slot[kSlots]; };

const char* const kTrackShort[NTR] = {"Kick", "Caisse", "Clap", "Charley", "Ouvert", "Rim", "Toms", "Percu"};
const char* const kTrackId[NTR] = {"kick", "snare", "clap", "chh", "ohh", "rim", "tom", "perc"};
const int kGmNotes[NTR] = {36, 38, 39, 42, 46, 37, 45, 56};
const int kMpcPadNotes[NTR] = {37, 36, 42, 82, 40, 38, 46, 44};   // pads A01..A08 du programme de batterie MPC (ordre « classique »)
const float kPan[NTR] = {0.0f, 0.0f, 0.15f, -0.3f, 0.3f, -0.2f, 0.25f, 0.4f};

enum Params
{
    kVolume = 0, kStyle, kOrig, kCplx, kTimeSig, kBars, kSlot, kView,
    kActNew, kActMutate, kActFill, kActGhost, kActSync, kActSimplify, kActCohere, kActVary, kActCopy, kActMidi,
    kKit, kPerc, kSwing, kHuman, kLofi, kPlayMode, kMidiMap, kInfo, kCoh,
    kLevel0, kMute0 = kLevel0 + NTR, kGrid0 = kMute0 + NTR, kNumParams = kGrid0 + NTR * kMaxBar
};
constexpr int kFirstAction = kActNew, kLastAction = kActMidi;

enum Cmd : uint32_t
{
    C_NEW = 1u << 0, C_MUTATE = 1u << 1, C_FILL = 1u << 2, C_GHOST = 1u << 3, C_SYNC = 1u << 4, C_SIMPLIFY = 1u << 5,
    C_COHERE = 1u << 6, C_VARY = 1u << 7, C_COPY = 1u << 8, C_MIDI = 1u << 9, C_TS = 1u << 10, C_BARS = 1u << 11,
    C_STYLE = 1u << 12, C_GRIDSYNC = 1u << 13, C_PUBLISH = 1u << 14, C_STATUS = 1u << 15,
};

uint32_t hash3(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 2654435761u ^ (b + 0x9e3779b9u) * 40503u ^ c * 2246822519u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16; return h;
}
float hash01(uint32_t a, uint32_t b, uint32_t c) { return (float)(hash3(a, b, c) >> 8) * (1.0f / 16777216.0f); }

thread_local bool tlSyncing = false;   // vrai quand le plugin écrit lui-même un paramètre (pas une action de l'utilisateur)

} // namespace

class AtelierRythme : public mpc::Plugin
{
public:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Atelier Rythme";
        i.vendor = "Atelier";
        i.uniqueId = MPC_FOURCC('A', 't', 'R', 'y');
        i.version = 1000;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        return i;
    }

    AtelierRythme() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        std::vector<std::string> styles; for (int s = 0; s < kNumStyles; ++s) styles.push_back(kStyles[s].name);
        std::vector<std::string> tss; for (int t = 0; t < kNumTS; ++t) tss.push_back(kTS[t].name);
        std::vector<std::string> kits; for (int k = 0; k < NKITS; ++k) kits.push_back(kKits[k].name);
        std::vector<std::string> percs; for (int k = 0; k < NPERC; ++k) percs.push_back(kPercNames[k]);

        addParam(floatParam("volume", "Volume", -40.0f, 6.0f, -4.0f, "dB", 1));            // index 0 : supporte le « coup de pouce » de la MPC
        addParam(choiceParam("style", "Style", styles, 0));
        addParam(floatParam("orig", "Originalite", 0, 100, 60, "%", 0));
        addParam(floatParam("cplx", "Complexite", 0, 100, 50, "%", 0));
        addParam(choiceParam("timesig", "Mesure", tss, 0));
        addParam(choiceParam("bars", "Longueur", {"1 mes.", "2 mes.", "4 mes."}, 1));
        addParam(choiceParam("slot", "Pattern", {"A", "B", "C", "D", "E", "F", "G", "H"}, 0));
        addParam(choiceParam("view", "Vue mesure", {"Mes. 1", "Mes. 2", "Mes. 3", "Mes. 4"}, 0));
        addParam(boolParam("act_new", "Nouveau", false));
        addParam(boolParam("act_mutate", "Muter", false));
        addParam(boolParam("act_fill", "Fill", false));
        addParam(boolParam("act_ghost", "Ghost notes", false));
        addParam(boolParam("act_sync", "Syncoper", false));
        addParam(boolParam("act_simplify", "Simplifier", false));
        addParam(boolParam("act_cohere", "Coherent", false));
        addParam(boolParam("act_vary", "Varier", false));
        addParam(boolParam("act_copy", "Copier", false));
        addParam(boolParam("act_midi", "Export MIDI", false));
        addParam(choiceParam("kit", "Kit", kits, 0));
        addParam(choiceParam("perc", "Percu", percs, 0));
        addParam(floatParam("swing", "Swing", 0, 100, 0, "%", 0));
        addParam(floatParam("human", "Humain", 0, 100, 10, "%", 0));
        addParam(boolParam("lofi", "Lo-fi", false));
        addParam(choiceParam("playmode", "Lecture", {"Avec MPC", "Toujours"}, 0));
        addParam(choiceParam("midimap", "Notes MIDI", {"GM", "Pads MPC"}, 0));
        { Param p = floatParam("info", "Info", 0, 1, 0); p.automatable = false; addParam(p); }
        { Param p = floatParam("coherence", "Coherence", 0, 100, 0, "%", 0); p.automatable = false; addParam(p); }
        for (int t = 0; t < NTR; ++t) { std::string id = std::string("lvl_") + kTrackId[t], nm = std::string("Niv. ") + kTrackShort[t]; addParam(floatParam(id.c_str(), nm.c_str(), 0, 100, 80, "%", 0)); }
        for (int t = 0; t < NTR; ++t) { std::string id = std::string("mute_") + kTrackId[t], nm = std::string("Muet ") + kTrackShort[t]; addParam(boolParam(id.c_str(), nm.c_str(), false)); }
        for (int t = 0; t < NTR; ++t) for (int s = 0; s < kMaxBar; ++s)
        {
            char id[24], nm[24]; std::snprintf(id, sizeof id, "g_%s_%02d", kTrackId[t], s + 1); std::snprintf(nm, sizeof nm, "%s %d", kTrackShort[t], s + 1);
            addParam(boolParam(id, nm, false));
        }
        if (numParams() != kNumParams) mpc::log("AtelierRythme: nombre de paramètres inattendu");
        for (int i = 0; i < kNumParams; ++i) prevAction_[i].store(0.0f);
        for (auto& g : gridDirty_) g.store(false);

        bufs_ = new Bank[3]; model_ = new Bank(); scratch_ = new Pattern[3];
        // 8 premiers rythmes tout de suite (quelques ms) : le plugin joue dès la première mesure.
        // Un projet rechargé remplacera ensuite ces patterns par les siens (loadExtraState).
        rng_.seed((uint32_t)std::chrono::steady_clock::now().time_since_epoch().count() ^ (uint32_t)(uintptr_t)this);
        for (int s = 0; s < kSlots; ++s) newPattern(model_->slot[s]);
        for (int b = 0; b < 3; ++b) std::memcpy(&bufs_[b], model_, sizeof(Bank));
        std::snprintf(status_[0], sizeof status_[0], "Pret"); std::snprintf(status_[1], sizeof status_[1], "%s", status_[0]);
        worker_ = std::thread([this] { workerLoop(); });
    }

    ~AtelierRythme() override
    {
        quit_.store(true);
        if (worker_.joinable()) worker_.join();
        delete[] bufs_; delete model_; delete[] scratch_;
    }

    // ------------------------------------------------------------------
    // Paramètres : les actions de l'utilisateur deviennent des commandes pour le fil de calcul
    // ------------------------------------------------------------------
    void parameterChanged(int index, float plain) override
    {
        if (tlSyncing) return;
        if (index >= kFirstAction && index <= kLastAction)
        {
            const float prev = prevAction_[index].exchange(plain);
            if (plain >= 0.5f && prev < 0.5f)
            {
                static const uint32_t map[] = {C_NEW, C_MUTATE, C_FILL, C_GHOST, C_SYNC, C_SIMPLIFY, C_COHERE, C_VARY, C_COPY, C_MIDI};
                cmds_.fetch_or(map[index - kFirstAction]);
            }
            return;
        }
        if (index >= kGrid0 && index < kNumParams) { gridDirty_[index - kGrid0].store(true); cmds_.fetch_or(0); return; }
        switch (index)
        {
            // ces trois-là modifient le pattern : on note la « génération » de chargement pour ignorer
            // les valeurs restaurées par la MPC juste avant les patterns d'un projet (voir workerLoop)
            case kTimeSig: structGen_.store(loadGen_.load()); cmds_.fetch_or(C_TS); break;
            case kBars: structGen_.store(loadGen_.load()); cmds_.fetch_or(C_BARS); break;
            case kStyle: structGen_.store(loadGen_.load()); cmds_.fetch_or(C_STYLE | C_STATUS); break;
            case kSlot: case kView: cmds_.fetch_or(C_GRIDSYNC | C_STATUS); break;
            default: break;
        }
    }

    bool formatValue(int index, float, std::string& out) override
    {
        if (index != kInfo) return false;
        out = status_[statusIdx_.load(std::memory_order_acquire)];
        return true;
    }

    // ------------------------------------------------------------------
    // Sauvegarde : tous les patterns (la grille et les réglages sont des paramètres, sauvés à part)
    // ------------------------------------------------------------------
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::lock_guard<std::mutex> lock(modelMutex_);
        const uint32_t size = (uint32_t)sizeof(Bank);
        out.push_back(1);                                       // version du format
        for (int b = 0; b < 4; ++b) out.push_back((uint8_t)(size >> (8 * b)));
        const uint8_t* p = reinterpret_cast<const uint8_t*>(model_);
        out.insert(out.end(), p, p + size);
    }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (size < 5 || data[0] != 1) return;
        const uint32_t sz = (uint32_t)data[1] | ((uint32_t)data[2] << 8) | ((uint32_t)data[3] << 16) | ((uint32_t)data[4] << 24);
        if (sz != sizeof(Bank) || size < 5 + sz) return;
        {
            std::lock_guard<std::mutex> lock(modelMutex_);
            std::memcpy(model_, data + 5, sz);
            loaded_.store(true);
            loadGen_.fetch_add(1);
        }
        for (auto& g : gridDirty_) g.store(false);
        cmds_.fetch_or(C_PUBLISH | C_GRIDSYNC | C_STATUS);
    }

    // ------------------------------------------------------------------
    // Audio
    // ------------------------------------------------------------------
    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate;
        for (int t = 0; t < NTR; ++t) voices_[t].init(t, sr_, 0x1234567u + (uint32_t)t * 7919u);
        lofiL_.setCoeffs(mpc::dsp::BiquadCoeffs::lowpass(sampleRate, 3600)); lofiR_.setCoeffs(mpc::dsp::BiquadCoeffs::lowpass(sampleRate, 3600));
    }
    void reset() override
    {
        for (auto& v : voices_) v.kill();
        lofiL_.reset(); lofiR_.reset();
        for (auto& l : lastId_) l = -1;
        havePrev_ = false;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        // nouveaux patterns venant du fil de calcul ?
        if (mid_.load(std::memory_order_acquire) & 4) front_ = mid_.exchange(front_, std::memory_order_acq_rel) & 3;
        const Bank& bank = bufs_[front_];

        const float master = mpc::dsp::dbToGain(get(kVolume));
        const KitDef& kit = kKits[mpc::clamp(getInt(kKit), 0, NKITS - 1)];
        const int perc = mpc::clamp(getInt(kPerc), 0, NPERC - 1);
        const float swing = get(kSwing) / 100.0f, human = get(kHuman) / 100.0f;
        const int styleIdx = mpc::clamp(getInt(kStyle), 0, kNumStyles - 1);
        const int swingUnit = kStyles[styleIdx].swingUnit;
        float level[NTR]; bool mute[NTR];
        for (int t = 0; t < NTR; ++t) { level[t] = get(kLevel0 + t) / 100.0f; mute[t] = getBool(kMute0 + t); }
        const int wantedSlot = mpc::clamp(getInt(kSlot), 0, kSlots - 1);
        if (padSlot_ >= 0) { pendingSlot_ = padSlot_; padSlot_ = -1; } else if (wantedSlot != lastParamSlot_) { pendingSlot_ = wantedSlot; }
        lastParamSlot_ = wantedSlot;

        // --- position musicale : transport de la MPC, ou lecture libre au tempo de la MPC
        const mpc::Transport& tr = ctx.transport;
        const double bpm = tr.tempoValid ? tr.bpm : 120.0;
        bpm_.store((float)bpm);
        const double qps = bpm / 60.0 / ctx.sampleRate;               // noires par échantillon
        bool run = false; double p0 = 0;
        if (tr.playing && tr.ppqValid) { run = true; p0 = tr.ppqPos; freePpq_ = p0; }
        else if (getInt(kPlayMode) == 1) { run = true; p0 = freePpq_; }
        const double p1 = p0 + ctx.numFrames * qps;
        const bool hostPlaying = tr.playing && tr.ppqValid;
        const bool jumped = havePrev_ && std::fabs(p0 - prevP1_) > 1e-3;
        if (!run || jumped) for (auto& l : lastId_) l = -1;                               // arrêt ou saut de position
        // après un « all sound off » (panique), le séquenceur se tait jusqu'au prochain départ / déplacement
        const int playMode = getInt(kPlayMode);
        if (panic_ && ((hostPlaying && !lastHostPlaying_) || (hostPlaying && jumped) || playMode != lastPlayMode_)) panic_ = false;
        lastHostPlaying_ = hostPlaying; lastPlayMode_ = playMode;
        if (panic_) run = false;

        nEvents_ = 0;
        if (run)
        {
            const Pattern* P = &bank.slot[curSlot_];
            const TimeSig* ts = &kTS[mpc::clamp((int)P->ts, 0, kNumTS - 1)];
            // changement de pattern demandé : à la prochaine mesure (tout de suite si on ne joue pas encore)
            if (pendingSlot_ >= 0 && pendingSlot_ != curSlot_)
            {
                const double barQ = (double)ts->steps / ts->perQ;
                if (!havePrev_ || std::floor(p0 / barQ) != std::floor(p1 / barQ) || std::fmod(p0, barQ) < 1e-6)
                { curSlot_ = pendingSlot_; pendingSlot_ = -1; P = &bank.slot[curSlot_]; ts = &kTS[mpc::clamp((int)P->ts, 0, kNumTS - 1)]; for (auto& l : lastId_) l = -1; }
            }
            if (P->valid) scheduleSteps(*P, *ts, p0, p1, qps, swing, swingUnit, human, bpm);
        }
        else if (pendingSlot_ >= 0) { curSlot_ = pendingSlot_; pendingSlot_ = -1; }
        if (!(tr.playing && tr.ppqValid) && getInt(kPlayMode) == 1) freePpq_ = p1;
        prevP1_ = p1; havePrev_ = run;

        // --- pads de la MPC
        for (int e = 0; e < ctx.numMidiEvents; ++e)
        {
            const mpc::MidiEvent& ev = ctx.midi[e];
            if (ev.isAllNotesOff()) { if (ev.controller() == 120) { for (auto& v : voices_) v.kill(); panic_ = true; nEvents_ = 0; } continue; }
            if (!ev.isNoteOn()) continue;
            const int note = ev.note();
            if (note >= 44 && note < 44 + kSlots) { pendingSlot_ = note - 44; padSlotForUi_.store(note - 44); }
            else addEvent(ev.sampleOffset, ((note - 36) % NTR + NTR) % NTR, ev.velocity() / 127.0f, 0, 16);   // 36-43, puis en boucle (60 = kick...)
        }
        sortEvents();

        // --- rendu
        float* L = ctx.outputs[0]; float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        float gl[NTR], gr[NTR];
        for (int t = 0; t < NTR; ++t) { mpc::dsp::equalPowerPan(kPan[t], gl[t], gr[t]); gl[t] *= level[t] * 0.9f; gr[t] *= level[t] * 0.9f; }
        int ev = 0;
        for (int i = 0; i < ctx.numFrames; ++i)
        {
            while (ev < nEvents_ && events_[ev].offset <= i)
            {
                const Event& E = events_[ev++];
                if (mute[E.track] && E.fromSeq) continue;
                if (E.track == CHH) voices_[OHH].choke();
                voices_[E.track].trigger(kit, perc, E.vel, E.pos, E.barSteps);
            }
            float l = 0, r = 0;
            for (int t = 0; t < NTR; ++t) { if (!voices_[t].active) continue; const float y = voices_[t].process(); l += y * gl[t]; r += y * gr[t]; }
                L[i] = l; R[i] = r;
        }
        const bool lofi = getBool(kLofi);
        for (int i = 0; i < ctx.numFrames; ++i)
        {
            float l = L[i], r = R[i];
            if (lofi) { l = lofiL_.process(l); r = lofiR_.process(r); }
            l = mpc::dsp::softClip(l * master); r = mpc::dsp::softClip(r * master);
            if (std::fabs(l) < 1e-20f) l = 0; if (std::fabs(r) < 1e-20f) r = 0;      // fins de décroissance
            L[i] = l; if (R != L) R[i] = r;
        }
    }

private:
    // ------------------------------------------------------------------
    // Séquenceur : déclenche les pas dont l'instant tombe dans ce bloc
    // ------------------------------------------------------------------
    struct Event { int offset; int track; float vel; int pos; int barSteps; bool fromSeq; };
    static constexpr int kMaxEvents = 512;
    Event events_[kMaxEvents];
    int nEvents_ = 0;
    void addEvent(int offset, int track, float vel, int pos, int barSteps, bool fromSeq = false)
    {
        if (nEvents_ >= kMaxEvents) return;
        events_[nEvents_++] = {offset, track, vel, pos, barSteps, fromSeq};
    }
    void sortEvents()
    {
        for (int i = 1; i < nEvents_; ++i) { Event k = events_[i]; int j = i - 1; while (j >= 0 && events_[j].offset > k.offset) { events_[j + 1] = events_[j]; --j; } events_[j + 1] = k; }
    }
    static float swingFrac(const BarInfo& in, int pos, float s, int unit)
    {
        if (s <= 0) return 0;
        const int g = in.gsize[pos], p = in.pos[pos];
        if (g % 2) return 0;
        if (unit == 8 && g == 4) return p == 1 ? s / 3 : p == 2 ? s * 2 / 3 : p == 3 ? s / 3 : 0;
        return p % 2 == 1 ? s / 3 : 0;
    }
    void scheduleSteps(const Pattern& P, const TimeSig& ts, double p0, double p1, double qps, float swing, int swingUnit, float human, double bpm)
    {
        const BarInfo in = atl::makeInfo(ts);
        const double stepQ = 1.0 / ts.perQ;
        const int n = ts.steps, N = n * mpc::clamp((int)P.bars, 1, kMaxBars);
        const double jitterQ = human * 0.012 * bpm / 60.0;            // jusqu'à 12 ms d'imprécision
        const long kStart = (long)std::floor(p0 / stepQ) - 2, kEnd = (long)std::floor(p1 / stepQ) + 1;
        for (long k = std::max(0L, kStart); k <= kEnd; ++k)
        {
            const int pos = (int)(k % n);
            const double base = ((double)k + swingFrac(in, pos, swing, swingUnit)) * stepQ;
            for (int t = 0; t < NTR; ++t)
            {
                const TrackData& td = P.t[t]; const int len = td.len > 0 && td.len <= kMaxSteps ? td.len : N;
                const Cell& c = td.c[(int)(k % (len < N ? len : N))];
                if (c.v <= 0) continue;
                if (c.p < 1 && hash01((uint32_t)k, (uint32_t)t, 77u) > c.p) continue;
                const int R = mpc::clamp((int)c.r, 1, 4);
                const double jit = jitterQ > 0 ? (hash01((uint32_t)k, (uint32_t)t, 13u) * 2 - 1) * jitterQ : 0;
                for (int r = 0; r < R; ++r)
                {
                    const double q = base + jit + r * stepQ / R;
                    if (q < p0 || q >= p1) continue;
                    const long long id = (long long)k * 8 + r;
                    if (id <= lastId_[t]) continue;
                    lastId_[t] = id;
                    const int off = mpc::clamp((int)((q - p0) / qps), 0, 1 << 20);
                    addEvent(off, t, c.v * (r ? 0.75f : 1.0f), pos, n, true);
                }
            }
        }
    }

    // ------------------------------------------------------------------
    // Fil de calcul
    // ------------------------------------------------------------------
    void publish()
    {
        std::memcpy(&bufs_[back_], model_, sizeof(Bank));
        back_ = mid_.exchange(back_ | 4, std::memory_order_acq_rel) & 3;
    }
    void setParamFromPlugin(int index, float plain)
    {
        if (std::fabs(get(index) - plain) < 1e-6f) return;
        tlSyncing = true; set(index, plain); tlSyncing = false;
        notifyHostParameterChanged(index);
    }
    // la grille de l'écran montre la mesure choisie du pattern choisi
    void syncGrid(const Pattern& P)
    {
        const int n = kTS[P.ts].steps, N = n * std::max(1, (int)P.bars);
        const int bar = getInt(kView) % std::max(1, (int)P.bars);
        for (int t = 0; t < NTR; ++t) for (int s = 0; s < kMaxBar; ++s)
        {
            float on = 0;
            if (s < n) { const TrackData& td = P.t[t]; const int len = td.len < N ? td.len : N; on = td.c[(bar * n + s) % std::max(1, len)].v > 0 ? 1.0f : 0.0f; }
            setParamFromPlugin(kGrid0 + t * kMaxBar + s, on);
        }
    }
    void syncGridSafe()
    {
        Pattern P;
        { std::lock_guard<std::mutex> lock(modelMutex_); P = model_->slot[mpc::clamp(getInt(kSlot), 0, kSlots - 1)]; }
        syncGrid(P);
    }
    // l'utilisateur a touché une case de la grille
    bool applyGridEdits(Pattern& P)
    {
        bool any = false; const int n = kTS[P.ts].steps, N = n * std::max(1, (int)P.bars);
        const int bar = getInt(kView) % std::max(1, (int)P.bars);
        for (int k = 0; k < NTR * kMaxBar; ++k)
        {
            if (!gridDirty_[k].exchange(false)) continue;
            const int t = k / kMaxBar, s = k % kMaxBar; if (s >= n) continue;
            TrackData& td = P.t[t]; const int len = td.len < N ? td.len : N;
            Cell& c = td.c[(bar * n + s) % std::max(1, len)];
            const bool on = getBool(kGrid0 + k);
            if (on && c.v <= 0) { c = hit(0.8f); any = true; }
            else if (!on && c.v > 0) { c = empty(); any = true; }
        }
        return any;
    }
    // ligne d'info de l'écran (32 caractères max côté MPC)
    void setStatus(const char* fmt, ...)
    {
        const int w = 1 - statusIdx_.load();
        va_list ap; va_start(ap, fmt); std::vsnprintf(status_[w], sizeof status_[w], fmt, ap); va_end(ap);
        statusIdx_.store(w, std::memory_order_release);
        setParamFromPlugin(kInfo, (float)w);          // la valeur change : la MPC relit le texte
        requestDisplayUpdate();
    }
    void statusLine(const char* action)
    {
        const int slot = mpc::clamp(getInt(kSlot), 0, kSlots - 1); Pattern P;
        { std::lock_guard<std::mutex> lock(modelMutex_); P = model_->slot[slot]; }
        GenCtx g = ctxFor(P);
        setParamFromPlugin(kCoh, P.valid ? std::round(coherence(P, g) * 100.0f) : 0.0f);
        if (action) setStatus("%c: %s", 'A' + slot, action);
        else setStatus("%c - %s - %s - %d mes.", 'A' + slot, kStyles[P.style].name, kTS[P.ts].name, (int)P.bars);
    }

    GenCtx ctxFor(const Pattern& P) const
    {
        return makeCtx(mpc::clamp((int)P.ts, 0, kNumTS - 1), mpc::clamp((int)P.bars, 1, kMaxBars), get(kCplx) / 100.0f, get(kOrig) / 100.0f, mpc::clamp((int)P.style, 0, kNumStyles - 1), const_cast<Rng*>(&rng_));
    }
    GenCtx ctxFromParams()
    {
        static const int barsMap[3] = {1, 2, 4};
        return makeCtx(mpc::clamp(getInt(kTimeSig), 0, kNumTS - 1), barsMap[mpc::clamp(getInt(kBars), 0, 2)], get(kCplx) / 100.0f, get(kOrig) / 100.0f, mpc::clamp(getInt(kStyle), 0, kNumStyles - 1), &rng_);
    }
    void newPattern(Pattern& P)
    {
        GenCtx g = ctxFromParams();
        generate(g, P, scratch_[0]);
        P.style = (uint8_t)mpc::clamp(getInt(kStyle), 0, kNumStyles - 1);
    }

    void workerLoop()
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));   // laisse l'hôte finir de nous brancher
        syncGridSafe();
        statusLine(nullptr);

        while (!quit_.load())
        {
            uint32_t cmd = cmds_.exchange(0);
            constexpr uint32_t kStruct = C_TS | C_BARS | C_STYLE;
            if (cmd & kStruct)
            {
                // un projet qui se recharge restaure d'abord les réglages puis les patterns, en une fois :
                // on attend un peu, et si des patterns ont été rechargés depuis, ce n'était pas l'utilisateur
                std::this_thread::sleep_for(std::chrono::milliseconds(120));
                cmd |= cmds_.exchange(0);
                if (structGen_.load() != loadGen_.load()) cmd &= ~kStruct;
            }
            bool gridTouched = false; for (auto& g : gridDirty_) if (g.load()) { gridTouched = true; break; }
            const int padSlot = padSlotForUi_.exchange(-1);
            if (!cmd && !gridTouched && padSlot < 0) { std::this_thread::sleep_for(std::chrono::milliseconds(8)); continue; }

            if (padSlot >= 0) { setParamFromPlugin(kSlot, (float)padSlot); lastUiSlot_ = padSlot; cmd |= C_GRIDSYNC | C_STATUS; }
            const char* msg = nullptr; char buf[96];
            bool changed = false;
            {
                std::lock_guard<std::mutex> lock(modelMutex_);
                const int slot = mpc::clamp(getInt(kSlot), 0, kSlots - 1);
                Pattern& P = model_->slot[slot];
                if (gridTouched && applyGridEdits(P)) { changed = true; msg = "Case modifiee"; }
                if (cmd & C_STYLE)
                {
                    // un nouveau style propose aussi son kit, sa percu et son swing
                    const Style& st = kStyles[mpc::clamp(getInt(kStyle), 0, kNumStyles - 1)];
                    setParamFromPlugin(kKit, (float)st.kit); setParamFromPlugin(kPerc, (float)st.perc); setParamFromPlugin(kSwing, st.swing * 100.0f);
                    msg = "Style choisi: touche Nouveau";
                }
                if (cmd & (C_NEW | C_TS)) { newPattern(P); changed = true; msg = cmd & C_TS ? "Nouvelle mesure" : "Nouveau rythme"; }
                if (cmd & C_BARS)
                {
                    static const int barsMap[3] = {1, 2, 4};
                    const int nb = barsMap[mpc::clamp(getInt(kBars), 0, 2)], n = kTS[P.ts].steps, oldN = n * std::max(1, (int)P.bars), N = n * nb;
                    for (int t = 0; t < NTR; ++t) { TrackData& td = P.t[t]; const bool full = td.len >= oldN; for (int i = oldN; i < N; ++i) td.c[i] = td.c[i % oldN]; for (int i = N; i < kMaxSteps; ++i) td.c[i] = empty(); td.len = full ? N : std::min(td.len, N); }
                    P.bars = (uint8_t)nb; changed = true; msg = "Longueur changee";
                }
                if (P.valid)
                {
                    GenCtx g = ctxFor(P);
                    if (cmd & C_MUTATE) { mutate(P, g, scratch_[0], scratch_[1]); changed = true; msg = "Mute"; }
                    if (cmd & C_FILL) { addFill(P, (g.bars - 1) * g.n(), g); changed = true; msg = "Fill en fin de boucle"; }
                    if (cmd & C_GHOST) { addGhosts(P, g); changed = true; msg = "Ghost notes ajoutees"; }
                    if (cmd & C_SYNC) { const int m = syncopate(P, g); changed = true; std::snprintf(buf, sizeof buf, m > 1 ? "%d coups anticipes" : "%d coup anticipe", m); msg = buf; }
                    if (cmd & C_SIMPLIFY) { simplify(P, g); changed = true; msg = "Simplifie"; }
                    if (cmd & C_COHERE) { const float c0 = coherence(P, g); const float c1 = makeCoherent(P, g, scratch_[0]); changed = true; std::snprintf(buf, sizeof buf, "Coherence %d -> %d %%", (int)std::lround(c0 * 100), (int)std::lround(c1 * 100)); msg = buf; }
                    if (cmd & C_VARY) { vary(P, g); changed = true; msg = "Nouvelles variations"; }
                    if (cmd & C_COPY) { const int dst = (slot + 1) % kSlots; model_->slot[dst] = P; changed = true; std::snprintf(buf, sizeof buf, "Copie vers %c", 'A' + dst); msg = buf; }
                }
                if (changed || (cmd & C_PUBLISH)) publish();
            }
            if (cmd & C_MIDI) { std::snprintf(buf, sizeof buf, "%s", exportMidi().c_str()); msg = buf; }
            // les boutons d'action reviennent à « Off »
            for (int a = kFirstAction; a <= kLastAction; ++a) if (getBool(a)) { setParamFromPlugin(a, 0); prevAction_[a].store(0); }
            if (changed || (cmd & (C_GRIDSYNC | C_PUBLISH))) syncGridSafe();
            if (changed || msg || (cmd & C_STATUS)) statusLine(msg);
        }
    }

    // ------------------------------------------------------------------
    // Export MIDI : <racine de la clé>/Atelier Rythme MIDI/AR-<pattern>-<style>-NNN.mid
    // ------------------------------------------------------------------
    std::string exportMidi()
    {
        Pattern P;
        { std::lock_guard<std::mutex> lock(modelMutex_); P = model_->slot[mpc::clamp(getInt(kSlot), 0, kSlots - 1)]; }
        if (!P.valid) return "Rien a exporter";
        std::string dir = mpc::pluginFolder();
        if (dir.empty()) return "Export: dossier introuvable";
        std::string parent = mpc::detail::parentOf(dir);                           // .../VST2 Plugins
        std::string root = mpc::detail::baseNameOf(parent) == "VST2 Plugins" ? mpc::detail::parentOf(parent) : parent;
        std::string outDir = root + "/Atelier Rythme MIDI";
        ::mkdir(outDir.c_str(), 0775);
        const int slot = mpc::clamp(getInt(kSlot), 0, kSlots - 1);
        std::string style = kStyles[P.style].name; for (char& ch : style) if (ch == ' ' || ch == '&' || ch == '/') ch = '-';
        std::string path; char name[128];
        for (int k = 1; k < 1000; ++k)
        {
            std::snprintf(name, sizeof name, "AR-%c-%s-%03d.mid", 'A' + slot, style.c_str(), k);
            path = outDir + "/" + name; struct stat sb; if (::stat(path.c_str(), &sb) != 0) break;
        }
        const std::vector<uint8_t> bytes = buildMidi(P);
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) return "Export impossible (cle ?)";
        std::fwrite(bytes.data(), 1, bytes.size(), f); std::fclose(f);
        return std::string("MIDI ") + name;
    }
    std::vector<uint8_t> buildMidi(const Pattern& P)
    {
        const TimeSig& ts = kTS[mpc::clamp((int)P.ts, 0, kNumTS - 1)];
        const BarInfo in = atl::makeInfo(ts);
        const int PPQ = 96, tps = PPQ / ts.perQ, n = ts.steps, N = n * std::max(1, (int)P.bars);
        const bool mpcMap = getInt(kMidiMap) == 1;
        const float swing = get(kSwing) / 100.0f; const int unit = kStyles[P.style].swingUnit;
        struct Ev { int t; int order; uint8_t d[4]; int len; };
        std::vector<Ev> evs;
        for (int k = 0; k < N; ++k)
        {
            const int pos = k % n; const int t0 = k * tps + (int)std::lround(swingFrac(in, pos, swing, unit) * tps);
            for (int t = 0; t < NTR; ++t)
            {
                const TrackData& td = P.t[t]; const int len = td.len < N ? td.len : N; const Cell& c = td.c[k % std::max(1, len)];
                if (c.v <= 0 || (c.p < 1 && rng_.f() > c.p)) continue;
                const int note = mpcMap ? kMpcPadNotes[t] : kGmNotes[t]; const int R = mpc::clamp((int)c.r, 1, 4);
                for (int r = 0; r < R; ++r)
                {
                    const int t1 = t0 + r * tps / R; const uint8_t v = (uint8_t)mpc::clamp((int)std::lround(c.v * (r ? 0.75f : 1.0f) * 127), 1, 127);
                    evs.push_back({t1, 1, {0x99, (uint8_t)note, v, 0}, 3});
                    evs.push_back({t1 + std::max(1, tps / R / 2), 0, {0x89, (uint8_t)note, 0, 0}, 3});
                }
            }
        }
        std::sort(evs.begin(), evs.end(), [](const Ev& a, const Ev& b) { return a.t != b.t ? a.t < b.t : a.order < b.order; });
        auto vlq = [](std::vector<uint8_t>& o, uint32_t v) { uint8_t b[5]; int n2 = 0; b[n2++] = v & 0x7f; while ((v >>= 7)) b[n2++] = (uint8_t)((v & 0x7f) | 0x80); while (n2) o.push_back(b[--n2]); };
        auto chunk = [](std::vector<uint8_t>& o, const char* id, const std::vector<uint8_t>& body) { o.insert(o.end(), id, id + 4); const uint32_t s = (uint32_t)body.size(); for (int i = 3; i >= 0; --i) o.push_back((uint8_t)(s >> (8 * i))); o.insert(o.end(), body.begin(), body.end()); };
        std::vector<uint8_t> meta, drums, out;
        const double bpm = bpm_.load() > 1 ? bpm_.load() : 120.0; const uint32_t usq = (uint32_t)std::lround(60000000.0 / bpm);
        const char* tname = "Atelier Rythme";
        vlq(meta, 0); meta.push_back(0xff); meta.push_back(0x03); meta.push_back((uint8_t)std::strlen(tname)); meta.insert(meta.end(), tname, tname + std::strlen(tname));
        vlq(meta, 0); meta.insert(meta.end(), {0xff, 0x51, 0x03, (uint8_t)(usq >> 16), (uint8_t)(usq >> 8), (uint8_t)usq});
        vlq(meta, 0); meta.insert(meta.end(), {0xff, 0x58, 0x04, (uint8_t)ts.num, (uint8_t)(ts.den == 8 ? 3 : 2), 24, 8});
        vlq(meta, (uint32_t)(N * tps)); meta.insert(meta.end(), {0xff, 0x2f, 0x00});
        const char* dname = "Batterie";
        vlq(drums, 0); drums.push_back(0xff); drums.push_back(0x03); drums.push_back((uint8_t)std::strlen(dname)); drums.insert(drums.end(), dname, dname + std::strlen(dname));
        int last = 0;
        for (const Ev& e : evs) { vlq(drums, (uint32_t)std::max(0, e.t - last)); last = std::max(last, e.t); drums.insert(drums.end(), e.d, e.d + e.len); }
        vlq(drums, (uint32_t)std::max(0, N * tps - last)); drums.insert(drums.end(), {0xff, 0x2f, 0x00});
        std::vector<uint8_t> head = {0, 1, 0, 2, (uint8_t)(PPQ >> 8), (uint8_t)PPQ};
        chunk(out, "MThd", head); chunk(out, "MTrk", meta); chunk(out, "MTrk", drums);
        return out;
    }

    // ----- état -----
    Bank* bufs_ = nullptr; Bank* model_ = nullptr; Pattern* scratch_ = nullptr;
    int front_ = 0, back_ = 1; std::atomic<int> mid_{2};
    std::mutex modelMutex_;
    std::thread worker_;
    std::atomic<bool> quit_{false}, loaded_{false};
    std::atomic<uint32_t> loadGen_{0}, structGen_{0};
    std::atomic<uint32_t> cmds_{0};
    std::atomic<float> prevAction_[kNumParams];
    std::atomic<bool> gridDirty_[NTR * kMaxBar];
    std::atomic<int> padSlotForUi_{-1};
    std::atomic<float> bpm_{120.0f};
    char status_[2][160];
    std::atomic<int> statusIdx_{0};
    Rng rng_;
    int lastUiSlot_ = 0;

    float sr_ = 44100;
    DrumVoice voices_[NTR];
    mpc::dsp::Biquad lofiL_, lofiR_;
    int curSlot_ = 0, pendingSlot_ = -1, padSlot_ = -1, lastParamSlot_ = 0;
    long long lastId_[NTR] = {-1, -1, -1, -1, -1, -1, -1, -1};
    double freePpq_ = 0, prevP1_ = 0; bool havePrev_ = false;
    bool panic_ = false, lastHostPlaying_ = false; int lastPlayMode_ = 0;
};

MPC_PLUGIN_ENTRY(AtelierRythme)
