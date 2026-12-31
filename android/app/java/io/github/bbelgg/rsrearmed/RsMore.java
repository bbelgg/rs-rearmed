// The key bar's MORE: what can be changed in the game's place, without its launcher: the stats on the screen at once,
// the frame rate and the picture's size at the next start (options.env), and the song folder.
package io.github.bbelgg.rsrearmed;

import android.app.AlertDialog;

import java.util.Arrays;

final class RsMore {
    private static final String[] HUD = {"Off", "Frame rate", "Everything"}, HUD_VALUES = {"0", "1", ""};
    private static final String[] RATES = {"60 frames a second", "90 frames a second", "120 frames a second"},
                                  RATE_VALUES = {"", "90", "120"};
    private static final String[] SIZES = {"540 lines (fastest)", "720 lines", "1080 lines (sharpest)"},
                                  SIZE_VALUES = {"75", "", "150"};

    static void menu(RsActivity a, RsHud hud) {
        String[] items = {"Stats on screen: " + HUD[Math.max(0, Math.min(2, hud.level()))],
            "Frame rate: " + named(a, "RS_FPS", RATES, RATE_VALUES),
            "Picture: " + named(a, "RS_METAL_SCALE", SIZES, SIZE_VALUES), "Songs\u2026"};
        new AlertDialog.Builder(a).setTitle("RS Re-ARMed").setItems(items, (d, which) -> {
            if (which == 0) choose(a, "Stats on screen", RsHud.KEY, HUD, HUD_VALUES, hud.level(), hud);
            else if (which == 1)
                choose(a, "Frame rate, from the next start", "RS_FPS", RATES, RATE_VALUES, at(a, "RS_FPS", RATE_VALUES),
                    null);
            else if (which == 2)
                choose(a, "Picture, from the next start", "RS_METAL_SCALE", SIZES, SIZE_VALUES,
                    at(a, "RS_METAL_SCALE", SIZE_VALUES), null);
            else RsSongs.menu(a);
        }).setNegativeButton("Close", null).show();
    }

    private static int at(RsActivity a, String key, String[] values) {
        return Arrays.asList(values).indexOf(RsOptions.get(a, RsOptions.OPTIONS, key));
    }

    private static String named(RsActivity a, String key, String[] names, String[] values) {
        int i = at(a, key, values);
        return i >= 0 ? names[i] : RsOptions.get(a, RsOptions.OPTIONS, key);  // (another value, set elsewhere)
    }

    private static void choose(
        RsActivity a, String title, String key, String[] names, String[] values, int now, RsHud hud) {
        new AlertDialog.Builder(a).setTitle(title).setSingleChoiceItems(names, now, (d, i) -> {
            RsOptions.set(a, RsOptions.OPTIONS, key, values[i]);
            if (hud != null) hud.level(i);
            d.dismiss();
        }).setNegativeButton("Cancel", null).show();
    }

    private RsMore() { }
}
