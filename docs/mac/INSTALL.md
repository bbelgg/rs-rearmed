# Installing the Mac port

RS Re-ARMed turns the Steam Mac version of Rocksmith 2014 Remastered into a native app for Apple Silicon Macs, so it
needs no Rosetta. The installer builds the app on your Mac from your own copy of the game. What it builds contains
the game: keep it to yourself. Every detail, from each setting to building it by hand, is in
[the full install guide](details/INSTALL.md).

## Requirements

- A Mac with Apple Silicon (M1 or later) and macOS 12 Monterey or later.
- The Steam macOS version of **Rocksmith 2014 (Remastered)** on your Steam account. It doesn't need to be installed in
  Steam: the installer can have Steam download it. Steam must then be on the Mac, signed in with that account.
- A Real Tone cable, or another audio input the game accepts: an audio interface or the Mac's microphone.
- Apple's command line tools. If they are missing, the installer starts their install for you. You don't need
  Homebrew or Rosetta.
- An internet connection while the installer runs.
- Free space:
  - If the game isn't installed in Steam, about 7 GB for Steam's download, plus your DLC. The installer can put it
    on another disk.
  - RS Re-ARMed's copy of the game takes no extra space when the game is on an APFS disk, such as the startup disk.
    From any other disk, the copy needs about 6.5 GB plus your DLC on the startup disk.
  - The installer keeps 2 GB free for macOS, and checks the space before it starts.

More on each requirement: [Requirements](details/INSTALL.md#requirements).

## Install with the installer

### 1. Get the installer

Download `RS.Re-ARMed.Installer.app.zip` from the [latest release](https://github.com/bbelgg/rs-rearmed/releases/latest)
and double-click the zip. This unzips **RS Re-ARMed Installer**, which can stay in Downloads.

### 2. Open it

The installer isn't notarized, so macOS refuses to open it the first time.

1. Double-click **RS Re-ARMed Installer**, then close the message.
2. Open **System Settings**, then **Privacy & Security**.
3. Scroll down to the line about RS Re-ARMed Installer, click **Open Anyway** and confirm.

### 3. Click Build & Install

Leave **Game** on **Rocksmith 2014 for Mac** and click **Build & Install**.
The installer then:

1. checks Apple's command line tools, and installs them if they are missing.
2. finds the game in your Steam libraries, or has Steam download it and your DLC.
3. builds the app from the game on disk. The game isn't started or changed.
4. makes RS Re-ARMed's copy of the game files, and adds **RS Re-ARMed** to the Applications folder in your home
   folder.
5. with Metal, prepares the game's shaders, which takes a few minutes. **Skip** ends this early, and the game then
   prepares the rest as it plays.

The first install takes about 20 minutes on an M2. **Stop** ends the run. What is done is
kept, and the next **Build & Install** carries on from there.

Two choices you may want to change:

- **Renderer**: **Metal (recommended)** or **OpenGL**, the renderer of the original Mac game. Choose OpenGL if Metal
  keeps crashing, or for a mod that draws with OpenGL.
- **Game files**: only when the game is on another drive. **On the game's drive** takes no extra space, but the game
  then needs that drive connected. **On this Mac** makes a full copy, and the game plays without the drive.

Every choice in the window: [The steps](details/INSTALL.md#the-steps).

### 4. When it needs you

Whenever the installer needs something from you, a box above the log says what, with a button for it. Do what it
says and the installer carries on by itself.

| The box says | What to do |
|---|---|
| **Install Apple's command line tools** | In the window from macOS, click **Install**, then **Agree**. No window? Click **Open Apple's Installer**. |
| **Finish setting up Xcode** | In Xcode, click **Agree** for its license. When it asks to install components, click **Install** and type your Mac's password. |
| **Install Steam** | Click **Get Steam**, drag Steam to Applications, open it and sign in. |
| **Steam is starting** | Wait. Steam may update itself first. |
| **Sign in to Steam** | Sign in with the account that owns the game. If Steam is in Offline Mode, open the Steam menu and choose **Go Online…**. |
| **This Steam account doesn't have the Mac game** | If the account has Learn & Play, click **Stop** and choose **Learn & Play** under **Game**. Otherwise open the Steam menu, choose **Change Account…** and sign in with the account that owns the game. |
| **Steam is downloading the game**, **…your DLC**, **Steam is installing the game** | Nothing: leave Steam open. |
| **Steam lost its connection** | Check the Mac's internet connection. The installer goes on by itself. |
| **The download has stopped moving**, **Steam couldn't download the game** | Check your internet connection and that Steam is signed in, then click **Try Again**. |
| **One step in Steam, please** | Rare. In Steam's console, click in the box at the bottom, press ⌘V, then Return. |
| **Is macOS asking something?** | Look for a window from macOS, which may be behind another window, and answer it. |

The installer may also ask, in a window of its own:

| The window says | What to do |
|---|---|
| **The startup disk is short of space** | Free some space and click **Check Again**. A folder on another disk doesn't help: macOS needs this space on the startup disk. **Go On Anyway** starts the build, which can then stop with the disk full. |
| **Not enough space for the download** | Click **Choose Folder…** and pick a folder on another disk, such as an external drive. Or free some space and click **Check Again**. |

macOS asks some questions itself, in its own window:

| macOS asks | What to do |
|---|---|
| Whether the installer, Steam or RS Re-ARMed may access files on a removable volume | Click **Allow**. This comes up when the build folder, Steam's download or the game files are on another disk. |
| Whether the game may access the microphone, the first time it listens for your guitar | Click **Allow**, or you hear no guitar. |

If you clicked **Don't Allow**, turn it on in **System Settings**, **Privacy & Security**, under **Files & Folders**
or **Microphone**. Then click **Try Again** or start the game again. More: [What macOS will
ask](details/INSTALL.md#what-macos-will-ask).

### 5. Play

When the install is done, the box says so: click **Start the Game**. From then on, start **RS Re-ARMed** from the
Applications folder in your home folder, Launchpad or Spotlight. Always start the game this way: it sets the game up
to run offline.

At its first start the game copies in your Steam saves and plays on that copy. RS Re-ARMed never writes Steam's
saves, and progress made here isn't copied back.

## Playing

The game runs offline: no Steam, no Ubisoft login, no network. Return on the title screen goes straight to your
profiles.

Finder hides the Library folder. To open a folder such as `~/Library/Application Support/RS Re-ARMed`, choose
**Go → Go to Folder…** in Finder (Shift-Command-G) and paste the path.

- **An audio interface**: in the game, press Control at the main menu to open Path/Input. Choose DIRECT CONNECT,
  then Available Inputs, and pick the input whose bar moves as you play. Then run the game's calibration once.
  More: [Guitar input](details/INSTALL.md#guitar-input).
- **Custom songs**: put their Mac versions (`*_m.psarc`) in
  `~/Library/Application Support/RS Re-ARMed/game/dlc`. PC versions (`*_p.psarc`) don't load. To add a song while you
  play, put it there and press **ENUMERATE** in the main menu. More: [How the game finds
  DLC](details/INSTALL.md#how-the-game-finds-dlc).
- **New DLC, or a Steam update**: open the installer and click **Refresh Game Files**
  ([Game files](details/INSTALL.md#game-files)).
- **Full screen**: Shift-Command-F or Control-Command-F. A window can be resized to any shape, and the game fills it
  without stretching ([Window modes](details/INSTALL.md#window-modes)).
- **Keys**: where the game says DELETE (for example to skip the tuner), press **fn + Delete**
  ([Keys](details/INSTALL.md#keys)).
- **Less guitar delay**: in the game's Audio settings, set the audio engine setting to 1 and restart the game. Use 2
  if the sound crackles; the game's default is 4. Listen through headphones or an audio interface, not the
  Mac's speakers ([Audio latency](details/INSTALL.md#audio-latency)).
- **Two players**: open MULTIPLAYER. Choose Player 2's profile under PROFILE, and each player's input under INPUT. On
  the next page, leave players 3 and 4 at "-" ([Two players](details/INSTALL.md#two-players)).
- **The renderer**: if two starts with Metal in a row end in a crash or a force quit, the game switches to OpenGL by
  itself and tells you. Choose Metal in the installer to try it again ([Renderer](details/INSTALL.md#renderer)).

### Three and four players

Up to four players can play on one screen, in MULTIPLAYER's Play a Song and Nonstop Play. Each has their own highway,
input and tone. This is a beta and on by default. Few people have tried it yet, so please
[report](https://github.com/bbelgg/rs-rearmed/issues) what goes wrong.

1. Save a profile for each player first.
2. Open MULTIPLAYER. Choose Player 2's profile under PROFILE, and an input for players 1 and 2 under INPUT.
3. Press CONTINUE. On the second page, choose a profile and an input for players 3 and 4. "-" means nobody plays.
4. Choose Play a Song or Nonstop Play. The other modes are for two players. The tuner comes twice: for players 1 and 2,
   then for 3 and 4.

INPUT lists every input by name, and again as a microphone ("Mic: NAME"). It skips an input another player has. Use one
microphone at most, and headphones for everyone: a microphone also hears the other guitars and the speakers.

**To turn it off**, open **Settings and switches…** in the installer, set **Players** to **2 (off)**, click Save and
start the game again. MULTIPLAYER is then the game's own, and each player's input is the one in their profile.

The views of the highways, and what is saved: [Three and four players](details/INSTALL.md#three-and-four-players).

## Settings and switches

**Settings and switches…** in the installer (or ⌘,) sets the game's options. These are the built-in mods (custom
songs, skipping the intro screens and more), the number of players, the sound and the picture. The common ones come
first; the rest are under **Advanced**. A change takes effect the next time the game starts, with nothing to
reinstall. The app's name in the Dock and the menu is the exception: it changes at the next Build & Install.

In the game, **OPTIONS → ADV DISPLAY SETTINGS** has the picture settings too.

Change your mods' settings in the game: **MOD SETTINGS** on the same list, or Control+O (new in 1.25.0).

Each setting, and its switch for a terminal: [Settings and switches](details/INSTALL.md#settings-and-switches).

## Third-party mods

Mods are optional extras from other projects. They aren't part of RS Re-ARMed, and the game works without them.

1. Quit the game, open the installer and click **Third-party mods…**.
2. Click **Install** beside the one you want. **Read more on GitHub** opens its page.
3. Click **Open** to set it up. In Re-ARMed Mods, most mods are off until you turn them on.

If you have both games, the mod goes into both. When a mod has a new version, the installer offers it at
its next start. To take a mod out, click **Remove** beside it. It goes to the Trash, and its settings are kept.

A new version of RS Re-ARMed may not work with an old version of a mod. The game then starts without the mod and tells
you. Open the installer to update or remove it.

You can also put mods in `~/Library/Application Support/RS Re-ARMed/mods/` yourself. They load at every start and stay
through a reinstall.

## Update and uninstall

- **Update**: when a newer version is out, the installer offers it when it opens. Click **Update Now**, then
  **Build & Install** in the new installer, once for each game you installed. Your saves are kept. An installer from
  1.16.0 or earlier opens the release's page instead: download the new installer there.
- **Uninstall**:
  1. To keep your progress, back up `~/Library/Application Support/RS Re-ARMed/steam/`.
  2. Delete `~/Applications/RS Re-ARMed.app`.
  3. Delete `~/Library/Application Support/RS Re-ARMed`. **If you also have Learn & Play and want to keep it**, leave
     `learn-play` and `guitar-input.ini` in that folder, and delete the rest.
  4. If the game files were kept on the game's drive, delete the `RS Re-ARMed` folder at the top of that drive too. If
     Learn & Play's files are also kept there, delete only `game` in it.

  To remove Learn & Play too, follow [its own steps](../windows/INSTALL.md#update-and-uninstall) first.

  A game Steam downloaded for the installer stays in Steam's download folder:
  [where it is](details/INSTALL.md#update-and-uninstall).

## Known issues

- There are no online features: Ubisoft's services aren't available.
- Progress made in RS Re-ARMed isn't copied back to your Steam saves.
- Only the one Steam macOS build of the game is supported.
- The game lists 10 inputs at most. Two interfaces can fill the list, such as an 8-channel and a 2-channel one, and
  then the built-in microphone isn't listed. To list an interface once, give it a `Channel` in `guitar-input.ini`
  ([Guitar input](details/INSTALL.md#guitar-input)).
- A calibration stopped partway still counts as done. Run it to the end to set the level.
- Of two custom songs that share an arrangement ID or a song key, one may not be listed.
- With Metal, the first play of a song, venue or mode can stutter briefly in its first half-minute. Later plays are
  smooth.
- After a macOS update the game prepares its shaders again as it plays. Click **Build & Install** to have this done
  first.
- Mods that draw with OpenGL show nothing with Metal. Use a version of the mod that draws through RS Re-ARMed's
  overlay, or choose OpenGL.
- [Three and four players](#three-and-four-players) are a beta. Nonstop Play ignores the favourites and the tuning
  filter of players 3 and 4. If you give player 3 or 4 another profile, start the game again before you change
  anything in that profile, or the changes are lost.
- With rearmed-mods 0.22.0 or older, Custom Tunings and Default Tones stop working while **Players** is above 2. Update
  rearmed-mods, or set **Players** to **2 (off)**.
- 7-string charts need a Mac song archive (`*_m.psarc`). RS Re-ARMed can't convert a Windows one.

Causes, workarounds and the iPhone and iPad app's issues: [Known issues](details/INSTALL.md#known-issues).

## Troubleshooting

The game's logs are in `~/Library/Application Support/RS Re-ARMed/logs/`: `last-run.log` and `previous-run.log`.
The installer's are in `~/Library/Logs/RS Re-ARMed Installer/`, and **Show Log File** opens the last one.

| Problem | What to do |
|---|---|
| A step stands still | Look for a window from macOS behind the others, and answer it. |
| The installer says "Apple's command line tools are there but don't run" | Open Xcode once and accept its license. |
| `not enough free space for the game files` | Free the space it names, then click **Try Again**. What was copied is kept. |
| The game says it can't read its files | Allow RS Re-ARMed in **System Settings**, **Privacy & Security**, **Files & Folders**, then start it again. |
| No guitar sound | Check the game's INPUT setting, and that the game may use the microphone (**Privacy & Security**, **Microphone**). |
| Songs or profiles are missing after you switched Steam accounts | Click **Refresh Game Files**. |
| Rocksmith 1 DLC songs you own are missing | Open Steam and sign in with the account that owns them, then click **Refresh Game Files**. Steam can be closed afterwards. |
| The game now starts with OpenGL | Two starts with Metal in a row ended in a crash or a force quit. Choose Metal in the installer to try again. |
| The game crashes | Report it, as below. |

More messages, including those of a build by hand: [Troubleshooting](details/INSTALL.md#troubleshooting).

To report a problem, open an [issue](https://github.com/bbelgg/rs-rearmed/issues) and attach `last-run.log` and
`previous-run.log`.

## iPhone and iPad

An app for iPhone and iPad is experimental and not released. Each owner builds it from a clone, for their own device,
from their own copy of the game: [ios/README.md](../../ios/README.md) and
[iPhone and iPad](details/INSTALL.md#iphone-and-ipad).

## Build by hand

You can build and install from a clone of the repository instead of with the installer. The commands, and what each
step reads: [Build by hand](details/INSTALL.md#build-by-hand).
