# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't every one. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

**The Guitarcade minigame "Gone Wailin'" no longer crashes on start** (Linux). The game references a
ForkEffectAsset that is absent from all archives, creating a NULL particle-effect object. Reading its key string
through `rsg_efd_fixedstring_c_str` for the hash-table lookup segfaulted on the NULL pointer. The fix guards that
call with a null-check, as the Mac and Learn & Play editions' rewritten `efd::FixedString` already does.
