package fr.guizmoh.mescourses;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.Base64;
import android.view.View;
import android.view.Window;
import android.webkit.JavascriptInterface;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Toast;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Collections;

/**
 * L'appli « Mes courses » : la page web du dossier courses/, embarquée dans l'APK.
 *
 * Les fichiers viennent de l'APK (elle marche donc hors connexion dès l'installation),
 * mais la page garde l'adresse du site : les liens partagés pointent vers le site,
 * et la liste reste rangée au même endroit d'une version à l'autre.
 */
public class MainActivity extends Activity {

    static final String BASE = "https://guizmoh.github.io/Glitch-visualisateur/courses/";

    // Ajouté en tête de chaque page : branche le partage et le presse-papiers d'Android,
    // et suit la couleur de la page pour colorer les barres du téléphone.
    private static final String SCRIPT_ANDROID = "<script>(function(){"
        + "var A=window.MesCoursesAndroid;if(!A)return;"
        + "navigator.share=function(d){return new Promise(function(ok,ko){d=d||{};"
        + "if(d.files&&d.files.length){var f=d.files[0],r=new FileReader();"
        + "r.onload=function(){A.partagerFichier(String(r.result).split(',')[1],f.type||'application/octet-stream',f.name||'fichier',d.title||'');ok();};"
        + "r.onerror=ko;r.readAsDataURL(f);}"
        + "else{A.partagerTexte(d.title||'',[d.text,d.url].filter(Boolean).join('\\n'));ok();}});};"
        + "navigator.canShare=function(){return true;};"
        + "try{if(!navigator.clipboard)Object.defineProperty(navigator,'clipboard',{value:{},configurable:true});"
        + "navigator.clipboard.writeText=function(t){A.copier(String(t));return Promise.resolve();};}catch(e){}"
        + "function barres(){var m=document.querySelector('meta[name=theme-color]');if(m)A.barres(m.content);}"
        + "document.addEventListener('DOMContentLoaded',function(){barres();"
        + "var m=document.querySelector('meta[name=theme-color]');"
        + "if(m)new MutationObserver(barres).observe(m,{attributes:true});});"
        + "})();</script>";

    private WebView vue;

    @Override
    protected void onCreate(Bundle etat) {
        super.onCreate(etat);
        vue = new WebView(this);
        setContentView(vue);

        WebSettings reglages = vue.getSettings();
        reglages.setJavaScriptEnabled(true);
        reglages.setDomStorageEnabled(true);
        reglages.setUserAgentString(reglages.getUserAgentString() + " MesCoursesApp/1");

        vue.addJavascriptInterface(new Pont(), "MesCoursesAndroid");
        vue.setWebChromeClient(new WebChromeClient()); // pour les fenêtres confirm()
        vue.setWebViewClient(new Client());

        if (etat == null || vue.restoreState(etat) == null) {
            vue.loadUrl(adresse(getIntent()));
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        String url = adresse(intent);
        if (!url.equals(BASE)) vue.loadUrl(url);
    }

    private String adresse(Intent intent) {
        Uri donnees = intent == null ? null : intent.getData();
        if (donnees != null && donnees.toString().startsWith(BASE)) return donnees.toString();
        return BASE;
    }

    @Override
    protected void onSaveInstanceState(Bundle etat) {
        super.onSaveInstanceState(etat);
        vue.saveState(etat);
    }

    @Override
    public void onBackPressed() {
        // Retour : ferme d'abord la fenêtre ouverte dans la page, puis revient en arrière
        vue.evaluateJavascript(
            "(function(){var d=document.querySelector('dialog[open]');if(d){d.close();return 1}return 0})()",
            resultat -> {
                if ("1".equals(resultat)) return;
                if (vue.canGoBack()) vue.goBack();
                else finish();
            });
    }

    // ---------- Pages servies depuis l'APK ----------

    private class Client extends WebViewClient {
        @Override
        public WebResourceResponse shouldInterceptRequest(WebView v, WebResourceRequest requete) {
            return depuisApk(requete.getUrl().toString());
        }

        @Override
        public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest requete) {
            String url = requete.getUrl().toString();
            if (url.startsWith(BASE)) return false;
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
            } catch (ActivityNotFoundException e) {
                // aucune appli pour ouvrir ce lien
            }
            return true;
        }
    }

    private WebResourceResponse depuisApk(String url) {
        if (!url.startsWith(BASE)) return null;
        String chemin = url.substring(BASE.length());
        int coupure = chemin.length();
        for (char c : new char[] {'?', '#'}) {
            int i = chemin.indexOf(c);
            if (i >= 0 && i < coupure) coupure = i;
        }
        chemin = Uri.decode(chemin.substring(0, coupure));
        if (chemin.isEmpty() || chemin.endsWith("/")) chemin += "index.html";
        if (chemin.contains("..")) return introuvable();

        try (InputStream entree = getAssets().open("courses/" + chemin)) {
            byte[] octets = lire(entree);
            String type = typeDe(chemin);
            if (type.equals("text/html")) {
                String html = new String(octets, StandardCharsets.UTF_8);
                int tete = html.indexOf("<head>");
                if (tete >= 0) {
                    tete += "<head>".length();
                    html = html.substring(0, tete) + SCRIPT_ANDROID + html.substring(tete);
                }
                octets = html.getBytes(StandardCharsets.UTF_8);
            }
            return new WebResourceResponse(type, "utf-8", new ByteArrayInputStream(octets));
        } catch (IOException e) {
            return introuvable();
        }
    }

    private static WebResourceResponse introuvable() {
        return new WebResourceResponse("text/plain", "utf-8", 404, "Introuvable",
            Collections.<String, String>emptyMap(), new ByteArrayInputStream(new byte[0]));
    }

    private static byte[] lire(InputStream entree) throws IOException {
        ByteArrayOutputStream sortie = new ByteArrayOutputStream();
        byte[] tampon = new byte[8192];
        int n;
        while ((n = entree.read(tampon)) > 0) sortie.write(tampon, 0, n);
        return sortie.toByteArray();
    }

    static String typeDe(String nom) {
        String n = nom.toLowerCase();
        if (n.endsWith(".html")) return "text/html";
        if (n.endsWith(".js")) return "text/javascript";
        if (n.endsWith(".css")) return "text/css";
        if (n.endsWith(".svg")) return "image/svg+xml";
        if (n.endsWith(".png")) return "image/png";
        if (n.endsWith(".json") || n.endsWith(".webmanifest")) return "application/json";
        return "application/octet-stream";
    }

    // ---------- Pont entre la page et Android ----------

    private class Pont {
        @JavascriptInterface
        public void partagerTexte(String titre, String texte) {
            Intent envoi = new Intent(Intent.ACTION_SEND);
            envoi.setType("text/plain");
            envoi.putExtra(Intent.EXTRA_TEXT, texte);
            if (!titre.isEmpty()) envoi.putExtra(Intent.EXTRA_SUBJECT, titre);
            runOnUiThread(() -> startActivity(Intent.createChooser(envoi, titre.isEmpty() ? "Partager" : titre)));
        }

        @JavascriptInterface
        public void partagerFichier(String base64, String type, String nom, String titre) {
            try {
                String nomSur = nom.replaceAll("[^A-Za-z0-9._-]", "_");
                if (nomSur.isEmpty() || nomSur.startsWith(".")) nomSur = "fichier" + nomSur;
                File dossier = new File(getCacheDir(), FichiersPartages.DOSSIER);
                if (!dossier.isDirectory() && !dossier.mkdirs()) throw new IOException("dossier");
                try (FileOutputStream sortie = new FileOutputStream(new File(dossier, nomSur))) {
                    sortie.write(Base64.decode(base64, Base64.DEFAULT));
                }
                Uri uri = Uri.parse("content://" + FichiersPartages.AUTORITE + "/" + Uri.encode(nomSur));
                Intent envoi = new Intent(Intent.ACTION_SEND);
                envoi.setType(type);
                envoi.putExtra(Intent.EXTRA_STREAM, uri);
                envoi.setClipData(ClipData.newRawUri(nomSur, uri));
                envoi.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                runOnUiThread(() -> startActivity(Intent.createChooser(envoi, titre.isEmpty() ? "Partager" : titre)));
            } catch (IOException | IllegalArgumentException e) {
                runOnUiThread(() -> Toast.makeText(MainActivity.this, "Partage impossible", Toast.LENGTH_SHORT).show());
            }
        }

        @JavascriptInterface
        public void copier(String texte) {
            runOnUiThread(() -> {
                ClipboardManager presse = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
                if (presse != null) presse.setPrimaryClip(ClipData.newPlainText("Mes courses", texte));
            });
        }

        @JavascriptInterface
        public void barres(String couleur) {
            runOnUiThread(() -> colorerBarres(couleur));
        }
    }

    // Les barres du téléphone prennent la couleur de fond de la page (thème clair ou sombre)
    @SuppressWarnings("deprecation")
    private void colorerBarres(String couleur) {
        int c;
        try {
            c = Color.parseColor(couleur.trim());
        } catch (IllegalArgumentException e) {
            return;
        }
        Window fenetre = getWindow();
        fenetre.setStatusBarColor(c);
        fenetre.setNavigationBarColor(c);
        View decor = fenetre.getDecorView();
        decor.setBackgroundColor(c);
        boolean clair = Color.luminance(c) > 0.5f;
        int drapeaux = decor.getSystemUiVisibility();
        drapeaux = clair ? drapeaux | View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR : drapeaux & ~View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
        if (Build.VERSION.SDK_INT >= 26) {
            drapeaux = clair ? drapeaux | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR : drapeaux & ~View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
        }
        decor.setSystemUiVisibility(drapeaux);
    }
}
