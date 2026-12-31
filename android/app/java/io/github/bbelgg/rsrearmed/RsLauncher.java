// What the app's icon opens: Play, the settings, the songs, the saves and the log, and the screen that takes the game's
// files in while there is none (RsImport). The game runs in a process of its own (RsActivity) over this, in the same
// task: at its end this is there again, and the icon brings a running game back, not this.
//
// What is one edition's own, its name, colour, settings and saves' folders, is in assets/launcher.json, which
// build_lp.py writes (android/android_settings.py). Android's own widgets alone: the build has no AndroidX.
package io.github.bbelgg.rsrearmed;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

public class RsLauncher extends Activity {
    static final int BACK = 0xFF101418, CARD = 0xFF1B2229, LINE = 0xFF2A333C, TEXT = 0xFFF1F4F6, DIM = 0xFFA3AEB9;
    private static final int ASK_COPY_OUT = 10, ASK_COPY_IN = 11;  // (and RsActivity's ASK_FOLDER and ASK_FILES)
    private static final String HOME = "home", SETTINGS = "settings", SONGS = "songs", SAVES = "saves", LOG = "log",
                                FILES = "files";

    JSONObject edition;
    int accent = 0xFFE8781E;
    private final List<String> saves = new ArrayList<>();
    private final Handler hand = new Handler(Looper.getMainLooper());
    private String page = HOME;
    private float dp;
    private FrameLayout root;
    private ScrollView scroll;
    private RsImport files;
    private RsSettings settings;
    private boolean busy;  // with the saves

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        dp = getResources().getDisplayMetrics().density;
        try (InputStream in = getAssets().open("launcher.json")) {
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            android.os.FileUtils.copy(in, b);
            edition = new JSONObject(b.toString("UTF-8"));
            accent = Color.parseColor(edition.getString("accent"));
            JSONArray s = edition.getJSONArray("saves");
            for (int i = 0; i < s.length(); i++) saves.add(s.getString(i));
            settings = new RsSettings(this, edition.getJSONArray("groups"));
        } catch (IOException | JSONException e) {
            throw new IllegalStateException(e);  // (the APK's own)
        }
        root = new FrameLayout(this);
        root.setBackgroundColor(BACK);
        root.setOnApplyWindowInsetsListener((v, in) -> {
            Insets i = in.getInsets(
                WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            return WindowInsets.CONSUMED;
        });
        setContentView(root);
        if (state != null) page = state.getString("page", HOME);
        settings.open = state != null && state.getBoolean("advanced");
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putString("page", page);
        out.putBoolean("advanced", settings.open);
    }

    @Override protected void onResume() {
        super.onResume();
        if (game() == 0) RsSongs.copyFolder(this, false);  // (else the game's own to do)
        again();
    }

    @Override protected void onPause() {
        super.onPause();
        hand.removeCallbacksAndMessages(null);
    }

    // The screen turned: laid out again. (The import goes on in its own view)
    @Override public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        dp = getResources().getDisplayMetrics().density;
        again();
    }

    @Override public void onBackPressed() {
        if (files != null && files.busy()) return;
        if (page.equals(HOME)) super.onBackPressed();
        else go(HOME);
    }

    // --- the pages
    // ------------------------------------------------------------------------------------------------------
    private void go(String to) {
        page = to;
        scroll = null;
        if (!to.equals(FILES)) files = null;
        again();
    }

    // The page made anew, where it was scrolled to
    void again() {
        int y = scroll != null ? scroll.getScrollY() : 0;
        root.removeAllViews();
        scroll = null;
        switch (page) {
            case SETTINGS: settings.page(page("Settings")); break;
            case SONGS: songs(page("Songs")); break;
            case SAVES: saves(page("Saves")); break;
            case LOG: log(page("Log")); break;
            case FILES: files(); break;
            default: home();
        }
        if (scroll != null && y > 0) {
            ScrollView s = scroll;
            s.post(() -> s.scrollTo(0, y));
        }
    }

    private boolean wide() {
        Configuration c = getResources().getConfiguration();
        return c.screenWidthDp > c.screenHeightDp && c.screenWidthDp >= 560;
    }

    // A page's bar, and the column under it for what is on it
    private LinearLayout page(String title) {
        LinearLayout all = column();
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        TextView back = text("\u2190", 24, TEXT);
        back.setGravity(Gravity.CENTER);
        back.setContentDescription("Back");
        back.setBackground(ripple(null, 28));
        back.setOnClickListener(v -> onBackPressed());
        bar.addView(back, new LinearLayout.LayoutParams(px(56), px(56)));
        TextView t = text(title, 22, TEXT);
        t.setPadding(px(8), 0, px(16), 0);
        bar.addView(t, new LinearLayout.LayoutParams(-2, -2));
        all.addView(bar, new LinearLayout.LayoutParams(-1, px(56)));
        all.addView(scrolled(), new LinearLayout.LayoutParams(-1, 0, 1));
        root.addView(all, new FrameLayout.LayoutParams(-1, -1));
        return (LinearLayout) ((ViewGroup) scroll.getChildAt(0)).getChildAt(0);
    }

    // A column that scrolls, no wider than reads well
    private View scrolled() {
        scroll = new ScrollView(this);
        scroll.setClipToPadding(false);
        scroll.setDefaultFocusHighlightEnabled(false);
        FrameLayout middle = new FrameLayout(this);
        LinearLayout in = column();
        in.setPadding(px(16), px(4), px(16), px(24));
        int most = px(680), w = getResources().getDisplayMetrics().widthPixels;
        middle.addView(in, new FrameLayout.LayoutParams(w > most ? most : -1, -2, Gravity.CENTER_HORIZONTAL));
        scroll.addView(middle, new ScrollView.LayoutParams(-1, -2));
        return scroll;
    }

    private void home() {
        String wrong = RsGame.look(this);
        LinearLayout name = column();
        TextView t = text(edition.optString("name"), 34, TEXT);
        t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        name.addView(t);
        TextView e = text(edition.optString("edition"), 20, accent);
        name.addView(e);
        TextView v = text(version(), 13, DIM);
        v.setPadding(0, px(6), 0, 0);
        name.addView(v);
        if (wrong != null) {
            TextView w = text(wrong + "\n\nOr add the files you downloaded to this phone:", 15, TEXT);
            w.setPadding(0, px(16), 0, 0);
            name.addView(w);
        }
        TextView play = text(wrong != null ? "Add the Game\u2026" : alive() ? "Continue" : "Play", 24, 0xFF1A0E04);
        play.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        play.setGravity(Gravity.CENTER);
        play.setBackground(ripple(shape(accent, 20), 20));
        play.setOnClickListener(x -> { if (wrong != null) go(FILES); else play(SystemClock.uptimeMillis()); });
        LinearLayout.LayoutParams big = new LinearLayout.LayoutParams(-1, px(84));
        big.topMargin = px(24);
        name.addView(play, big);

        LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, -1, 1);
        if (wide()) {  // (Play at the left, the rest at its right)
            LinearLayout two = new LinearLayout(this);
            LinearLayout left = column();
            left.setGravity(Gravity.CENTER_VERTICAL);
            left.setPadding(px(28), px(8), px(20), px(8));
            ScrollView s = new ScrollView(this);
            s.setFillViewport(true);
            s.setDefaultFocusHighlightEnabled(false);
            left.addView(name);
            s.addView(left);
            two.addView(s, half);
            LinearLayout right = column();
            two.addView(right, half);
            right.addView(scrolled(), new LinearLayout.LayoutParams(-1, -1));
            root.addView(two, new FrameLayout.LayoutParams(-1, -1));
            LinearLayout in = (LinearLayout) ((ViewGroup) scroll.getChildAt(0)).getChildAt(0);
            ((FrameLayout.LayoutParams) in.getLayoutParams()).width = -1;
            in.setPadding(px(12), px(16), px(20), px(16));
            scroll.setFillViewport(true);
            ((FrameLayout.LayoutParams) in.getLayoutParams()).gravity = Gravity.CENTER_VERTICAL;
            rows(in);
        } else {
            root.addView(scrolled(), new FrameLayout.LayoutParams(-1, -1));
            LinearLayout in = (LinearLayout) ((ViewGroup) scroll.getChildAt(0)).getChildAt(0);
            in.setPadding(px(20), px(40), px(20), px(24));
            in.addView(name);
            rows(in);
        }
    }

    private void rows(LinearLayout in) {
        LinearLayout c = card(in);
        row(c, "Settings", settings.changedWords(), () -> go(SETTINGS));
        TextView songs = row(c, "Songs", " ", () -> go(SONGS));
        TextView kept = row(c, "Saves", " ", () -> go(SAVES));
        row(c, "Log", lastRun(), () -> go(LOG));
        look(() -> {
            int many = RsSongs.count(this);
            long last = RsSaves.last(this, saves);
            String folder = RsSongs.folderName(this), trouble = folder != null ? RsSongs.trouble(this) : null;
            return () -> {
                songs.setText(trouble != null ? trouble
                                              : many + (many == 1 ? " song" : " songs") + " added"
                            + (folder != null ? ", from " + folder : ""));
                kept.setText(last > 0 ? String.format("Last played on %tF, %<tR", last) : "None yet");
            };
        });
    }

    private interface Later { Runnable get() throws IOException; }
    // What reads files, on a thread of its own; then what it answers, here
    private void look(Later l) {
        new Thread(() -> {
            try {
                Runnable r = l.get();
                runOnUiThread(() -> { if (!isDestroyed()) r.run(); });
            } catch (IOException e) {
                Log.i("rs-rearmed", "launcher: " + e);
            }
        }, "launcher").start();
    }

    private String fullName() {
        return edition.optString("name") + " " + edition.optString("edition");
    }  // (both games' files can be on one phone)

    private String version() {
        String id = RsGame.app(this), name = "";
        try {
            name = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            // (it is this one)
        }
        return "Version " + name + (id != null && id.length() > 8 ? ", build " + id.substring(0, 8) : "");
    }

    // --- the game
    // ------------------------------------------------------------------------------------------------------- Its
    // process, or 0
    private int game() {
        List<ActivityManager.RunningAppProcessInfo> all =
            getSystemService(ActivityManager.class).getRunningAppProcesses();
        if (all != null)
            for (ActivityManager.RunningAppProcessInfo p : all)
                if (p.processName.equals(getPackageName() + ":game")) return p.pid;
        return 0;
    }

    // It waits under this, in the background: its process is there, and its screen
    private boolean alive() {
        if (game() == 0) return false;
        for (ActivityManager.AppTask t : getSystemService(ActivityManager.class).getAppTasks()) {
            ActivityManager.RecentTaskInfo i = t.getTaskInfo();
            if (i.numActivities > 1
                || i.baseActivity != null && i.baseActivity.getClassName().equals(RsActivity.class.getName()))
                return true;
        }
        return false;
    }

    // A game that has just ended is on its way out for a moment: its process can't start another
    private void play(long asked) {
        int p = game();
        if (p != 0 && !alive()) {
            if (SystemClock.uptimeMillis() - asked > 4000) Process.killProcess(p);
            hand.postDelayed(() -> play(asked), 100);
            return;
        }
        startActivity(new Intent(this, RsActivity.class));
    }

    private boolean closed(String what) {
        if (!alive()) return true;
        say(what, "The game is still open. Close it first: EXIT GAME in its menu.");
        return false;
    }

    private void files() {
        if (files == null) {
            files = new RsImport(this, () -> go(HOME));
            files.setBackgroundColor(BACK);
        }
        root.addView(files, new FrameLayout.LayoutParams(-1, -1));
    }

    // --- songs, saves, the log
    // --------------------------------------------------------------------------------------------
    private void songs(LinearLayout in) {
        String folder = RsSongs.folderName(this);
        TextView t = note(in, "\u2026");
        LinearLayout c = card(in);
        row(c, "Choose Song Folder\u2026",
            folder != null
                ? "Now: " + folder
                : "Its songs, *" + (RsKeyBar.mac(this) ? "_m" : "_p") + ".psarc files, are copied into the app.",
            () -> startActivityForResult(RsSongs.ask(), RsActivity.ASK_FOLDER));
        if (folder != null)
            row(c, "Copy Songs Now", "New and changed songs. This is also done each time the app opens.", () -> {
                RsSongs.copyFolder(this, true);
                again();
            });
        note(in,
            "The game lists new songs when it starts. While it runs, use ENUMERATE in its menu. A song can also be "
            + "opened with "
                + "this app, from the Files app.");
        Runnable count = () -> look(() -> {
            int n = RsSongs.count(this);
            String trouble = folder != null ? RsSongs.trouble(this) : null;
            return () -> t.setText(n + (n == 1 ? " song" : " songs") + " added to the game's own."
                + (trouble != null ? "\n\n" + trouble : ""));
        });
        count.run();
        RsSongs.afterwards(() -> runOnUiThread(count));
    }

    private void saves(LinearLayout in) {
        TextView t = note(in, "\u2026");
        LinearLayout c = card(in);
        row(c, "Save a Copy\u2026", "Your profiles and progress as one file, where you choose.", () -> {
            if (busy || !closed("Save a Copy")) return;
            // (not in this app's own folder, which goes with the app)
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT)
                                       .addCategory(Intent.CATEGORY_OPENABLE)
                                       .setType("application/zip")
                                       .putExtra(DocumentsContract.EXTRA_EXCLUDE_SELF, true)
                                       .putExtra(Intent.EXTRA_TITLE,
                                           String.format("%s saves %tF.zip", fullName(), System.currentTimeMillis())),
                ASK_COPY_OUT);
        });
        row(c, "Put a Copy Back\u2026", "The saves on this phone now are kept beside it.", () -> {
            if (busy || !closed("Put a Copy Back")) return;
            startActivityForResult(
                new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"),
                ASK_COPY_IN);
        });
        note(in, "Removing the app removes the saves in it: save a copy first.");
        look(() -> {
            long last = RsSaves.last(this, saves);
            return ()
                       -> t.setText(last > 0 ? String.format("Last played on %tF, %<tR.", last)
                                             : "There are no saves yet. The game makes them.");
        });
    }

    private void copyOut(Uri to) {
        busy = true;
        work("Save a Copy", () -> {
            String done = RsSaves.out(this, to, saves, edition.optString("id"));
            return () -> say("Save a Copy", done);
        });
    }

    private void copyIn(Uri from) {
        busy = true;
        work("Put a Copy Back", () -> {
            String ask = RsSaves.in(this, from, saves, edition.optString("id"));
            return () -> new AlertDialog.Builder(this).setTitle("Put these saves back?").setMessage(ask)
                    .setPositiveButton("Put Back", (d, w) -> {
                        if (!closed("Put a Copy Back")) return;
                        busy = true;
                        work("Put a Copy Back", () -> {
                            String done = RsSaves.put(this, saves);
                            return () -> say("Put a Copy Back", done);
                        });
                    })
                    .setNegativeButton("Cancel", (d, w) -> d.cancel()).setOnCancelListener(d -> look(() -> {
                        RsSaves.forget(this, saves);
                        return () -> { };
                    })).show();
        });
    }

    private void work(String title, Later l) {
        look(() -> {
            Runnable r;
            try {
                r = l.get();
            } catch (IOException | RuntimeException e) {  // (a document's own provider can throw anything)
                Log.i("rs-rearmed", "saves: " + e);
                r = () -> say(title, e.getMessage() != null ? e.getMessage() : e.toString());
            }
            Runnable then = r;
            return () -> {
                busy = false;
                if (page.equals(SAVES)) again();
                then.run();
            };
        });
    }

    // How the game's last run ended, as Android has it: the first end after its log's last line (the copying from the
    // PC is in a process of the same name, with a log of its own)
    private String lastRun() {
        long wrote = new File(RsActivity.home(this), "logs/" + LAST).lastModified(), at = wrote;
        if (wrote == 0) return "Not run yet";
        if (alive()) return "Running now";
        String how = "ended";
        for (ApplicationExitInfo x :
            getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 16)) {
            if (x.getTimestamp() < wrote - 5000) break;  // (the newest is the first)
            if (!x.getProcessName().endsWith(":game")) continue;
            int why = x.getReason();
            at = x.getTimestamp();
            how = why == ApplicationExitInfo.REASON_CRASH || why == ApplicationExitInfo.REASON_CRASH_NATIVE
                    || why == ApplicationExitInfo.REASON_INITIALIZATION_FAILURE ? "crashed"
                    : why == ApplicationExitInfo.REASON_ANR ? "stopped answering"
                    : why == ApplicationExitInfo.REASON_LOW_MEMORY ? "was ended by Android for its memory" : "ended";
        }
        return String.format("The last run %s on %tF, %<tR", how, at);
    }

    private static final String LAST = "last-run.log", BEFORE = "previous-run.log";
    private void log(LinearLayout in) {
        note(in, lastRun() + ".");
        File dir = new File(RsActivity.home(this), "logs");
        boolean last = new File(dir, LAST).isFile(), before = new File(dir, BEFORE).isFile();
        if (!last && !before) return;
        LinearLayout c = card(in);
        if (last)
            row(c, "Share the Last Run's Log\u2026",
                "With an app you choose. It names the phone, the sound devices, the songs and, if set, "
                    + "your Steam account and name.",
                () -> share(LAST));
        if (before)
            row(c, last ? "Share Both Logs\u2026" : "Share the Log\u2026",
                last ? "The last run's and the one before it." : "Of the run before the last.", () -> {
                    if (last) share(LAST, BEFORE);
                    else
                        share(BEFORE);
                });
        if (!last) return;
        TextView t = text("", 10, DIM);
        t.setTypeface(Typeface.MONOSPACE);
        t.setTextIsSelectable(true);
        t.setPadding(px(4), px(20), px(4), 0);
        in.addView(t);
        look(() -> {
            byte[] b;
            try (RandomAccessFile f = new RandomAccessFile(new File(dir, LAST), "r")) {
                f.seek(Math.max(0, f.length() - (12 << 10)));
                b = new byte[(int) (f.length() - f.getFilePointer())];
                f.readFully(b);
            }
            String s = new String(b, StandardCharsets.UTF_8);
            return () -> t.setText("The end of it:\n\n" + s.substring(s.indexOf('\n') + 1));
        });
    }

    private void share(String... names) {
        ArrayList<Uri> all = new ArrayList<>();
        for (String n : names) all.add(RsFiles.log(this, n));
        ClipData c = ClipData.newRawUri("logs", all.get(0));  // (the grants go by it)
        for (int i = 1; i < all.size(); i++) c.addItem(new ClipData.Item(all.get(i)));
        Intent i = new Intent(all.size() > 1 ? Intent.ACTION_SEND_MULTIPLE : Intent.ACTION_SEND).setType("text/plain")
                .putExtra(Intent.EXTRA_SUBJECT, fullName() + " log").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        if (all.size() > 1) i.putParcelableArrayListExtra(Intent.EXTRA_STREAM, all);
        else i.putExtra(Intent.EXTRA_STREAM, all.get(0));
        i.setClipData(c);
        startActivity(Intent.createChooser(i, null));
    }

    @Override protected void onActivityResult(int what, int result, Intent data) {
        Uri u = result == RESULT_OK && data != null ? data.getData() : null;
        if (what == RsActivity.ASK_FILES && result == RESULT_OK) {
            page = FILES;
            if (files == null) again();
            files.chosen(data);
        } else if (what == RsActivity.ASK_FOLDER) RsSongs.chosen(this, u != null ? data : null);
        else if (what == ASK_COPY_OUT && u != null) copyOut(u);
        else if (what == ASK_COPY_IN && u != null) copyIn(u);
    }

    @Override public void startActivityForResult(Intent i, int what) {
        try {
            super.startActivityForResult(i, what);
        } catch (android.content.ActivityNotFoundException e) {
            say(edition.optString("name"), "Android has no file picker here.");
        }
    }

    // --- the widgets
    // ------------------------------------------------------------------------------------------------------
    int px(float x) { return Math.round(x * dp); }

    void say(String title, String what) {
        new AlertDialog.Builder(this).setTitle(title).setMessage(what).setPositiveButton("OK", null).show();
    }

    LinearLayout column() {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        return l;
    }

    TextView text(String s, float size, int colour) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(colour);
        return t;
    }

    static GradientDrawable shape(int colour, float radius) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(colour);
        g.setCornerRadius(radius * android.content.res.Resources.getSystem().getDisplayMetrics().density);
        return g;
    }
    static RippleDrawable ripple(GradientDrawable under, float radius) {
        return new RippleDrawable(ColorStateList.valueOf(0x33FFFFFF), under, shape(Color.WHITE, radius));
    }

    TextView note(LinearLayout in, String s) {
        TextView t = text(s, 14, DIM);
        t.setPadding(px(4), px(12), px(4), px(4));
        in.addView(t);
        return t;
    }

    LinearLayout card(LinearLayout in) {
        LinearLayout c = column();
        c.setBackground(shape(CARD, 16));
        c.setClipToOutline(true);
        c.setShowDividers(LinearLayout.SHOW_DIVIDER_MIDDLE);
        GradientDrawable line = shape(LINE, 0);
        line.setSize(1, Math.max(1, px(1)));
        c.setDividerDrawable(line);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = px(in.getChildCount() == 0 ? 0 : 16);
        in.addView(c, p);
        return c;
    }

    // A row to tap: a title, and a line under it, which is returned
    TextView row(LinearLayout card, String title, String words, Runnable r) { return row(card, title, words, null, r); }
    TextView row(LinearLayout card, String title, String words, View end, Runnable r) {
        LinearLayout l = new LinearLayout(this);
        l.setGravity(Gravity.CENTER_VERTICAL);
        l.setMinimumHeight(px(68));
        l.setPadding(px(18), px(12), px(18), px(12));
        LinearLayout in = column();
        in.addView(text(title, 17, TEXT));
        TextView w = text(words, 13.5f, DIM);
        w.setPadding(0, px(2), 0, 0);
        in.addView(w);
        l.addView(in, new LinearLayout.LayoutParams(0, -2, 1));
        if (end != null) {
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2);
            p.leftMargin = px(16);
            l.addView(end, p);
        }
        l.setBackground(ripple(null, 0));
        if (r != null) l.setOnClickListener(v -> r.run());
        card.addView(l, new LinearLayout.LayoutParams(-1, -2));
        return w;
    }
}
