#!/usr/bin/env python3
"""The game's list of the third-party mods it can't run (rc_mods_known.inc) is what mods.json makes, and what mods.json
may say of one.

    python3 tools/installer/test_mods_known.py
"""
import json
import os
import re
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mods_known  # noqa: E402


class Known(unittest.TestCase):
    def mod(self, **kw):
        return {"id": "one", "name": "Mod One", "library": "one", "version_tag": "one-version:", **kw}

    def test_the_game_has_the_list(self):
        self.assertEqual(mods_known.main(["--check"]), 0, "run tools/installer/mods_known.py")

    def test_a_row(self):
        made = mods_known.header({"mods": [self.mod(oldest="1.2.0", since="1.25.0")], "others": [self.mod(id="two")]})
        self.assertIn('    {"one", "Mod One", "one-version:", "1.2.0"},\n    {"one", "Mod One", "one-version:", ""},\n', made)

    def test_what_it_refuses(self):
        for kw in ({"oldest": "1.2.0"}, {"since": "1.25.0"}, {"oldest": "2", "since": "1.25.0"},
                   {"oldest": "1.2.0", "since": "next"}, {"name": 'a"b'}):
            with self.assertRaises(ValueError, msg=kw):
                mods_known.header({"mods": [self.mod(**kw)]})

    def test_the_others(self):
        with open(mods_known.LIST, encoding="utf-8") as f:
            listed = json.load(f)
        for m in listed["others"]:
            self.assertTrue(re.fullmatch(r"https://github\.com/[\w-]+/[\w.-]+", m["page"]), m["page"])
            self.assertTrue(m["text"])
            self.assertNotIn("public_key", m)  # (what the installers take for one they can install)
        ids = [m["id"] for m in listed["mods"] + listed["others"]]
        self.assertEqual(len(set(ids)), len(ids))


if __name__ == "__main__":
    unittest.main()
