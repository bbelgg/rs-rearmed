// RsRules.java on a PC (test_settings.py). Its input, a line for each number: LEAST MOST DECIMALS WANTED VALUE, as
// linux/install/rs_settings.py judges the value
package io.github.bbelgg.rsrearmed;

import java.util.Scanner;

public final class RulesTest {
    private static int bad;
    private static void want(String what, boolean got, boolean is) {
        if (got == is) return;
        bad++;
        System.out.println("FAIL " + what + ": " + got);
    }

    public static void main(String[] args) {
        int n = 0;
        for (Scanner s = new Scanner(System.in); s.hasNextLine(); n++) {
            String[] x = s.nextLine().split(" ", 5);
            want(x[4] + " from " + x[0] + " to " + x[1],
                RsRules.number(x[4], Double.parseDouble(x[0]), Double.parseDouble(x[1]), x[2].equals("1")),
                x[3].equals("1"));
        }
        for (String id : new String[] {"home", "home/options.env", "home/steam/1", "home/game/dlc",
                "home/game/dlc/a b.psarc", "home/game/RSMods.ini"})
            want("writable " + id, RsRules.writable(id), true);
        for (String id : new String[] {"home/mods/x.so", "home/mods", "home/lib/libgame.so", "home/image", "home/game",
                "home/game/songs.psarc", "home/game/dlcs/x"}) {
            want("a path " + id, RsRules.isPath(id), true);
            want("writable " + id, RsRules.writable(id), false);
        }
        // (one file under another name than its own, or none in the home)
        for (String id : new String[] {"home/./mods/x.so", "home//mods/x.so", "home/steam/../mods/x.so",
                "home/game/./songs.psarc", "home/", "home/mods/", "home/..", "homes", "", "/home"}) {
            want("a path " + id, RsRules.isPath(id), false);
            want("writable " + id, RsRules.writable(id), false);
        }
        long mb = 1 << 20;
        want("room for it", RsRules.fits(50 * mb, 250 * mb), true);
        want("too little", RsRules.fits(50 * mb, 249 * mb), false);
        want("room for one of no known size", RsRules.fits(-1, 200 * mb), true);
        want("none for it", RsRules.fits(-1, 199 * mb), false);
        System.out.println(bad == 0 ? n + " numbers, all passed" : bad + " FAILED");
        System.exit(bad == 0 && n > 0 ? 0 : 1);
    }
}
