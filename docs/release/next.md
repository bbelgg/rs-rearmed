# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't both. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

- **A game file locked in Steam's folder no longer stops the install.** The copy of the game files clones each file,
  and a clone keeps the Finder's Locked: the copy stopped at a locked file (Packaging, or Refresh Game Files) with
  "Operation not permitted", and every Try Again after it at the part file it left. The copy's files are now never
  locked, Steam's are left as they are, and such a leftover is removed. (Both editions: the same copy.)
- **When macOS refuses a file, the installer says which, and what to do when the installer isn't in the list.** Its
  message names the path. For a folder no privacy setting covers (its own, Steam's) it says the file is locked or
  another user's; elsewhere, if the installer is not in Files & Folders' list (macOS lists only the apps it has
  asked, and has no + button there), it says to add it under Full Disk Access instead, and for a path inside an app,
  App Management too. The launcher and Learn & Play say the same about themselves. Before, the installer sent you to
  Files & Folders without a path, and showed that message after any failure once any step had printed "Operation not
  permitted", in place of the failure's own reason; now it looks only at the step that failed, and a Refresh Game
  Files stopped by macOS says it too.
- **The branding switch names the app too.** `RS_REARMED` (Settings and switches…: RS Re-ARMed branding) shows the
  Re-ARMed title logo and app name, in the Dock, the menu, the window title and the launcher's icon; off shows
  the game's own title (`Rocksmith 2014`, `Rocksmith 2014 Learn & Play`). The logo and the window title change at
  the next start; the Dock, menu and launcher names at the next install, so Build & Install again for a new name.
  On the Mac the game now shows as `RS Re-ARMed` in the Dock by default, where before it showed as `Rocksmith2014`;
  Learn & Play's Dock name and the Mac menu bar name are unchanged by default. (Both editions; Learn & Play has no
  launcher: its app's icon is the game.)
- **Render scale above 100% for a cleaner picture:** Render scale, under Advanced in the installer's Settings and
  switches and RENDER SCALE in the game's ADV DISPLAY SETTINGS, goes up to 150% and 200% (`RS_METAL_SCALE`): the
  game draws more pixels, for less shimmer on thin lines and fine textures. Where that is more than the screen has (a
  screen that isn't Retina, or with Full Retina resolution) each frame is scaled down to it (supersampling); on a
  Retina screen without Full Retina, 200% draws the screen's own pixels. Before, it went from 50% to 100%.
