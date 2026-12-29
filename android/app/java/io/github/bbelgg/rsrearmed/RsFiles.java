// The app's folder in the system's Files app (a DocumentsProvider), as the iOS app's Documents are in Apple's: the
// saves out, songs into game/dlc, guitar-input.ini and options.env in, and the logs, without a PC. From Android 11 no
// file manager sees Android/data. The system alone may call it (MANAGE_DOCUMENTS), for a folder or file the player
// picks. The game's own files are shown and can be read, and only dlc/ of them written, and a mod's settings there.
package io.github.bbelgg.rsrearmed;

import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

public final class RsFiles extends DocumentsProvider {
    private static final String[] ROOT = {Root.COLUMN_ROOT_ID, Root.COLUMN_FLAGS, Root.COLUMN_ICON, Root.COLUMN_TITLE,
            Root.COLUMN_DOCUMENT_ID, Root.COLUMN_AVAILABLE_BYTES};
    private static final String[] DOC = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_MIME_TYPE,
        Document.COLUMN_DISPLAY_NAME, Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS, Document.COLUMN_SIZE};
    private static final String TOP = "home", MOD_SETTINGS = TOP + "/game/RSMods.ini";  // (rearmed-mods')

    @Override public boolean onCreate() { return true; }

    // The logs/ file NAME as another app is given it (the launcher's share: RsLauncher), with a grant for that file
    // alone
    static Uri log(Context c, String name) {
        return DocumentsContract.buildDocumentUri(c.getPackageName() + ".files", TOP + "/logs/" + name);
    }

    private File home() { return RsActivity.home(getContext()); }

    // An id is the path within the home; one that leads out of it is no document
    private File file(String id) throws FileNotFoundException {
        File h = home();
        if (h == null) throw new FileNotFoundException("no storage");
        if (!TOP.equals(id) && !id.startsWith(TOP + "/") || ("/" + id + "/").contains("/../"))
            throw new FileNotFoundException(id);
        File f = TOP.equals(id) ? h : new File(h, id.substring(TOP.length() + 1));
        try {
            String top = h.getCanonicalPath(), p = f.getCanonicalPath();
            if (!p.equals(top) && !p.startsWith(top + "/")) throw new FileNotFoundException(id);
        } catch (IOException e) {
            throw new FileNotFoundException(id);
        }
        return f;
    }

    // The game's own files, its library and image among them, stay as they were copied; its songs' folder is the
    // player's
    private static boolean writable(String id) {
        if ((id + "/").startsWith(TOP + "/lib/") || (id + "/").startsWith(TOP + "/image/")
                || (id + "/").startsWith(TOP + "/mods/")) return false;
        if (id.equals(MOD_SETTINGS)) return true;
        return !id.equals(TOP + "/game")
            && (!id.startsWith(TOP + "/game/") || (id + "/").startsWith(TOP + "/game/dlc/"));
    }

    // (a log is shared as the text it is. The settings aren't: the Files app would copy guitar-input.ini out as
    // .ini.txt)
    private static String kind(String name) {
        return name.endsWith(".log") ? "text/plain" : "application/octet-stream";
    }

    private void add(MatrixCursor c, String id, File f) {
        boolean dir = f.isDirectory(), w = writable(id);
        int flags = !w ? 0 : dir ? Document.FLAG_DIR_SUPPORTS_CREATE : Document.FLAG_SUPPORTS_WRITE;
        if (w && !TOP.equals(id) && !id.equals(TOP + "/game/dlc")) flags |= Document.FLAG_SUPPORTS_DELETE;
        c.newRow().add(Document.COLUMN_DOCUMENT_ID, id).add(Document.COLUMN_DISPLAY_NAME, f.getName())
                .add(Document.COLUMN_MIME_TYPE, dir ? Document.MIME_TYPE_DIR : kind(f.getName()))
                .add(Document.COLUMN_LAST_MODIFIED, f.lastModified()).add(Document.COLUMN_FLAGS, flags)
                .add(Document.COLUMN_SIZE, dir ? null : f.length());
    }

    @Override public Cursor queryRoots(String[] want) {
        MatrixCursor c = new MatrixCursor(want != null ? want : ROOT);
        File h = home();
        if (h != null)
            c.newRow()
                .add(Root.COLUMN_ROOT_ID, TOP)
                .add(Root.COLUMN_DOCUMENT_ID, TOP)
                .add(Root.COLUMN_TITLE,
                    getContext().getApplicationInfo().loadLabel(getContext().getPackageManager()).toString())
                .add(Root.COLUMN_ICON, getContext().getApplicationInfo().icon)
                .add(Root.COLUMN_FLAGS, Root.FLAG_LOCAL_ONLY | Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD)
                .add(Root.COLUMN_AVAILABLE_BYTES, h.getUsableSpace());
        return c;
    }

    @Override public Cursor queryDocument(String id, String[] want) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(want != null ? want : DOC);
        File f = file(id);
        if (!f.exists()) throw new FileNotFoundException(id);
        add(c, id, f);
        return c;
    }

    @Override public Cursor queryChildDocuments(String id, String[] want, String sort) throws FileNotFoundException {
        MatrixCursor c = new MatrixCursor(want != null ? want : DOC);
        File[] all = file(id).listFiles();
        if (all != null) for (File f : all) add(c, id + "/" + f.getName(), f);
        return c;
    }

    @Override public boolean isChildDocument(String parent, String id) { return id.startsWith(parent + "/"); }

    @Override
    public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal s)
        throws FileNotFoundException {
        if (!"r".equals(mode) && !writable(id)) throw new FileNotFoundException(id + ": read only");
        return ParcelFileDescriptor.open(file(id), ParcelFileDescriptor.parseMode(mode));
    }

    @Override public String createDocument(String parent, String mime, String name) throws FileNotFoundException {
        String id = parent + "/" + name.replace('/', '_');
        if (!writable(id)) throw new FileNotFoundException(id + ": read only");
        File f = file(id);
        try {
            if (Document.MIME_TYPE_DIR.equals(mime) ? !f.mkdir() : !f.createNewFile())
                throw new FileNotFoundException(id + ": there already");
        } catch (IOException e) {
            throw new FileNotFoundException(id + ": " + e.getMessage());
        }
        return id;
    }

    @Override public void deleteDocument(String id) throws FileNotFoundException {
        File f = file(id);
        if (TOP.equals(id) || !writable(id) || !f.delete()) throw new FileNotFoundException(id + ": not deleted");
    }
}
