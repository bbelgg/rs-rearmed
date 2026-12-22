#!/usr/bin/env python3
"""The edits every release makes, and the texts it needs. Nothing is committed, tagged or sent.

  tools/release/bump.py 1.13.0              edit the tree, write the notes and a commit message draft
  tools/release/bump.py 1.13.0 --dry-run    say what would change
  tools/release/bump.py --notes             print the notes as they stand, for the version in VERSION
  tools/release/bump.py --notes --next-from HEAD^    the same at the release commit, which has emptied next.md:
                                            What's new is read from that commit (the release workflow's notes)

In the tree:
  VERSION                                 the new version
  .github/ISSUE_TEMPLATE/bug_report.md    its example version
  docs/{mac,windows,linux}/PLAN.md, docs/{mac,windows,linux}/details/PLAN.md (each plan in full)
  and docs/linux/LOG.md (the Linux plan's log)
                                          "(after 1.12.0, not released)" becomes "(new in 1.13.0)"
  README.md, docs/EDITIONS.md and each edition's README, INSTALL, CAPTURE and PERFORMANCE pages, details/ too
                                          "(not released)", "Not released yet: " and their like are taken out
  docs/release/next.md                    emptied, once its lines are in the notes

In OUT ($RS_RELEASE_OUT, else build/release under $RS_BUILD_DIR or the repository):
  notes-1.13.0.md     the release notes: What's new from docs/release/next.md, Install from
                      docs/release/install.md
  commit-1.13.0.txt   the release commit's message to finish: the subject's words and the "Since" paragraph are
                      yours, the "Checked for the release" paragraph comes from check.py's checks.json

Said and left to you: every other "not released" in the documentation. It is a developer's page, or the thing is still
not in a release.

Before it: bring README.md's comparison, the Known issues of README.md and of each edition's INSTALL.md, and the
editions' PLAN.md files up to date if the release changes what an edition supports or what a player meets.
"""
import argparse
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VERSION = re.compile(r"^\d+\.\d+\.\d+$")
PLANS = ("docs/mac/PLAN.md", "docs/windows/PLAN.md", "docs/linux/PLAN.md", "docs/mac/details/PLAN.md",
         "docs/windows/details/PLAN.md", "docs/linux/details/PLAN.md", "docs/linux/LOG.md")
TEMPLATE = ".github/ISSUE_TEMPLATE/bug_report.md"
NEXT, INSTALL = "docs/release/next.md", "docs/release/install.md"
NOT_RELEASED = re.compile(r"\((?:after \d+\.\d+\.\d+, )?not released\)")
# The pages a player reads: their marks go, as the page describes the release from then on.
PAGES = ("README.md", "docs/EDITIONS.md") + tuple(
    "docs/%s/%s.md" % (d, p) for d in ("mac", "windows", "linux", "mac/details", "windows/details", "linux/details")
    for p in ("README", "INSTALL", "CAPTURE", "PERFORMANCE"))
MARK = r"(?:after \d+\.\d+\.\d+, )?not released"
GONE = ((re.compile(r"^\*Not released yet\.\*\n\n?", re.M), ""),
        (re.compile(r"(?<!\S)Not released yet: (\w)"), lambda m: m.group(1).upper()),
        (re.compile(r"^Not released\. (?=[A-Z])", re.M), ""),
        (re.compile(r"^\(" + MARK + r"\) ", re.M), ""),
        (re.compile(r" \(" + MARK + r"\)"), ""),
        (re.compile(r"\(" + MARK + r"[:;,]\s+"), "("),
        (re.compile(r"(?<!xperimental), not released\)"), ")"))
STILL = re.compile(r"(?<!xperimental, )(?<!marked as )(?<!an `)\bnot released\b", re.I)
EXAMPLE = re.compile(r"(<!-- e\.g\. )\d+\.\d+\.\d+(\. Finder)")
COMMENT = re.compile(r"<!--.*?-->\n?", re.S)


def read(root, rel):
    with open(os.path.join(root, rel)) as f:
        return f.read()


def body(text):
    """A notes file without its title line and its comments (the instructions for whoever edits it)."""
    text = COMMENT.sub("", text)
    lines = text.split("\n")
    if lines and lines[0].startswith("# "):
        lines = lines[1:]
    return "\n".join(lines).strip("\n")


def out_now(text):
    """A player's page with its "not released" marks taken out, and how many there were."""
    n = 0
    for mark, instead in GONE:
        text, k = mark.subn(instead, text)
        n += k
    return text, n


def still_marked(root, writes):
    """{page: its line numbers} of each "not released" the documentation keeps after WRITES ({page: its new text})."""
    pages = [f for f in os.listdir(root) if f.endswith(".md")]
    for top in ("docs", "linux", "tools"):
        for d, _, files in os.walk(os.path.join(root, top)):
            pages += [os.path.relpath(os.path.join(d, f), root) for f in files if f.endswith(".md")]
    found = {}
    for page in sorted(pages):
        if not page.startswith(os.path.join("docs", "release")):  # (how the marks are written)
            text = writes.get(page) or read(root, page)
            lines = [str(n) for n, line in enumerate(text.split("\n"), 1) if STILL.search(line)]
            if lines:
                found[page] = lines
    return found


def notes(root, version, next_text=None):
    """NEXT_TEXT stands in for next.md: the release commit's own copy is empty."""
    new = body(read(root, NEXT) if next_text is None else next_text)
    if not re.search(r"^- \S", new, re.M):
        raise SystemExit("error: %s has no entry: a release needs something new to say" % NEXT)
    parts = ["## What's new", new, "## Install", body(read(root, INSTALL)).replace("{version}", version)]
    return "\n\n".join(parts) + "\n"


def emptied(text):
    """next.md with its title and comments kept and its entries gone."""
    keep = [m.group(0).rstrip("\n") for m in COMMENT.finditer(text)]
    title = text.split("\n", 1)[0]
    return "\n\n".join([title] + keep) + "\n"


def checked(out):
    """The "Checked for the release" paragraph, from check.py's results."""
    path = os.path.join(out, "checks.json")
    if not os.path.exists(path):
        return "Checked for the release: (no checks.json: run tools/release/check.py, or say what ran.)"
    with open(path) as f:
        c = json.load(f)
    by = {k: [r for r in c["results"] if r["status"] == k] for k in ("pass", "skip", "fail")}

    def names(rs):
        return ", ".join(r["what"] + (" (%s)" % r["note"] if r.get("note") else "") for r in rs)
    s = "Checked for the release"
    if c.get("since"):
        s += ", by what changed since %s" % c["since"]
    s += ": " + (names(by["pass"]) or "no suite") + "."
    if by["skip"]:
        s += " Skipped: %s." % names(by["skip"])
    if by["fail"]:
        s += " FAILED: %s." % names(by["fail"])
    if c.get("owed"):  # made on x86-64 Linux, by neither check.py nor this
        s += " Owed on Linux: %s (say whether each was made, and where)." % ", ".join(c["owed"])
    s += " Game runs: (say which edition ran to the note highway on this code, or that none did.)"
    return s


def wrap(text, width=79):
    out, line = [], ""
    for word in text.split():
        if line and len(line) + 1 + len(word) > width:
            out.append(line)
            line = word
        else:
            line = (line + " " + word).strip()
    return "\n".join(out + [line])


def bump(root, new, out, dry=False):
    """Make the edits under ROOT and write the texts into OUT. Returns the lines that say what changed."""
    old = read(root, "VERSION").split("\n")[0].strip()
    if not VERSION.match(new):
        raise SystemExit("error: %r is not a version (1.13.0)" % new)
    if tuple(map(int, new.split("."))) <= tuple(map(int, old.split("."))):
        raise SystemExit("error: %s is not after %s" % (new, old))
    text = notes(root, new)  # first: it refuses an empty next.md before anything is written
    said, writes = [], {}
    writes["VERSION"] = new + "\n"
    said.append("VERSION: %s -> %s" % (old, new))
    t = read(root, TEMPLATE)
    t2, n = EXAMPLE.subn(r"\g<1>%s\g<2>" % new, t)
    if n != 1:
        raise SystemExit("error: %s: the example version line is not as expected" % TEMPLATE)
    writes[TEMPLATE] = t2
    said.append("%s: the example version" % TEMPLATE)
    for plan in PLANS:
        p = read(root, plan)
        p2, n = NOT_RELEASED.subn("(new in %s)" % new, p)
        if n:
            writes[plan] = p2
        said.append("%s: %d \"not released\" marks become \"new in %s\"" % (plan, n, new))
    for page in PAGES:
        if os.path.isfile(os.path.join(root, page)):
            p, n = out_now(read(root, page))
            if n:
                writes[page] = p
                said.append("%s: %d \"not released\" marks taken out" % (page, n))
    for page, lines in still_marked(root, writes).items():
        said.append("by hand, what is in this release: %s says \"not released\" on line %s" % (page, ", ".join(lines)))
    writes[NEXT] = emptied(read(root, NEXT))
    said.append("%s: emptied" % NEXT)
    message = "Release %s: (what a player gets, in a line)\n\n%s\n\n%s\n" % (
        new, "Since %s: (the changes, by area, and what the other edition got or still needs.)" % old,
        wrap(checked(out)))
    said.append("%s: notes-%s.md and commit-%s.txt" % (out, new, new))
    if not dry:
        for rel, content in writes.items():
            with open(os.path.join(root, rel), "w") as f:
                f.write(content)
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, "notes-%s.md" % new), "w") as f:
            f.write(text)
        with open(os.path.join(out, "commit-%s.txt" % new), "w") as f:
            f.write(message)
    return said


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("version", nargs="?")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--notes", action="store_true", help="print the notes and change nothing")
    ap.add_argument("--next-from", metavar="COMMIT", help="with --notes: What's new from that commit's next.md")
    a = ap.parse_args()
    out = os.environ.get("RS_RELEASE_OUT") or os.path.join(os.environ.get("RS_BUILD_DIR") or
                                                           os.path.join(ROOT, "build"), "release")
    if a.next_from and not a.notes:
        ap.error("--next-from goes with --notes")
    if a.notes:
        earlier = None
        if a.next_from:
            earlier = subprocess.run(["git", "-C", ROOT, "show", "%s:%s" % (a.next_from, NEXT)], check=True,
                                     stdout=subprocess.PIPE, universal_newlines=True).stdout
        sys.stdout.write(notes(ROOT, a.version or read(ROOT, "VERSION").split("\n")[0].strip(), earlier))
        return
    if not a.version:
        ap.error("the new version, or --notes")
    for line in bump(ROOT, a.version, out, a.dry_run):
        print(("would: " if a.dry_run else "") + line)


if __name__ == "__main__":
    main()
