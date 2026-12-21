# Installing the Windows port (Learn & Play)

Rocksmith 2014 **Learn & Play** is sold on Steam for Windows only. RS Re-ARMed builds that Windows game into a native
Mac app, on your Mac, from your own copy. RS Re-ARMed itself contains none of the game, and what it builds is yours
alone: don't share it. Every detail, from each setting to building it yourself, is in
[the full install guide](details/INSTALL.md).

## Requirements

- A Mac with Apple Silicon (M1 or later) and macOS 12 Monterey or later, with 8 GB of memory or more.
- Steam for Mac, signed in with an account that owns **Rocksmith 2014 Learn & Play**. The installer has Steam download
  the Windows game, so you don't install it yourself.
- A Real Tone cable, an audio interface, or another audio input the game accepts.
- Apple's command line tools. If they are missing, the installer starts their installation.
- Free space:
  - about 5.5 GB for Steam's download, plus about 16 MB for each DLC;
  - about 2 GB for the build;
  - about 6 GB plus your DLC for RS Re-ARMed's copy of the game. The copy takes no extra space when Steam's download
    is on an APFS disk, such as the Mac's own.

  The installer also keeps 2 GB of the startup disk free for macOS, and checks all of this before it starts.
- An internet connection while it builds.

You need no Windows PC, Rosetta or Homebrew. More on each requirement: [Requirements](details/INSTALL.md#requirements).

## Install with the installer

One installer builds both the Mac edition and this one.

### 1. Get the installer

Download `RS.Re-ARMed.Installer.app.zip` from the [Releases](https://github.com/bbelgg/rs-rearmed/releases) page and
open it. That unzips it.

### 2. Open it

The installer isn't notarized, so macOS refuses to open it the first time:

1. Double-click **RS Re-ARMed Installer**, then close the message.
2. Open **System Settings**, then **Privacy & Security**.
3. Scroll down to the line about RS Re-ARMed Installer, click **Open Anyway**, and confirm.

The installer can stay in your Downloads folder.

### 3. Click Build & Install

Choose **Learn & Play** under **Game** and click **Build & Install**. Leave the other choices as they are. The
installer then:

1. Checks Apple's tools and downloads RS Re-ARMed's source.
2. Has Steam download the Windows game and your DLC, with your account. Your Mac game and saves are not touched. The
   progress shows in the installer, not in Steam.
3. Copies the game files into RS Re-ARMed's own folder, and gets the Microsoft libraries the game needs.
4. Unpacks your copy of the game's code and builds it into a Mac app. This is the long part.
5. Installs **RS Re-ARMed Learn & Play** in `~/Applications`, then prepares the game's shaders.

The first install takes about 25 minutes on an M2. **Stop** ends a run, and Build & Install later goes on from where
it stopped.

The choices you may want:

- **Game files**: only when Steam's download is on another drive. **On the game's drive** takes no extra space, but the
  game needs that drive connected. **On this Mac** makes a full copy, so the game plays without the drive.
- **Windows game folder**: leave it empty. Choose a folder only for a game copied from elsewhere, such as a Windows PC.
- **Renderer** has no effect on Learn & Play: it always uses Metal.

### 4. When it needs you

The box above the log says what to do, with a button for it. The installer goes on by itself once it's done.

| The box says | What to do |
|---|---|
| **Install Steam** | Click Get Steam, install it and open it. |
| **Steam is starting** | Wait. Steam may update itself first. |
| **Sign in to Steam** | Sign in, in Steam's window, with the account that owns Learn & Play. |
| **This Steam account doesn't have the game** | In Steam's menu, choose **Change Account…** and sign in with the account that owns it. The download then starts by itself. |
| **Steam lost its connection**, **The download has stopped moving** or **Steam couldn't download the game** | Check the Mac's internet connection. The download goes on by itself, or click **Try Again**. |
| **One step in Steam, please** | Steam's console is open, and the command is copied. Click in the box at the bottom of the console, press ⌘V, then Return. |
| **The startup disk is short of space** | Free some space and click **Check Again**. A folder on another disk doesn't help: macOS needs this space on the startup disk. |
| **Not enough space for the download** | Click **Choose Folder…** and pick a folder on another disk, such as an external drive. Or free some space and click **Check Again**. |

macOS asks some things itself. Its windows can hide behind others, so if a step stands still, look for one:

| macOS asks | What to do |
|---|---|
| Install the command line developer tools? | Click **Install**, then **Agree**. |
| Xcode's license, then "install additional required components" | Click **Agree**, then **Install**, and type your Mac's password. |
| The installer, Steam or the game would like to access files on a removable volume | Click **Allow**. |
| The game would like to access the microphone, the first time it listens for your guitar | Click **Allow**, or you won't hear your guitar. |

If you clicked no by mistake: [What macOS will ask](details/INSTALL.md#what-macos-will-ask).

### 5. Play

When the run ends, click **Start the Game**. Later, start **RS Re-ARMed Learn & Play** from `~/Applications`, Launchpad
or Spotlight.

At its first start, the game copies your Steam saves for Learn & Play, if this Mac has any. From then on it uses its
own copy, and never writes to your Steam saves.

## Playing

- **Offline**: the game runs with no Steam client, Ubisoft login or network.
- **The title screen**: press Return to go straight to the profiles.
- **An audio interface**: choose DIRECT CONNECT for the game's input. Each channel of your interface is listed. Play,
  and pick the one whose bar moves. Then run the game's calibration once. More:
  [Guitar input](details/INSTALL.md#guitar-input).
- **Custom songs**: use the PC version, ending in `_p.psarc`. Put them in
  `~/Library/Application Support/RS Re-ARMed/learn-play/game/dlc`. The installer names this folder at the end of each
  install. In the Finder, choose **Go > Go to Folder…** and paste the path. To add a song while you play, put it there
  and choose **ENUMERATE** in the main menu. More: [How the game finds DLC](details/INSTALL.md#how-the-game-finds-dlc).
- **New DLC**: click **Refresh Game Files** in the installer. It has Steam download what you bought since.
- **Full screen or a window**: from the main menu, Space (Tools) > OPTIONS > VISUAL SETTINGS > Windowed Mode. The
  change applies at once. In a window, drag the edges to resize. More: [Window modes](details/INSTALL.md#window-modes).
- **Keys**: each Mac key works as the Windows key in the same place. For DELETE, as in Skip Tuner, press
  **fn + Delete**. More: [Keys](details/INSTALL.md#keys).
- **Less guitar delay**: in the game's Audio settings, set the audio engine setting to 1, then restart the game. Use 2
  if the sound crackles. Listen through headphones or an audio interface, not the Mac's speakers. More:
  [Audio latency](details/INSTALL.md#audio-latency).
- **Two players**: each player sets their input in their own profile before you start Multiplayer. More:
  [Two players](details/INSTALL.md#two-players).

## Settings and switches

The installer's **Settings and switches…** button turns the built-in fixes on or off, and sets the picture, sound
and other options. Choose **Learn & Play** under **Game** first. A change applies the next time the game starts.

Some picture settings are also in the game, under OPTIONS > ADV DISPLAY SETTINGS. Sharpening, anti-aliasing, texture
filtering and colour change at once there. The rest change at the next start.

What each switch does: [Settings and switches](details/INSTALL.md#settings-and-switches).

## Update and uninstall

**Update**: open the installer. When a newer release is out, it offers it: click **Update Now**. Then choose Learn &
Play and click **Build & Install**. Your saves are kept, and the game files are refreshed.

**Uninstall**:

1. To keep your progress, back up `~/Library/Application Support/RS Re-ARMed/learn-play/steam/`.
2. Delete `~/Applications/RS Re-ARMed Learn & Play.app`.
3. Delete `~/Library/Application Support/RS Re-ARMed/learn-play`.
4. If the game files were on another drive, delete `RS Re-ARMed/learn-play/game` at the top of that drive too.
5. To get Steam's download space back, delete the folder
   `~/Library/Application Support/Steam/Steam.AppBundle/Steam/Contents/MacOS/steamapps/content/app_221680`, or the one
   you chose for the download.

`guitar-input.ini` in `~/Library/Application Support/RS Re-ARMed` stays, as the Mac edition uses it too. More:
[Update and uninstall](details/INSTALL.md#update-and-uninstall).

## Known issues

- There are no online features, and your progress isn't copied back to your Steam saves.
- Only one build of the Windows game is supported: the one the installer has Steam download.
- This edition has had far less testing than the Mac edition. The Workshop, apart from the Tone Designer, and the DLC
  preview haven't been tried.
- Custom songs must be the PC version (`_p.psarc`). A collection of Mac versions doesn't load.
- The game lists at most 10 inputs.
- A calibration stopped partway still counts. Run it to the end.
- Inputs can't be chosen on the Multiplayer screen.
- If two custom songs share an arrangement ID or song key, only one is listed. Seen with the Mac game; not yet checked
  in Learn & Play.
- It uses more CPU and memory than the Mac edition.
- Two crashes have each been seen once.
- The first time you play a Guitarcade game, and maybe some venues, the picture can stall for a moment.
- After a macOS update, the game stutters until its shaders are compiled again. Click **Build & Install** again to do
  it before you play.
- rearmed-mods runs here as on the Mac. Some other mods may not load, or may work only in part:
  [what a mod can't do](details/INSTALL.md#known-issues).

Causes and more on each: [Known issues](details/INSTALL.md#known-issues).

## Troubleshooting

The game's logs are in `~/Library/Application Support/RS Re-ARMed/learn-play/logs/`. The installer's are in
`~/Library/Logs/RS Re-ARMed Installer/`. The game's own alerts say what to do.

| Problem | What to do |
|---|---|
| A Ubisoft login screen shows | Press Esc (Cancel). Never type an email or password there. |
| `the Xcode command line tools are missing` | The installer starts their installation. Or run `xcode-select --install` in Terminal, then try again. |
| "Apple's command line tools are there but don't run" | You have Xcode, and its license isn't accepted yet. Open Xcode once and accept it. |
| `a different build of the game` | Steam served another build than the one RS Re-ARMed is made for. The message names both. Open an issue with the installer's log. |
| `Steam's download folder is …, on a drive that isn't connected` | Connect the drive, or choose another folder. |
| `could not install the Python packages` | Check the internet connection and click **Build & Install** again. |
| `Steam isn't signed in, so no DLC was downloaded` | Quit Steam, open it again and sign in with the account that owns the game. Then click **Refresh Game Files**. |
| Songs or profiles missing after switching Steam accounts | Click **Refresh Game Files**. The game then plays as the account that owns Learn & Play. |
| Songs of the first Rocksmith's DLC are missing | Open Steam, signed in to the account that owns them. Then click **Refresh Game Files**. |
| The game starts in the wrong mode or size | Set **Window mode** in Settings and switches, or change Windowed Mode in the game. |
| No guitar sound | Check the game's input setting (Real Tone cable, microphone or DIRECT CONNECT). Check that macOS allowed the microphone. |
| The game crashes | Open an [issue on GitHub](https://github.com/bbelgg/rs-rearmed/issues) with `last-run.log` and `previous-run.log`. |

Every message, and the switches that log more: [Troubleshooting](details/INSTALL.md#troubleshooting).

## iPhone and iPad

An app for iPhone and iPad is experimental and not released. Each owner builds it from a clone of the repository, for
their own device: [ios/README.md](../../ios/README.md) and [iPhone and iPad](details/INSTALL.md#iphone-and-ipad).
It loads no mods.

## Build by hand

From a clone of the repository, `tools/play-native/learn-play.sh` does the installer's steps in Terminal. A clone has
no seed, so unless you have one, it needs a one-time capture from a Windows PC ([CAPTURE.md](CAPTURE.md)). The steps
and every variable: [Install from a clone](details/INSTALL.md#install-from-a-clone).
