// Songs from outside the app, as the iOS app has them (ios/README.md, Songs): a folder the player picks once, whose
// songs are copied into game/dlc/android-import at every return to the app, and a .psarc opened with the app or shared
// to it. Android lets a picked folder be read only through its document providers, so the game can't read it in place.
//
// The launcher and the game do this, each in its own process: one at a time by a lock, with the settings read anew.
package io.github.bbelgg.rsrearmed;

import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.net.Uri;
import android.os.FileUtils;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.channels.FileLock;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class RsSongs {
    private static final String TAG = "rs-rearmed", FOLDER = "songFolder", OPENED = "openedSongs";
    // one at a time: two copies of one song would step on each other's .part file
    private static final ExecutorService WORK = Executors.newSingleThreadExecutor();
    private static volatile String next;  // the folder just chosen, till its turn comes and it is written

    private static void work(Context c, Runnable r) {
        WORK.execute(() -> {
            try (RandomAccessFile f = new RandomAccessFile(new File(c.getCacheDir(), "songs.lock"), "rw");
                FileLock l = f.getChannel().lock()) {
                r.run();
            } catch (IOException e) { Log.i(TAG, "songs not copied: " + e); }
        });
    }

    private static File into(Context c) {
        File d = new File(RsActivity.home(c), "game/dlc/android-import");
        d.mkdirs();
        return d;
    }
    @SuppressWarnings("deprecation")
    // (MULTI_PROCESS: the file as the other process left it. Written with commit, under the lock)
    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("songs", Context.MODE_MULTI_PROCESS);
    }
    private static boolean isSong(String name) {
        return name != null && (name.toLowerCase().endsWith(".psarc") || name.toLowerCase().endsWith(".feedpak"));
    }
    // (a song is made for one of the two games, and its name ends so: _p is Learn & Play's, _m the Mac game's)
    // With mods all are taken: a mod may read the other game's, and feedpaks
    private static boolean isOurs(Context c, String name) {
        String[] mods = new File(RsActivity.home(c), "mods").list((d, n) -> n.endsWith(".so"));
        if (mods != null && mods.length > 0) return isSong(name);
        return isSong(name) && name.toLowerCase().endsWith(".psarc")
            && !name.toLowerCase().endsWith(RsKeyBar.mac(c) ? "_p.psarc" : "_m.psarc");
    }

    // a document's name is another program's word: never a path
    private static String plain(String name) { return name.replace('/', '_').replace('\\', '_'); }

    private static boolean copy(ContentResolver r, Uri from, File to, long size, long when) {
        if (size >= 0 && to.length() == size && (when <= 0 || Math.abs(to.lastModified() - when) < 2000)) return false;
        File part = new File(to.getPath() + ".part");  // the game never sees half a song
        try (InputStream in = r.openInputStream(from); FileOutputStream out = new FileOutputStream(part)) {
            FileUtils.copy(in, out);
        } catch (Exception e) {
            Log.i(TAG, "song " + to.getName() + " not copied: " + e);
            part.delete();
            return false;
        }
        if (when > 0) part.setLastModified(when);
        return part.renameTo(to);
    }

    static void opened(Context c, Intent i) {
        if (i == null) return;
        ArrayList<Uri> all = new ArrayList<>();
        if (Intent.ACTION_VIEW.equals(i.getAction()) && i.getData() != null) all.add(i.getData());
        if (Intent.ACTION_SEND.equals(i.getAction())) all.add(i.getParcelableExtra(Intent.EXTRA_STREAM));
        if (Intent.ACTION_SEND_MULTIPLE.equals(i.getAction())) {
            ArrayList<Uri> l = i.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
            if (l != null) all.addAll(l);
        }
        for (Uri u : all) if (u != null && "content".equals(u.getScheme())) work(c, () -> open(c, u));
    }

    private static void open(Context c, Uri u) {
        String name = null;
        long size = -1;
        try (Cursor q = c.getContentResolver().query(
                 u, new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null)) {
            if (q != null && q.moveToFirst()) {
                name = q.getString(0);
                size = q.isNull(1) ? -1 : q.getLong(1);
            }
        } catch (Exception e) { Log.i(TAG, "a song opened with the app can't be read: " + e); }
        if (!isOurs(c, name)) return;
        boolean done = copy(c.getContentResolver(), u, new File(into(c), plain(name)), size, 0);
        Set<String> mine = new HashSet<>(prefs(c).getStringSet(OPENED, new HashSet<>()));
        mine.add(plain(name));
        prefs(c).edit().putStringSet(OPENED, mine).commit();
        Log.i(TAG, "song " + name + " opened with the app" + (done ? ", copied" : ""));
    }

    // The system's picker for the folder, without this app's own among them: that has the copies
    static Intent ask() {
        return new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE).putExtra(DocumentsContract.EXTRA_EXCLUDE_SELF, true);
    }

    static void menu(RsActivity a) {
        boolean has = prefs(a).getString(FOLDER, null) != null;
        AlertDialog.Builder b =
            new AlertDialog.Builder(a)
                .setTitle("RS Re-ARMed")
                .setPositiveButton(
                    "Choose Song Folder\u2026", (d, w) -> a.startActivityForResult(ask(), RsActivity.ASK_FOLDER))
                .setNegativeButton("Cancel", null)
                .setMessage(
                    "Songs in the song folder are copied in at every return to the app; then use ENUMERATE in the "
                    + "game's menu (or start it again).");
        if (has) b.setNeutralButton("Copy Songs Now", (d, w) -> copyFolder(a));
        b.show();
    }

    static void chosen(Context c, Intent data) {
        Uri u = data != null ? data.getData() : null;
        if (u == null) return;
        c.getContentResolver().takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        String s = next = u.toString();
        work(c, () -> {
            prefs(c).edit().putString(FOLDER, s).commit();
            if (s.equals(next)) next = null;
            folder(c, u);
        });
    }

    // (which folder is asked when its turn comes: another may be chosen while one is copied)
    static void copyFolder(Context c) {
        work(c, () -> {
            String s = prefs(c).getString(FOLDER, null);
            if (s != null) folder(c, Uri.parse(s));
        });
    }

    static void afterwards(Runnable r) { WORK.execute(r); }  // R once the copies asked for are done, on their thread

    // For the launcher: the song folder's name, or null; and the songs in the app, however they came
    static String folderName(Context c) {
        String s = next;
        if (s == null) s = prefs(c).getString(FOLDER, null);
        if (s == null) return null;
        String id = DocumentsContract.getTreeDocumentId(Uri.parse(s));  // ("primary:Music/Songs")
        return id.substring(id.indexOf(':') + 1).isEmpty() ? id : id.substring(id.indexOf(':') + 1);
    }
    static int count(Context c) { return count(new File(RsActivity.home(c), "game/dlc")); }
    private static int count(File dir) {
        int n = 0;
        File[] all = dir.listFiles();
        if (all != null) for (File f : all) n += f.isDirectory() ? count(f) : isSong(f.getName()) ? 1 : 0;
        return n;
    }

    private static void folder(Context c, Uri tree) {
        Set<String> names = new HashSet<>(), opened = prefs(c).getStringSet(OPENED, new HashSet<>());
        int[] copied = {0};
        try {
            walk(c, tree, DocumentsContract.getTreeDocumentId(tree), "", names, opened, copied);
        } catch (Exception e) {  // nothing in android-import goes when the folder can't be read
            Log.i(
                TAG, "the song folder can't be read now (" + e + "): choose it again in the menu (the key bar's MORE)");
            return;
        }
        int gone = 0;
        File[] have = into(c).listFiles();
        if (have != null) for (File f : have)
                if (isSong(f.getName()) && !names.contains(f.getName()) && !opened.contains(f.getName()) && f.delete())
                    gone++;
        Log.i(TAG, "song folder: " + names.size() + " songs, " + copied[0] + " copied, " + gone + " gone");
    }

    private static void walk(
        Context c, Uri tree, String id, String before, Set<String> names, Set<String> opened, int[] copied) {
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
        try (Cursor q = c.getContentResolver().query(children,
                 new String[] {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
                     Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED},
                 null, null)) {
            if (q == null) throw new IllegalStateException("no answer");
            while (q.moveToNext()) {
                String name = q.getString(1);
                if (name == null || name.startsWith(".")) continue;
                String full =
                    before + plain(name);  // two songs of one name in two folders don't take each other's place
                if (Document.MIME_TYPE_DIR.equals(q.getString(2))) {
                    walk(c, tree, q.getString(0), full + "~", names, opened, copied);
                } else if (isOurs(c, name) && !opened.contains(full)) {
                    names.add(full);
                    if (copy(c.getContentResolver(), DocumentsContract.buildDocumentUriUsingTree(tree, q.getString(0)),
                            new File(into(c), full), q.isNull(3) ? -1 : q.getLong(3), q.isNull(4) ? 0 : q.getLong(4)))
                        copied[0]++;
                }
            }
        }
    }

    private RsSongs() {}
}
