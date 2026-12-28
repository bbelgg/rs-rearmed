"""Where the setup puts what takes room, as the Mac installer's Game files and Build folder choices have it:

    the copy of the game's files   in the game's home (game/), or in a folder on another drive, FOLDER/RS Re-ARMed/game
                                   (learn-play/game for Learn & Play), where game/ in the home is then a link to it.
                                   --game-files, or RS_GAME_COPY_DIR: home, or the folder that has game/ in it. A copy
                                   that is in another place than the one asked for is moved there, whole, at an install
                                   or a refresh; without either it stays where it is
    the build's files              where a game is built on this PC: build/ in the home, or a folder (--build-dir, or
                                   RS_BUILD_DIR), deleted after the install when that is asked for (--delete-build)

The moves are the Mac's (gamefiles.py). What is Linux's: any folder can be chosen, as a drive can be mounted anywhere, and
a real copy is made where the drive has no clones (ext4).

Deleting takes only what a setup made. A folder the player chose gets a folder of the installer's own name in it
(own_folder), the setup marks the folder it makes there as its own (claim_build), and without that mark nothing in it is
deleted. In a marked one, only the names a setup makes are.
"""
import os
import shutil

HOME = "home"  # --game-files' and --build-dir's word for the place in the game's home
BUILD_FOLDER = "rs-rearmed-build"  # the Mac installer's (buildFolderName)
MARK = ".rs-rearmed-build"  # in a build folder a setup made: the home it is for
DELETED = "build-deleted"  # in the game's home: the last setup deleted the build's files


def rsi():
    import rs_install
    return rs_install


def Failure(msg, code=1):
    return rsi().Failure(msg, code)


def full(path):
    return os.path.abspath(os.path.expanduser(path.strip()))


def own_folder(folder, name):
    """The folder NAME in FOLDER, where a player chose FOLDER; FOLDER itself when it is one already."""
    folder = full(folder)
    return folder if os.path.basename(folder) == name else os.path.join(folder, name)


def writable(folder):
    """FOLDER, or the nearest folder above it that is there, can be written in."""
    while not os.path.lexists(folder) and folder != os.path.dirname(folder):
        folder = os.path.dirname(folder)
    return os.path.isdir(folder) and os.access(folder, os.W_OK | os.X_OK)


# --- the copy of the game's files -----------------------------------------------------------------------------

def missing_copy(dest, is_mounted=None):
    """gamefiles.missing_copy for Linux: (False, what to do) where DEST is a link to a copy that isn't there now. Whether
    its drive is away or the copy is gone can't be told, as a drive can be mounted anywhere."""
    if not os.path.islink(dest) or os.path.exists(dest):
        return None
    target = os.path.join(os.path.dirname(dest), os.readlink(dest))
    return False, ("The game files are in %s, which isn't there now. Connect the drive, then try again. If you no longer "
                   "have them, delete the link %s and install again." % (target, dest))


def check(home):
    """A Failure where the copy of the game in HOME is on a drive that isn't there now."""
    missing = missing_copy(os.path.join(home, "game"))
    if missing:
        raise Failure(missing[1], 3)


def place_now(home):
    """HOME (the word), or the folder the copy of the game in HOME is in, there now or not."""
    link = os.path.join(home, "game")
    return os.path.dirname(os.path.join(home, os.readlink(link))) if os.path.islink(link) else HOME


def before_setup(home, asked):
    """--game-files, ASKED, for the copier (place), and what stands in the copy's way, said before anything is
    downloaded."""
    if asked:
        os.environ["RS_GAME_COPY_DIR"] = asked if asked == HOME else full(asked)
    check(home)
    asked = os.environ.get("RS_GAME_COPY_DIR", "").strip()
    if asked and asked.lower() not in (HOME, "drive"):
        if not writable(full(asked)):
            raise Failure("The game files can't go to %s: that folder isn't there, or can't be written in. Connect its "
                          "drive, or choose another folder." % full(asked), 2)


def can_hold(folder):
    """A Failure where FOLDER, made here if need be, can't hold the copy: it has links in it, which exFAT and FAT have
    not."""
    try:
        os.makedirs(folder, exist_ok=True)
        probe = os.path.join(folder, ".probe.rs-tmp")
        if os.path.lexists(probe):
            os.unlink(probe)
        os.symlink("probe", probe)
        os.unlink(probe)
    except OSError as e:
        raise Failure("The game files can't go to %s (%s). The drive needs a file system with links, such as ext4, btrfs "
                      "or NTFS, not exFAT or FAT." % (folder, e.strerror or e), 2)


def place(edition, source, dest, clone=None, say=None, progress=None, free=None, **_):
    """gamefiles.place for Linux: the copy DEST where RS_GAME_COPY_DIR asks for it. Returns the folder DEST leads to when
    it has a new one, else None."""
    gamefiles, _tools = rsi().the_tools()
    dest = os.path.abspath(dest)
    gamefiles.finish_move(dest)
    asked = os.environ.get(gamefiles.COPY_DIR_ENV, "").strip()
    if not asked:
        return None
    say = say or progress.say
    clone, free = clone or gamefiles.clonefile, free or gamefiles.free_bytes
    there = os.path.isfile(os.path.join(dest, gamefiles.META, gamefiles.SOURCE_INFO))
    word = asked.lower() if asked.lower() in (HOME, "drive") else ""
    target = None if word else os.path.join(full(asked), gamefiles.edition_path(edition))
    if target:
        now = os.path.realpath(dest)
        if os.path.exists(dest) and (now == os.path.realpath(target) or os.path.islink(dest) and
                                     os.path.dirname(now) == os.path.realpath(os.path.dirname(target))):
            return None  # (there already, in "game 2" too: _free_name)
        for a in (now, os.path.realpath(source)):
            if (os.path.realpath(target) + os.sep).startswith(a + os.sep):
                raise gamefiles.Failure("The game files can't go to %s: it is inside %s." % (target, a))
        can_hold(os.path.dirname(target))

    def device(path):
        """gamefiles counts a move within one device as clones; ext4 has none, so there each file counts as copied."""
        path = os.path.realpath(path)
        if clones:
            return 0
        return path
    clones = there and clones_into(gamefiles, clone, dest, os.path.dirname(target) if target else os.path.dirname(dest))
    try:
        if not there or word == "drive":
            if not word and os.path.isdir(dest) and not os.path.islink(dest) and os.listdir(dest):
                say("%s is not a finished copy of the game files: it stays there." % dest)
                return None
            return gamefiles.place(edition, source, dest, clone=clone, say=say, progress=progress, free=free)
        if word == HOME:
            return gamefiles.place(edition, source, dest, clone=clone, device=device, say=say, progress=progress, free=free)
        target = gamefiles._free_name(target, dest, empty=True, say=say)
        if os.path.islink(dest):
            move_on(gamefiles, dest, target, clone, device, free, progress)
        else:
            gamefiles._move_to_drive(dest, target, clone, device, free, progress)
        return target
    except OSError as e:
        raise gamefiles.Failure("The game files could not be moved (%s). They are still in %s."
                                % (e.strerror or e, os.path.realpath(dest)))


def move(home, edition, progress):
    """A refresh's move, before the copy is brought up to date: it needs no game folder, which Steam may have cleared."""
    gamefiles, _tools = rsi().the_tools()
    dest = os.path.join(home, "game")
    info = gamefiles.read_json(os.path.join(dest, gamefiles.META, gamefiles.SOURCE_INFO)) or {}
    try:
        place(edition, info.get("source") or dest, dest, clone=rsi().reflink, progress=progress)
    except gamefiles.Failure as e:
        raise Failure(str(e), e.code or 1)


def clones_into(gamefiles, clone, dest, folder):
    """Whether the copy DEST's files clone into FOLDER, tried with one of them."""
    return gamefiles._usable(folder, os.path.join(dest, gamefiles.META, gamefiles.SOURCE_INFO), clone, True)


def move_on(gamefiles, dest, target, clone, device, free, progress):
    """The copy DEST leads to, from one folder elsewhere to another: the link changes only when the new one is whole."""
    old = os.path.realpath(dest)
    if os.path.isdir(target):
        os.rmdir(target)  # empty (_free_name)
    gamefiles._move(old, target, clone, device, free, progress)
    os.rename(target + gamefiles.MOVING, target)
    gamefiles.write_json(os.path.join(target, gamefiles.META, gamefiles.LINK_INFO),
                         {"format": gamefiles.FORMAT, "link": dest})
    link = dest + ".link"
    if os.path.lexists(link):
        os.unlink(link)
    os.symlink(target, link)
    os.replace(link, dest)
    gamefiles._discard(old, dest, progress.say)
    progress.say("The game files are now in %s, and %s leads there." % (target, dest))


# --- the build's files ----------------------------------------------------------------------------------------

def choose_build(home, asked):
    """--build-dir, ASKED, for this setup (RS_BUILD_DIR, which rs_lp.build_dir reads). Returns the folder of the build
    before it, for after_build."""
    import rs_lp
    before = rs_lp.kept_build_dir(home) or os.path.join(home, "build")
    if asked:
        os.environ["RS_BUILD_DIR"] = HOME if asked == HOME else full(asked)
    return before


def can_make(build):
    if not writable(build):
        raise Failure("The game can't be built in %s: that folder isn't there, or can't be written in. Connect its disk, "
                      "or choose another build folder." % build, 2)


def claim_build(home, build):
    """BUILD, made here, marked as this setup's own: only an empty folder or one that wasn't there is. The home's build/
    needs no mark."""
    if build == os.path.join(home, "build") or (os.path.isdir(build) and os.listdir(build)):
        return
    os.makedirs(build, exist_ok=True)
    with open(os.path.join(build, MARK), "w", encoding="utf-8") as f:
        f.write(home + "\n")


def ours(home, build):
    if build == os.path.join(home, "build"):
        return True
    try:
        with open(os.path.join(build, MARK), encoding="utf-8", errors="replace") as f:
            return f.read().rstrip("\n") == home
    except OSError:
        return False


def du(top):
    n = 0
    for d, _, files in os.walk(top):
        for f in files:
            n += os.lstat(os.path.join(d, f)).st_size
    return n


def delete_build(home, build, names, say):
    """What a setup made in BUILD, its NAMES there, deleted: the bytes freed, or None where BUILD isn't marked as a
    setup's own. Anything else in it stays, and so does a folder that is a link."""
    if not ours(home, build):
        say("The build's files in %s were not deleted: the installer didn't make that folder. Delete it yourself if "
            "nothing in it is needed." % build)
        return None
    gamefiles, _ = rsi().the_tools()
    freed = 0
    for name in names:
        path = os.path.join(build, name)
        if os.path.isdir(path) and not os.path.islink(path):
            size = du(path)
            shutil.rmtree(path)
            freed += size
    if os.path.isdir(build) and not os.path.islink(build) and not set(os.listdir(build)) - {MARK}:
        shutil.rmtree(build)
    say("Build files deleted: %s freed in %s." % (gamefiles.human(freed), build))
    return freed


def after_build(home, build, before, names, delete, say):
    """Once the game is installed: the files of the build BEFORE this one deleted where this one has another folder, and
    this one's too with DELETE. Never fails the setup."""
    try:
        if before and os.path.realpath(before) != os.path.realpath(build) and os.path.isdir(before):
            delete_build(home, before, names, say)
        if delete and delete_build(home, build, names, say) is not None:
            with open(os.path.join(home, DELETED), "w", encoding="utf-8") as f:
                f.write("The build's files were deleted after the install, as chosen in the installer.\n")
    except OSError as e:
        say("note: not all of the build's files could be deleted: %s" % e)


def build_deleted(home):
    return os.path.exists(os.path.join(home, DELETED))


def forget_deleted(home):
    if build_deleted(home):
        os.remove(os.path.join(home, DELETED))
