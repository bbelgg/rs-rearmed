// The launcher's Settings: every option and built-in mod of assets/launcher.json (android/android_settings.py makes it
// of the project's own lists), read from and written to options.env and settings.env (RsOptions), where the game reads
// them at its start. Only what isn't the default is written, so an option at its default follows the app's.
//
// A row: key, title, words, kind (toggle with its default "on"; choice with [title, value]...; number with least, most
// and decimals; text; accounts, a choice of those whose saves are there), more (words for its box), and needs (a file
// in the app's folder it takes) with without (what to say when that isn't there; nothing: the row isn't shown then).
package io.github.bbelgg.rsrearmed;

import android.app.AlertDialog;
import android.content.res.ColorStateList;
import android.text.InputType;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Switch;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

final class RsSettings {
    private final RsLauncher app;
    private final JSONArray groups;
    boolean open;  // the advanced ones are shown
    private TextView count;  // the page's line on how many are changed

    RsSettings(RsLauncher a, JSONArray groups) {
        app = a;
        this.groups = groups;
    }

    private interface Each { void row(String file, JSONObject o); }
    private void each(Each e) {
        for (int g = 0; g < groups.length(); g++)
            for (String part : new String[] {"rows", "advanced"}) {
                JSONArray rows = groups.optJSONObject(g).optJSONArray(part);
                for (int i = 0; i < rows.length(); i++)
                    e.row(groups.optJSONObject(g).optString("file"), rows.optJSONObject(i));
            }
    }

    // The value set, or "" at the default. (A toggle set to its default by hand is at it)
    private String now(String file, JSONObject o) {
        String v = RsOptions.get(app, file, o.optString("key"));
        if (!o.optString("kind").equals("toggle")) return v;
        return v.equals(o.optBoolean("on") ? "0" : "1") ? v : "";
    }

    int changed() {
        int[] n = {0};
        each((file, o) -> { if (!now(file, o).isEmpty()) n[0]++; });
        return n[0];
    }

    private void set(String file, JSONObject o, String value) {
        if (!RsOptions.set(app, file, o.optString("key"), value))
            app.say(o.optString("title"), "It can't be written: is the phone full?");
        if (count != null) count.setText(changedWords());
    }

    String changedWords() {
        int n = changed();
        return n == 0 ? "All at their defaults" : n + " changed";
    }

    void page(LinearLayout in) {
        app.note(in, "Changes take effect when the game next starts.");
        for (int g = 0; g < groups.length(); g++) {
            JSONObject o = groups.optJSONObject(g);
            section(in, o.optString("title"), o.optString("file"), o.optJSONArray("rows"));
        }
        app.row(app.card(in), "Advanced", open ? "Hide them" : "For less delay, for tests, and what goes into the log",
            null, () -> {
                open = !open;
                app.again();
            });
        for (int g = 0; open && g < groups.length(); g++) {
            JSONObject o = groups.optJSONObject(g);
            section(in, o.optString("title"), o.optString("file"), o.optJSONArray("advanced"));
        }
        count = app.row(app.card(in), "Reset to Defaults\u2026", changedWords(), null,
            ()
                -> new AlertDialog.Builder(app)
                    .setTitle("Reset to Defaults")
                    .setMessage("Every setting and built-in mod here goes back to its default. "
                        + "Saves and songs stay as they are.")
                    .setPositiveButton("Reset",
                        (d, w) -> {
                            each((file, o) -> set(file, o, ""));
                            app.again();
                        })
                    .setNegativeButton("Cancel", null)
                    .show());
    }

    private void section(LinearLayout in, String title, String file, JSONArray rows) {
        if (rows.length() == 0) return;
        TextView t = app.text(title, 14, app.accent);
        t.setPadding(app.px(4), app.px(24), 0, 0);
        in.addView(t);
        LinearLayout card = app.card(in);
        ((LinearLayout.LayoutParams) card.getLayoutParams()).topMargin = app.px(8);
        for (int i = 0; i < rows.length(); i++) row(card, file, rows.optJSONObject(i));
    }

    private void row(LinearLayout card, String file, JSONObject o) {
        String title = o.optString("title"), words = o.optString("words"), needs = o.optString("needs");
        if (!needs.isEmpty() && !new File(RsActivity.home(app), needs).exists()) {
            if (!o.optString("without").isEmpty())
                app.row(card, title, o.optString("without"), null, null).setAlpha(0.8f);
            return;
        }
        if (o.optString("kind").equals("toggle")) {
            boolean dflt = o.optBoolean("on");
            Switch s = new Switch(app);
            s.setChecked(now(file, o).isEmpty() == dflt);
            s.setClickable(false);  // (the row's)
            s.setContentDescription(title);
            int[][] is = {{android.R.attr.state_checked}, {}};
            s.setThumbTintList(new ColorStateList(is, new int[] {app.accent, 0xFFB9C2CA}));
            s.setTrackTintList(new ColorStateList(is, new int[] {app.accent & 0x80FFFFFF, 0xFF4A555F}));
            app.row(card, title, words, s, () -> {
                boolean on = !s.isChecked();
                set(file, o, on == dflt ? "" : on ? "1" : "0");
                s.setChecked(now(file, o).isEmpty() == dflt);
            });
            return;
        }
        String now = now(file, o);
        TextView value =
            app.text(shown(o, now).replace(" (default)", ""), 14.5f, now.isEmpty() ? RsLauncher.DIM : app.accent);
        value.setMaxWidth(app.px(140));
        value.setGravity(Gravity.END);
        app.row(card, title, words, value, () -> { if (choices(o, now) != null) choose(file, o); else type(file, o); });
    }

    // A choice's [title, value]..., with NOW among them; null for what is typed
    private List<String[]> choices(JSONObject o, String now) {
        List<String[]> all = new ArrayList<>();
        JSONArray c = o.optJSONArray("choices");
        if (o.optString("kind").equals("accounts")) {
            all.add(new String[] {"Automatic", ""});
            File[] there = new File(RsActivity.home(app), "steam").listFiles();
            if (there != null) {
                Arrays.sort(there);
                for (File f : there)
                    if (f.getName().matches("[0-9]+") && f.isDirectory())
                        all.add(new String[] {f.getName(), f.getName()});
            }
        } else if (c != null) {
            for (int i = 0; i < c.length(); i++)
                all.add(new String[] {c.optJSONArray(i).optString(0), c.optJSONArray(i).optString(1)});
        } else return null;
        for (String[] a : all) if (a[1].equals(now)) return all;
        all.add(new String[] {now, now});  // (set by hand, or in the game's menu)
        return all;
    }

    private String shown(JSONObject o, String now) {
        List<String[]> all = choices(o, now);
        if (all != null) for (String[] a : all) if (a[1].equals(now)) return a[0];
        return now.isEmpty() ? "Default" : now;
    }

    // The box's head: the title, and more words where there are any
    private View head(JSONObject o) {
        LinearLayout l = app.column();
        l.setPadding(app.px(24), app.px(20), app.px(24), app.px(6));
        l.addView(app.text(o.optString("title"), 20, RsLauncher.TEXT));
        TextView w =
            app.text(o.optString("words") + (o.has("more") ? " " + o.optString("more") : ""), 14, RsLauncher.DIM);
        w.setPadding(0, app.px(6), 0, 0);
        l.addView(w);
        return l;
    }

    private void choose(String file, JSONObject o) {
        String now = now(file, o);
        List<String[]> all = choices(o, now);
        String[] names = new String[all.size()];
        int at = 0;
        for (int i = 0; i < names.length; i++) {
            names[i] = all.get(i)[0];
            if (all.get(i)[1].equals(now)) at = i;
        }
        new AlertDialog.Builder(app).setCustomTitle(head(o)).setSingleChoiceItems(names, at, (d, i) -> {
            set(file, o, all.get(i)[1]);
            d.dismiss();
            app.again();
        }).setNegativeButton("Cancel", null).show();
    }

    // What is wrong with V for a number, or null
    private static String wrong(JSONObject o, String v) {
        if (v.isEmpty() || !o.optString("kind").equals("number")) return null;
        double lo = o.optDouble("least"), hi = o.optDouble("most");
        boolean number = v.matches(o.optBoolean("decimals") ? "-?[0-9]{1,6}(\\.[0-9]{1,6})?" : "[0-9]{1,6}");
        return number && Double.parseDouble(v) >= lo && Double.parseDouble(v) <= hi
            ? null
            : "From " + (int)lo + " to " + (int)hi;
    }

    // At the top of the screen, the field and its buttons first: held sideways, a phone's keyboard leaves room for
    // little more
    private void type(String file, JSONObject o) {
        boolean number = o.optString("kind").equals("number");
        EditText e = new EditText(app);
        e.setInputType(!number ? InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                               : InputType.TYPE_CLASS_NUMBER
                    | (o.optBoolean("decimals") ? InputType.TYPE_NUMBER_FLAG_DECIMAL | InputType.TYPE_NUMBER_FLAG_SIGNED
                                                : 0));
        e.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        e.setSingleLine();
        e.setText(now(file, o));
        e.setHint(number ? o.optInt("least") + " to " + o.optInt("most") : o.optString("hint"));
        e.selectAll();
        LinearLayout line = new LinearLayout(app), all = app.column();
        line.setGravity(Gravity.CENTER_VERTICAL);
        line.setPadding(app.px(20), app.px(10), app.px(12), 0);
        line.addView(e, new LinearLayout.LayoutParams(0, -2, 1));
        AlertDialog d = new AlertDialog.Builder(app).create();
        Runnable ok = () -> {
            String t = e.getText().toString().trim();
            if (wrong(o, t) != null) {  // (it stays open for a value that isn't one)
                e.setError(wrong(o, t));
                return;
            }
            set(file, o, t);
            d.dismiss();
            app.again();
        };
        e.setOnEditorActionListener((v, what, key) -> {
            if (key == null || key.getAction() == KeyEvent.ACTION_DOWN) ok.run();
            return true;
        });
        line.addView(button("Default", () -> {
            e.setText("");
            ok.run();
        }));
        line.addView(button("OK", ok));
        all.addView(line);
        View head = head(o);
        head.setPadding(app.px(24), app.px(6), app.px(24), app.px(20));
        all.addView(head);
        d.setView(all);
        d.getWindow().setGravity(Gravity.TOP);
        d.getWindow().setSoftInputMode(
            WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        d.show();
        e.requestFocus();
    }

    private TextView button(String s, Runnable r) {
        TextView t = app.text(s, 15, app.accent);
        t.setGravity(Gravity.CENTER);
        t.setMinWidth(app.px(72));
        t.setMinHeight(app.px(52));
        t.setPadding(app.px(12), 0, app.px(12), 0);
        t.setBackground(RsLauncher.ripple(null, 12));
        t.setOnClickListener(v -> r.run());
        return t;
    }
}
