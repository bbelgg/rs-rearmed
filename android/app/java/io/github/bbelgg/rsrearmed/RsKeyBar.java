// The key bar: the keys the game's menus name, as in the iOS app (ios/app/rs_ios_app.m). Most phones are longer than
// the game's 16:9 picture, and the keys are in the black beside it, the arrows at the left. Where there is no such room
// they are two columns over the picture's right edge, closed until the KEYS button opens them. See-through while they
// aren't used; it stays open or closed as it was left. While a song is played it is all away: a touch shows a PAUSE
// button for some seconds, and a three-finger tap the keys. A button is its key, held as long as it is touched.
package io.github.bbelgg.rsrearmed;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.TextView;

final class RsKeyBar extends ViewGroup {
    private static final long IDLE_MS = 4000;
    private static final int KEYBOARD = -1, MORE = -2, FLIP = -3;
    // title, the Mac's key code (or an action), the character it types; the song search's key is Learn & Play's, and
    // the Mac game has its own
    private static final Object[][] OUTER = {{"KEYBOARD", KEYBOARD, 0}, {"ENTER", 0x24, 13}, {"ESC", 0x35, 27},
        {"SPACE", 0x31, 32}, {"HIDE", FLIP, 0}, {"DELETE", 0x75, 0}, {"CTRL", 0x3B, 0}, {"SHIFT", 0x38, 0},
        {"MORE", MORE, 0}};
    private static final Object[][] INNER = {{"\u25B2", 0x7E, 0}, {"\u25BC", 0x7D, 0}, {"\u25C0", 0x7B, 0},
        {"\u25B6", 0x7C, 0}, {"TAB", 0x30, 9}, {"ALT", 0x3A, 0}};
    static final Object[] MAC_SEARCH = {"/", 0x2C, 47};
    private final RsActivity activity;
    private final TextView[] outer, inner;
    private final TextView keys, pause;  // the buttons there are while the columns aren't
    private final SharedPreferences prefs;
    private final float dp;
    private int side;
    private boolean open, playing, flipped, idle;
    private final Runnable fade = () -> { idle = true; update(); };

    RsKeyBar(RsActivity a) {
        super(a);
        activity = a;
        dp = getResources().getDisplayMetrics().density;
        outer = column(OUTER);
        inner = column(INNER);
        keys = column(new Object[][] {{"KEYS", FLIP, 0}})[0];
        pause = column(new Object[][] {{"PAUSE", 0x35, 27}})[0];
        prefs = a.getSharedPreferences("keys", Context.MODE_PRIVATE);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        setMotionEventSplittingEnabled(true);
        poke();
    }

    static boolean mac(Context c) { return c.getPackageName().endsWith(".mac"); }  // the Mac game's app

    // SIDE: the black beside the game's 16:9 picture, in pixels. The keys start open where that has room for them
    void beside(int side) {
        this.side = side;
        open = prefs.getBoolean("open", side >= 60 * dp);
        update();
    }

    private TextView[] column(Object[][] keys) {
        TextView[] v = new TextView[keys.length];
        for (int i = 0; i < keys.length; i++) {
            if (keys[i][0].equals("SHIFT") && mac(activity)) keys[i] = MAC_SEARCH;
            TextView b = v[i] = new TextView(getContext());
            final int mac = (Integer) keys[i][1], ch = (Integer) keys[i][2];
            b.setText((String) keys[i][0]);
            b.setTextColor(Color.WHITE);
            b.setTextSize(11);
            b.setTypeface(null, android.graphics.Typeface.BOLD);
            b.setGravity(Gravity.CENTER);
            b.setSingleLine();
            GradientDrawable g = new GradientDrawable();
            g.setColor(0x66000000);
            g.setCornerRadius(8 * dp);
            g.setStroke(Math.max(1, (int) dp), 0x59FFFFFF);
            b.setBackground(g);
            b.setOnTouchListener((view, e) -> {
                int what = e.getActionMasked();
                if (what == MotionEvent.ACTION_DOWN) {
                    view.performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                    if (mac >= 0) RsActivity.nativeKey(mac, true, ch);
                } else if (what == MotionEvent.ACTION_UP || what == MotionEvent.ACTION_CANCEL) {
                    if (mac >= 0) RsActivity.nativeKey(mac, false, 0);
                    else if (what == MotionEvent.ACTION_UP && mac == KEYBOARD) RsActivity.nativeKeyboard();
                    else if (what == MotionEvent.ACTION_UP && mac == MORE) activity.more();
                    else if (what == MotionEvent.ACTION_UP) flip();
                }
                return true;
            });
            addView(b);
        }
        return v;
    }

    // Every touch passes here first and goes on to the game: this view takes none itself
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) poke();
        return super.dispatchTouchEvent(e);
    }

    private void poke() {
        removeCallbacks(fade);
        postDelayed(fade, IDLE_MS);
        if (!idle) return;
        idle = false;
        update();
    }

    void flip() {
        if (playing) flipped = !flipped;
        else prefs.edit().putBoolean("open", open = !open).apply();
        poke();
        update();
    }

    void playing(boolean on) {
        playing = on;
        flipped = false;
        idle = on;  // (nothing over the song until it is touched)
        update();
    }

    private void update() {
        boolean all = playing ? flipped : open;
        for (TextView[] c : new TextView[][] {outer, inner})
            for (View v : c) v.setVisibility(all ? VISIBLE : INVISIBLE);
        keys.setVisibility(all || playing ? INVISIBLE : VISIBLE);
        pause.setVisibility(playing && !flipped && !idle ? VISIBLE : INVISIBLE);
        requestLayout();  // (the part of the window that Android shows over the game's surface is told by a layout
                          // alone)
        animate().alpha(idle ? 0.35f : 1).setDuration(200);
    }

    @Override
    protected void onMeasure(int w, int h) {
        setMeasuredDimension(MeasureSpec.getSize(w), MeasureSpec.getSize(h));
    }

    @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        Insets safe = Insets.NONE;
        WindowInsets in = getRootWindowInsets();
        if (in != null) safe = in.getInsetsIgnoringVisibility(WindowInsets.Type.displayCutout());
        int gap = (int) (6 * dp), n = outer.length, top = safe.top, height = b - t - safe.top - safe.bottom;
        int h = Math.min((int) (40 * dp), (height - 2 * gap - (n - 1) * gap) / n);
        int wo = (int) (72 * dp), wi = (int) (46 * dp), y0 = top + (height - (n * h + (n - 1) * gap)) / 2;
        int xo = r - l - safe.right - gap - wo, xi = xo - gap - wi;
        if (side >= 60 * dp) xi = safe.left + gap;  // (the arrows in the black at the left, the rest at the right)
        for (int i = 0; i < outer.length; i++) place(outer[i], xo, y0 + i * (h + gap), wo, h);
        for (int i = 0; i < inner.length; i++) place(inner[i], xi, y0 + i * (h + gap), wi, h);
        // the two small ones: the game's picture has nothing there, at the middle of its right edge; in the black
        // beside it where a cut-out leaves enough
        int ws = (int)(46 * dp), hs = (int)(34 * dp),
            x = r - l - gap - Math.max(ws, safe.right > ws ? 0 : safe.right + ws);
        place(keys, x, (b - t - hs) / 2, ws, hs);
        place(pause, x, (b - t - hs) / 2, ws, hs);
    }

    private static void place(View v, int x, int y, int w, int h) {
        v.measure(
            MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(h, MeasureSpec.EXACTLY));
        v.layout(x, y, x + w, y + h);
    }
}
