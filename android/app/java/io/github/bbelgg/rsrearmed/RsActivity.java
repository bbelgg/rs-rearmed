// The game's activity, in a process of its own, as it starts once in one and ends with it (the app's icon opens the
// launcher, RsLauncher.java): SDL's, with what a phone needs around the game (android/app/rs_android.h has the native
// half). It asks for the microphone, which the guitar is to Android; tells the native half of the sound devices as they
// come and go; keeps the bars of the system away; and has the key bar over the game's picture.
package io.github.bbelgg.rsrearmed;

import android.Manifest;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.hardware.display.DisplayManager;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.PowerManager;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.WindowMetrics;

import org.libsdl.app.SDLActivity;

import java.io.File;

public class RsActivity extends SDLActivity {
    static final int ASK_MICROPHONE = 1, ASK_FOLDER = 2, ASK_FILES = 3;

    static native boolean nativeStart(String home, float density, int width, int height, int side);
    static native void nativeMicrophone(boolean allowed);
    static native void nativeAudioDevices(int[] numbers, String[] strings);
    static native void nativeKey(int mac, boolean down, int ch);
    static native void nativeKeyboard();
    static native void nativeScreenRate(float hz);
    static native void nativeSound(int is);
    static native void nativeEnd(boolean finishing);

    private RsKeyBar bar;
    private RsHud hud;  // the stats, over a game alone
    private RsAudio audio;
    private RsImport files;  // the screen in the place of a game that isn't here
    private boolean takesArguments;
    private String copying;  // the word deploy.py started this with (rs_android_deploy.c), or null: the PC copies
                             // files, and no game starts

    // The app's folder: the Mac's "RS Re-ARMed" folder here. In the app's private storage: its files can be linked (the
    // title logo's is a link), and nothing adb or a file manager made there is closed to the app, as in Android/data.
    // The owner's PC reaches it through the app (deploy, below), the player through RsFiles, in the Files app.
    static File home(Context c) { return c.getFilesDir(); }

    // The libraries: the game's own is not in the APK (RsGame)
    @Override public void loadLibraries() { RsGame.load(this, copying != null); }
    @Override protected String[] getLibraries() { return new String[] {"SDL3", "main"}; }
    @Override protected String getMainSharedObject() {
        return RsGame.loaded() != null ? RsGame.loaded().getPath() : super.getMainSharedObject();
    }

    // `am start --esa args a,b` (android/deploy.py's RS_ANDROID_ARGS), as the iOS deploy's RS_IOS_ARGS: a build for
    // tests alone takes them, and the app without a game, as any app on the device can start this one
    @Override protected String[] getArguments() {
        if (copying != null) return new String[] {"--deploy", getPackageName(), copying};
        if (RsGame.wrong() != null) return new String[] {"--no-game"};
        String[] a = takesArguments ? getIntent().getStringArrayExtra("args") : null;
        return a != null ? a : new String[0];
    }

    @Override protected void onCreate(Bundle state) {
        // (Android starts it again with the intent it had, from the recent apps too: that is the player, and no PC)
        if (state == null && (getIntent().getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) == 0)
            copying = getIntent().getStringExtra("deploy");
        super.onCreate(state);  // (loads the libraries, or says why it can't)
        if (mBrokenLibraries) return;
        WindowMetrics m = getWindowManager().getMaximumWindowMetrics();
        int w = m.getBounds().width(), h = m.getBounds().height();
        // (landscape's, whichever way it is held now: a cut-out at the top is at a side then)
        Insets cut = m.getWindowInsets().getInsetsIgnoringVisibility(WindowInsets.Type.displayCutout());
        int side = w >= h ? Math.max(cut.left, cut.right) : Math.max(cut.top, cut.bottom);
        takesArguments = nativeStart(
            home(this).getPath(), getResources().getDisplayMetrics().density, Math.max(w, h), Math.min(w, h), side);
        mSurface.setDefaultFocusHighlightEnabled(
            false);  // (12 % white over the picture, once a name was typed with real keys)
        audio = new RsAudio(this);
        bar = new RsKeyBar(this);
        int black = (Math.max(w, h) - Math.min(Math.max(w, h) - 2 * side, Math.min(w, h) * 16 / 9)) / 2;
        bar.beside(black);
        mLayout.addView(bar, new android.widget.RelativeLayout.LayoutParams(-1, -1));
        calmScreen();
        hideBars();
        if (copying != null) {
            android.widget.TextView t = new android.widget.TextView(this);
            t.setText("Copying from the PC. Keep this screen open.");
            t.setTextColor(android.graphics.Color.WHITE);
            t.setTextSize(22);
            t.setGravity(android.view.Gravity.CENTER);
            mLayout.addView(t, new android.widget.RelativeLayout.LayoutParams(-1, -1));
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            nativeMicrophone(false);
            return;
        }
        if (RsGame.wrong() != null) {
            files = new RsImport(this, this::close);
            mLayout.addView(files, new android.widget.RelativeLayout.LayoutParams(-1, -1));
            nativeMicrophone(false);
            return;
        }
        hud = new RsHud(this);
        hud.beside(black);
        mLayout.addView(hud);
        RsSongs.opened(this, getIntent());
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)
            nativeMicrophone(true);
        else requestPermissions(new String[] {Manifest.permission.RECORD_AUDIO}, ASK_MICROPHONE);
    }

    @Override public void onRequestPermissionsResult(int what, String[] names, int[] answers) {
        if (what == ASK_MICROPHONE)
            nativeMicrophone(answers.length > 0 && answers[0] == PackageManager.PERMISSION_GRANTED);
        else super.onRequestPermissionsResult(what, names, answers);
    }

    // The bars of the system stay away: a swipe from the edge shows them for a moment (which Android hides again
    // itself, and doesn't report here). What else brings them back, SDL's own window flags or the keyboard, is answered
    // here.
    private void hideBars() {
        View root = getWindow().getDecorView();
        root.setOnApplyWindowInsetsListener((v, in) -> {
            keyboard = in.isVisible(WindowInsets.Type.ime()) ? in.getInsets(WindowInsets.Type.ime()).bottom : 0;
            movePicture();
            // (each asked for: of several together isVisible says whether all are)
            if ((in.isVisible(WindowInsets.Type.statusBars()) || in.isVisible(WindowInsets.Type.navigationBars()))
                    && !in.isVisible(WindowInsets.Type.ime())) {
                root.removeCallbacks(hide);
                root.postDelayed(hide, 100);
            }
            return v.onApplyWindowInsets(in);
        });
        hide.run();
    }
    private final Runnable hide = () -> {
        WindowInsetsController c = getWindow().getInsetsController();
        if (c == null) return;
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        c.hide(WindowInsets.Type.systemBars());
    };

    // Android's keyboard covers most of the picture in landscape: the picture goes up until the game's text field is in
    // the middle of what is left
    private int keyboard;
    private float field = 0.48f;  // the field's height in the picture (a dialog's)
    private void movePicture() {
        int h = mLayout.getHeight();
        mSurface.setTranslationY(keyboard > 0 ? -Math.max(0, field * h - (h - keyboard) / 2f) : 0);
    }

    // 60 frames a second is the game's rate on every edition's test machine, and a 90 or 120 Hz screen would have a
    // phone draw more for its heat alone: the screen's lowest mode at its own size that shows 60, or RS_FPS, is asked
    // for. And the clocks a phone can keep up, not its short bursts, where it offers that.
    private void calmScreen() {
        WindowManager.LayoutParams p = getWindow().getAttributes();
        Display d = getDisplay();
        if (d != null) {
            Display.Mode now = d.getMode(), best = null, most = now;
            int fps = RsOptions.number(this, RsOptions.OPTIONS, "RS_FPS", 60);
            for (Display.Mode m : d.getSupportedModes())
                if (m.getPhysicalWidth() == now.getPhysicalWidth()
                    && m.getPhysicalHeight() == now.getPhysicalHeight()) {
                    if (m.getRefreshRate() > fps - 1 && (best == null || m.getRefreshRate() < best.getRefreshRate()))
                        best = m;
                    if (m.getRefreshRate() > most.getRefreshRate()) most = m;
                }
            p.preferredDisplayModeId = (best != null ? best : most).getModeId();
        }
        getWindow().setAttributes(p);
        // The touch screen's boost off (Android 15 on): each touch sent the screen to 120 Hz and back again
        if (Build.VERSION.SDK_INT >= 35) getWindow().setFrameRateBoostOnTouchEnabled(false);
        steadyRate(RsOptions.number(this, RsOptions.OPTIONS, "RS_FPS", 60));
        nativeScreenRate(d != null ? d.getRefreshRate() : 60);
        getSystemService(DisplayManager.class).registerDisplayListener(screens, null);
        PowerManager pm = getSystemService(PowerManager.class);
        if (pm.isSustainedPerformanceModeSupported()) getWindow().setSustainedPerformanceMode(true);
    }

    // The rate the frames come at, told to Android for the picture's surface, each time it has a new one: the screen
    // keeps to it, or to a multiple, whatever else is on it
    private void steadyRate(int fps) {
        mSurface.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) { }
            @Override public void surfaceDestroyed(SurfaceHolder h) { }
            @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int height) {
                try {
                    h.getSurface().setFrameRate(fps, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
                } catch (IllegalStateException | IllegalArgumentException e) {
                    // (gone again: the next one's)
                }
            }
        });
    }

    @Override public void onWindowFocusChanged(boolean on) {
        super.onWindowFocusChanged(on);
        if (on) hide.run();
    }

    // (a phone with a 120 Hz screen changes its rate as it sees fit, whatever was asked)
    private final DisplayManager.DisplayListener screens = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { }
        @Override public void onDisplayRemoved(int id) { }
        @Override public void onDisplayChanged(int id) {
            Display d = getDisplay();
            if (d != null && d.getDisplayId() == id) nativeScreenRate(d.getRefreshRate());
        }
    };

    @Override protected void onResume() {
        super.onResume();
        if (mBrokenLibraries) return;
        RsSongs.copyFolder(this, false);
        // The other apps' music stops, as a game with sound of its own has it. During a call the answer is "later", and
        // the listener below hears when.
        nativeSound(
            getSystemService(AudioManager.class).requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
                ? 1
                : 0);
    }

    private final AudioFocusRequest focus =
        new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build())
            .setAcceptsDelayedFocusGain(true)
            .setOnAudioFocusChangeListener(
                (change) -> {  // (a notification's sound only makes ours quieter: Android's to do)
                    if (change == AudioManager.AUDIOFOCUS_GAIN) nativeSound(1);
                    else if (change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
                        nativeSound(0);
                    else if (change == AudioManager.AUDIOFOCUS_LOSS)
                        nativeSound(-1);
                })
            .build();

    // A game controller as the keys the menus name (the game itself knows none): A Enter, B and Start Escape, X Space,
    // Y the song search's (Shift, or / in the Mac game), the shoulders Control and Tab, the cross and the left stick
    // the arrows.
    private int[] padKey(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_A: return new int[] {0x24, 13};
            case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_BUTTON_START: return new int[] {0x35, 27};
            case KeyEvent.KEYCODE_BUTTON_X: return new int[] {0x31, 32};
            case KeyEvent.KEYCODE_BUTTON_Y: return RsKeyBar.mac(this) ? new int[] {0x2C, 47} : new int[] {0x38, 0};
            case KeyEvent.KEYCODE_BUTTON_L1: return new int[] {0x3B, 0};
            case KeyEvent.KEYCODE_BUTTON_R1: return new int[] {0x30, 9};
            default: return null;
        }
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        int[] k = padKey(e.getKeyCode());
        if (k == null || mBrokenLibraries) return super.dispatchKeyEvent(e);
        if (e.getRepeatCount() == 0) nativeKey(k[0], e.getAction() == KeyEvent.ACTION_DOWN, k[1]);
        return true;
    }
    private static final int[] ARROWS = {0x7B, 0x7C, 0x7E, 0x7D};  // left, right, up, down
    private int arrows;  // those held, a bit each
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.getAction() != MotionEvent.ACTION_MOVE
            || mBrokenLibraries)
            return super.dispatchGenericMotionEvent(e);
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (x == 0 && y == 0) {
            x = e.getAxisValue(MotionEvent.AXIS_X);
            y = e.getAxisValue(MotionEvent.AXIS_Y);
        }
        int now = (x < -0.6f ? 1 : x > 0.6f ? 2 : 0) | (y < -0.6f ? 4 : y > 0.6f ? 8 : 0);
        for (int i = 0; i < 4; i++) if (((now ^ arrows) >> i & 1) != 0) nativeKey(ARROWS[i], (now >> i & 1) != 0, 0);
        arrows = now;
        return true;
    }

    @Override protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        RsSongs.opened(this, i);
    }

    @Override protected void onActivityResult(int what, int result, Intent data) {
        if (what == ASK_FOLDER) RsSongs.chosen(this, result == RESULT_OK ? data : null);
        else if (what == ASK_FILES) { if (files != null && result == RESULT_OK) files.chosen(data); }
        else super.onActivityResult(what, result, data);
    }

    @Override protected void onDestroy() {
        // (SDL would wait for the game and then take its window from under it)
        if (!mBrokenLibraries) nativeEnd(isFinishing());
        super.onDestroy();
    }

    void more() { if (hud != null) RsMore.menu(this, hud); }

    // The launcher is under this, or it comes now: the PC started the game without it, or a song opened with the app
    // did
    private void end() {
        if (copying != null || RsGame.app() == null || !isTaskRoot()) {
            finishAndRemoveTask();
            return;
        }
        // (as the icon starts it, in the place of this whole task: so the icon finds it again)
        startActivity(
            getPackageManager().getLaunchIntentForPackage(getPackageName()).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TASK));
    }

    // called by the native half, from any thread
    public void close() { runOnUiThread(this::end); }
    public void stats(int level) {
        runOnUiThread(() -> {
            if (hud != null) hud.level(level);
        });
    }  // (the game's own menu)
    public void flipBar() { runOnUiThread(() -> { if (bar != null) bar.flip(); }); }
    public void typing(float y) { runOnUiThread(() -> { if (y > 0) field = y; movePicture(); }); }
    public void playing(boolean on) { runOnUiThread(() -> { if (bar != null) bar.playing(on); }); }
}
