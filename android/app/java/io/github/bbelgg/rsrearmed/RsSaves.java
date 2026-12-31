// The saves as one file, for the launcher: out to where the player says with Android's file picker, and back in. A ZIP
// of what deploy.py's `pull` brings (Learn & Play's steam/, userdata/ and the file players.txt: the launcher's list
// names them), with ABOUT first. What is written is read back and compared. What comes in goes into <name>.incoming and
// is swapped in only once all of it is there, and the ones that were there stay beside them, as <name>.before-<time>:
// as with deploy.py's `restore` (rs_android_deploy.c). Never a stored login (crd), in either direction.
package io.github.bbelgg.rsrearmed;

import android.content.Context;
import android.net.Uri;
import android.util.Log;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

final class RsSaves {
    private static final String ABOUT = "saves.json";
    private static final long MOST = 1L << 30;  // (some megabytes, as a rule)

    private static final class Refused extends IOException {
        Refused(String why) { super(why); }
    }

    // The files under TOP, by their paths from the home. With a stored login's left out.
    private static void files(File at, String path, Map<String, File> out) {
        File[] all = at.listFiles();
        if (all != null) for (File f : all) {
            if (f.getName().equalsIgnoreCase("crd")) continue;
            if (f.isDirectory()) files(f, path + "/" + f.getName(), out);
            else out.put(path + "/" + f.getName(), f);
        }
    }
    private static Map<String, File> files(Context c, List<String> tops) {
        Map<String, File> out = new TreeMap<>();
        for (String t : tops) {
            File f = new File(RsActivity.home(c), t);
            if (f.isFile()) out.put(t, f);
            else files(f, t, out);
        }
        return out;
    }

    // When the saves last changed, or 0 without any
    static long last(Context c, List<String> tops) {
        long t = 0;
        for (File f : files(c, tops).values()) t = Math.max(t, f.lastModified());
        return t;
    }

    private static long crc(InputStream in, OutputStream out, long most) throws IOException {
        CRC32 sum = new CRC32();
        byte[] b = new byte[1 << 16];
        for (int n; (n = in.read(b)) > 0; most -= n) {
            if (n > most) throw new Refused("It is too large for saves.");
            sum.update(b, 0, n);
            if (out != null) out.write(b, 0, n);
        }
        return sum.getValue();
    }

    // The saves to TO: what to tell the player. EDITION: whose they are (the launcher's id)
    static String out(Context c, Uri to, List<String> tops, String edition) throws IOException {
        Map<String, File> all = files(c, tops);
        if (all.isEmpty()) throw new Refused("There are no saves yet.");
        Map<String, Long> sums = new TreeMap<>();
        try (OutputStream raw = c.getContentResolver().openOutputStream(to, "wt");
            ZipOutputStream z = new ZipOutputStream(raw)) {
            z.putNextEntry(new ZipEntry(ABOUT));
            z.write(("{\"what\": \"RS Re-ARMed saves\", \"edition\": \"" + edition + "\", \"files\": " + all.size()
                + ", \"made\": " + System.currentTimeMillis() + "}\n")
                    .getBytes(StandardCharsets.UTF_8));
            for (Map.Entry<String, File> f : all.entrySet()) {
                ZipEntry e = new ZipEntry(f.getKey());
                e.setTime(f.getValue().lastModified());
                z.putNextEntry(e);
                try (FileInputStream in = new FileInputStream(f.getValue())) {
                    sums.put(f.getKey(), crc(in, z, MOST));
                }
            }
        }
        int same = 0;  // (a cloud's folder, a full card: what is there is read again)
        try (ZipInputStream z =
                 new ZipInputStream(new BufferedInputStream(c.getContentResolver().openInputStream(to)))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null;) {
                Long sum = sums.get(e.getName());
                if (sum != null && crc(z, null, MOST) == sum) same++;
            }
        }
        if (same != all.size())
            throw new Refused("What was written isn't what is here. Save the copy again, somewhere else.");
        Log.i("rs-rearmed", "saves: " + same + " files copied out");
        return same + " files saved, and read again: all the same.";
    }

    private static void remove(File f) {
        File[] all = f.listFiles();
        if (all != null) for (File x : all) remove(x);
        f.delete();
    }
    private static File incoming(Context c, String top) { return new File(RsActivity.home(c), top + ".incoming"); }

    static void forget(Context c, List<String> tops) { for (String t : tops) remove(incoming(c, t)); }

    // FROM unpacked beside the saves: what to ask the player before `put`
    static String in(Context c, Uri from, List<String> tops, String edition) throws IOException {
        forget(c, tops);
        int n = 0, of = -1;
        long size = 0, made = 0, newest = 0;
        boolean whole = false;
        try (ZipInputStream z =
                 new ZipInputStream(new BufferedInputStream(c.getContentResolver().openInputStream(from)))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null;) {
                String name = e.getName();
                if (name.equals(ABOUT)) {
                    ByteArrayOutputStream b = new ByteArrayOutputStream();
                    crc(z, b, 1 << 16);
                    try {
                        JSONObject o = new JSONObject(b.toString("UTF-8"));
                        if (!edition.equals(o.getString("edition")))
                            throw new Refused("These saves are the other game's.");
                        made = o.getLong("made");
                        of = o.getInt("files");
                    } catch (JSONException x) {
                        throw new Refused("It is damaged.");
                    }
                    continue;
                }
                String[] parts = name.split("/");
                if (e.isDirectory() || parts[parts.length - 1].equalsIgnoreCase("crd")) continue;
                boolean ours =
                    (parts.length == 1) == parts[0].endsWith(".txt") && tops.contains(parts[0]) && !name.contains("\\");
                for (String p : parts) ours &= !p.isEmpty() && !p.equals(".") && !p.equals("..");
                if (!ours) throw new Refused("This isn't a copy of the saves: it has " + name + ".");
                File f = new File(incoming(c, parts[0]).getPath() + name.substring(parts[0].length()));
                if (!f.getParentFile().isDirectory() && !f.getParentFile().mkdirs())
                    throw new Refused("The phone can't store " + name + ".");
                try (FileOutputStream out = new FileOutputStream(f)) {
                    crc(z, out, MOST - size);
                    out.getFD().sync();
                }
                size += f.length();
                if (e.getTime() > 0) f.setLastModified(e.getTime());
                newest = Math.max(newest, e.getTime());
                n++;
            }
            if (n == 0) throw new Refused("This isn't a copy of the saves.");
            if (of >= 0 && n != of) throw new Refused("It is damaged: " + n + " of " + of + " files are in it.");
            whole = true;
        } catch (ZipException | EOFException e) { throw new Refused("It is damaged."); } finally {
            if (!whole) forget(c, tops);
        }
        return String.format("A copy of %tF, %<tR, with %d files, last played on %tF.\n\nThe saves here now stay on "
                             + "the phone, beside them.",
            made > 0 ? made : newest, n, newest);
    }

    // What `in` unpacked in the place of the saves: all of it, or nothing
    static String put(Context c, List<String> tops) throws IOException {
        long t = System.currentTimeMillis() / 1000;
        List<File[]> moved = new ArrayList<>();
        StringBuilder kept = new StringBuilder();
        for (String top : tops) {
            File in = incoming(c, top), at = new File(RsActivity.home(c), top),
                 old = new File(at.getPath() + ".before-" + t);
            if (!in.exists()) continue;
            boolean ok = !at.exists() || at.renameTo(old);
            if (ok) moved.add(new File[] {old, at});
            if (!ok || !in.renameTo(at)) {
                for (File[] m : moved) {  // (what is at its place by now came from the copy)
                    remove(m[1]);
                    m[0].renameTo(m[1]);
                }
                throw new Refused("The saves can't be put in place. Those that were here are.");
            }
            if (old.exists()) kept.append(kept.length() > 0 ? ", " : "").append(old.getName());
        }
        Log.i("rs-rearmed", "saves: put back from a copy; before: " + kept);
        return "The saves are back."
            + (kept.length() > 0 ? " Those that were here are kept as " + kept + ", in the Files app." : "");
    }

    private RsSaves() { }
}
