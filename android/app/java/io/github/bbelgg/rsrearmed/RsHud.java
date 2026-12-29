// Stats on the screen, for testing: the frame rate, what a frame costs, the phone's heat, the app's memory and the
// sound's gaps (rs_android_hud.c counts them). In the black beside the game's 16:9 picture where a long phone has it,
// under the arrow keys, so that nothing of the game is covered; elsewhere over the picture's corner. A tap marks the
// moment in the log: something stuttered or crackled. RS_HUD in options.env: 0 off, 1 the frame rate, 2 everything (the
// default).
package io.github.bbelgg.rsrearmed;

import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.os.BatteryManager;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.widget.RelativeLayout;

final class RsHud extends View {
    static final String KEY = "RS_HUD";
    static final int DEFAULT = 2;
    private static final long EVERY_MS = 250;
    // rs_android_hud.c's order
    private static final int FPS = 0, MS = 1, WORST = 2, CPU = 3, GPU = 4, CORES = 5, MEMORY = 6, HEAT = 7, STATUS = 8,
                             GAPS = 9, TARGET = 10, VALUES = 11;
    private static final int GREEN = 0xFF39F900, YELLOW = 0xFFFDFD09, RED = 0xFFFF4B3E;

    static native void nativeLevel(int level);
    static native int nativeRead(float[] values, float[] times);
    static native int nativeMark();

    private final float[] v = new float[VALUES], times = new float[120];
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float dp;
    private final String build;
    private int n, level, side, marks;
    private float x0, line, y, battery = -1;
    private long markedAt, batteryAt;
    private final Runnable tick = this::tick;

    RsHud(RsActivity a) {
        super(a);
        dp = getResources().getDisplayMetrics().density;
        String id = RsGame.app();
        build = (RsKeyBar.mac(a) ? "Mac " : "L&P ") + (id != null && id.length() > 6 ? id.substring(0, 6) : "test");
        p.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        level(RsOptions.number(a, RsOptions.OPTIONS, KEY, DEFAULT));
    }

    // SIDE: the black beside the game's picture, in pixels
    void beside(int side) {
        this.side = side >= 60 * dp ? side : 0;
        int w = this.side > 0 ? side - (int) (11 * dp) : (int) (104 * dp);
        RelativeLayout.LayoutParams l = new RelativeLayout.LayoutParams(w, -2);
        l.addRule(RelativeLayout.ALIGN_PARENT_LEFT);
        l.addRule(this.side > 0 ? RelativeLayout.ALIGN_PARENT_BOTTOM : RelativeLayout.ALIGN_PARENT_TOP);
        l.leftMargin = (int) (6 * dp);
        l.bottomMargin = l.topMargin = (int) (4 * dp);
        setLayoutParams(l);
    }

    int level() { return level; }

    void level(int to) {
        level = to;
        nativeLevel(to);
        setVisibility(to > 0 ? VISIBLE : GONE);
        requestLayout();
        removeCallbacks(tick);
        if (to > 0) post(tick);
    }

    @Override protected void onDetachedFromWindow() {
        removeCallbacks(tick);
        super.onDetachedFromWindow();
    }

    private void tick() {
        if (getWindowVisibility() == VISIBLE) {
            n = nativeRead(v, times);
            long now = SystemClock.elapsedRealtime();
            if (level > 1 && now - batteryAt > 10000) {  // (a phone's battery is the best thermometer it shows)
                batteryAt = now;
                Intent i = getContext().registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
                int t = i != null ? i.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1) : -1;
                battery = t > 0 ? t / 10f : -1;
            }
            invalidate();
        }
        postDelayed(tick, EVERY_MS);
    }

    @Override protected void onMeasure(int w, int h) {
        int width = MeasureSpec.getSize(w);
        p.setTextSize(100);
        p.setTextSize(100 * (width - 2 * dp) / p.measureText("GPU  16.7 ms"));
        line = p.getTextSize() * 1.24f;
        setMeasuredDimension(width, (int) (line * (level > 1 ? 11.4f : 2.1f)));
    }

    private void row(Canvas c, String name, int colour, String value, int valueColour) {
        y += line;
        p.setColor(colour);
        c.drawText(name, x0, y, p);
        p.setColor(valueColour);
        c.drawText(value, getWidth() - dp - p.measureText(value), y, p);
    }

    private static String ms(float x) { return x < 0 ? "-" : String.format(x < 99.95f ? "%.1f ms" : "%.0f ms", x); }

    @Override protected void onDraw(Canvas c) {
        x0 = dp;
        y = 0;
        if (side == 0) c.drawColor(0x99000000);
        float text = p.getTextSize(), target = Math.max(1, v[TARGET]), period = 1000 / target;
        boolean slow = n > 0 && v[FPS] < 0.95f * target;
        int state = n == 0 ? Color.GRAY : !slow ? GREEN : v[FPS] < 0.75f * target ? RED : YELLOW;
        p.setTextSize(text * 1.9f);
        p.setColor(state);
        y += text * 1.75f;
        String fps = n > 0 ? String.valueOf(Math.round(v[FPS])) : "--";
        c.drawText(fps, x0, y, p);
        float after = x0 + p.measureText(fps) + 3 * dp;
        p.setTextSize(text);
        p.setColor(0xFFBBBBBB);
        c.drawText("/" + Math.round(target), after, y, p);
        if (level > 1) {
            // which of the two a slow frame waits for: the one that takes most of its time
            boolean gpu = slow && v[GPU] >= 0.75f * v[MS] && v[GPU] >= v[CPU],
                    cpu = slow && !gpu && v[CPU] >= 0.6f * v[MS];
            row(c, "CPU", 0xFF2E97CB, ms(v[CPU]), cpu ? RED : Color.WHITE);
            row(c, "GPU", 0xFF2EB872, ms(v[GPU]), gpu ? RED : Color.WHITE);
            row(c, "Max", 0xFFEB5B5B, ms(v[WORST]), v[WORST] > 2.5f * period ? YELLOW : Color.WHITE);
            row(c, "Cores", 0xFF2E97CB, String.format("%.1f", v[CORES]), Color.WHITE);
            row(c, "RAM", 0xFFC26693, Math.round(v[MEMORY]) + " MB", Color.WHITE);
            row(c, "Gaps", 0xFFA491D3, String.valueOf(Math.round(v[GAPS])), v[GAPS] > 0 ? YELLOW : Color.WHITE);
            // the heat as a bar: full where the phone begins to slow itself down
            row(c, "Heat", 0xFFFF9078, battery > 0 ? Math.round(battery) + "\u00B0" : "", Color.WHITE);
            float a = x0 + p.measureText("Heat "), b = getWidth() - dp - p.measureText(" 88\u00B0"),
                  h = Math.min(1, Math.max(0, v[HEAT]));
            p.setColor(0xFF444444);
            c.drawRect(a, y - text * 0.62f, b, y - text * 0.05f, p);
            p.setColor(v[STATUS] > 0 || h >= 0.95f ? RED : h > 0.8f ? YELLOW : GREEN);
            c.drawRect(a, y - text * 0.62f, a + (b - a) * h, y - text * 0.05f, p);
            // the frames' times, the newest at the right; the line is the frame rate asked for
            float top = y + line * 0.35f, bottom = top + line * 1.25f, w = getWidth() - 2 * dp, most = 3 * period;
            p.setColor(0xFF555555);
            c.drawRect(x0, bottom - (bottom - top) / 3 - 1, x0 + w, bottom - (bottom - top) / 3, p);
            for (int i = 0; i < n; i++) {
                float t = times[i], x = x0 + w * (times.length - n + i) / times.length;
                p.setColor(t > 2.5f * period ? RED : t > 1.5f * period ? YELLOW : GREEN);
                c.drawRect(x, bottom - (bottom - top) * Math.min(1, t / most), x + w / times.length, bottom, p);
            }
            y = bottom;
            boolean marked = SystemClock.elapsedRealtime() - markedAt < 1500;
            p.setTextSize(text * 0.85f);
            p.setColor(marked ? YELLOW : 0xFF888888);
            c.drawText(marked ? "marked " + marks : build, x0, y + line * 0.85f, p);
            p.setTextSize(text);
        }
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            marks = nativeMark();
            markedAt = SystemClock.elapsedRealtime();
            invalidate();
        }
        return true;
    }
}
