# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use. Each entry is a list item: a bold first line saying what changed
for the player, then one to three plain sentences. Say which edition when it isn't every one. Causes and how a fix
works go in the edition's docs, not here. tools/release/bump.py moves these entries into the release notes and
empties this file. -->

- **Esc on the main menu goes to the title screen, with no question first.** Press Return there to choose a profile. To
  close the game, choose **EXIT GAME** in the main menu.
- **Learn & Play has to be built again this time** (Learn & Play). On the Mac, click **Build & Install** as usual and
  allow about 25 minutes. On Linux, click **Install Again**, for the Mac game on arm64 too. Your saves are kept.
- **For mod authors: one more hook point**, `main_menu_back`, in both games.
