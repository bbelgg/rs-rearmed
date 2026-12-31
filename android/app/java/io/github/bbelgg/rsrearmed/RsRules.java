// The launcher's and the Files app's decisions, apart from Android so that a PC can test them (test/RulesTest.java).
package io.github.bbelgg.rsrearmed;

final class RsRules {
    static final String TOP = "home", MOD_SETTINGS = TOP + "/game/RSMods.ini";  // (rearmed-mods')
    private static final long SPARE = 200L << 20;  // what a copy leaves free on the phone

    // Whether V is a number from LEAST to MOST, with DECIMALS or without, as rs_settings.py's valid has it
    static boolean number(String v, double least, double most, boolean decimals) {
        if (!v.matches((least < 0 ? "-?" : "") + "[0-9]{1,6}" + (decimals ? "(\\.[0-9]{1,6})?" : ""))) return false;
        return Double.parseDouble(v) >= least && Double.parseDouble(v) <= most;
    }

    // SIZE bytes more (-1: nobody knows) fit where FREE are left
    static boolean fits(long size, long free) { return free - Math.max(size, 0) >= SPARE; }

    // An id of the Files app's is a path within the home, and says so in one way alone: what may be written is told
    // by its text
    static boolean isPath(String id) {
        if (!TOP.equals(id) && !id.startsWith(TOP + "/")) return false;
        for (String s : id.split("/", -1)) if (s.isEmpty() || s.equals(".") || s.equals("..")) return false;
        return true;
    }

    // The game's own files, its library and image among them, stay as they were copied; its songs' folder is the
    // player's
    static boolean writable(String id) {
        if (!isPath(id)) return false;
        if ((id + "/").startsWith(TOP + "/lib/") || (id + "/").startsWith(TOP + "/image/")
                || (id + "/").startsWith(TOP + "/mods/")) return false;
        if (id.equals(MOD_SETTINGS)) return true;
        return !id.equals(TOP + "/game")
            && (!id.startsWith(TOP + "/game/") || (id + "/").startsWith(TOP + "/game/dlc/"));
    }

    private RsRules() {}
}
