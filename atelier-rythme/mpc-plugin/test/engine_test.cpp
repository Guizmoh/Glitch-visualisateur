// Test du générateur seul : affiche des rythmes et mesure cohérence / ressemblance aux clichés.
#include "../src/engine.h"
#include <cstdio>
using namespace atl;
static const char* names[NTR] = {"kick ", "snare", "clap ", "chh  ", "ohh  ", "rim  ", "tom  ", "perc "};
static void show(const Pattern& p, const GenCtx& g) {
  for (int t = 0; t < NTR; ++t) { std::printf("  %s ", names[t]); for (int i = 0; i < g.N() && i < 32; ++i) { const Cell& c = p.t[t].c[i % p.t[t].len];
      std::putchar(i && i % g.n() == 0 ? '|' : 0 == 1 ? ' ' : '\0'); std::putchar(c.v == 0 ? '.' : c.v < 0.4f ? 'g' : c.r > 1 ? 'r' : 'X'); }
    if (p.t[t].len != g.N()) std::printf("  len=%d", p.t[t].len); std::printf("\n"); }
}
int main() {
  Rng r; r.seed(12345); Pattern out, scratch, best;
  for (int st : {0, 2, 4, 9, 11}) for (float o : {0.3f, 0.8f}) {
    GenCtx g = makeCtx(0, 2, 0.5f, o, st, &r); generate(g, out, scratch);
    std::printf("== %s orig %.1f  coherence %.0f%%  cliche %.0f%%\n", kStyles[st].name, o, coherence(out, g) * 100, clicheSim(out, g.info) * 100); show(out, g);
  }
  // statistiques sur plusieurs styles et mesures
  for (int ts = 0; ts < kNumTS; ++ts) { float co = 0, cl = 0; int K = 20;
    for (int k = 0; k < K; ++k) { GenCtx g = makeCtx(ts, 2, 0.55f, 0.6f, k % kNumStyles, &r); generate(g, out, scratch); co += coherence(out, g); cl += clicheSim(out, g.info); }
    std::printf("mesure %-4s : cohérence moyenne %.0f%%, cliché %.0f%%\n", kTS[ts].name, co / K * 100, cl / K * 100); }
  GenCtx g = makeCtx(0, 2, 0.5f, 0.6f, 8, &r); generate(g, out, scratch);
  std::printf("== actions sur Funk : avant coh %.0f%%\n", coherence(out, g) * 100);
  mutate(out, g, scratch, best); std::printf("  muter -> %.0f%%\n", coherence(out, g) * 100);
  addFill(out, (g.bars - 1) * g.n(), g); addGhosts(out, g); int m = syncopate(out, g); std::printf("  fill+ghost+syncope (%d) -> %.0f%%\n", m, coherence(out, g) * 100);
  std::printf("  rendre cohérent -> %.0f%%\n", makeCoherent(out, g, scratch) * 100); simplify(out, g); vary(out, g); show(out, g);
  return 0;
}
