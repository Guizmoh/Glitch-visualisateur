// plugin_test.cpp - test fonctionnel en temps réel du plugin (fil de calcul, actions, grille, export, état).
// Compile : c++ -std=c++17 -O2 -Iframework -Isrc -o build/plugin_test test/plugin_test.cpp -lpthread
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <vector>
#include <string>
#include <atomic>
#include <mutex>
#include <cstdarg>
#include <sys/stat.h>
#include "mpc_plugin.h"
#include "mpc_resources.h"
#define private public   // le test lit l'état interne
#include "../src/AtelierRythme.cpp"
#undef private

static int fails = 0;
#define CHECK(c, ...) do { if (c) { std::printf("PASS  "); } else { std::printf("FAIL  "); ++fails; } std::printf(__VA_ARGS__); std::printf("\n"); } while (0)

static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static std::string info(AtelierRythme& p) { std::string s; p.formatValue(kInfo, 0, s); if (s.size() > 31) { std::printf("FAIL  info trop longue (%zu) : %s\n", s.size(), s.c_str()); ++fails; } char b[16]; std::snprintf(b, sizeof b, " [%.0f%%]", p.get(kCoh)); return s + b; }
static bool press(AtelierRythme& p, int act)
{
    p.set(act, 1);
    for (int i = 0; i < 200; ++i) { sleepMs(5); if (!p.getBool(act)) return true; }
    return false;
}

// rend `bars` mesures avec un transport qui joue ; renvoie le nombre de déclenchements du séquenceur
struct Render { int onsets = 0; float peak = 0; bool finite = true; };
static Render render(AtelierRythme& p, double bars, double bpm = 120, double startPpq = 0, int notesPad = -1)
{
    Render r; const int B = 128; std::vector<float> L(B), R(B); float* outs[2] = {L.data(), R.data()};
    const int ts = p.getInt(kTimeSig); const double barQ = (double)kTS[ts].steps / kTS[ts].perQ;
    const long total = (long)(bars * barQ * 60.0 / bpm * 44100.0);
    double ppq = startPpq;
    for (long f = 0; f < total; f += B)
    {
        mpc::ProcessContext c; c.outputs = outs; c.numOutputs = 2; c.numFrames = B; c.sampleRate = 44100;
        c.transport.valid = c.transport.playing = c.transport.ppqValid = c.transport.tempoValid = true;
        c.transport.bpm = bpm; c.transport.ppqPos = ppq;
        mpc::MidiEvent ev; if (notesPad >= 0 && f == 0) { ev = mpc::MidiEvent::noteOn(9, notesPad, 100, 0); c.midi = &ev; c.numMidiEvents = 1; }
        std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f);
        p.process(c);
        for (int e = 0; e < p.nEvents_; ++e) r.onsets += p.events_[e].fromSeq ? 1 : 0;   // coups lancés par le séquenceur
        for (int i = 0; i < B; ++i) { const float a = std::fabs(L[i]) + std::fabs(R[i]); if (!std::isfinite(a)) r.finite = false; r.peak = std::max(r.peak, a); }
        ppq += B * bpm / 60.0 / 44100.0;
    }
    return r;
}

int main()
{
    const char* folder = "build/fake-drive/VST2 Plugins/Atelier - VST - Atelier Rythme";
    std::system("rm -rf build/fake-drive && mkdir -p 'build/fake-drive/VST2 Plugins/Atelier - VST - Atelier Rythme'");
    setenv("MPC_PLUGIN_FOLDER", folder, 1);

    AtelierRythme p; p.prepare(44100, 128); p.reset();
    sleepMs(80);
    std::printf("info : %s\n", info(p).c_str());
    CHECK(info(p).find("Libre") != std::string::npos && p.get(kCoh) > 50, "le statut affiche le pattern (cohérence %.0f %%)", p.get(kCoh));

    // la grille de l'écran reflète le pattern A
    { int on = 0; for (int k = 0; k < NTR * kMaxBar; ++k) on += p.getBool(kGrid0 + k); CHECK(on > 4, "grille synchronisée (%d cases allumées)", on); }

    // tous les styles : Nouveau, puis ça joue
    for (int s = 0; s < kNumStyles; ++s)
    {
        p.set(kStyle, (float)s); sleepMs(200);
        const bool ok = press(p, kActNew);
        Render r = render(p, 2);
        CHECK(ok && r.finite && r.onsets >= 4 && r.peak < 4, "style %-11s : %2d coups joués, crête %.2f, kit %s, swing %.0f %% | %s", kStyles[s].name, r.onsets, r.peak, kKits[p.getInt(kKit)].name, p.get(kSwing), info(p).c_str());
    }
    // toutes les mesures
    p.set(kStyle, 0); sleepMs(200);
    for (int t = 0; t < kNumTS; ++t)
    {
        p.set(kTimeSig, (float)t); sleepMs(250);
        Render r = render(p, 2);
        CHECK(r.finite && r.onsets >= 3, "mesure %-5s : %2d coups | %s", kTS[t].name, r.onsets, info(p).c_str());
    }
    p.set(kTimeSig, 0); sleepMs(250);
    // longueur
    for (int b : {2, 0, 1}) { p.set(kBars, (float)b); sleepMs(220); std::printf("      longueur -> %s\n", info(p).c_str()); }

    // chaque action
    const char* names[] = {"Nouveau", "Muter", "Fill", "Ghost", "Syncoper", "Simplifier", "Cohérent", "Varier", "Copier", "Export MIDI"};
    for (int a = kFirstAction; a <= kLastAction; ++a)
    {
        const bool ok = press(p, a); sleepMs(30);
        CHECK(ok, "action %-11s -> %s", names[a - kFirstAction], info(p).c_str());
    }
    // le fichier MIDI existe et commence par MThd
    {
        std::system("ls -la 'build/fake-drive/Atelier Rythme MIDI/' 2>&1 | tail -n +2");
        FILE* f = std::fopen("build/fake-drive/Atelier Rythme MIDI/AR-A-Libre-001.mid", "rb");
        char hd[4] = {0}; if (f) { std::fread(hd, 1, 4, f); std::fclose(f); }
        CHECK(f && !std::memcmp(hd, "MThd", 4), "fichier MIDI écrit à la racine de la clé");
    }

    // modifier une case de la grille change bien le pattern joué
    {
        const int k = KICK * kMaxBar + 3; const bool was = p.getBool(kGrid0 + k);
        p.set(kGrid0 + k, was ? 0.f : 1.f); sleepMs(60);
        Pattern P; { std::lock_guard<std::mutex> l(p.modelMutex_); P = p.model_->slot[0]; }
        CHECK((P.t[KICK].c[3].v > 0) == !was, "case Kick 4 basculée dans le pattern (%s)", info(p).c_str());
    }
    // pad 45 = pattern B (à la mesure suivante) ; l'écran suit
    {
        render(p, 1.1, 120, 100.0, 45); sleepMs(60);
        CHECK(p.getInt(kSlot) == 1, "pad 45 -> pattern B (param Pattern = %d) | %s", p.getInt(kSlot), info(p).c_str());
        render(p, 1, 120, 104.4);
        CHECK(p.curSlot_ == 1, "le séquenceur joue B après la barre de mesure");
    }
    // vue mesure 2 : la grille change
    {
        p.set(kSlot, 0); p.set(kBars, 1); sleepMs(220);
        std::vector<int> a, b; for (int k = 0; k < NTR * kMaxBar; ++k) a.push_back(p.getBool(kGrid0 + k));
        p.set(kView, 1); sleepMs(60); for (int k = 0; k < NTR * kMaxBar; ++k) b.push_back(p.getBool(kGrid0 + k));
        int diff = 0; for (size_t i = 0; i < a.size(); ++i) diff += a[i] != b[i];
        std::printf("      vue mesure 2 : %d cases différentes de la mesure 1\n", diff);
        p.set(kView, 0); sleepMs(40);
    }

    // sauvegarde -> nouvelle instance -> mêmes patterns
    {
        std::vector<uint8_t> st; p.saveExtraState(st);
        AtelierRythme q; q.loadExtraState(st.data(), st.size()); sleepMs(80);
        bool same; { std::lock_guard<std::mutex> l1(p.modelMutex_); std::lock_guard<std::mutex> l2(q.modelMutex_); same = !std::memcmp(p.model_, q.model_, sizeof(Bank)); }
        CHECK(same && st.size() > sizeof(Bank), "état sauvé/rechargé à l'identique (%zu octets)", st.size());
        Render r = render(q, 1);
        CHECK(r.onsets > 2, "l'instance rechargée joue (%d coups)", r.onsets);
        q.loadExtraState(st.data(), 3); q.loadExtraState((const uint8_t*)"xxxxxxxxxxxx", 12);
        CHECK(true, "état invalide ignoré sans plantage");
    }
    // rechargement d'un projet complet (réglages + patterns, comme la MPC) : rien ne doit être regénéré
    {
        p.set(kStyle, 9); sleepMs(250);                      // Reggae (propose son kit...)
        p.set(kTimeSig, 3); sleepMs(250);                    // 6/8 -> nouveau rythme
        p.set(kKit, 8); p.set(kSwing, 77); sleepMs(60);       // ... puis l'utilisateur choisit Jazz et 77 %
        const std::vector<uint8_t> chunk = p.internalSaveState();
        Bank saved; { std::lock_guard<std::mutex> l(p.modelMutex_); saved = *p.model_; }
        AtelierRythme q; sleepMs(60);
        q.internalLoadState(chunk.data(), chunk.size()); sleepMs(400);
        bool same; { std::lock_guard<std::mutex> l(q.modelMutex_); same = !std::memcmp(&saved, q.model_, sizeof(Bank)); }
        CHECK(same, "projet rechargé : les 8 patterns sont intacts");
        CHECK(q.getInt(kKit) == 8 && std::lround(q.get(kSwing)) == 77 && q.getInt(kStyle) == 9 && q.getInt(kTimeSig) == 3,
              "projet rechargé : kit %d, swing %.0f, style %d, mesure %d gardés", q.getInt(kKit), q.get(kSwing), q.getInt(kStyle), q.getInt(kTimeSig));
        // après le chargement, un vrai changement de l'utilisateur marche toujours
        q.set(kStyle, 4); sleepMs(300);
        CHECK(q.getInt(kKit) == kStyles[4].kit, "après chargement, changer de style propose bien son kit");
        p.set(kTimeSig, 0); p.set(kStyle, 0); sleepMs(300);
    }
    // tempos extrêmes et pads
    { Render r = render(p, 2, 300); CHECK(r.finite && r.peak < 4, "300 BPM ok"); r = render(p, 0.5, 40); CHECK(r.finite, "40 BPM ok"); }
    { Render r = render(p, 0.2, 120, 0, 36); CHECK(r.finite, "pad kick ok"); }

    std::printf("\n%s (%d échec%s)\n", fails ? "ÉCHEC" : "OK", fails, fails > 1 ? "s" : "");
    return fails ? 1 : 0;
}
