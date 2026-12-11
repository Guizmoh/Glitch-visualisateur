# Applications de Guizmoh

Branche `main` : c'est elle qui est publiée sur GitHub Pages, à l'adresse
https://guizmoh.github.io/Glitch-visualisateur/

Chaque application est dans son propre dossier et garde sa branche de travail.
Ici, on ne fait que rassembler la dernière version de chacune.

| Dossier | Application | Branche de travail |
| --- | --- | --- |
| [`musique/`](musique/) | Création musicale : page noire qui rassemble tous les outils de musique (ceux de ce dépôt, plus KAWA, K-WASUB, K-GLITCH, BASSKRUSHER, Expansion Lab, Playlist) | écrite directement sur `main` |
| [`atelier-rythme/mpc/`](atelier-rythme/mpc/) | Atelier Rythme pour MPC : le plugin à télécharger (zip), son mode d'emploi et un aperçu | construit dans `atelier-rythme/mpc-plugin/` de la branche `ccr-015edbb0-iznl6d` |
| [`page-noir/`](page-noir/) | Page noir, inspiration musicale | `claude/inspiration-musicale-6kua9g` |
| [`atelier-rythme/`](atelier-rythme/) | Atelier rythme & mélodie | `ccr-015edbb0-iznl6d` |
| [`plan-de-morceau/`](plan-de-morceau/) | Plan de morceau | `claude/music-arrangement-app-4llo35` (version PWA : `pages-site`) |
| [`midi/`](midi/) | Fiches MIDI (fichier `midi.html` de la branche) | `claude/midi-controller-mapping-tool-djr5gc` |
| [`visualisateur/`](visualisateur/) | Glitch, visualisateur | `claude/visualisateur-rendu-yiwotw` |
| [`moteur/`](moteur/) | La Légende de Night (jeu Zelda-like) | `claude/busy-bohr-bei1po` |
| [`mariages/`](mariages/) | Carnet de mariages | `claude/friendly-planck-1tqdoy` |
| [`courses/`](courses/) | Mes courses, liste de courses avec cases à cocher | `ccr-069c8afe-27gi2a` |
| [`visualiseur-abstrait/`](visualiseur-abstrait/) | Visualiseur abstrait, 21 scènes (sphères qui dansent…) | dépôt `Guizmoh/Visualisateur-Glitch`, branche `main` |
| [`studio-omnipotard/`](studio-omnipotard/) | Studio Omnipotard, version navigateur (construite par `python3 tools/build_web_studio.py`, avec l'en-tête HTML de la page) | `claude/omnipotard-intro-video-5bj8zu` |
| [`encre-et-soie/`](encre-et-soie/) | Encre et Soie | page Claude « Encre et Soie », copiée telle quelle |
| [`fumee-volumetrique/`](fumee-volumetrique/) | Fumée Volumétrique | page Claude « Fumée Volumétrique », copiée telle quelle |
| [`flamecycle/`](flamecycle/) | Flamecycle | page Claude « Flamecycle », copiée telle quelle (téléchargement direct des clips ajouté) |
| [`membrane-vivante/`](membrane-vivante/) | Membrane Vivante | page Claude « Membrane Vivante », copiée telle quelle |
| [`odyssee-recursive/`](odyssee-recursive/) | Odyssée Récursive | page Claude « Odyssée Récursive », copiée telle quelle |
| [`trois-directions/`](trois-directions/) | Trois directions | page Claude « Trois directions », copiée telle quelle (mise en page sombre ajoutée : la page n'en avait pas) |

`index.html` à la racine est la page d'accueil qui pointe vers toutes les applications.

La version de base du Studio Omnipotard, la plus complète (vidéo jusqu'en 4K,
tous les effets), tourne sur PC : elle vit dans le dépôt
`Guizmoh/Omnipotard-HARDWARE-VISUEL`, que `Mettre-a-jour.bat` télécharge.
`studio-omnipotard/` n'en est que la version navigateur, pour essayer vite.

## Mettre à jour une application

1. Copier la nouvelle version du dossier depuis sa branche de travail vers `main`.
2. Pousser sur `main` : le workflow **Deploy to GitHub Pages** republie le site tout seul.
