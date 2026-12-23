// Liste en direct : la même liste sur plusieurs téléphones, les coches passent de l'un
// à l'autre. Les données sont rangées dans Firebase Realtime Database, à l'adresse
// listes/<identifiant>. On passe par son API web (REST + flux d'événements), sans SDK.
//
// Seul qui a le lien (et donc l'identifiant, long et tiré au hasard) peut lire ou écrire
// la liste : voir les règles dans courses/firebase-regles.json.
//
// Contenu d'une liste : { v: 1, d: "2026-12-24", fini: true?, a: { <id article>: {
//   n: nom, r: rayon, e: emoji, q: quantité?, o: ordre du rayon, p: pris (true ou absent) } } }
(() => {
  "use strict";

  const BASE = window.MES_COURSES_BASE ||
    "https://mes-courses-b262b-default-rtdb.europe-west1.firebasedatabase.app";
  const SUFFIXE = window.MES_COURSES_NS ? `?ns=${encodeURIComponent(window.MES_COURSES_NS)}` : "";

  const adresse = (id) => `${BASE}/listes/${id}.json${SUFFIXE}`;
  const valide = (id) => typeof id === "string" && /^[A-Za-z0-9_-]{20,64}$/.test(id);

  function nouvelIdentifiant() {
    const octets = crypto.getRandomValues(new Uint8Array(16));
    return btoa(String.fromCharCode(...octets)).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
  }

  // Écrit une liste entière (pour la créer). Lance une erreur si c'est impossible.
  async function creer(id, contenu) {
    let reponse;
    try {
      reponse = await fetch(adresse(id), { method: "PUT", body: JSON.stringify(contenu) });
    } catch (e) {
      throw new Error("reseau");
    }
    if (reponse.status === 401 || reponse.status === 403) throw new Error("refuse");
    if (!reponse.ok) throw new Error("serveur");
  }

  // chemin "a/x/p" → modifie objet.a.x.p (null = supprimer)
  function poserDans(objet, chemin, valeur) {
    const morceaux = chemin.split("/").filter(Boolean);
    if (!morceaux.length) return valeur;
    if (!objet || typeof objet !== "object") objet = {};
    let ici = objet;
    for (let i = 0; i < morceaux.length - 1; i++) {
      if (!ici[morceaux[i]] || typeof ici[morceaux[i]] !== "object") {
        if (valeur === null) return objet;
        ici[morceaux[i]] = {};
      }
      ici = ici[morceaux[i]];
    }
    const dernier = morceaux[morceaux.length - 1];
    if (valeur === null) delete ici[dernier]; else ici[dernier] = valeur;
    return objet;
  }

  // Se branche sur une liste et suit ses changements.
  //   quandChange(vue)  : la liste a changé (vue = serveur + nos écritures pas encore parties)
  //   quandEtat(etat)   : "connexion" | "direct" | "hors-ligne" | "refuse"
  // Renvoie { poser(chemin, valeur), vue(), fermer() }.
  function suivre(id, quandChange, quandEtat) {
    let serveur;          // dernière version reçue (undefined = pas encore reçue)
    const enAttente = {}; // chemin → valeur, écrites ici mais pas encore confirmées
    let flux = null;
    let ferme = false;
    let minuteurEnvoi = null;
    let minuteurReprise = null;
    let envoiEnCours = false;
    let etat = "";

    function changerEtat(nouveau) {
      if (nouveau !== etat) { etat = nouveau; quandEtat && quandEtat(etat); }
    }

    function vue() {
      if (serveur === undefined) return undefined;
      let v = serveur === null ? null : JSON.parse(JSON.stringify(serveur));
      for (const [chemin, valeur] of Object.entries(enAttente)) v = poserDans(v, chemin, valeur);
      return v;
    }

    function prevenir() {
      if (!ferme && serveur !== undefined) quandChange(vue());
    }

    function ouvrir() {
      if (ferme) return;
      changerEtat(etat === "direct" ? "hors-ligne" : etat || "connexion");
      flux = new EventSource(adresse(id));
      const recevoir = (patch) => (e) => {
        let message;
        try { message = JSON.parse(e.data); } catch (err) { return; }
        if (!message || typeof message.path !== "string") return;
        if (patch && message.data && typeof message.data === "object") {
          for (const [cle, valeur] of Object.entries(message.data)) {
            serveur = poserDans(serveur || {}, message.path + "/" + cle, valeur);
          }
        } else if (message.path === "/") {
          serveur = message.data;
        } else {
          serveur = poserDans(serveur || {}, message.path, message.data);
        }
        changerEtat("direct");
        prevenir();
        envoyerBientot();
      };
      flux.addEventListener("put", recevoir(false));
      flux.addEventListener("patch", recevoir(true));
      flux.addEventListener("cancel", () => { fermerFlux(); changerEtat("refuse"); });
      flux.addEventListener("auth_revoked", () => { fermerFlux(); reprendreBientot(); });
      flux.onerror = () => {
        if (etat === "direct") changerEtat("hors-ligne");
        if (flux && flux.readyState === EventSource.CLOSED) {
          // Le serveur a refusé le flux : on regarde pourquoi
          fermerFlux();
          fetch(adresse(id) + (SUFFIXE ? "&" : "?") + "shallow=true")
            .then((r) => { if (r.status === 401 || r.status === 403) changerEtat("refuse"); else reprendreBientot(); })
            .catch(() => { changerEtat("hors-ligne"); reprendreBientot(); });
        }
        // Sinon, le navigateur se reconnecte tout seul
      };
    }

    function fermerFlux() {
      if (flux) { flux.close(); flux = null; }
    }

    function reprendreBientot() {
      clearTimeout(minuteurReprise);
      minuteurReprise = setTimeout(() => { if (!flux) ouvrir(); }, 4000);
    }

    function envoyerBientot(delai = 60) {
      if (ferme || !Object.keys(enAttente).length) return;
      clearTimeout(minuteurEnvoi);
      minuteurEnvoi = setTimeout(envoyer, delai);
    }

    // Toutes les écritures en attente partent ensemble (mise à jour à plusieurs endroits)
    async function envoyer() {
      if (ferme || envoiEnCours) return;
      const lot = { ...enAttente };
      if (!Object.keys(lot).length) return;
      envoiEnCours = true;
      let reussi = false;
      try {
        const r = await fetch(adresse(id), { method: "PATCH", body: JSON.stringify(lot) });
        if (r.status === 401 || r.status === 403) changerEtat("refuse");
        reussi = r.ok;
      } catch (e) { /* pas de réseau : on réessaiera */ }
      envoiEnCours = false;
      if (reussi) {
        for (const [chemin, valeur] of Object.entries(lot)) {
          if (enAttente[chemin] === valeur) {
            delete enAttente[chemin];
            if (serveur !== undefined) serveur = poserDans(serveur || {}, chemin, valeur);
          }
        }
        envoyerBientot();
      } else if (etat !== "refuse") {
        if (etat === "direct") changerEtat("hors-ligne");
        envoyerBientot(5000);
      }
    }

    const quandReseau = () => { if (!flux) ouvrir(); envoyerBientot(0); };
    window.addEventListener("online", quandReseau);

    ouvrir();

    return {
      vue,
      enAttente: () => Object.keys(enAttente).length,
      // Écrit une valeur (null = effacer). Ne prévient pas quandChange : l'appelant
      // affiche lui-même son changement, et vue() en tient déjà compte.
      poser(chemin, valeur) {
        enAttente[chemin] = valeur === undefined ? null : valeur;
        envoyerBientot();
      },
      fermer() {
        ferme = true;
        fermerFlux();
        clearTimeout(minuteurEnvoi);
        clearTimeout(minuteurReprise);
        window.removeEventListener("online", quandReseau);
      }
    };
  }

  window.ListeDirecte = { valide, nouvelIdentifiant, creer, suivre };
})();
