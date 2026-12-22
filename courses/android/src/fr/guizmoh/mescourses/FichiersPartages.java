package fr.guizmoh.mescourses;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;

/**
 * Donne aux autres applis (WhatsApp, Messages…) l'accès en lecture à l'image
 * de la liste qu'on partage. Seuls les fichiers du dossier de partage sont servis.
 */
public class FichiersPartages extends ContentProvider {

    static final String AUTORITE = "fr.guizmoh.mescourses.fichiers";
    static final String DOSSIER = "partage";

    @Override
    public boolean onCreate() {
        return true;
    }

    private File fichier(Uri uri) throws FileNotFoundException {
        String nom = uri.getLastPathSegment();
        if (nom == null || nom.contains("/") || nom.startsWith(".")) throw new FileNotFoundException();
        File f = new File(new File(getContext().getCacheDir(), DOSSIER), nom);
        if (!f.isFile()) throw new FileNotFoundException();
        return f;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        return ParcelFileDescriptor.open(fichier(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) {
        String nom = uri.getLastPathSegment();
        return nom == null ? null : MainActivity.typeDe(nom);
    }

    @Override
    public Cursor query(Uri uri, String[] colonnes, String selection, String[] args, String tri) {
        File f;
        try {
            f = fichier(uri);
        } catch (FileNotFoundException e) {
            return null;
        }
        if (colonnes == null) colonnes = new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor curseur = new MatrixCursor(colonnes, 1);
        Object[] ligne = new Object[colonnes.length];
        for (int i = 0; i < colonnes.length; i++) {
            if (OpenableColumns.DISPLAY_NAME.equals(colonnes[i])) ligne[i] = f.getName();
            else if (OpenableColumns.SIZE.equals(colonnes[i])) ligne[i] = f.length();
        }
        curseur.addRow(ligne);
        return curseur;
    }

    @Override
    public Uri insert(Uri uri, ContentValues valeurs) {
        throw new UnsupportedOperationException();
    }

    @Override
    public int update(Uri uri, ContentValues valeurs, String selection, String[] args) {
        throw new UnsupportedOperationException();
    }

    @Override
    public int delete(Uri uri, String selection, String[] args) {
        throw new UnsupportedOperationException();
    }
}
