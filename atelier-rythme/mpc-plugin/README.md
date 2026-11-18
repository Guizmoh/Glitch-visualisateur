# Atelier Rythme pour MPC

L'Atelier Rythme en **plugin instrument pour MPC autonome** (MPC OS 3.10.1+), pour les MPC 64 bits « Gen 2 »
(Live III, XL, One G2, Key 37 G2…) et les MPC 32 bits (Live, Live II, One, One+, X, Key 61, Key 37, Force).

Il garde le moteur de batterie de l'appli web : rythmes originaux mais cohérents, 17 styles (dont reggae, dub
et dubstep), mesures 4/4, 7/8, 3/4, 6/8 et 12/8, actions Muter / Fill / Ghost / Syncoper / Simplifier /
Cohérent / Varier. Il joue avec ses propres sons (9 kits synthétisés), calé sur le tempo et le transport de la
MPC, garde 8 patterns (A à H) choisis aux pads, et exporte le pattern en `.mid` sur la clé pour le jouer avec
tes samples.

| Grille | Réglages | Mix |
| --- | --- | --- |
| ![Grille](docs/mpc-grille.png) | ![Réglages](docs/mpc-reglages.png) | ![Mix](docs/mpc-mix.png) |

*(aperçus générés sur PC, l'écran réel de la MPC peut différer un peu)*

## Installer

Le dossier prêt à copier est `dist/Atelier - VST - Atelier Rythme/` (ou `dist/Atelier-Rythme-MPC.zip`).
Mode d'emploi complet : [`INSTALLER.txt`](INSTALLER.txt) (copié dans le plugin sous le nom `LISEZ-MOI.txt`).

En bref : `<clé USB>/VST2 Plugins/Atelier - VST - Atelier Rythme/`, puis sur la MPC
*Preferences → Enhancements (Beta) → Enable Enhancements* et *External Plugin Support*, puis une piste Plugin.

## Recompiler

```
pip install ziglang        # compilateur qui vise les MPC depuis n'importe quel PC
tools/build.sh             # tests PC + binaires ARM 32/64 + écran + zip, dans dist/
```

`build.sh` lance d'abord les tests sur le PC :

- `test/host_sim.cpp` : hôte qui se comporte comme la MPC (blocs de 32 à 512, sauvegarde / rechargement,
  balayage des paramètres, all-notes-off, NaN, saturation, temps CPU) ;
- `test/plugin_test.cpp` : test fonctionnel en temps réel (les 17 styles, les 5 mesures, chaque bouton,
  la grille, les pads de pattern, l'export MIDI, l'état sauvé) ;
- `test/engine_test.cpp` : statistiques du moteur (cohérence moyenne par mesure).

puis vérifie les binaires MPC (`tools/check_elf.py` : architecture, glibc ≤ 2.39, libc++ statique,
seul `VSTPluginMain` exporté).

## Organisation

| Fichier | Rôle |
| --- | --- |
| `src/engine.h` | moteur de rythmes (portage C++ de l'appli web : styles, génération, cohérence, transformations) |
| `src/drums.h` | les sons : 8 voix synthétisées, 9 kits |
| `src/AtelierRythme.cpp` | le plugin : paramètres, séquenceur calé sur la MPC, pads, fil de calcul, export MIDI, sauvegarde |
| `tools/make_skin.py` | écrit l'écran tactile (`TUI.json`, `Q-Links.json`, images) et un aperçu HTML |
| `framework/` | framework MIT du MPC Plugin Builder SDK (inMusic), sans code Steinberg |

Le plugin n'a pas encore été essayé sur une vraie MPC : tout est testé sur PC avec l'hôte simulé.
