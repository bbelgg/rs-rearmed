// The game's files from the phone's own storage, for an owner whose phone isn't at the PC: android/pack_files.py makes
// a few large files of what deploy.py copies, the owner downloads them to the phone, and this screen takes them in: the
// launcher's (RsLauncher), and RsActivity's in the place of a game that isn't whole. In any order, one or several at a
// time.
//
// A pack: the line MAGIC, a line of JSON, then the bytes of its files, one after the other. The JSON, the same in every
// pack of a set but for "pack", lists the files of all of them: {"edition": "lp" or "mac" (none: lp's of before there
// were two), "app": the APK's id, "pack": n, "of": how many, "files": [{"pack", "path", "size", "mtime",
// "sha256"}...]}. The other game's are refused: the two have files of the same names. Each file is compared by its
// SHA-256 before it gets its name. The two that make the game startable (LAST) get theirs once all the others are here.
// The part with them and the game's library is of one build of the app; the others, the game's own files, are taken
// from any build's set. Only game/, lib/ and image/ are written: no saves and no settings.
package io.github.bbelgg.rsrearmed;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.system.Os;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.TreeSet;

final class RsImport extends LinearLayout {
    private static final String MAGIC = "RS Re-ARMed files 1", LIST = "import.json";
    // (in this order: with the .id in place the game starts, and this screen doesn't come again)
    private static final List<String> LAST = Arrays.asList("game/.rearmed/manifest.json", "lib/libgame.so.id");

    private final Activity app;
    private final TextView text;
    private final Button choose, close;
    private boolean busy;

    // END: what the Close button does
    RsImport(Activity a, Runnable end) {
        super(a);
        app = a;
        setOrientation(VERTICAL);
        setGravity(Gravity.CENTER);
        setBackgroundColor(Color.BLACK);
        setClickable(true);  // (nothing under it gets a touch)
        int p = (int) (24 * getResources().getDisplayMetrics().density);
        setPadding(2 * p, p, 2 * p, p);
        text = new TextView(a);
        text.setTextColor(Color.WHITE);
        text.setTextSize(18);
        text.setGravity(Gravity.CENTER);
        addView(text, new LayoutParams(-1, -2));
        LinearLayout row = new LinearLayout(a);
        row.setGravity(Gravity.CENTER);
        row.setPadding(0, p, 0, 0);
        choose = button(row, "Choose Files\u2026", v -> ask());
        close = button(row, "Close", v -> end.run());
        addView(row, new LayoutParams(-1, -2));
        show(left(), "");
    }

    // LEFT: left()'s word. BAD: what went wrong before it
    private void show(String left, String bad) {
        boolean done = "".equals(left);
        choose.setVisibility(done ? GONE : VISIBLE);
        close.setVisibility(VISIBLE);
        String wrong = RsGame.wrong() != null ? RsGame.wrong() : RsGame.look(app);
        text.setText(done ? "The game is here, and every file is right.\n\nThe files you downloaded can be deleted."
                          : bad
                    + (left != null ? left
                                    : (wrong != null ? wrong + "\n\nOr download"
                                                     : "The game is here.\n\nFor another copy of it, download")
                                + " its files to this phone and choose them here."));
    }

    boolean busy() { return busy; }

    private Button button(LinearLayout row, String label, View.OnClickListener l) {
        Button b = new Button(app);
        b.setAllCaps(false);
        b.setText(label);
        b.setTextSize(16);
        b.setMinimumHeight((int) (56 * getResources().getDisplayMetrics().density));
        b.setMinimumWidth((int) (140 * getResources().getDisplayMetrics().density));
        b.setOnClickListener(l);
        row.addView(b, new LayoutParams(-2, -2));
        return b;
    }

    private void ask() {
        Intent i =
            new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE)
                .setType("*/*")
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
                .putExtra(DocumentsContract.EXTRA_INITIAL_URI,
                    DocumentsContract.buildDocumentUri("com.android.providers.downloads.documents", "downloads"));
        try {
            app.startActivityForResult(i, RsActivity.ASK_FILES);
        } catch (RuntimeException e) {
            text.setText("Android has no file picker here: " + e.getMessage());
        }
    }

    // What the picker brought
    void chosen(Intent data) {
        if (data == null || busy) return;
        ArrayList<Uri> all = new ArrayList<>();
        ClipData c = data.getClipData();
        for (int i = 0; c != null && i < c.getItemCount(); i++) all.add(c.getItemAt(i).getUri());
        if (all.isEmpty() && data.getData() != null) all.add(data.getData());
        if (all.isEmpty()) return;
        busy = true;
        choose.setVisibility(GONE);
        close.setVisibility(GONE);
        app.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            StringBuilder wrong = new StringBuilder();
            for (int i = 0; i < all.size(); i++) {
                String which = all.size() > 1 ? "File " + (i + 1) + " of " + all.size() + ": " : "";
                try {
                    take(all.get(i), which);
                } catch (Exception e) {  // (a document's own provider can throw anything)
                    Log.i("rs-rearmed", "import: " + e);
                    wrong.append(which).append(e instanceof IOException ? e.getMessage() : e.toString()).append("\n\n");
                }
            }
            String left = left();
            app.runOnUiThread(() -> {
                busy = false;
                app.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                show(left, wrong.toString());
            });
        }, "import").start();
    }

    private static final class Refused extends IOException {
        Refused(String why) { super(why); }
    }

    private void say(String s) { app.runOnUiThread(() -> { if (busy) text.setText(s); }); }

    private static String line(InputStream in, int most) throws IOException {
        ByteArrayOutputStream b = new ByteArrayOutputStream();
        for (int c; (c = in.read()) != '\n'; b.write(c)) if (c < 0 || b.size() >= most) return "";
        return b.toString("UTF-8");
    }

    // PATH of the list within the home, and only where the game's files are
    private File file(String path) throws IOException {
        boolean ours = path.startsWith("game/") || path.startsWith("lib/") || path.startsWith("image/");
        for (String s : path.split("/", -1))
            ours &= !s.isEmpty() && !s.equals(".") && !s.equals("..") && !s.equalsIgnoreCase("crd");
        File home = RsActivity.home(app), f = new File(home, path);
        if (!ours || !f.getParentFile().getCanonicalPath().startsWith(home.getCanonicalPath() + "/"))
            throw new Refused("It names a file that isn't the game's: " + path);
        return f;
    }

    private static File incoming(File f, String path) {
        return LAST.contains(path) ? new File(f.getPath() + ".incoming") : f;
    }

    private static boolean same(File f, JSONObject o) throws JSONException {  // (it was compared when it came)
        return f.isFile() && f.length() == o.getLong("size")
            && Math.abs(f.lastModified() / 1000 - o.getLong("mtime")) <= 1;
    }

    private void take(Uri u, String which) throws IOException, JSONException, NoSuchAlgorithmException {
        InputStream raw = app.getContentResolver().openInputStream(u);
        if (raw == null) throw new Refused("It can't be opened.");
        try (InputStream in = new BufferedInputStream(raw, 1 << 18)) {
            if (!MAGIC.equals(line(in, 100))) throw new Refused("This isn't one of the game's downloaded files.");
            String head = line(in, 1 << 22);
            JSONObject list;
            try {
                list = new JSONObject(head);
            } catch (JSONException e) {
                throw new Refused("It is damaged. Download it again.");
            }
            if (!list.optString("edition", "lp").equals(RsKeyBar.mac(app) ? "mac" : "lp"))
                throw new Refused("These files are the other game's.");
            JSONArray files = list.getJSONArray("files");
            int pack = list.getInt("pack");
            boolean ours = list.getString("app").equals(RsGame.app(app));
            long total = 0, need = 0;
            for (int i = 0; i < files.length(); i++) {
                JSONObject o = files.getJSONObject(i);
                File f = file(o.getString("path"));
                if (o.getInt("pack") != pack) continue;
                if (!ours && LAST.contains(o.getString("path")))
                    throw new Refused("It is of another build than this app. Download the app and this part again.");
                total += o.getLong("size");
                if (!same(incoming(f, o.getString("path")), o) && !same(f, o)) need += o.getLong("size");
            }
            if (!RsRules.fits(need, RsActivity.home(app).getUsableSpace()))
                throw new Refused(String.format("The phone needs %.1f GB more free space.", need / 1e9));
            if (ours) Files.write(new File(RsActivity.home(app), LIST).toPath(), head.getBytes(StandardCharsets.UTF_8));
            String what = which + "copying part " + pack + " of " + list.getInt("of");
            byte[] buf = new byte[1 << 18];
            long at = 0, told = 0;
            for (int i = 0; i < files.length(); i++) {
                JSONObject o = files.getJSONObject(i);
                if (o.getInt("pack") != pack) continue;
                String path = o.getString("path");
                File to = incoming(file(path), path);
                boolean there = same(to, o) || same(file(path), o);
                if (!to.getParentFile().isDirectory() && !to.getParentFile().mkdirs())
                    throw new Refused("The phone can't store " + path + ".");
                File part = new File(to.getPath() + ".part");
                MessageDigest sum = MessageDigest.getInstance("SHA-256");
                try (FileOutputStream out = there ? null : new FileOutputStream(part)) {
                    for (long left = o.getLong("size"); left > 0;) {
                        int n = in.read(buf, 0, (int) Math.min(left, buf.length));
                        if (n < 0) throw new Refused("It ends too early. Download it again.");
                        if (out != null) {
                            out.write(buf, 0, n);
                            sum.update(buf, 0, n);
                        }
                        left -= n;
                        at += n;
                        if (at - told > 20 << 20) {
                            told = at;
                            say(String.format(
                                "%s\n%.1f of %.1f GB\n\nKeep this screen open.", what, at / 1e9, total / 1e9));
                        }
                    }
                    if (out != null) out.getFD().sync();
                } catch (IOException e) {
                    part.delete();
                    throw e;
                }
                if (there) continue;
                StringBuilder hex = new StringBuilder();
                for (byte b : sum.digest()) hex.append(String.format("%02x", b));
                if (!hex.toString().equals(o.getString("sha256"))) {
                    part.delete();
                    throw new Refused("It is damaged. Download it again.");
                }
                part.setLastModified(o.getLong("mtime") * 1000);
                Files.move(
                    part.toPath(), to.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            }
            Log.i("rs-rearmed", "import: part " + pack + " of " + list.getInt("of") + " is in");
        }
    }

    // What is still to come of the set begun, "" when all is here (and the game may start), null when none was begun
    private String left() {
        File at = new File(RsActivity.home(app), LIST);
        if (!at.isFile()) return null;
        try {
            JSONObject list = new JSONObject(new String(Files.readAllBytes(at.toPath()), StandardCharsets.UTF_8));
            if (!list.getString("app").equals(RsGame.app(app))) return null;  // (another build's)
            JSONArray files = list.getJSONArray("files");
            TreeSet<Integer> missing = new TreeSet<>();
            for (int i = 0; i < files.length(); i++) {
                JSONObject o = files.getJSONObject(i);
                String path = o.getString("path");
                if (!same(file(path), o) && !same(incoming(file(path), path), o)) missing.add(o.getInt("pack"));
            }
            if (!missing.isEmpty()) {
                String s = missing.toString();
                return "Still to come: part " + s.substring(1, s.length() - 1) + " of " + list.getInt("of")
                        + ".\n\nDownload it to this phone and choose it here.";
            }
            for (String path : LAST) {
                File f = file(path), came = incoming(f, path);
                if (came.isFile())
                    Files.move(
                        came.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
            }
            // (a file of Update/ that is gone at the PC goes here too: deploy.py's step_files says why)
            TreeSet<String> menus = new TreeSet<>();
            for (int i = 0; i < files.length(); i++) menus.add(files.getJSONObject(i).getString("path"));
            File[] there = file("game/Update").listFiles();
            if (there != null) for (File f : there) if (!menus.contains("game/Update/" + f.getName())) f.delete();
            File logo = file("game/static.psarc");  // (the program links it again at its start, by RS_REARMED)
            if (!Files.exists(logo.toPath()) && file("game/static.psarc.rearmed").isFile()) {
                Files.deleteIfExists(logo.toPath());
                Os.symlink("static.psarc.rearmed", logo.getPath());
            }
            Files.delete(at.toPath());
            return "";
        } catch (Exception e) {
            Log.i("rs-rearmed", "import: " + e);
            return "The files can't be put in place: " + e.getMessage();
        }
    }
}
