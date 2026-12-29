// The switches of options.env and settings.env in the app's folder, as the other editions' launchers write them: a line
// KEY=value for each that is set to something other than its default, the first line of a key with a value counts,
// white space around either doesn't, and lines this app doesn't know stay. The game reads both files at its start, by
// the same rules (win-x86/app/lp_settings.c).
package io.github.bbelgg.rsrearmed;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;

final class RsOptions {
    static final String OPTIONS = "options.env", SETTINGS = "settings.env";

    // A character for each byte, so that a line written by hand stays as it is, whatever it was written in
    private static List<String> lines(Context c, String file) throws IOException {
        File f = new File(RsActivity.home(c), file);
        return f.isFile() ? new ArrayList<>(Files.readAllLines(f.toPath(), StandardCharsets.ISO_8859_1))
                          : new ArrayList<>();
    }

    private static boolean of(String key, String line) {
        int eq = line.indexOf('=');
        return eq >= 0 && line.substring(0, eq).trim().equals(key);
    }

    // KEY's value in FILE, or "" when it isn't set
    static String get(Context c, String file, String key) {
        try {
            for (String l : lines(c, file)) {
                String v = of(key, l) ? l.substring(l.indexOf('=') + 1).trim() : "";
                if (!v.isEmpty()) return new String(v.getBytes(StandardCharsets.ISO_8859_1), StandardCharsets.UTF_8);
            }
        } catch (IOException e) {
            Log.i("rs-rearmed", file + " can't be read: " + e);
        }
        return "";
    }

    static int number(Context c, String file, String key, int none) {
        try {
            return Integer.parseInt(get(c, file, key));
        } catch (NumberFormatException e) {
            return none;
        }
    }

    // VALUE "": the default again, so no line. False when it couldn't be written.
    static synchronized boolean set(Context c, String file, String key, String value) {
        File f = new File(RsActivity.home(c), file), part = new File(f.getPath() + ".part");
        try {
            List<String> l = lines(c, file);
            l.removeIf(x -> of(key, x));
            if (!value.isEmpty())
                l.add(new String((key + "=" + value.replace('\n', ' ')).getBytes(StandardCharsets.UTF_8),
                    StandardCharsets.ISO_8859_1));
            Files.write(part.toPath(), l, StandardCharsets.ISO_8859_1);
            Files.move(part.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            return true;
        } catch (IOException e) {
            Log.i("rs-rearmed", file + " can't be written: " + e);
            return false;
        }
    }

    private RsOptions() { }
}
