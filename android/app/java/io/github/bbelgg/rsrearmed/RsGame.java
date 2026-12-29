// The game's library. It isn't in the APK: that has nothing of a game, and is the same whoever built it. The owner's PC
// puts it into the app's private storage (android/deploy.py), with a file beside it that has its SHA-256 and the APK it
// was built with (assets/app-id), and it is loaded from there when both are right. Otherwise the APK's own library is
// (rs_android_nogame.c), which takes the files from the PC or says what is wrong. The launcher only looks (look).
package io.github.bbelgg.rsrearmed;

import android.app.Activity;
import android.content.Context;
import android.os.SystemClock;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.channels.FileChannel;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

final class RsGame {
    private static File loaded;  // the game's library, once it is loaded (one start a process)
    private static String wrong = "", app;

    private static String line(InputStream in) throws IOException {
        try (BufferedReader r = new BufferedReader(new InputStreamReader(in))) { return r.readLine(); }
    }

    private static String hash(File f) throws IOException {
        try (FileInputStream in = new FileInputStream(f)) {
            MessageDigest d = MessageDigest.getInstance("SHA-256");
            d.update(in.getChannel().map(FileChannel.MapMode.READ_ONLY, 0, f.length()));
            StringBuilder s = new StringBuilder();
            for (byte b : d.digest()) s.append(String.format("%02x", b));
            return s.toString();
        } catch (NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
    }

    private static String onPc(Context c, String steps) {
        return "android/deploy.py " + (RsKeyBar.mac(c) ? "--edition mac " : "") + steps;
    }

    // What is wrong at a look, or null: something isn't there, or it is of another build. (check has the rest)
    static String look(Context c) {
        File library = new File(RsActivity.home(c), "lib/libgame.so"), id = new File(library.getPath() + ".id");
        if (!library.isFile() || !id.isFile())
            return "The game isn't here yet. Copy it from your PC: " + onPc(c, "files");
        try (BufferedReader r = new BufferedReader(new FileReader(id))) {
            r.readLine();
            if (!app(c).equals(r.readLine()))
                return "The app and the game's library are of different builds. On your PC: "
                    + onPc(c, "install files");
        } catch (IOException e) {
            return "The game's library can't be read: " + e.getMessage();
        }
        return new File(RsActivity.home(c), "game/.rearmed/manifest.json").isFile()
            ? null  // (the last file of a copy)
            : "The game's files aren't all here. Copy them again from your PC, which goes on from there: "
                + onPc(c, "files");
    }

    // What is wrong with the game, its library read through, or null
    private static String check(Context c, File library) {
        String wrong = look(c);
        if (wrong != null) return wrong;
        try (BufferedReader r = new BufferedReader(new FileReader(library.getPath() + ".id"))) {
            long t = SystemClock.elapsedRealtime();
            if (!hash(library).equals(r.readLine())) {
                library.delete();  // (its size and time would pass it for a good one: RsImport, deploy.py)
                return "The game's library is not whole. Copy it again from your PC: " + onPc(c, "files");
            }
            Log.i("rs-rearmed", "the game's library: " + library.length() + " bytes, its SHA-256 is right ("
                    + (SystemClock.elapsedRealtime() - t) + " ms)");
            return null;
        } catch (IOException e) {
            return "The game's library can't be read: " + e.getMessage();
        }
    }

    // SDL's library, then the game's, or (COPYING, or nothing to load) the APK's own
    static void load(Activity a, boolean copying) {
        System.loadLibrary("SDL3");
        if (app(a) != null && !copying) {
            File f = new File(RsActivity.home(a), "lib/libgame.so");
            wrong = check(a, f);
            if (wrong == null) {
                f.setWritable(false, false);  // (Android 17 loads none that can be written)
                System.load(f.getPath());
                loaded = f;
                return;
            }
            Log.i("rs-rearmed", wrong);
        }
        System.loadLibrary("main");
    }

    static File loaded() { return loaded; }
    static String app() { return app; }  // the APK's id, or null: once it was asked for

    static String app(Context c) {
        if (app == null) {
            try {
                app = line(c.getAssets().open("app-id"));
            } catch (IOException e) {
                // (the app without a game, android/stub, or a game in the APK: libmain.so is the whole of it)
            }
        }
        return app;
    }

    // What to say in the game's place, or null
    static String wrong() { return "".equals(wrong) ? null : wrong; }
}
