"""The game's place in the Mac game's arm64 program for `make -C linux mac-check`: no game.

    nm -u mac-host.o | python3 -I nogame.py > nogame.c

Writes C for the translation's part of the link (linux/mac/mac-link.sh): an empty table of translated functions
(rc_table, which the runtime's rc_image.c reads), and a stand-in for each of the game's functions mac-host.o calls by
name, its F_<address> (a translated function), W_<address> (one that a native function stands in front of) and
I_<address> (an import's thunk), which says which and stops. None is reached: the check binds the image's imports and
stops before the game runs (--bind-only). The hook points' table is the runtime's default, none (rc_hook.c), as is every
other of the translation's tables.
"""
import re
import sys

GAME = re.compile(r"^(F|W|I)_[0-9a-f]+$")


def names(lines):
    """The game's names among nm -u's lines (`                 U F_100001b40`)."""
    out = set()
    for line in lines:
        f = line.split()
        if len(f) >= 2 and f[-2] in ("U", "w", "v") and GAME.match(f[-1]):
            out.add(f[-1])
    return sorted(out)


def nogame_c(game):
    lines = [
        "// written by linux/mac/test/nogame.py: the game's place in the program, with no game (make -C linux mac-check)",
        "#include <stdint.h>",
        "#include <stdio.h>",
        "#include <stdlib.h>",
        "",
        "typedef struct rc_ctx rc_ctx;",
        "typedef struct {",
        "  uint64_t vmaddr;",
        "  void (*fn)(rc_ctx *);",
        "} rc_entry;",
        "const rc_entry rc_table[1];",
        "const int rc_table_len = 0;",
        "",
        "static void no_game(const char *name) {",
        '  fprintf(stderr, "rs-rearmed: no game linked in: %s called\\n", name);',
        "  abort();",
        "}",
        "",
    ]
    for n in game:
        lines.append('void %s(rc_ctx *c) { (void)c; no_game("%s"); }' % (n, n))
    return "\n".join(lines) + "\n"


def main():
    sys.stdout.write(nogame_c(names(sys.stdin)))


if __name__ == "__main__":
    main()
