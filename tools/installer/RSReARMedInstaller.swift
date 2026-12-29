// RS Re-ARMed Installer — a native macOS app that builds and installs the game
// following the steps in docs/mac/details/INSTALL.md, with a progress bar and live log.
//
// Build:  tools/installer/build.sh
// Requires macOS 12+, Apple Silicon.
//
// When run from inside the repository it builds in place. When run standalone
// (e.g. a binary GitHub release) it downloads the source of its release into a build folder the user
// can choose (default ~/Library/Caches/rs-rearmed-build), builds there, and
// optionally cleans up afterwards.

import AppKit
import CryptoKit

let repoWebURL = "https://github.com/bbelgg/rs-rearmed"
// RS_SOURCE_URL: another archive (a test of the standalone path before the release is published).
func sourceArchiveURL(_ tag: String) -> String {
    ProcessInfo.processInfo.environment["RS_SOURCE_URL"] ?? "\(repoWebURL)/archive/refs/tags/\(tag).tar.gz"
}
// What the source this installer was built from adds up to: every file's SHA-256 and every link's target, by
// path. tools/installer/build.sh runs this same line (it reads it from here) over `git archive HEAD` and
// builds the result in as rsSourceDigest; downloadSource runs it over what it downloaded.
let sourceDigestCommand = #"export LC_ALL=C; { find . -type l -exec sh -c 'printf "%s -> %s\n" "$1" "$(readlink "$1")"' _ {} \; | sort; find . -type f -print0 | sort -z | xargs -0 shasum -a 256; } | shasum -a 256 | cut -d' ' -f1"#
// The newest release, asked at every start. RS_UPDATE_URL: another answer to that question (a test of the update
// before a release is published); the installer it names is checked against updatePublicKey all the same.
let releasesURL = "https://api.github.com/repos/bbelgg/rs-rearmed/releases/latest"
// A release's installer and its signature, by their names on the Releases page (tools/release/package.sh).
let updateZipName = "RS.Re-ARMed.Installer.app.zip"
let updateSigName = updateZipName + ".sig"
let installerBundleID = "io.github.bbelgg.rs-rearmed.installer"  // build.sh's CFBundleIdentifier
// Whose signature a newer installer has to carry before this one replaces itself with it: the public half of the
// maintainer's key (tools/release/sign.swift), in one line, which tools/installer/test_update.sh replaces in the
// copy it builds.
let updatePublicKey = "PquA+2nIGSvLrGRK4l8NFAaYxfXMTSZ6nUdvVJdJQgc="
// No spaces: the recompiler's build scripts pass lists of paths as space-separated strings.
let buildFolderName = "rs-rearmed-build"
let oldBuildFolderName = "RS Re-ARMed Build"  // 1.0.0-1.0.2; a saved path ending in it gets the new name
let defaultBuildBase = NSHomeDirectory() + "/Library/Caches/" + buildFolderName
let buildBaseDefaultsKey = "BuildFolder"
let launcherApp = NSHomeDirectory() + "/Applications/RS Re-ARMed.app"  // made by tools/play-native/install.sh
let nativeHome = NSHomeDirectory() + "/Library/Application Support/RS Re-ARMed"  // install.sh's folder
// The renderer (install.sh's RS_RENDERER, written to <nativeHome>/renderer): "metal" or "opengl".
let rendererDefaultsKey = "Renderer"
let rendererChoices: [(title: String, value: String)] = [("Metal (recommended)", "metal"), ("OpenGL", "opengl")]
let logsDir = NSHomeDirectory() + "/Library/Logs/RS Re-ARMed Installer"  // kept when build files are deleted
// The game to build from: the Mac game, or the Windows game, Learn & Play, for Macs without the Mac game
// (win-x86/install/lp_install.py gets the game and its DLLs, builds and installs the app).
let gameDefaultsKey = "Game"
let gameMac = "Rocksmith 2014 for Mac"
let gameLP = "Rocksmith 2014 Learn & Play"
let gameChoices: [(title: String, value: String)] = [
    (gameMac, "mac"), ("Learn & Play (the Windows game)", "learnplay")]
// Standard library Python and macOS's own tools only (no venv, no Rosetta).
let lpInstall = "python3 -I win-x86/install/lp_install.py"
let gameFilesTool = "python3 -I tools/play-native/gamefiles.py"
// The offline unpacker's seed (win-x86/unpack): in the release's app bundle, never in git (build.sh).
func bundledSeed() -> [String: String] {
    guard let path = Bundle.main.path(forResource: "seed", ofType: "bin") else { return [:] }
    return ["LP_SEED": path]
}
// RS_XCODE_SELECT: a stand-in, to test the walk through Apple's installer.
let xcodeSelect = ProcessInfo.processInfo.environment["RS_XCODE_SELECT"] ?? "/usr/bin/xcode-select"
let xcodeBuild = ProcessInfo.processInfo.environment["RS_XCODEBUILD"] ?? "/usr/bin/xcodebuild"
// What a macOS privacy answer looks like from here: a file that can't be used, with the reason macOS gives.
let deniedByMacOS = "Operation not permitted"
// The path in a line that says so: Python's "[Errno 1] Operation not permitted: 'PATH'", or a command's
// "cp: PATH: Operation not permitted" (the shell's own "/…/install.sh: line 12: PATH: …" too: the part just before
// the reason). "" for such a line without one, nil for any other line.
func refusedPath(_ line: Substring) -> String? {
    guard let at = line.range(of: deniedByMacOS) else { return nil }
    let after = line[at.upperBound...]
    if after.hasPrefix(": "), let quote = after.dropFirst(2).first, quote == "'" || quote == "\"" {
        let rest = after.dropFirst(3)
        if let end = rest.firstIndex(of: quote) { return String(rest[..<end]) }
    }
    let before = line[..<at.lowerBound]
    guard before.hasSuffix(": ") else { return "" }
    let head = before.dropLast(2)
    let last = head.range(of: ": ", options: .backwards).map { head[$0.upperBound...] } ?? head
    return last.hasPrefix("/") ? String(last) : ""
}
// What to do about it. Files & Folders lists only the apps macOS has asked, and has no + button: an app it never
// asked goes under Full Disk Access, which covers every folder and drive once the app is opened again. A path in an
// app's bundle can be App Management's too, which keeps apps from changing other apps.
// In a folder no privacy setting covers (the install's own, Steam's, the build's, Applications) it is the file's own:
// locked (the Finder's Locked; a clone of a locked file was locked too) or another user's.
func deniedHelp(_ path: String, again: String) -> String {
    let what = path.isEmpty ? "that folder" : (path as NSString).abbreviatingWithTildeInPath
    let inApp = path.contains(".app/") || path.hasSuffix(".app") || path.contains("/Contents/MacOS/")
    let home = NSHomeDirectory()
    let unguarded = [nativeHome, home + "/Library/Application Support/Steam", home + "/Library/Caches",
                     home + "/Applications"].contains { path.hasPrefix($0 + "/") }
    if unguarded && !inApp {
        return "macOS did not let the installer change \(what). No privacy setting covers that folder, so Full Disk "
            + "Access does not help: the file is locked (in the Finder, File > Get Info, Locked) or belongs to another "
            + "user. Unlock it, then click Try Again."
    }
    return "macOS is not letting the installer use \(what). In System Settings, open Privacy & Security, then "
        + "Files & Folders, turn on the folder or Removable Volumes for RS Re-ARMed Installer, and click Try Again. "
        + "If the installer is not in that list, add it under Full Disk Access with the + button instead, then quit "
        + "the installer, open it again and click \(again)."
        + (inApp ? " That is inside an app: if it stops there again, add RS Re-ARMed Installer under App Management "
            + "too, in the same place." : "")
}
// Seconds without any output before the box says macOS may be waiting for an answer.
let quietAfter = 120.0
let steamBundleID = "com.valvesoftware.steam"
let steamDownloadPage = "https://store.steampowered.com/about/"
let lpDLLDir = "build/win-x86/dlls"  // in the source folder
let lpImage = "build/win-x86/image/Rocksmith2014.exe"  // the code image (lp_image.py), in the source folder
let lpWork = "build/win-x86/lp"  // lp_install.py build's folder; its translated libraries stay as a cache
let lpApp = NSHomeDirectory() + "/Applications/RS Re-ARMed Learn & Play.app"  // lp_install.py app-install
let lpHome = nativeHome + "/learn-play"  // lp_install.py app-install's folder (settings, saves, game files)
// Each edition's own copy of the game files (tools/play-native/gamefiles.py), which the game reads instead of
// Steam's folders; "Refresh Game Files" syncs it again. The copy's tool is installed next to it.
func gameCopy(_ game: String) -> String { (game == "learnplay" ? lpHome : nativeHome) + "/game" }
func gameCopyTool(_ game: String) -> String { (game == "learnplay" ? lpHome : nativeHome) + "/gamefiles.py" }
// The built-in mods switched off (Settings and switches…), which the edition's launcher reads at every start.
func settingsFile(_ game: String) -> String { (game == "learnplay" ? lpHome : nativeHome) + "/settings.env" }
func gameCopyExists(_ game: String) -> Bool {
    (FileManager.default.fileExists(atPath: gameCopy(game) + "/.rearmed/source.json") || gameCopyElsewhere(game) != nil)
        && FileManager.default.fileExists(atPath: gameCopyTool(game))
}
// A game on another drive: the copy is on that drive too and gameCopy is a link to it (gamefiles.py).
func gameCopyElsewhere(_ game: String) -> String? {
    guard let t = try? FileManager.default.destinationOfSymbolicLink(atPath: gameCopy(game)) else { return nil }
    return t.hasPrefix("/") ? t : ((gameCopy(game) as NSString).deletingLastPathComponent as NSString).appendingPathComponent(t)
}
// The name of that drive when it is not connected (the link leads nowhere), else nil.
func gameCopyDriveMissing(_ game: String) -> String? {
    guard let t = gameCopyElsewhere(game), !FileManager.default.fileExists(atPath: t), t.hasPrefix("/Volumes/")
    else { return nil }
    let name = String(t.dropFirst("/Volumes/".count).split(separator: "/").first ?? "")
    let mounted = (try? URL(fileURLWithPath: "/Volumes/" + name).resourceValues(forKeys: [.isVolumeKey]))?.isVolume ?? false
    return name.isEmpty || mounted ? nil : name
}
// For the messages: where the copy is when it is on another drive.
func gameCopyElsewhereNote(_ game: String) -> String {
    guard let t = gameCopyElsewhere(game) else { return "" }
    return " The game files themselves are on the drive with the game, in \(t) (the folder above leads there): " +
        "to uninstall, delete that folder too."
}
// For the log's last lines: where the player's own songs go, the copy's dlc folder. It is always there, a
// refresh never removes a song put in it (gamefiles.py), and the game reads it at each start and on ENUMERATE.
// install.sh and learn-play.sh end with the same words.
func customSongsNote(_ game: String) -> String {
    let dlc = ((gameCopy(game) + "/dlc") as NSString).abbreviatingWithTildeInPath
    let kind = game == "learnplay" ? "PC archives (*_p.psarc)" : "Mac archives (*_m.psarc)"
    return "Custom songs (CDLC): put them in \(dlc), as \(kind). The game has them at its next start, or at once "
        + "with ENUMERATE in its main menu."
}

// Where the copy is kept when the game is on another drive (gamefiles.py's RS_GAME_COPY_DIR): on that drive as
// clones, or on this Mac as a real copy. An install or a refresh moves a copy that is in the other place.
let gameCopyPlaceEnv = "RS_GAME_COPY_DIR"
let gameCopyPlaces: [(title: String, value: String)] = [
    ("On the game's drive (no extra space)", "drive"),
    ("On this Mac (plays without that drive)", "home")]
let gameCopyPlaceDefaultsKey = "gameCopyPlace"
// A folder of the user's own choosing there (launchctl setenv): the installer leaves it alone.
func gameCopyPlaceFixed() -> Bool {
    let v = (ProcessInfo.processInfo.environment[gameCopyPlaceEnv] ?? "").trimmingCharacters(in: .whitespaces).lowercased()
    return !v.isEmpty && !gameCopyPlaces.contains(where: { $0.value == v })
}
// Where the edition's copy is now, else what was chosen last time, else the game's drive.
func gameCopyPlaceNow(_ game: String) -> String {
    if gameCopyElsewhere(game) != nil { return "drive" }
    if FileManager.default.fileExists(atPath: gameCopy(game) + "/.rearmed/source.json") { return "home" }
    let saved = UserDefaults.standard.string(forKey: gameCopyPlaceDefaultsKey)
    return gameCopyPlaces.contains(where: { $0.value == saved }) ? saved! : "drive"
}

// What macOS asks the game, for the last window of the install: both editions the same.
func macOSQuestions(_ game: String) -> String {
    let drive = gameCopyElsewhere(game) == nil ? "" : "The game files are on another drive, so macOS asks too whether "
        + "the game may use that disk: click Allow, or the game can't start. "
    return drive + "When the game first listens for your guitar, macOS asks for microphone access: click Allow, or "
        + "there is no guitar sound. Clicked Don't Allow? Turn it on in System Settings, Privacy & Security, under "
        + "Microphone or Files & Folders."
}

// A word for bash, quoted.
func shq(_ s: String) -> String { "'" + s.replacingOccurrences(of: "'", with: "'\\''") + "'" }

// MARK: - Progress lines

// "progress F LABEL" lines on a command's stdout (build-m4.sh, warm-shaders.sh): F is the fraction
// of the current step. Parsed apart from the UI, so `--parse-progress FILE` can check it.
struct ProgressLine {
    let fraction: Double
    let label: String

    static func parse(_ line: Substring) -> ProgressLine? {
        let parts = line.split(separator: " ", maxSplits: 2)
        guard parts.count == 3, parts[0] == "progress", let f = Double(parts[1]) else { return nil }
        return ProgressLine(fraction: min(max(f, 0), 1), label: String(parts[2]))
    }

    // The log line: "→ Linking the app…", "→ Preparing shaders… 120 of 3880".
    var logText: String { label.contains(where: { $0.isNumber }) ? "→ \(label)" : "→ \(label)…" }

    // What the step label shows: the label without the step's own title ("Preparing shaders… 120
    // of 3880" in the step "Preparing shaders" -> "120 of 3880").
    func detail(inStep title: String) -> String {
        let prefix = title + "… "
        return label.hasPrefix(prefix) ? String(label.dropFirst(prefix.count)) : label
    }
}

// Which progress lines go to the log: a new label, and for a counting label ("… 120 of 3880") also
// every further tenth of the step, rather than every count.
struct ProgressLog {
    private var lastKey = ""
    private var lastTenth = -1

    mutating func shouldLog(_ p: ProgressLine) -> Bool {
        let key = String(p.label.filter { !$0.isNumber })
        let tenth = Int(p.fraction * 10)
        if key != lastKey {
            lastKey = key
            lastTenth = tenth
            return true
        }
        if key != p.label && tenth > lastTenth {
            lastTenth = tenth
            return true
        }
        return false
    }

    mutating func reset() { self = ProgressLog() }
}

// `RS Re-ARMed Installer --parse-progress FILE [STEP]`: feeds FILE (a command's captured output) through
// the parsing above and prints what the step label and the log would show; exit 1 if the fractions go
// backwards or do not end at 1. A check of the step's parsing without the UI, e.g. on the output of
// tools/play-native/warm-shaders.sh.
func parseProgressFile(_ path: String, step: String) -> Int32 {
    guard let text = try? String(contentsOfFile: path, encoding: .utf8) else {
        print("parse-progress: cannot read \(path)")
        return 2
    }
    var log = ProgressLog()
    var last = -1.0, lines = 0, logged = 0, backwards = 0, detail = ""
    for line in text.split(separator: "\n") {
        guard let p = ProgressLine.parse(line) else { continue }
        lines += 1
        if p.fraction < last { backwards += 1 }
        last = p.fraction
        detail = p.detail(inStep: step)
        if log.shouldLog(p) {
            logged += 1
            print("log: \(p.logText)")
        }
    }
    print("parse-progress: \(lines) progress lines, \(logged) logged, last \(last), last label shown: \(detail)")
    let ok = lines > 0 && backwards == 0 && last == 1.0
    print(ok ? "parse-progress: ok" : "parse-progress: FAILED (\(backwards) steps backwards, last fraction \(last))")
    return ok ? 0 : 1
}

// MARK: - Build runner

@MainActor
final class BuildRunner {
    var currentStep = 0
    var totalSteps = 0
    var stepTitle = ""
    var progress: Double = 0
    // Within the current step: what a command reports with "progress F LABEL" lines (build-m4.sh),
    // and when the step started, so a long step visibly moves.
    var stepFraction: Double = 0
    var stepDetail = ""
    var stepStart = Date()
    var progressLog = ProgressLog()
    // The shader warm-up step compiled everything (the first Metal start is quick then).
    var shadersReady = false
    var isRunning = false
    var isFinished = false
    var failure: Error?
    var failed = false
    var log = ""

    var repoRoot = ""
    var gameDir = ""
    var buildBase = defaultBuildBase  // standalone only: holds the source, its build/ and the logs
    var embeddedInRepo = false
    var cleanupAfterInstall = false
    var renderer = "metal"  // rendererChoices' value
    var game = "mac"        // gameChoices' value
    var gameCopyPlace = ""  // gameCopyPlaces' value for the run's commands; empty: the environment's own
    var refreshOnly = false // the run only refreshes the game's own copy of the game files (Refresh Game Files)
    // What the user has to do now, in the box above the log: "guide" lines of lp_install.py and gamefiles.py,
    // the same words in both editions and in a terminal, or the installer's own. Empty code: nothing.
    var guideCode = ""
    var guideTitle = ""
    var guideText = ""
    var guideSeen = 0  // counts new messages, so the window can ask for attention once each
    var lastActivity = Date()  // a command's last output: long silence may mean macOS is asking something
    var stopRequested = false
    var lastError = ""  // the last "error: ..." line of a command: what the failure alert says
    var refused: String?  // the step's last path macOS refused (refusedPath), "" if its line named none
    var notes: [String] = []  // "note: ..." lines of a command: said again when the run is done
    var lpStopped = ""  // Learn & Play: why the run stopped before the build (no code image yet), "" if it did not
    var lpUnpinned = false  // Learn & Play: the code image is a capture's, which can differ from the pin
    var lpGameFolder = ""  // the Windows game folder lp_install.py found
    var macGameFrom = ""   // where gamefiles.py mac-game found the Mac game: folder, library or download
    var logFileURL: URL?
    // The command shell() is running, so Skip and Quit can stop it (with what it started).
    var currentProcess: Process?
    var lastOutput = ""  // of the last shell(), also when it failed
    var shadersSkipped = false

    private var logFileHandle: FileHandle?

    // Stops the running command and every process it started (warm-shaders.sh runs the game's
    // executable, which would otherwise keep running after the installer quits).
    func stopCurrentCommand() {
        guard let p = currentProcess, p.isRunning else { return }
        terminateTree(p.processIdentifier)
    }

    func appendLog(_ text: String) {
        let line = text.hasSuffix("\n") ? text : text + "\n"
        log += line
        guard let data = line.data(using: .utf8) else { return }
        if let handle = logFileHandle {
            handle.write(data)
        } else if !isRunning, let url = logFileURL, let handle = try? FileHandle(forWritingTo: url) {
            // after the run: where everything is and how to uninstall are the kept log's last lines too
            handle.seekToEndOfFile()
            handle.write(data)
            try? handle.close()
        }
    }

    func setGuide(_ code: String, _ title: String, _ text: String) {
        if code != guideCode { guideSeen += 1 }
        guideCode = code
        guideTitle = title
        guideText = text
        if !code.isEmpty { appendLog("→ \(title)") }
    }

    // A command's output: "progress F LABEL" lines move the bar within the step and set the step
    // label (ProgressLog picks the ones that go to the log), "guide" lines fill the box above the log, the
    // rest is logged as is.
    func appendOutput(_ text: String) {
        lastActivity = Date()
        if guideCode == "quiet" { setGuide("", "", "") }
        var rest: [Substring] = []
        for line in text.split(separator: "\n", omittingEmptySubsequences: false) {
            if line.hasPrefix("note: ") {
                notes.append(String(line.dropFirst("note: ".count)))
                rest.append(line)
            } else if line.hasPrefix("guide\t") {
                let f = line.split(separator: "\t", maxSplits: 3).map(String.init)
                if f.count == 4 { setGuide(f[1], f[2], f[3]) } else { setGuide("", "", "") }
            } else if let p = ProgressLine.parse(line) {
                stepFraction = p.fraction
                progress = (Double(currentStep - 1) + stepFraction) / Double(max(totalSteps, 1))
                stepDetail = p.detail(inStep: stepTitle)
                if progressLog.shouldLog(p) {
                    rest.append(Substring(p.logText))
                }
            } else {
                if line.hasPrefix("error: ") {
                    let text = line.dropFirst("error: ".count)
                    lastError = text.prefix(1).uppercased() + text.dropFirst()
                }
                if let path = refusedPath(line) { refused = path }
                rest.append(line)
            }
        }
        if !rest.isEmpty { appendLog(rest.joined(separator: "\n")) }
    }

    func openLogFile() {
        // ~/Library/Logs: outside the build folder, so the log survives "Delete build files" and shows in Console.
        let dir = URL(fileURLWithPath: logsDir)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let formatter = DateFormatter()
        formatter.dateFormat = "yyyy-MM-dd_HHmmss"
        let name = "install-\(formatter.string(from: Date())).log"
        let url = dir.appendingPathComponent(name)
        FileManager.default.createFile(atPath: url.path, contents: nil)
        logFileHandle = try? FileHandle(forWritingTo: url)
        logFileURL = url
        appendLog("RS Re-ARMed Installer v\(rsVersion) — \(Date())")
        appendLog("Repository: \(repoRoot.isEmpty ? "(will download)" : repoRoot)")
        if !embeddedInRepo { appendLog("Build folder: \(buildBase)") }
        appendLog("Game: \(gameChoices.first(where: { $0.value == game })?.title ?? game)")
        appendLog("Game directory: \(!gameDir.isEmpty ? gameDir : game == "learnplay" ? "(Steam's download folder)" : "(Steam's library, else Steam's download folder)")")
        appendLog("Embedded in repo: \(embeddedInRepo)")
        appendLog("Log file: \(url.path)\n")
    }

    func closeLogFile() {
        try? logFileHandle?.close()
        logFileHandle = nil
    }

    // The run ended at the player's word: Stop, or Cancel in one of its questions.
    var stoppedByUser: Bool {
        if stopRequested || failure is CancellationError { return true }
        if case InstallerError.userCancelled? = failure as? InstallerError { return true }
        return false
    }

    @discardableResult
    func shell(_ command: String, workDir: String? = nil, env: [String: String]? = nil) async throws -> String {
        appendLog("$ \(command)")
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/bash")
        process.arguments = ["-c", command]
        process.currentDirectoryURL = URL(fileURLWithPath: workDir ?? repoRoot)

        var environment = ProcessInfo.processInfo.environment
        // macOS's own tools and the Xcode command line tools only (launchd's PATH, what an app opened from
        // the Finder gets), whatever else the user's shell has: CMake and Ninja come from the build's venv.
        environment["PATH"] = "/usr/bin:/bin:/usr/sbin:/sbin"
        if !gameCopyPlace.isEmpty { environment[gameCopyPlaceEnv] = gameCopyPlace }
        if let env = env {
            for (k, v) in env { environment[k] = v }
        }
        process.environment = environment

        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe

        let handle = pipe.fileHandleForReading
        var output = ""
        var pending = Data()  // bytes after the last newline: a read can end mid-line or mid-character

        let runner = self
        // Complete lines only (all of it when `flush`), decoded leniently. Only the reader below calls it.
        let take: (Data, Bool) -> String? = { data, flush in
            pending.append(data)
            let end = flush ? pending.endIndex : pending.lastIndex(of: UInt8(ascii: "\n")).map { $0 + 1 }
            guard let end = end, end > pending.startIndex else { return nil }
            let str = String(decoding: pending[pending.startIndex..<end], as: UTF8.self)
            pending = Data(pending[end...])
            output += str
            return str
        }

        try process.run()
        currentProcess = process
        defer { currentProcess = nil }

        // One reader, to the end of the output: nothing can arrive after the result is returned.
        let status: Int32 = await withCheckedContinuation { (cont: CheckedContinuation<Int32, Never>) in
            DispatchQueue.global().async {
                while true {
                    let data = handle.availableData
                    guard !data.isEmpty else { break }
                    if let str = take(data, false) {
                        DispatchQueue.main.async { runner.appendOutput(str.hasSuffix("\n") ? String(str.dropLast()) : str) }
                    }
                }
                if let str = take(Data(), true), !str.isEmpty {
                    DispatchQueue.main.async { runner.appendOutput(str.hasSuffix("\n") ? String(str.dropLast()) : str) }
                }
                process.waitUntilExit()
                DispatchQueue.main.async { cont.resume(returning: process.terminationStatus) }
            }
        }

        lastOutput = output
        if status != 0 {
            throw InstallerError.commandFailed(command, status)
        }
        return output
    }

    // A command's exit status (its output is logged as with shell()).
    func status(_ command: String, env: [String: String]? = nil) async -> Int32 {
        await capture(command, env: env).status
    }

    // A command's exit status and what it printed.
    func capture(_ command: String, env: [String: String]? = nil) async -> (status: Int32, text: String) {
        lastOutput = ""
        do {
            let out = try await shell(command, env: env)
            return (0, out.trimmingCharacters(in: .whitespacesAndNewlines))
        } catch InstallerError.commandFailed(_, let code) {
            return (code, lastOutput.trimmingCharacters(in: .whitespacesAndNewlines))
        } catch {
            return (-1, error.localizedDescription)
        }
    }

    // A command's exit status, not logged: for checks made every few seconds.
    func quietly(_ path: String, _ args: [String]) async -> Bool {
        await withCheckedContinuation { (cont: CheckedContinuation<Bool, Never>) in
            DispatchQueue.global().async {
                let p = Process()
                p.executableURL = URL(fileURLWithPath: path)
                p.arguments = args
                p.standardOutput = FileHandle.nullDevice
                p.standardError = FileHandle.nullDevice
                guard (try? p.run()) != nil else { return cont.resume(returning: false) }
                p.waitUntilExit()
                cont.resume(returning: p.terminationStatus == 0)
            }
        }
    }

    // The guide's Try Again: lp_install.py game-download or gamefiles.py mac-game starts over (SIGUSR1). Started with
    // exec, so this is its own process.
    func tryAgain() {
        if let p = currentProcess, p.isRunning { kill(p.processIdentifier, SIGUSR1) }
    }

    // The guide's Stop: the step that waits for the user ends, and the run with it.
    func stop() {
        stopRequested = true
        stopCurrentCommand()
    }

    func checkStopped() throws {
        if stopRequested { throw InstallerError.userCancelled }
    }

    func run() async {
        isRunning = true
        isFinished = false
        failed = false
        failure = nil
        log = ""
        stopRequested = false
        lastError = ""
        refused = nil
        notes = []
        setGuide("", "", "")
        openLogFile()

        // Apple's tools first, before anything runs that needs them: everything else waits behind their questions.
        var steps: [(String, (BuildRunner) async throws -> Void)] = [("Checking Apple's tools", Steps.ensureXcodeTools)]

        if refreshOnly {
            steps.append(("Copying the game files", Steps.refreshGameFiles))
        } else if !embeddedInRepo {
            steps.append(("Downloading source", Steps.downloadSource))
        }
        if refreshOnly {
            // nothing else
        } else if game == "learnplay" {
            // The game and its DLLs, the code image (from the seed, else a harvest), then the build and the app.
            // The step titles match the "progress" labels of lp_install.py.
            steps += [
                ("Checking prerequisites",       Steps.checkPrereqsWindows),
                ("Downloading the Windows game", Steps.windowsGame),
                ("Downloading your DLC",         Steps.windowsDLC),
                ("Copying the game files",       Steps.windowsCopy),
                ("Getting Microsoft libraries",  Steps.windowsLibraries),
                ("Code image",                   Steps.windowsCodeImage),
                ("Building the game",            Steps.windowsBuild),
                ("Installing",                   Steps.windowsInstall),
            ]
        } else {
            steps += [
                ("Checking prerequisites",       Steps.checkPrereqs),
                ("Finding the Mac game",         Steps.macGame),
                ("Downloading your DLC",         Steps.macDLC),
                ("Setting up Python environment", Steps.setupVenv),
                ("Decrypting the game",           Steps.obtainGameImage),
                ("Building shims",                Steps.buildShims),
                ("Building the app",              Steps.buildApp),
                ("Packaging",                     Steps.packageApp),
            ]
        }
        // The Metal shaders only for Metal: an OpenGL install needs none (after a later switch to Metal
        // the game compiles them as it uses them).
        if (renderer == "metal" || game == "learnplay") && !refreshOnly {
            steps.append(("Preparing shaders", Steps.prepareShaders))
        }
        if !embeddedInRepo && cleanupAfterInstall && game == "mac" && !refreshOnly {
            steps.append(("Cleaning up", Steps.cleanup))
        }

        totalSteps = steps.count
        currentStep = 0

        do {
            for (i, (title, action)) in steps.enumerated() {
                currentStep = i + 1
                stepTitle = title
                stepFraction = 0
                stepDetail = ""
                lastError = ""  // the reason a step gives is its own, not an earlier step's
                refused = nil
                progressLog.reset()
                stepStart = Date()
                progress = Double(i) / Double(steps.count)
                appendLog("\n══════════════════════════════════════════")
                appendLog("Step \(i + 1)/\(steps.count): \(title)")
                appendLog("══════════════════════════════════════════\n")
                try await action(self)
            }
            progress = 1.0
            stepTitle = "Done"
            isFinished = true
            appendLog(refreshOnly ? "\n✓ Game files refreshed." : "\n✓ Installation complete.")
        } catch {
            failed = true
            failure = stopRequested ? InstallerError.userCancelled : error
            appendLog(stoppedByUser ? "\nStopped." : "\n✗ FAILED: \(error.localizedDescription)")
        }

        setGuide("", "", "")
        isRunning = false
        closeLogFile()
    }
}

enum InstallerError: LocalizedError {
    case commandFailed(String, Int32)
    case missingPrerequisite(String)
    case userCancelled
    case fileNotFound(String)
    case downloadFailed(String)
    case unsupportedGame(String)
    case driveNotConnected(String)

    var errorDescription: String? {
        switch self {
        case .commandFailed(let cmd, let code):
            if cmd.contains("curl ") || cmd.contains("pip install") {
                return "A download failed. Check that this Mac is on the internet."
            }
            return "A build command stopped with status \(code): \(cmd)"
        case .missingPrerequisite(let what):
            return what
        case .userCancelled:
            return "Cancelled by user."
        case .fileNotFound(let path):
            return "File not found: \(path)"
        case .downloadFailed(let what):
            return "Download failed: \(what)"
        case .unsupportedGame(let what):
            return "Unsupported game: \(what)"
        case .driveNotConnected(let name):
            return "The drive with the game files (\(name)) isn't connected. Connect it and try again."
        }
    }
}

// MARK: - Build steps

@MainActor
enum Steps {

    static func downloadSource(_ r: BuildRunner) async throws {
        let srcDir = r.buildBase + "/rs-rearmed"
        let stamp = srcDir + "/.installer-version"
        let fm = FileManager.default
        try fm.createDirectory(atPath: r.buildBase, withIntermediateDirectories: true)

        // The installer builds the source of its own release, not whatever is on main.
        let tag = "v\(rsVersion)"
        if (try? String(contentsOfFile: stamp, encoding: .utf8))?
            .trimmingCharacters(in: .whitespacesAndNewlines) == tag,
           fm.fileExists(atPath: srcDir + "/CMakeLists.txt") {
            r.appendLog("Source of \(tag) already downloaded.")
            r.repoRoot = srcDir
            return
        }

        // Unpack next to the old source, then swap; build/ (venv, decrypted game image) carries over.
        let archive = r.buildBase + "/source.tar.gz"
        let newDir = r.buildBase + "/rs-rearmed.new"
        try? fm.removeItem(atPath: newDir)
        try fm.createDirectory(atPath: newDir, withIntermediateDirectories: true)
        r.appendLog("Downloading the source of \(tag)…")
        try await r.shell("curl -fsSL --retry 3 --retry-all-errors -o \(shq(archive)) \(shq(sourceArchiveURL(tag)))", workDir: r.buildBase)
        // GitHub can answer 200 with an HTML page (e.g. a release that is not public yet).
        do {
            try await r.shell("gzip -t \(shq(archive))", workDir: r.buildBase)
        } catch {
            throw InstallerError.downloadFailed(
                "no source archive of \(tag) at \(repoWebURL); is the \(tag) release published?")
        }
        try await r.shell("tar -xzf \(shq(archive)) -C \(shq(newDir)) --strip-components 1", workDir: r.buildBase)
        try? fm.removeItem(atPath: archive)
        guard fm.fileExists(atPath: newDir + "/CMakeLists.txt") else {
            throw InstallerError.fileNotFound("CMakeLists.txt in the downloaded source")
        }
        // The scripts in it are run next, so it has to be the source this installer was made from, file for
        // file: a tag can be moved, and an archive can be whole and still be something else.
        if rsSourceDigest.isEmpty {
            r.appendLog("This installer was built without its source's digest: the download is not checked.")
        } else {
            let got = try await r.shell(sourceDigestCommand, workDir: newDir)
                .trimmingCharacters(in: .whitespacesAndNewlines)
            guard got == rsSourceDigest else {
                try? fm.removeItem(atPath: newDir)
                throw InstallerError.downloadFailed(
                    "the source of \(tag) at \(repoWebURL) is not the source this installer was made from "
                    + "(\(got.prefix(12)), not \(rsSourceDigest.prefix(12))). Nothing of it was run. "
                    + "Download the installer again from \(repoWebURL)/releases")
            }
            r.appendLog("The source is the one this installer was made from (\(got.prefix(12))).")
        }

        if fm.fileExists(atPath: srcDir + "/build") {
            try fm.moveItem(atPath: srcDir + "/build", toPath: newDir + "/build")
        }
        if fm.fileExists(atPath: srcDir) {
            try fm.removeItem(atPath: srcDir)
        }
        try fm.moveItem(atPath: newDir, toPath: srcDir)
        try (tag + "\n").write(toFile: stamp, atomically: true, encoding: .utf8)

        r.repoRoot = srcDir
        r.appendLog("Using source at \(srcDir)")
    }

    // Apple's command line tools (clang and the python3 everything here runs): macOS's own installer does it, so
    // the user only clicks Install in its window, and the installer goes on when they are there. Both editions.
    static func ensureXcodeTools(_ r: BuildRunner) async throws {
        if !(await r.quietly(xcodeSelect, ["-p"])) {
            r.appendLog("Asking macOS to install the Xcode command line tools…")
            _ = await r.quietly(xcodeSelect, ["--install"])
            r.setGuide("xcode", "Install Apple's command line tools",
                       "RS Re-ARMed needs Apple's free command line tools to build the game. A window from macOS has "
                       + "opened (it may be behind this one): click Install, then Agree. It takes a few minutes, and "
                       + "the installer goes on by itself. No window? Click Open Apple's Installer.")
            while !(await r.quietly(xcodeSelect, ["-p"])) {
                try r.checkStopped()
                try await Task.sleep(nanoseconds: 3_000_000_000)
            }
            r.setGuide("", "", "")
        }
        r.appendLog("  ✓ Xcode CLI tools")
        try await finishXcode(r)
    }

    // With Xcode itself selected, every clang and python3 goes through it, and an Xcode that has not been set
    // up (a new one, or just updated) stops them with macOS's question for an administrator's password, behind
    // whatever is on the screen. So it is asked here, up front, with words for it.
    static func finishXcode(_ r: BuildRunner) async throws {
        let dir = (try? await r.shell("\(shq(xcodeSelect)) -p"))?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        guard let app = dir.range(of: ".app/") else { return }  // the command line tools alone: nothing to set up
        func ready() async -> Bool {
            let license = await r.quietly(xcodeBuild, ["-license", "check"])
            let components = await r.quietly(xcodeBuild, ["-checkFirstLaunchStatus"])
            return license && components
        }
        if await ready() { return }
        r.appendLog("Xcode isn't set up yet: opening it.")
        NSWorkspace.shared.open(URL(fileURLWithPath: String(dir[..<app.upperBound])))
        r.setGuide("xcode-setup", "Finish setting up Xcode",
                   "Xcode is on this Mac and the build goes through it, but it hasn't installed its own components "
                   + "yet. Xcode is opening: if it shows a license, click Agree; when it asks to install components, "
                   + "click Install and type your Mac's password. The password goes to macOS, not to this installer. "
                   + "When that is done, you can quit Xcode: the installer goes on by itself.")
        while !(await ready()) {
            try r.checkStopped()
            try await Task.sleep(nanoseconds: 3_000_000_000)
        }
        r.setGuide("", "", "")
    }

    // The tools that are there must also run: a full Xcode whose license nobody accepted makes every clang
    // fail.
    static func checkTools(_ r: BuildRunner) async throws {
        guard await r.status("clang --version >/dev/null && python3 --version") == 0 else {
            throw InstallerError.missingPrerequisite(
                "Apple's command line tools are there but don't run. If you have Xcode, open it once and accept "
                + "its license, then click Build & Install.")
        }
    }

    static func checkPrereqs(_ r: BuildRunner) async throws {
        let arch = try await r.shell("uname -m")
        guard arch.trimmingCharacters(in: .whitespacesAndNewlines) == "arm64" else {
            throw InstallerError.missingPrerequisite("Apple Silicon Mac required")
        }
        r.appendLog("  ✓ Apple Silicon")
        // CMake and Ninja are not prerequisites: setupVenv installs them into the build's venv with pip.
        try await checkTools(r)
        try await askForStartupRoom(r)  // the same recompiler, the same memory
    }

    // The Mac game (gamefiles.py mac-game): the folder chosen; else the game installed in a Steam library; else
    // Steam's download of the Mac depot, got as Learn & Play's Windows game is, with nothing to paste: Steam is
    // opened and given the download command, and the box above the log says what the user has to do, if anything.
    static func macGame(_ r: BuildRunner) async throws {
        func found(_ out: String) throws {
            for line in out.split(separator: "\n") {
                if line.hasPrefix("game-folder ") { r.gameDir = String(line.dropFirst("game-folder ".count)) }
                if line.hasPrefix("game-from ") { r.macGameFrom = String(line.dropFirst("game-from ".count)) }
            }
            guard FileManager.default.fileExists(atPath: r.gameDir + "/Rocksmith2014.app") else {
                throw InstallerError.fileNotFound("Rocksmith2014.app not found in \(r.gameDir)")
            }
            r.appendLog("  ✓ Game found at \(r.gameDir)")
        }
        r.macGameFrom = ""
        let folder = r.gameDir.isEmpty ? "" : " --folder \(shq(r.gameDir))"
        let look = await r.capture("\(gameFilesTool) mac-game --locate\(folder)")
        switch look.status {
        case 0:
            return try found(look.text)
        case 2:
            throw InstallerError.unsupportedGame(
                "Steam's folder holds a different build of the Mac game from the one RS Re-ARMed is made for "
                + "(the log says which), so it can't be used.")
        default:
            if !r.gameDir.isEmpty { throw InstallerError.fileNotFound("Rocksmith2014.app in \(r.gameDir)") }
        }

        r.appendLog("The Mac game is not installed in Steam: Steam downloads it, without installing it.")
        while true {
            try await askForRoom(r, mac: true)
            let run = await r.capture("exec \(gameFilesTool) --progress-lines mac-game")
            try r.checkStopped()
            switch run.status {
            case 0: return try found(run.text)
            case 2:
                throw InstallerError.unsupportedGame(
                    "Steam downloaded a different build of the Mac game from the one RS Re-ARMed is made for "
                    + "(the log says which), so it can't be used.")
            case 4: continue  // no room after all: a Steam update can drop the link to another disk
            default: throw InstallerError.downloadFailed("the Mac game: \(r.lastError)")
            }
        }
    }

    // A game from Steam's download has no DLC with it (Steam installs DLC only for a game in its library): every
    // DLC the signed-in account owns is downloaded as Learn & Play's is (gamefiles.py dlc-fetch), and the copy
    // takes the Mac archives. Never stops the install. A game installed in Steam, or a folder the user gave, has
    // its own dlc folder.
    static func macDLC(_ r: BuildRunner) async throws {
        guard r.macGameFrom == "download" else {
            r.appendLog("The game's own dlc folder has its DLC: nothing to download.")
            return
        }
        _ = await r.status("exec \(gameFilesTool) --progress-lines dlc-fetch --edition mac "
            + shq(nativeHome + "/dlc-fetched.json"))
        try r.checkStopped()
    }

    // The Mac build's venv: requirements.txt, with the CMake and Ninja the shims and the game code are
    // built with. Learn & Play's build has a list of its own: Capstone, and Unicorn and pefile for the unpacker.
    static func setupVenv(_ r: BuildRunner) async throws { try await setupVenv(r, packages: "-r requirements.txt") }
    static func setupVenvWindows(_ r: BuildRunner) async throws { try await setupVenv(r, packages: "-r win-x86/install/requirements.txt") }

    static func setupVenv(_ r: BuildRunner, packages: String) async throws {
        let venvPy = r.repoRoot + "/build/venv/bin/python"

        if FileManager.default.fileExists(atPath: venvPy) {
            r.appendLog("Virtual environment already exists, updating…")
        } else {
            try await r.shell("python3 -m venv build/venv")
        }
        // On a drive without extended attributes (exFAT, FAT) macOS writes a "._" file next to every file it
        // creates, and Python reads ._distutils-precedence.pth as a .pth file and fails to start.
        let removeAppleDouble = "find build/venv -name '._*' -delete"
        try await r.shell(removeAppleDouble)
        try await r.shell("build/venv/bin/pip install \(packages)")
        try await r.shell(removeAppleDouble)
        if packages == "-r requirements.txt" {
            try await r.shell("build/venv/bin/cmake --version && build/venv/bin/ninja --version")
        }
    }

    // The recompiler's input, from the Steam binary on disk: nothing runs, and no Steam, Rosetta or account is
    // involved (tools/steamless/decrypt.py checks it against the pin).
    static func obtainGameImage(_ r: BuildRunner) async throws {
        // Every run, as it takes seconds: an image kept from an earlier version may not be this version's.
        try await r.shell("python3 -I tools/steamless/decrypt.py --game \(shq(r.gameDir))")
    }

    static func buildShims(_ r: BuildRunner) async throws {
        // The venv's CMake and Ninja (setupVenv); CMake looks for ninja on PATH, so name it. RS_GNU_STDCXX=OFF: not
        // the iOS app's GNU C++ runtime and its tests, which the app built here doesn't link.
        r.appendLog("Configuring CMake…")
        try await r.shell("build/venv/bin/cmake -S . -B build -G Ninja -DCMAKE_MAKE_PROGRAM=\"$PWD/build/venv/bin/ninja\" -DRS_GNU_STDCXX=OFF")

        r.appendLog("Building shims (Bink/FFmpeg, Cg, OpenGL, game libraries)…")
        try await r.shell("build/venv/bin/cmake --build build")

        r.appendLog("Building Steam shim…")
        try await r.shell("make -C shims/steam")

        r.appendLog("Building network guard…")
        try await r.shell("tools/ws8/netguard/build.sh")
    }

    static func buildApp(_ r: BuildRunner) async throws {
        let rcPy = r.repoRoot + "/build/venv/bin/python"
        let rcImage = r.repoRoot + "/build/steamless/Rocksmith2014_x64_decrypted"

        let env = [
            "RC_PY": rcPy,
            "RC_IMAGE": rcImage,
            "RS_GAME_DIR": r.gameDir,
        ]

        r.appendLog("Recompiling game to ARM64 — this will take a while…")
        try await r.shell("tools/ws7/recomp/app/build-m4.sh build/m4", env: env)
    }

    static func packageApp(_ r: BuildRunner) async throws {
        let builtApp = r.repoRoot + "/build/m4/app/Rocksmith2014.app"
        guard FileManager.default.fileExists(atPath: builtApp + "/Contents/MacOS/Rocksmith2014") else {
            throw InstallerError.fileNotFound(builtApp)
        }

        // install.sh refuses to run while any Rocksmith2014 process is up: ask to quit it rather than fail at the
        // last step.
        while (try? await r.shell("pgrep -x Rocksmith2014")) != nil {
            let choice = showAlert(
                title: "Quit Rocksmith 2014",
                message: """
                    The app is built. Quit Rocksmith 2014 so the installer can install it, then click Continue.
                    """,
                buttons: ["Continue", "Cancel"]
            )
            if choice == "Cancel" { throw InstallerError.userCancelled }
        }

        // The same install as a manual build: the game goes into ~/Library/Application Support/RS Re-ARMed/game
        // with the install's own copy of the game files (clones on the same volume; the game finds its files next
        // to its .app) and ~/Applications/RS Re-ARMed.app is the launcher.
        // The shader warm-up is a step of its own (prepareShaders).
        try await r.shell("tools/play-native/install.sh \(shq(builtApp))",
                          env: ["RS_GAME_DIR": r.gameDir, "RS_WARM_SHADERS": "0", "RS_RENDERER": r.renderer,
                                "RS_DLC_FETCH": "0"])  // (the DLC has had its own step, macDLC)
        guard FileManager.default.fileExists(atPath: launcherApp + "/Contents/MacOS/launch") else {
            throw InstallerError.fileNotFound(launcherApp)
        }

        r.appendLog("\n══════════════════════════════════════════")
        r.appendLog("Installed: \(launcherApp)")
        r.appendLog("Game, its own copy of the game files (game/) and saves: ~/Library/Application Support/RS Re-ARMed/")
        r.appendLog("Renderer: \(r.renderer == "metal" ? "Metal" : "OpenGL") (the file \"renderer\" there; "
            + "write metal or opengl into it to switch)")
        r.appendLog("To uninstall, delete both (keep the folder learn-play in there if you have Learn & Play).")
        r.appendLog("══════════════════════════════════════════")
    }

    // The installed game compiles its Metal shaders once (warm-shaders.sh runs its executable with
    // --warm-shaders: no window), so it does not have to as it plays; "progress" lines
    // with "Preparing shaders… N of M" move the bar. Never fails the install: without it the game
    // compiles them as it uses them.
    static func prepareShaders(_ r: BuildRunner) async throws {
        guard r.lpStopped.isEmpty else { return }
        let lp = r.game == "learnplay"
        let later = "the game compiles them while it plays."
        r.appendLog(lp
            ? "Compiling the game's Metal shaders, so its first play doesn't stall on them. "
                + "The first time this takes under a minute; after an update usually seconds."
            : "Compiling the game's Metal shaders, so its first play doesn't stall on them. "
                + "The first time this takes a few minutes; after an update usually seconds.")
        r.shadersSkipped = false
        r.shadersReady = false  // Build Again: not what the run before found
        do {
            let out = try await r.shell("tools/play-native/warm-shaders.sh"
                + (r.game == "learnplay" ? " \(shq(lpApp))" : ""))
            r.shadersReady = out.contains("shader libraries ready")
        } catch {
            // Skipped (Skip stops it) or failed: not a failed install.
            r.appendLog(r.shadersSkipped
                ? "Shader preparation skipped: \(later)"
                : "Shader preparation stopped (\(error.localizedDescription)); \(later)")
        }
    }

    static func cleanup(_ r: BuildRunner) async throws {
        let srcDir = r.buildBase + "/rs-rearmed"
        r.appendLog("Removing build files at \(srcDir)…")
        try? FileManager.default.removeItem(atPath: srcDir)
        r.appendLog("Done. Freed disk space from the downloaded source and build artifacts.")
    }

    // MARK: Learn & Play (the Windows game)

    // Natively on Apple Silicon with what macOS ships: no Rosetta, no Homebrew, no steamcmd.
    static func checkPrereqsWindows(_ r: BuildRunner) async throws {
        let arch = try await r.shell("uname -m")
        guard arch.trimmingCharacters(in: .whitespacesAndNewlines) == "arm64" else {
            throw InstallerError.missingPrerequisite("Apple Silicon Mac required")
        }
        r.appendLog("  ✓ Apple Silicon")
        try await checkTools(r)
        guard FileManager.default.fileExists(atPath: r.repoRoot + "/win-x86/install/lp_install.py") else {
            throw InstallerError.fileNotFound("win-x86/install/lp_install.py: this version has no Learn & Play support")
        }
        try await askForStartupRoom(r)
    }

    // The startup disk holds swap whatever folder the build uses: asked up front, not half an hour in, when
    // macOS runs out of it. Only freeing space helps; the estimate is an estimate, so Go On Anyway is there.
    static func askForStartupRoom(_ r: BuildRunner) async throws {
        while true {
            let check = await r.capture("\(lpInstall) startup-space \(lpWork)")
            if check.status == 0 { return }
            let choice = showAlert(
                title: "The startup disk is short of space",
                message: """
                    \(check.text)

                    Free some space and click Check Again, or the build can stop with the disk full. A folder on \
                    another disk doesn't help with this: macOS uses the startup disk for it.
                    """,
                buttons: ["Check Again", "Go On Anyway", "Cancel"]
            )
            if choice == "Cancel" { throw InstallerError.userCancelled }
            if choice == "Go On Anyway" { return }
        }
    }

    // Room for Steam's download, or a folder on another disk. Steam puts the whole game on the startup disk at
    // once; checked before every download, since a Steam update can undo a redirection.
    static func askForRoom(_ r: BuildRunner, mac: Bool = false) async throws {
        var note = ""
        while true {
            let check = await r.capture(mac ? "\(gameFilesTool) mac-game-space"
                                            : "\(lpInstall) game-space --with-build \(lpWork)")
            if check.status == 0 { return }
            let choice = showAlert(
                title: "Not enough space for the download",
                message: """
                    Steam downloads the \(mac ? "Mac game (about 7 GB)" : "Windows game (about 6 GB)") at once\
                    \(mac ? "." : ", and it needs room for the build too.")
                    \(check.text).

                    Choose a folder on another disk, such as an external drive, and Steam downloads it there \
                    instead (if macOS asks whether Steam may use that disk, click Allow). Or free some space \
                    and click Check Again.\(note)
                    """,
                buttons: ["Choose Folder…", "Check Again", "Cancel"]
            )
            if choice == "Cancel" { throw InstallerError.userCancelled }
            note = ""
            guard choice == "Choose Folder…" else { continue }
            let panel = NSOpenPanel()
            panel.canChooseFiles = false
            panel.canChooseDirectories = true
            panel.canCreateDirectories = true
            panel.directoryURL = URL(fileURLWithPath: "/Volumes")
            panel.message = "Choose a folder for Steam's download of the \(mac ? "Mac" : "Windows") game"
            if panel.runModal() == .OK, let url = panel.url {
                let moved = await r.capture(mac ? "\(gameFilesTool) mac-game-redirect \(shq(url.path))"
                                                : "\(lpInstall) game-redirect \(shq(url.path))")
                if moved.status != 0 { note = "\n\nThat folder didn't work: \(moved.text)" }
            }
        }
    }

    // The game from Steam, with nothing to paste: lp_install.py game-download opens Steam and gives the running
    // Steam the download command, says what the user has to do, if anything, in the box above the log, and goes
    // on by itself. A folder the user picked (e.g. copied from a Windows PC) is only checked.
    static func windowsGame(_ r: BuildRunner) async throws {
        let folder = r.gameDir.isEmpty ? "" : " " + shq(r.gameDir)
        switch await r.status("\(lpInstall) game-locate\(folder)") {
        case 0:
            return
        case 2:
            throw InstallerError.unsupportedGame(
                "Steam's folder holds a different build of the Windows game from the one RS Re-ARMed is made for "
                + "(the log says which), so it can't be used.")
        default:
            if !r.gameDir.isEmpty { throw InstallerError.fileNotFound("Rocksmith2014.exe in \(r.gameDir)") }
        }

        while true {
            try await askForRoom(r)
            r.appendLog("Your Mac game and saves are not touched.")
            let status = await r.status("exec \(lpInstall) --progress-lines game-download")
            try r.checkStopped()
            switch status {
            case 0: return
            case 2:
                throw InstallerError.unsupportedGame(
                    "Steam downloaded a different build of the Windows game from the one RS Re-ARMed is made for "
                    + "(the log says which), so it can't be used.")
            case 4: continue  // no room after all: a Steam update can drop the link to another disk
            default: throw InstallerError.downloadFailed("the Windows game: \(r.lastError)")
            }
        }
    }

    // Every DLC the signed-in Steam account owns, one after another, the same way as the game (gamefiles.py
    // dlc-fetch). Never stops the install: what could not be fetched is said at the end, and Refresh Game Files
    // tries again. A game folder the user gave comes without Steam.
    static func windowsDLC(_ r: BuildRunner) async throws {
        guard r.gameDir.isEmpty else { return }
        _ = await r.status("exec \(gameFilesTool) --progress-lines dlc-fetch \(shq(lpHome + "/dlc-fetched.json"))")
        try r.checkStopped()
    }

    // The app's own copy of the game files (lp_install.py game-copy: the game and the PC DLC archives of the Mac
    // game's dlc folder; clones on the same volume, else a real copy with progress), which the app then reads.
    static func windowsCopy(_ r: BuildRunner) async throws {
        let folder = r.gameDir.isEmpty ? "" : " " + shq(r.gameDir)
        let found = try await r.shell("\(lpInstall) game-locate --path-only\(folder)")
            .trimmingCharacters(in: .whitespacesAndNewlines)
        try await r.shell("\(lpInstall) --progress-lines game-copy \(shq(found))")
        r.lpGameFolder = gameCopy("learnplay")
    }

    // Refresh Game Files: the edition's copy synced with the folders it was made from (new DLC, a Steam update),
    // with the copy's own tool (installed next to it, so the build folder is not needed).
    static func refreshGameFiles(_ r: BuildRunner) async throws {
        let tool = gameCopyTool(r.game)
        guard FileManager.default.fileExists(atPath: tool) else { throw InstallerError.fileNotFound(tool) }
        if let drive = gameCopyDriveMissing(r.game) {
            r.appendLog("\(gameCopy(r.game)) leads to the drive \(drive), which isn't connected.")
            throw InstallerError.driveNotConnected(drive)
        }
        if r.game == "learnplay" {  // new DLC from Steam first, as the install gets it
            _ = await r.status("exec python3 -I \(shq(tool)) --progress-lines dlc-fetch --wait 30 "
                + shq(lpHome + "/dlc-fetched.json"))
            try r.checkStopped()
        } else {  // the same for a Mac game from Steam's download (one installed in Steam: nothing, says the tool)
            _ = await r.status("exec python3 -I \(shq(tool)) --progress-lines dlc-fetch --wait 30 "
                + "--copy \(shq(gameCopy("mac"))) \(shq(nativeHome + "/dlc-fetched.json"))")
            try r.checkStopped()
        }
        r.appendLog("Syncing \(gameCopy(r.game)) with the game folder it was copied from. Only new and changed "
            + "files are copied; your settings and saves are not touched.")
        try await r.shell("python3 -I \(shq(tool)) --progress-lines refresh \(shq(gameCopy(r.game)))",
                          workDir: NSHomeDirectory())
        // The copy's tool of an install from before the choice keeps the copy where it is.
        if r.gameCopyPlace == "home", gameCopyElsewhere(r.game) != nil {
            r.appendLog("The game files are still on the other drive: this install is from before they could be "
                + "moved. Click Build & Install to move them.")
        }
    }

    // msvcr100, msvcp100, d3dx9_42 and D3DCompiler_42: from Steam's Common Redistributables, else from
    // Microsoft's redistributables (the only download outside Steam), each checked by SHA-256.
    static func windowsLibraries(_ r: BuildRunner) async throws {
        try await r.shell("\(lpInstall) --progress-lines redist \(lpDLLDir)")
    }

    // The code image: kept from an earlier run when it is the pinned one; else with nothing from the user, the exe
    // unpacked offline with the seed the release's app bundle has; else (a build of the repository without one) an
    // earlier capture's, or one from a harvest folder (harvester v2, run once on a Windows PC), and without that the
    // run stops here (lpStopped), as learn-play.sh does.
    static func windowsCodeImage(_ r: BuildRunner) async throws {
        r.lpStopped = ""
        r.lpUnpinned = false
        let earlier = FileManager.default.fileExists(atPath: r.repoRoot + "/" + lpImage)
        if earlier, await r.status("\(lpInstall) image-check \(lpImage)") == 0 {
            r.appendLog("Code image from an earlier run: \(lpImage)")
            return
        }
        if await r.status("\(lpInstall) seed-check", env: bundledSeed()) == 0 {
            try await setupVenvWindows(r)
            try await r.shell("\(lpInstall) --progress-lines game-image \(shq(gameCopy("learnplay"))) \(lpImage) "
                + "--py build/venv/bin/python --report build/win-x86/image/report.txt", env: bundledSeed())
            return
        }
        if earlier {
            r.appendLog("Code image from an earlier capture: \(lpImage)")
            r.lpUnpinned = true
            return
        }
        let choice = showAlert(
            title: "The game's code from a Windows PC",
            message: """
                The Windows game and the libraries it needs are ready. Its code has to be captured once from \
                the game running on a Windows PC with the harvester (win-x86/harvest: a prebuilt exe and a \
                one-click script, nothing to install; `lp_install.py harvest-export DIR` makes the folder \
                to copy there).

                If you have the harvest folder it makes, choose it and the installer builds and installs the \
                game (about half an hour).
                """,
            buttons: ["Choose Harvest Folder…", "Stop Here"]
        )
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.message = "Choose the harvest folder (harvester v2)"
        guard choice == "Choose Harvest Folder…", panel.runModal() == .OK, let url = panel.url else {
            r.lpStopped = "no harvest folder was chosen"
            r.appendLog("Stopped before the code image: \(r.lpStopped).")
            return
        }
        try await setupVenvWindows(r)  // lp_image.py and the translator need capstone
        try await r.shell("mkdir -p build/win-x86/image && build/venv/bin/python win-x86/image/lp_image.py "
            + "\(shq(url.path)) \(lpImage) --report build/win-x86/image/report.txt")
        r.lpUnpinned = true
    }

    // Translate, compile and link (lp_install.py build: resumable, each translation keyed by its inputs).
    static func windowsBuild(_ r: BuildRunner) async throws {
        guard r.lpStopped.isEmpty else { return }
        if !FileManager.default.fileExists(atPath: r.repoRoot + "/build/venv/bin/python") { try await setupVenvWindows(r) }
        if r.lpGameFolder.isEmpty { r.lpGameFolder = gameCopy("learnplay") }  // the copy (windowsCopy)
        r.appendLog(try await r.shell("\(lpInstall) build-estimate"))
        try await r.shell("\(lpInstall) --progress-lines build \(lpWork) --image \(lpImage)"
            + "\(r.lpUnpinned ? " --unpinned" : "") --dlls \(lpDLLDir) "
            + "--game \(shq(r.lpGameFolder)) --py build/venv/bin/python")
    }

    // The app in ~/Applications and its folder for settings and saves; the build's intermediates are deleted
    // (the translated libraries stay, so a rebuild after an update is quick).
    static func windowsInstall(_ r: BuildRunner) async throws {
        guard r.lpStopped.isEmpty else { return }
        if r.lpGameFolder.isEmpty { r.lpGameFolder = gameCopy("learnplay") }
        try await r.shell("\(lpInstall) app-install \(lpWork) --game \(shq(r.lpGameFolder))")
        _ = await r.status("\(lpInstall) build-clean \(lpWork)")  // the app is installed: not worth failing over
    }
}

// MARK: - Process helpers

// SIGTERM to pid and all its descendants, children first.
func terminateTree(_ pid: pid_t) {
    let pgrep = Process()
    pgrep.executableURL = URL(fileURLWithPath: "/usr/bin/pgrep")
    pgrep.arguments = ["-P", String(pid)]
    let pipe = Pipe()
    pgrep.standardOutput = pipe
    pgrep.standardError = FileHandle.nullDevice
    if (try? pgrep.run()) != nil {
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        pgrep.waitUntilExit()
        for line in String(decoding: data, as: UTF8.self).split(separator: "\n") {
            if let child = pid_t(line.trimmingCharacters(in: .whitespaces)) { terminateTree(child) }
        }
    }
    kill(pid, SIGTERM)
}

// MARK: - Alert helper

@MainActor
func showAlert(title: String, message: String, buttons: [String]) -> String {
    let alert = NSAlert()
    alert.messageText = title
    alert.informativeText = message
    alert.alertStyle = .informational
    for b in buttons { alert.addButton(withTitle: b) }
    let response = alert.runModal()
    let idx = response.rawValue - NSApplication.ModalResponse.alertFirstButtonReturn.rawValue
    return idx >= 0 && idx < buttons.count ? buttons[idx] : buttons.last!
}

// MARK: - Repo detection

func detectRepoRoot() -> String? {
    // Walk up from the executable.
    var dir = (CommandLine.arguments[0] as NSString).deletingLastPathComponent
    for _ in 0..<10 {
        if FileManager.default.fileExists(atPath: dir + "/CMakeLists.txt") &&
           FileManager.default.fileExists(atPath: dir + "/tools/play-native/install.sh") {
            return dir
        }
        dir = (dir as NSString).deletingLastPathComponent
    }
    // Fallback: cwd.
    let cwd = FileManager.default.currentDirectoryPath
    if FileManager.default.fileExists(atPath: cwd + "/CMakeLists.txt") &&
       FileManager.default.fileExists(atPath: cwd + "/tools/play-native/install.sh") {
        return cwd
    }
    return nil
}

// MARK: - AppKit UI

@MainActor
class InstallerWindow: NSWindow {
    let runner = BuildRunner()
    let repoDetected: String?

    let gameDirField = NSTextField()
    let browseButton = NSButton(title: "Browse…", target: nil, action: nil)
    let buildDirField = NSTextField()
    let buildBrowseButton = NSButton(title: "Browse…", target: nil, action: nil)
    let startButton = NSButton(title: "Build & Install", target: nil, action: nil)
    let progressBar = NSProgressIndicator()
    let stepLabel = NSTextField(labelWithString: "Ready")
    let progressLabel = NSTextField(labelWithString: "")
    let logView = NSTextView()
    var shownLog = ""   // what logView has of the runner's log (updateUI)
    // What the user has to do now, between the progress and the log (runner.guideCode).
    let guideBox = NSBox()
    let guideTitle = NSTextField(labelWithString: "")
    let guideText = NSTextField(wrappingLabelWithString: "")
    let guideAction = NSButton(title: "", target: nil, action: nil)
    let guideStop = NSButton(title: "Stop", target: nil, action: nil)
    var guideClosed: NSLayoutConstraint!
    var guideOpen: [NSLayoutConstraint] = []
    var startAtEdge: NSLayoutConstraint!
    var startBesideClose: NSLayoutConstraint!
    var guideShown = 0
    let showLogButton = NSButton(title: "Show Log File", target: nil, action: nil)
    let closeButton = NSButton(title: "Close", target: nil, action: nil)
    let updateButton = NSButton(title: "", target: nil, action: nil)
    var update: Update?
    var selfUpdating = false  // while this copy replaces itself: no build starts, and the app stays
    // How the last run ended, in the box above the log until the next one starts: what the alerts said before,
    // in the window, with what to do next as its buttons and Close beside Build Again.
    struct RunResult {
        var good: Bool
        var title: String
        var text: String
        var primary = ""    // the box's buttons ("" : none)
        var secondary = ""
        var reveal = ""     // what Show in Finder shows
    }
    var result: RunResult?
    let refreshButton = NSButton(title: "Refresh Game Files", target: nil, action: nil)
    let cleanupCheck = NSButton(checkboxWithTitle: "Delete build files after install (saves ~5 GB)", target: nil, action: nil)
    let rendererPopup = NSPopUpButton(frame: .zero, pullsDown: false)
    let gameCopyPlacePopup = NSPopUpButton(frame: .zero, pullsDown: false)
    let modsButton = NSButton(title: "Settings and switches…", target: nil, action: nil)
    var modsSheet: OptionsSheet?  // while it is shown
    let thirdPartyButton = NSButton(title: "Third-party mods…", target: nil, action: nil)
    var thirdPartySheet: ThirdPartyModsSheet?  // while it is shown
    let gamePopup = NSPopUpButton(frame: .zero, pullsDown: false)
    let gameDirLabel = NSTextField(labelWithString: "Rocksmith 2014 game folder:")
    var macGameDir = ""  // the Mac game folder field, kept while Learn & Play is chosen
    var lpGameDir = ""   // the Windows game folder field (empty: Steam's download folder)

    var selectedGame: String { gameChoices[max(0, gamePopup.indexOfSelectedItem)].value }

    init() {
        repoDetected = detectRepoRoot()

        let rect = NSRect(x: 0, y: 0, width: 720, height: 620)
        super.init(contentRect: rect, styleMask: [.titled, .closable, .miniaturizable, .resizable],
                   backing: .buffered, defer: false)
        self.title = "RS Re-ARMed Installer v\(rsVersion)"
        self.minSize = NSSize(width: 600, height: 450)
        self.center()

        if let repo = repoDetected {
            runner.repoRoot = repo
            runner.embeddedInRepo = true
        }

        setupUI()
    }

    private func setupUI() {
        let content = NSView(frame: self.contentRect(forFrameRect: self.frame))
        self.contentView = content
        content.wantsLayer = true

        // The game folder the current install's copy comes from (install.sh's game-source; earlier versions' game-dir
        // named it, now the copy), else Steam's default library. The field shows it only when it is a folder the
        // user chose: Steam's default library and Steam's download folder are found without it (empty).
        let installedGameDir = ["/game-source", "/game-dir"].lazy.compactMap {
            (try? String(contentsOfFile: nativeHome + $0, encoding: .utf8))?
                .trimmingCharacters(in: .whitespacesAndNewlines)
        }.first { !$0.isEmpty && $0 != gameCopy("mac") }
        var isDir: ObjCBool = false
        let defaultGameDir = installedGameDir.flatMap {
            FileManager.default.fileExists(atPath: $0, isDirectory: &isDir) && isDir.boolValue ? $0 : nil
        } ?? NSHomeDirectory() + "/Library/Application Support/Steam/steamapps/common/Rocksmith2014"
        let steamFinds = defaultGameDir == NSHomeDirectory() + "/Library/Application Support/Steam/steamapps/common/Rocksmith2014"
            || defaultGameDir.range(of: #"/app_\d+/depot_\d+/?$"#, options: .regularExpression) != nil
        let macGameField = steamFinds ? "" : defaultGameDir
        runner.gameDir = macGameField

        let titleLabel = NSTextField(labelWithString: "RS Re-ARMed Installer")
        titleLabel.font = .boldSystemFont(ofSize: 20)
        titleLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(titleLabel)

        let versionLabel = NSTextField(labelWithString: "v\(rsVersion)")
        versionLabel.font = .systemFont(ofSize: 12)
        versionLabel.textColor = .tertiaryLabelColor
        versionLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(versionLabel)

        // A newer release: said here, where it does not stand in the way of this one (AppDelegate asks GitHub).
        updateButton.bezelStyle = .inline
        updateButton.isHidden = true
        updateButton.target = self
        updateButton.action = #selector(offerUpdate)
        updateButton.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(updateButton)

        let subtitleLabel = NSTextField(labelWithString: "Builds Rocksmith 2014 natively for Apple Silicon from your Steam copy.")
        subtitleLabel.font = .systemFont(ofSize: 12)
        subtitleLabel.textColor = .secondaryLabelColor
        subtitleLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(subtitleLabel)


        // Game: the Mac game; else (no Mac game installed, or chosen last time) Learn & Play.
        let gameLabel = NSTextField(labelWithString: "Game:")
        gameLabel.font = .systemFont(ofSize: 12, weight: .medium)
        gameLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(gameLabel)

        gamePopup.addItems(withTitles: gameChoices.map { $0.title })
        let macGameThere = FileManager.default.fileExists(atPath: defaultGameDir + "/Rocksmith2014.app")
        let savedGame = UserDefaults.standard.string(forKey: gameDefaultsKey) ?? (macGameThere ? "mac" : "learnplay")
        gamePopup.selectItem(at: gameChoices.firstIndex(where: { $0.value == savedGame }) ?? 0)
        gamePopup.font = .systemFont(ofSize: 12)
        gamePopup.target = self
        gamePopup.action = #selector(gameChanged)
        gamePopup.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(gamePopup)
        macGameDir = macGameField

        // Game directory
        gameDirLabel.font = .systemFont(ofSize: 12, weight: .medium)
        gameDirLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(gameDirLabel)

        gameDirField.stringValue = macGameField
        gameDirField.isEditable = true
        gameDirField.isBordered = true
        gameDirField.isBezeled = true
        gameDirField.bezelStyle = .roundedBezel
        gameDirField.font = .systemFont(ofSize: 12)
        gameDirField.translatesAutoresizingMaskIntoConstraints = false
        gameDirField.lineBreakMode = .byTruncatingMiddle
        content.addSubview(gameDirField)

        browseButton.bezelStyle = .rounded
        browseButton.target = self
        browseButton.action = #selector(browseGameDir)
        browseButton.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(browseButton)

        // Build folder (only when running standalone; in a checkout the build goes into its build/)
        let buildDirLabel = NSTextField(labelWithString: "Build folder:")
        buildDirLabel.font = .systemFont(ofSize: 12, weight: .medium)
        buildDirLabel.translatesAutoresizingMaskIntoConstraints = false

        if !runner.embeddedInRepo {
            if let saved = UserDefaults.standard.string(forKey: buildBaseDefaultsKey), !saved.isEmpty {
                runner.buildBase = buildBase(in: saved)
            }
            buildDirField.stringValue = runner.buildBase
            buildDirField.isEditable = true
            buildDirField.isBordered = true
            buildDirField.isBezeled = true
            buildDirField.bezelStyle = .roundedBezel
            buildDirField.font = .systemFont(ofSize: 12)
            buildDirField.translatesAutoresizingMaskIntoConstraints = false
            buildDirField.lineBreakMode = .byTruncatingMiddle

            buildBrowseButton.bezelStyle = .rounded
            buildBrowseButton.target = self
            buildBrowseButton.action = #selector(browseBuildDir)
            buildBrowseButton.translatesAutoresizingMaskIntoConstraints = false

            content.addSubview(buildDirLabel)
            content.addSubview(buildDirField)
            content.addSubview(buildBrowseButton)
        }

        // Renderer: what the current install uses (the game may have fallen back to OpenGL, or the user
        // switched with the file); else the one chosen last time; else Metal.
        let rendererLabel = NSTextField(labelWithString: "Renderer:")
        rendererLabel.font = .systemFont(ofSize: 12, weight: .medium)
        rendererLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(rendererLabel)

        rendererPopup.addItems(withTitles: rendererChoices.map { $0.title })
        let installed = (try? String(contentsOfFile: nativeHome + "/renderer", encoding: .utf8))?
            .trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        let current = installed == "gl" ? "opengl" : installed
        let saved = rendererChoices.contains(where: { $0.value == current })
            ? current : UserDefaults.standard.string(forKey: rendererDefaultsKey)
        rendererPopup.selectItem(at: rendererChoices.firstIndex(where: { $0.value == saved }) ?? 0)
        rendererPopup.font = .systemFont(ofSize: 12)
        rendererPopup.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(rendererPopup)

        let rendererHint = NSTextField(labelWithString: "Switch later without reinstalling (README: Renderer)")
        rendererHint.font = .systemFont(ofSize: 11)
        rendererHint.textColor = .secondaryLabelColor
        rendererHint.toolTip = "The file \"renderer\" in ~/Library/Application Support/RS Re-ARMed: metal or opengl"
        rendererHint.lineBreakMode = .byTruncatingTail
        rendererHint.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        rendererHint.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(rendererHint)

        // Game files: where the copy is kept when the game is on another drive (applyGame selects where it is now).
        let placeLabel = NSTextField(labelWithString: "Game files:")
        placeLabel.font = .systemFont(ofSize: 12, weight: .medium)
        placeLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(placeLabel)

        gameCopyPlacePopup.addItems(withTitles: gameCopyPlaces.map { $0.title })
        gameCopyPlacePopup.font = .systemFont(ofSize: 12)
        gameCopyPlacePopup.toolTip = "Only for a game on another drive than your home folder. On the game's drive the "
            + "copy takes no extra space, but the game needs that drive connected and macOS asks whether it may use "
            + "it. On this Mac it is a full copy. Install or Refresh Game Files moves a copy that is in the other place."
        gameCopyPlacePopup.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(gameCopyPlacePopup)

        let placeHint = NSTextField(labelWithString: "For other drives")
        placeHint.font = .systemFont(ofSize: 11)
        placeHint.textColor = .secondaryLabelColor
        placeHint.toolTip = gameCopyPlacePopup.toolTip
        placeHint.lineBreakMode = .byTruncatingTail
        placeHint.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        placeHint.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(placeHint)

        // Settings and switches, for the game chosen above (the sheet says which).
        modsButton.bezelStyle = .rounded
        modsButton.target = self
        modsButton.action = #selector(showOptions)
        modsButton.toolTip = "Set the game's options, such as custom songs or the output buffer. Takes effect the next "
            + "time the game starts; nothing to reinstall, except the branding's Dock, menu and launcher names, "
            + "which need another install."
        modsButton.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(modsButton)

        // Mods of other projects (ThirdPartyMods.swift).
        thirdPartyButton.bezelStyle = .rounded
        thirdPartyButton.target = self
        thirdPartyButton.action = #selector(showThirdPartyMods)
        thirdPartyButton.toolTip = "Optional mods from other projects. The game works without them."
        thirdPartyButton.isHidden = thirdPartyMods.isEmpty
        thirdPartyButton.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(thirdPartyButton)

        // Source info
        let sourceLabel = NSTextField(labelWithString: "Source:")
        sourceLabel.font = .systemFont(ofSize: 12, weight: .medium)
        sourceLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(sourceLabel)

        let sourceText: String
        if let repo = repoDetected {
            sourceText = repo
        } else {
            sourceText = "Will download the v\(rsVersion) source from \(repoWebURL) into the build folder"
        }
        let sourceField = NSTextField(labelWithString: sourceText)
        sourceField.font = .systemFont(ofSize: 12)
        sourceField.textColor = .secondaryLabelColor
        sourceField.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(sourceField)

        // Cleanup checkbox (only when running standalone)
        cleanupCheck.translatesAutoresizingMaskIntoConstraints = false
        cleanupCheck.isHidden = runner.embeddedInRepo
        cleanupCheck.state = .off
        content.addSubview(cleanupCheck)

        // Progress
        progressBar.isIndeterminate = false
        progressBar.minValue = 0
        progressBar.maxValue = 1
        progressBar.doubleValue = 0
        progressBar.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(progressBar)

        stepLabel.font = .systemFont(ofSize: 13, weight: .medium)
        stepLabel.lineBreakMode = .byTruncatingTail
        stepLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        stepLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(stepLabel)

        progressLabel.font = .systemFont(ofSize: 11)
        progressLabel.textColor = .secondaryLabelColor
        progressLabel.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(progressLabel)

        // Log view
        let scrollView = NSScrollView()
        scrollView.hasVerticalScroller = true
        scrollView.hasHorizontalScroller = false
        scrollView.autohidesScrollers = true
        scrollView.borderType = .bezelBorder
        scrollView.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(scrollView)

        logView.isEditable = false
        logView.isSelectable = true
        logView.font = NSFont.monospacedSystemFont(ofSize: 11, weight: .regular)
        logView.backgroundColor = NSColor.textBackgroundColor
        logView.textContainerInset = NSSize(width: 4, height: 4)
        logView.isVerticallyResizable = true
        logView.isHorizontallyResizable = false
        logView.autoresizingMask = [.width]
        logView.textContainer?.widthTracksTextView = true
        scrollView.documentView = logView

        // What to do now
        guideBox.boxType = .custom
        guideBox.titlePosition = .noTitle
        guideBox.cornerRadius = 8
        guideBox.borderWidth = 1
        guideBox.borderColor = .controlAccentColor
        guideBox.fillColor = NSColor.controlAccentColor.withAlphaComponent(0.1)
        guideBox.contentViewMargins = NSSize(width: 12, height: 10)
        guideBox.translatesAutoresizingMaskIntoConstraints = false
        guideBox.isHidden = true
        content.addSubview(guideBox)
        guideTitle.font = .boldSystemFont(ofSize: 14)
        guideText.font = .systemFont(ofSize: 13)
        guideText.isSelectable = true
        guideAction.bezelStyle = .rounded
        guideAction.target = self
        guideAction.action = #selector(guideActionClicked)
        guideStop.bezelStyle = .rounded
        guideStop.target = self
        guideStop.action = #selector(guideStopClicked)
        let inside = guideBox.contentView!
        for v in [guideTitle, guideText, guideAction, guideStop] as [NSView] {
            v.translatesAutoresizingMaskIntoConstraints = false
            inside.addSubview(v)
        }
        guideText.setContentHuggingPriority(.required, for: .vertical)
        guideClosed = guideBox.heightAnchor.constraint(equalToConstant: 0)
        guideClosed.isActive = true
        // As small as its text allows: the rest of the window is the log's.
        let guideSmall = guideBox.heightAnchor.constraint(equalToConstant: 0)
        guideSmall.priority = .defaultLow
        guideSmall.isActive = true
        // Laid out against the box itself, with its margins as constants, and not against its content view: where
        // the box puts that view depends on the SDK the app was built with (with macOS 15's the view sat 43 points
        // above a box 43 points too short, and every text of 1.18.0's installer ran over the line above it).
        let (mx, my) = (guideBox.contentViewMargins.width, guideBox.contentViewMargins.height)
        // The two that give the box its height, off while it is closed (guideClosed).
        guideOpen = [
            guideBox.bottomAnchor.constraint(greaterThanOrEqualTo: guideText.bottomAnchor, constant: my),
            guideBox.bottomAnchor.constraint(greaterThanOrEqualTo: guideStop.bottomAnchor, constant: my),
        ]
        NSLayoutConstraint.activate([
            guideTitle.topAnchor.constraint(equalTo: guideBox.topAnchor, constant: my),
            guideTitle.leadingAnchor.constraint(equalTo: guideBox.leadingAnchor, constant: mx),
            guideText.topAnchor.constraint(equalTo: guideTitle.bottomAnchor, constant: 4),
            guideText.leadingAnchor.constraint(equalTo: guideBox.leadingAnchor, constant: mx),
            guideText.trailingAnchor.constraint(equalTo: guideStop.leadingAnchor, constant: -12),
            guideAction.topAnchor.constraint(equalTo: guideBox.topAnchor, constant: my),
            guideAction.trailingAnchor.constraint(equalTo: guideBox.trailingAnchor, constant: -mx),
            guideStop.topAnchor.constraint(equalTo: guideAction.bottomAnchor, constant: 6),
            guideStop.trailingAnchor.constraint(equalTo: guideBox.trailingAnchor, constant: -mx),
            guideStop.widthAnchor.constraint(equalTo: guideAction.widthAnchor),
            guideAction.widthAnchor.constraint(greaterThanOrEqualToConstant: 130),
        ])

        // Buttons
        startButton.bezelStyle = .rounded
        startButton.keyEquivalent = "\r"
        startButton.target = self
        startButton.action = #selector(startBuild)
        startButton.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(startButton)

        showLogButton.bezelStyle = .rounded
        showLogButton.isHidden = true
        showLogButton.target = self
        showLogButton.action = #selector(revealLog)
        showLogButton.translatesAutoresizingMaskIntoConstraints = false

        refreshButton.bezelStyle = .rounded
        refreshButton.isHidden = true
        refreshButton.target = self
        refreshButton.action = #selector(refreshGameFiles)
        refreshButton.toolTip = "Copy new DLC, custom songs and game updates from Steam into RS Re-ARMed's own copy of the game files"
        refreshButton.translatesAutoresizingMaskIntoConstraints = false
        let leftButtons = NSStackView(views: [showLogButton, refreshButton])
        leftButtons.orientation = .horizontal
        leftButtons.spacing = 8
        leftButtons.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(leftButtons)

        // Close, once a run has ended: the window's own close button does the same, but the last thing an
        // installer shows should have a way out where the eye is. Escape presses it.
        closeButton.bezelStyle = .rounded
        closeButton.isHidden = true
        closeButton.keyEquivalent = "\u{1b}"
        closeButton.target = self
        closeButton.action = #selector(closeInstaller)
        closeButton.translatesAutoresizingMaskIntoConstraints = false
        content.addSubview(closeButton)

        // The cleanup checkbox goes between the source field and the progress bar.
        let checkTopAnchor = runner.embeddedInRepo
            ? sourceField.bottomAnchor
            : cleanupCheck.bottomAnchor

        let sourceTopAnchor = runner.embeddedInRepo ? gameDirField.bottomAnchor : buildDirField.bottomAnchor
        if !runner.embeddedInRepo {
            NSLayoutConstraint.activate([
                buildDirLabel.topAnchor.constraint(equalTo: gameDirField.bottomAnchor, constant: 12),
                buildDirLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

                buildDirField.topAnchor.constraint(equalTo: buildDirLabel.bottomAnchor, constant: 4),
                buildDirField.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
                buildDirField.trailingAnchor.constraint(equalTo: buildBrowseButton.leadingAnchor, constant: -8),

                buildBrowseButton.centerYAnchor.constraint(equalTo: buildDirField.centerYAnchor),
                buildBrowseButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
                buildBrowseButton.widthAnchor.constraint(equalToConstant: 90),
            ])
        }

        // Build & Install is at the window's edge until Close takes that place.
        startAtEdge = startButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20)
        startBesideClose = startButton.trailingAnchor.constraint(equalTo: closeButton.leadingAnchor, constant: -8)

        NSLayoutConstraint.activate([
            titleLabel.topAnchor.constraint(equalTo: content.topAnchor, constant: 20),
            titleLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            versionLabel.lastBaselineAnchor.constraint(equalTo: titleLabel.lastBaselineAnchor),
            versionLabel.leadingAnchor.constraint(equalTo: titleLabel.trailingAnchor, constant: 8),

            updateButton.centerYAnchor.constraint(equalTo: titleLabel.centerYAnchor),
            updateButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            updateButton.leadingAnchor.constraint(greaterThanOrEqualTo: versionLabel.trailingAnchor, constant: 12),

            subtitleLabel.topAnchor.constraint(equalTo: titleLabel.bottomAnchor, constant: 4),
            subtitleLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            gameLabel.centerYAnchor.constraint(equalTo: gamePopup.centerYAnchor),
            gameLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            gamePopup.topAnchor.constraint(equalTo: subtitleLabel.bottomAnchor, constant: 14),
            gamePopup.leadingAnchor.constraint(equalTo: gameLabel.trailingAnchor, constant: 8),

            gameDirLabel.topAnchor.constraint(equalTo: gamePopup.bottomAnchor, constant: 12),
            gameDirLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            gameDirField.topAnchor.constraint(equalTo: gameDirLabel.bottomAnchor, constant: 4),
            gameDirField.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
            gameDirField.trailingAnchor.constraint(equalTo: browseButton.leadingAnchor, constant: -8),

            browseButton.centerYAnchor.constraint(equalTo: gameDirField.centerYAnchor),
            browseButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            browseButton.widthAnchor.constraint(equalToConstant: 90),

            rendererLabel.centerYAnchor.constraint(equalTo: rendererPopup.centerYAnchor),
            rendererLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            rendererPopup.topAnchor.constraint(equalTo: sourceTopAnchor, constant: 12),
            rendererPopup.leadingAnchor.constraint(equalTo: rendererLabel.trailingAnchor, constant: 8),

            rendererHint.centerYAnchor.constraint(equalTo: rendererPopup.centerYAnchor),
            rendererHint.leadingAnchor.constraint(equalTo: rendererPopup.trailingAnchor, constant: 10),
            rendererHint.trailingAnchor.constraint(lessThanOrEqualTo: modsButton.leadingAnchor, constant: -10),

            modsButton.centerYAnchor.constraint(equalTo: rendererPopup.centerYAnchor),
            modsButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            modsButton.widthAnchor.constraint(equalToConstant: 180),

            placeLabel.centerYAnchor.constraint(equalTo: gameCopyPlacePopup.centerYAnchor),
            placeLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            gameCopyPlacePopup.topAnchor.constraint(equalTo: rendererPopup.bottomAnchor, constant: 10),
            gameCopyPlacePopup.leadingAnchor.constraint(equalTo: placeLabel.trailingAnchor, constant: 8),

            placeHint.centerYAnchor.constraint(equalTo: gameCopyPlacePopup.centerYAnchor),
            placeHint.leadingAnchor.constraint(equalTo: gameCopyPlacePopup.trailingAnchor, constant: 10),
            placeHint.trailingAnchor.constraint(lessThanOrEqualTo: thirdPartyButton.leadingAnchor, constant: -10),

            thirdPartyButton.centerYAnchor.constraint(equalTo: gameCopyPlacePopup.centerYAnchor),
            thirdPartyButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            thirdPartyButton.widthAnchor.constraint(equalToConstant: 180),

            sourceLabel.topAnchor.constraint(equalTo: gameCopyPlacePopup.bottomAnchor, constant: 12),
            sourceLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            sourceField.topAnchor.constraint(equalTo: sourceLabel.bottomAnchor, constant: 2),
            sourceField.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
            sourceField.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),

            cleanupCheck.topAnchor.constraint(equalTo: sourceField.bottomAnchor, constant: 8),
            cleanupCheck.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            progressBar.topAnchor.constraint(equalTo: checkTopAnchor, constant: 12),
            progressBar.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
            progressBar.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),

            stepLabel.topAnchor.constraint(equalTo: progressBar.bottomAnchor, constant: 6),
            stepLabel.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),

            progressLabel.centerYAnchor.constraint(equalTo: stepLabel.centerYAnchor),
            progressLabel.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            stepLabel.trailingAnchor.constraint(lessThanOrEqualTo: progressLabel.leadingAnchor, constant: -12),

            guideBox.topAnchor.constraint(equalTo: stepLabel.bottomAnchor, constant: 10),
            guideBox.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
            guideBox.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),

            scrollView.topAnchor.constraint(equalTo: guideBox.bottomAnchor, constant: 10),
            scrollView.heightAnchor.constraint(greaterThanOrEqualToConstant: 60),
            scrollView.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
            scrollView.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            scrollView.bottomAnchor.constraint(equalTo: startButton.topAnchor, constant: -12),

            closeButton.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -16),
            closeButton.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
            closeButton.widthAnchor.constraint(equalToConstant: 100),

            startButton.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -16),
            startAtEdge,
            startButton.widthAnchor.constraint(equalToConstant: 140),

            // (a stack: the one that is hidden leaves no gap)
            leftButtons.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -16),
            leftButtons.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
            showLogButton.widthAnchor.constraint(equalToConstant: 140),
            refreshButton.widthAnchor.constraint(equalToConstant: 160),
            startButton.leadingAnchor.constraint(greaterThanOrEqualTo: leftButtons.trailingAnchor, constant: 8),
        ])

        applyGame()

        Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
            DispatchQueue.main.async { self?.updateUI() }
        }
    }

    // The game folder field follows the game: the Mac game's folder, or the Windows game's (empty: the
    // folder Steam's console downloads into).
    private func applyGame() {
        let lp = selectedGame == "learnplay"
        gameDirLabel.stringValue = lp ? "Windows game folder (leave empty to download it with Steam):"
                                      : "Mac game folder (leave empty for the game in Steam, or to download it with Steam):"
        gameDirField.placeholderString = lp ? "Steam's download folder" : "Steam's library, else Steam's download folder"
        gameDirField.stringValue = lp ? lpGameDir : macGameDir
        cleanupCheck.isHidden = runner.embeddedInRepo || lp
        let place = gameCopyPlaceNow(selectedGame)
        gameCopyPlacePopup.selectItem(at: gameCopyPlaces.firstIndex(where: { $0.value == place }) ?? 0)
        if !runner.isRunning && !runner.isFinished && !runner.failed { runner.log = whatHappens(lp) }
    }

    // In the log's place until a run starts: what the installer is about to do, and what is left to the user.
    private func whatHappens(_ lp: Bool) -> String {
        let game = lp ? gameLP : gameMac
        return """
            Click Build & Install. The installer does the rest and tells you, in a box above this text, whenever \
            it needs you: \(lp ? "about half an hour" : "about 20 minutes") in all, and you can use the Mac meanwhile.

            What you need: Steam on this Mac, signed in with the account that owns \(game)\(lp ? "" : " (the game doesn't have to be installed in Steam)"), \
            and an internet connection. If anything is missing, the installer says what to do when it gets there.

            """
    }

    private func guideButton(_ code: String) -> String {
        switch code {
        case "steam-missing": return "Get Steam"
        case "steam-starting", "sign-in", "wrong-account", "wrong-account-mac", "steam-offline", "installing-game":
            return "Open Steam"
        case "download-stalled", "download-failed", "paste": return "Try Again"
        case "xcode": return "Open Apple's Installer"
        case "xcode-setup": return "Open Xcode"
        default: return ""
        }
    }

    @objc func guideActionClicked() {
        if !runner.isRunning, let r = result {
            switch r.primary {
            case "Try Again": if runner.refreshOnly { refreshGameFiles() } else { startBuild() }
            case "Show in Finder": NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: r.reveal)])
            default: startGame()
            }
            return
        }
        switch runner.guideCode {
        case "steam-missing":
            if let url = URL(string: steamDownloadPage) { NSWorkspace.shared.open(url) }
        case "xcode":
            Task { _ = await runner.quietly(xcodeSelect, ["--install"]) }
        case "xcode-setup":
            if let app = NSWorkspace.shared.urlForApplication(withBundleIdentifier: "com.apple.dt.Xcode") {
                NSWorkspace.shared.open(app)
            }
        case "download-stalled", "download-failed", "paste":
            runner.tryAgain()
        default:
            if let app = NSWorkspace.shared.urlForApplication(withBundleIdentifier: steamBundleID) {
                NSWorkspace.shared.openApplication(at: app, configuration: NSWorkspace.OpenConfiguration())
            }
        }
    }

    @objc func guideStopClicked() {
        if !runner.isRunning, let r = result {
            if r.secondary == "Show Log File" { revealLog() }
            else { NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: r.reveal)]) }
            return
        }
        runner.stop()
    }

    @objc func closeInstaller() { performClose(nil) }

    // A newer release than this installer: a button in the title row that offers it.
    func showUpdate(_ u: Update) {
        update = u
        updateButton.title = "Version \(u.version) is available: get it"
        updateButton.toolTip = "You are running v\(rsVersion)."
        updateButton.isHidden = false
    }

    // The offer: this installer replaced by the new one, when it can check and replace itself; else the release's
    // page, as before. The game is not touched either way.
    @objc func offerUpdate() {
        guard let u = update, !selfUpdating else { return }
        let alert = NSAlert()
        alert.alertStyle = .informational
        alert.messageText = "Version \(u.version) is available"
        let have = "You are running v\(rsVersion), and this installer installs v\(rsVersion)."
        let blocked = u.zip.isEmpty ? "" : selfUpdateBlocked(inRepo: runner.embeddedInRepo)
        if let why = blocked {
            alert.informativeText = why.isEmpty ? have : have + "\n\n" + why
            alert.addButton(withTitle: "Open Download Page")
            alert.addButton(withTitle: "Later")
        } else {
            alert.informativeText = have + "\n\nUpdate Now replaces this installer with v\(u.version) and opens it. "
                + "The game stays as it is until you click Build & Install there."
            alert.addButton(withTitle: "Update Now")
            alert.addButton(withTitle: "Later")
            alert.addButton(withTitle: "Open Download Page")
        }
        // What the release says of itself, without the part every release has.
        let notes = (u.notes.components(separatedBy: "\n## Install").first ?? "")
            .replacingOccurrences(of: "\r\n", with: "\n").trimmingCharacters(in: .whitespacesAndNewlines)
        if !notes.isEmpty {
            let scroll = NSScrollView(frame: NSRect(x: 0, y: 0, width: 460, height: 200))
            scroll.hasVerticalScroller = true
            scroll.borderType = .bezelBorder
            let text = NSTextView(frame: NSRect(origin: .zero, size: scroll.contentSize))
            text.isEditable = false
            text.autoresizingMask = [.width]
            text.textContainerInset = NSSize(width: 4, height: 6)
            text.font = .systemFont(ofSize: 11)
            text.string = notes
            scroll.documentView = text
            alert.accessoryView = scroll
        }
        let index = alert.runModal().rawValue - NSApplication.ModalResponse.alertFirstButtonReturn.rawValue
        let choice = index >= 0 && index < alert.buttons.count ? alert.buttons[index].title : "Later"
        if choice == "Open Download Page", let url = URL(string: u.page) { NSWorkspace.shared.open(url) }
        if choice == "Update Now" { updateInstaller(u) }
    }

    private func updateInstaller(_ u: Update) {
        if runner.isRunning {
            _ = showAlert(title: "A build is running",
                          message: "The installer can replace itself once the build has ended or been stopped.",
                          buttons: ["OK"])
            return
        }
        selfUpdating = true
        updateButton.title = "Getting version \(u.version)…"
        updateButton.isEnabled = false
        updateUI()
        let path = Bundle.main.bundlePath
        Task {
            let done = await Task.detached { Result { try installUpdate(u, over: path) } }.value
            selfUpdating = false
            switch done {
            case .success(let work):
                openUpdated(path, work: work)
                NSApp.terminate(nil)
            case .failure(let error):
                showUpdate(u)
                updateButton.isEnabled = true
                updateUI()
                let choice = showAlert(
                    title: "The installer was not updated",
                    message: error.localizedDescription + "\n\nThis installer is as it was. Version \(u.version) is "
                        + "also on the download page.",
                    buttons: ["Open Download Page", "Close"])
                if choice == "Open Download Page", let url = URL(string: u.page) { NSWorkspace.shared.open(url) }
            }
        }
    }

    // Opened by the installer that replaced itself with this one: said in the box above the log, where a run's end
    // is said. What to do next is the user's.
    func showUpdated(from: String) {
        result = RunResult(good: true, title: "This installer is now v\(rsVersion)",
                           text: "It replaced v\(from). The game on this Mac is as it was: Build & Install builds and "
                               + "installs v\(rsVersion).")
        updateUI()
    }

    private func boxColor(_ c: NSColor) {
        guideBox.borderColor = c
        guideBox.fillColor = c.withAlphaComponent(0.1)
    }

    private func updateGuide() {
        // Nothing moved for a while and nobody has said why: it may be a system window waiting for an answer.
        if runner.isRunning && runner.guideCode.isEmpty && Date().timeIntervalSince(runner.lastActivity) > quietAfter {
            runner.setGuide("quiet", "Is macOS asking something?",
                            "Nothing has changed for a while. Look for a window from macOS asking for permission or "
                            + "your password, which may be behind this one or another app: answer it and this goes "
                            + "on. If there is none, this step is simply taking its time.")
        }
        // After a run the same box says how it ended.
        if !runner.isRunning, let r = result {
            guideBox.isHidden = false
            guideClosed.isActive = false
            NSLayoutConstraint.activate(guideOpen)
            boxColor(r.good ? .systemGreen : .systemOrange)
            guideTitle.stringValue = r.title
            guideText.stringValue = r.text
            guideAction.title = r.primary
            guideAction.isHidden = r.primary.isEmpty
            guideStop.title = r.secondary
            guideStop.isHidden = r.secondary.isEmpty
            return
        }
        boxColor(.controlAccentColor)
        guideStop.title = "Stop"
        guideStop.isHidden = false
        let show = runner.isRunning && !runner.guideCode.isEmpty
        guideBox.isHidden = !show
        if show { guideClosed.isActive = false; NSLayoutConstraint.activate(guideOpen) }
        else { NSLayoutConstraint.deactivate(guideOpen); guideClosed.isActive = true }
        guard show else { return }
        guideTitle.stringValue = runner.guideTitle
        guideText.stringValue = runner.guideText
        let action = guideButton(runner.guideCode)
        guideAction.title = action
        guideAction.isHidden = action.isEmpty
        // A new message that asks for something: the Dock icon bounces if the installer is in the background.
        if guideShown != runner.guideSeen {
            guideShown = runner.guideSeen
            if !action.isEmpty { NSApp.requestUserAttention(.informationalRequest) }
        }
    }

    @objc func gameChanged() {
        // Keep what was typed for the other game.
        if selectedGame == "learnplay" { macGameDir = gameDirField.stringValue } else { lpGameDir = gameDirField.stringValue }
        // A run that ended was the other game's: its result, its log and what its buttons did (Build Again, Start
        // the Game) go with it, and the window is as it opens, for the game now chosen.
        if !runner.isRunning && runner.game != selectedGame {
            result = nil
            runner.isFinished = false
            runner.failed = false
            runner.failure = nil
            runner.refreshOnly = false
            runner.lpStopped = ""
            runner.progress = 0
            runner.setGuide("", "", "")
            runner.game = selectedGame
        }
        applyGame()
        updateUI()
    }

    private func updateUI() {
        progressBar.doubleValue = runner.progress
        let lp = runner.game == "learnplay"
        stepLabel.stringValue = runner.isRunning
            ? "Step \(runner.currentStep)/\(runner.totalSteps): \(runner.stepTitle)"
            : runner.isFinished && runner.refreshOnly ? "✓ Game files refreshed: \(gameCopy(runner.game))"
            : runner.isFinished ? (!lp ? "✓ Installed: ~/Applications/RS Re-ARMed.app"
                                   : runner.lpStopped.isEmpty ? "✓ Installed: ~/Applications/RS Re-ARMed Learn & Play.app"
                                   : "Stopped before the code image (\(runner.lpStopped))")
            : runner.failed && runner.stoppedByUser ? "Stopped. Build & Install goes on from here."
            : runner.failed ? (runner.refreshOnly ? "✗ Refresh failed (see the log)" : "✗ Build failed (see the log)")
            : "Ready"
        if runner.isRunning && !runner.stepDetail.isEmpty {
            // (a detail with its own numbers in brackets: the bar shows the rest)
            stepLabel.stringValue += " — \(runner.stepDetail)"
                + (runner.stepDetail.hasSuffix(")") ? "" : " (\(Int(runner.stepFraction * 100))%)")
        }
        if runner.isRunning {
            let t = Int(Date().timeIntervalSince(runner.stepStart))
            progressLabel.stringValue = String(format: "%d%% · %d:%02d", Int(runner.progress * 100), t / 60, t % 60)
        } else {
            progressLabel.stringValue = ""
        }
        // While the shaders are prepared the button skips that (optional) step.
        let canSkip = runner.isRunning && runner.stepTitle == "Preparing shaders" && !runner.shadersSkipped
        startButton.isEnabled = (!runner.isRunning || canSkip) && !selfUpdating
        startButton.title = canSkip ? "Skip" : runner.isFinished ? "Build Again" : "Build & Install"
        updateGuide()
        // Once a run has ended: Close at the edge, Return on what the box offers (Start the Game, Try Again).
        let ended = !runner.isRunning && (result != nil || runner.failed || runner.isFinished)
        closeButton.isHidden = !ended
        if startBesideClose.isActive != ended {
            startAtEdge.isActive = !ended
            startBesideClose.isActive = ended
        }
        let boxDefault = ended && !(result?.primary.isEmpty ?? true)
        guideAction.keyEquivalent = boxDefault ? "\r" : ""
        startButton.keyEquivalent = boxDefault ? "" : "\r"
        refreshButton.isHidden = runner.isRunning || selfUpdating || !gameCopyExists(selectedGame)
        gamePopup.isEnabled = !runner.isRunning
        thirdPartyButton.isEnabled = !runner.isRunning && !selfUpdating  // a build is putting the game in place
        browseButton.isEnabled = !runner.isRunning
        gameDirField.isEditable = !runner.isRunning
        buildBrowseButton.isEnabled = !runner.isRunning
        buildDirField.isEditable = !runner.isRunning
        cleanupCheck.isEnabled = !runner.isRunning
        rendererPopup.isEnabled = !runner.isRunning && selectedGame == "mac"
        gameCopyPlacePopup.isEnabled = !runner.isRunning && !gameCopyPlaceFixed()
        showLogButton.isHidden = runner.logFileURL == nil

        // Ten times a second: only what the log grew by is added (a build's log is thousands of lines, and
        // setting all of it lays all of it out again); a log that is another one (a new build) is set whole.
        let logText = runner.log
        if logText != shownLog {
            if !shownLog.isEmpty, logText.hasPrefix(shownLog), let storage = logView.textStorage {
                let more = String(logText[logText.index(logText.startIndex, offsetBy: shownLog.count)...])
                storage.append(NSAttributedString(string: more, attributes: [
                    .font: logView.font ?? NSFont.monospacedSystemFont(ofSize: 11, weight: .regular),
                    .foregroundColor: logView.textColor ?? NSColor.textColor]))
            } else {
                logView.string = logText
            }
            shownLog = logText
            logView.scrollToEndOfDocument(nil)
        }
    }

    @objc func showOptions() {
        guard modsSheet == nil, attachedSheet == nil else { return }
        let s = OptionsSheet(game: selectedGame)
        modsSheet = s
        beginSheet(s.sheet) { [weak self] _ in self?.modsSheet = nil; self?.sheetClosed() }
    }

    @objc func showThirdPartyMods() { openThirdPartyMods(ThirdPartyModsSheet()) }

    private func openThirdPartyMods(_ s: @autoclosure () -> ThirdPartyModsSheet) {
        guard thirdPartySheet == nil, attachedSheet == nil, !runner.isRunning, !selfUpdating, !thirdPartyMods.isEmpty
        else { return }
        let page = s()
        thirdPartySheet = page
        beginSheet(page.sheet) { [weak self] _ in self?.thirdPartySheet = nil; self?.sheetClosed() }
    }

    // What the start's checks offer waits while a page is open: an update under it could not finish.
    private var offers: [() -> Void] = []
    func offerWhenFree(_ offer: @escaping () -> Void) {
        offers.append(offer)
        while attachedSheet == nil, !offers.isEmpty { offers.removeFirst()() }
    }
    private func sheetClosed() {
        DispatchQueue.main.async { [weak self] in self?.offerWhenFree {} }
    }

    // A newer release of a mod that is installed: asked at the start, after the installer's own update.
    func offerModUpdates(_ found: [(mod: ThirdPartyMod, release: ModRelease)]) {
        // (the page may have updated one meanwhile)
        let updates = found.filter { modUpdateFits($0.mod, $0.release) }
        guard !updates.isEmpty, attachedSheet == nil, !runner.isRunning, !selfUpdating else { return }
        let what = updates.map { "\($0.mod.name) \($0.release.version)" }.joined(separator: " and ")
        let one = updates.count == 1
        guard showAlert(title: "\(what) \(one ? "is" : "are") available",
                        message: "\(one ? "This is a third-party mod" : "These are third-party mods") you have installed. "
                            + "Quit the game before you update.",
                        buttons: ["Update", "Later"]) == "Update" else { return }
        openThirdPartyMods(ThirdPartyModsSheet(update: updates))
    }

    // The installed mods the game starts without: asked at the start, after a build, and when the game sent the player
    // here (rc_mods_tell.h). One question for each; what is to be updated is then updated on the page.
    func offerBrokenMods(_ found: [(mod: ThirdPartyMod, release: ModRelease?)]) {
        guard attachedSheet == nil, !runner.isRunning, !selfUpdating else { return }
        var updates: [(mod: ThirdPartyMod, release: ModRelease)] = []
        for (mod, release) in found where isBroken(mod) {
            let act = release == nil ? "Open Its Page" : "Update"
            switch showAlert(title: "\(mod.name) needs an update",
                             message: "The installed version doesn't work with this version of RS Re-ARMed, so the game "
                                 + "starts without it. " + (release.map { "Update it to \($0.version), or remove it." }
                                     ?? "Look for a newer version on its page, or remove it."),
                             buttons: [act, "Remove", "Later"]) {
            case "Update":
                updates.append((mod, release!))
            case "Open Its Page":
                if let url = URL(string: mod.page) { NSWorkspace.shared.open(url) }
            case "Remove":
                do { try removeMod(mod) } catch {
                    _ = showAlert(title: "\(mod.name) was not removed", message: error.localizedDescription, buttons: ["OK"])
                }
            default:
                break
            }
        }
        if !updates.isEmpty { openThirdPartyMods(ThirdPartyModsSheet(update: updates)) }
    }

    private var askingBroken = false
    func checkBrokenMods() {
        guard !askingBroken else { return }
        askingBroken = true
        Task {
            let found = await Task.detached { brokenMods() }.value
            askingBroken = false
            if !found.isEmpty { offerWhenFree { [weak self] in self?.offerBrokenMods(found) } }
        }
    }

    @objc func browseGameDir() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.allowsMultipleSelection = false
        panel.message = selectedGame == "learnplay"
            ? "Select the Windows game folder (with Rocksmith2014.exe), e.g. one copied from a Windows PC"
            : "Select the Rocksmith 2014 game folder"
        if !gameDirField.stringValue.isEmpty { panel.directoryURL = URL(fileURLWithPath: gameDirField.stringValue) }
        if panel.runModal() == .OK, let url = panel.url {
            gameDirField.stringValue = url.path
        }
    }

    @objc func browseBuildDir() {
        let panel = NSOpenPanel()
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.allowsMultipleSelection = false
        panel.message = "Choose where to put the build files. A folder named \"\(buildFolderName)\" is made inside it."
        let current = URL(fileURLWithPath: buildDirField.stringValue)
        panel.directoryURL = current.lastPathComponent == buildFolderName ? current.deletingLastPathComponent() : current
        if panel.runModal() == .OK, let url = panel.url {
            buildDirField.stringValue = buildBase(in: url.path)
        }
    }

    // Always our own subfolder, so the source never lands in (and cleanup never touches) an unrelated folder.
    private func buildBase(in folder: String) -> String {
        let path = (folder.trimmingCharacters(in: .whitespaces) as NSString).expandingTildeInPath
        guard !path.isEmpty else { return defaultBuildBase }
        var std = (path as NSString).standardizingPath
        if (std as NSString).lastPathComponent == oldBuildFolderName {
            std = (std as NSString).deletingLastPathComponent
        }
        return (std as NSString).lastPathComponent == buildFolderName
            ? std : (std as NSString).appendingPathComponent(buildFolderName)
    }

    @objc func startBuild() {
        if runner.isRunning {
            if runner.stepTitle == "Preparing shaders" {
                runner.shadersSkipped = true
                runner.stopCurrentCommand()
            }
            return
        }
        result = nil
        runner.refreshOnly = false
        runner.game = selectedGame
        UserDefaults.standard.set(runner.game, forKey: gameDefaultsKey)
        runner.gameDir = gameDirField.stringValue.trimmingCharacters(in: .whitespaces)
        if !runner.embeddedInRepo {
            runner.buildBase = buildBase(in: buildDirField.stringValue)
            buildDirField.stringValue = runner.buildBase
            if runner.buildBase == defaultBuildBase {
                UserDefaults.standard.removeObject(forKey: buildBaseDefaultsKey)
            } else {
                UserDefaults.standard.set(runner.buildBase, forKey: buildBaseDefaultsKey)
            }
        }
        // The recompiler's build scripts can't handle spaces or shell characters in their own paths (the
        // game folder may have them).
        let buildPath = runner.embeddedInRepo ? runner.repoRoot : runner.buildBase
        if buildPath.contains(where: { $0.isWhitespace || "$`\"'&();<>|\\*?#~".contains($0) }) {
            _ = showAlert(
                title: "Choose a folder without spaces",
                message: """
                    The build can't run in a folder whose path contains spaces or characters such as $ & ' ( ):
                    \(buildPath)

                    \(runner.embeddedInRepo ? "Move the repository" : "Choose another build folder").
                    """,
                buttons: ["OK"]
            )
            return
        }
        runner.cleanupAfterInstall = cleanupCheck.state == .on
        runner.renderer = rendererChoices[max(0, rendererPopup.indexOfSelectedItem)].value
        UserDefaults.standard.set(runner.renderer, forKey: rendererDefaultsKey)
        takeGameCopyPlace()
        Task { @MainActor in
            await runner.run()
            updateUI()
            finished()
        }
    }

    // The Game files choice, for the run's commands (not when the environment names a folder of its own).
    private func takeGameCopyPlace() {
        runner.gameCopyPlace = gameCopyPlaceFixed() ? "" : gameCopyPlaces[max(0, gameCopyPlacePopup.indexOfSelectedItem)].value
        if !runner.gameCopyPlace.isEmpty {
            UserDefaults.standard.set(runner.gameCopyPlace, forKey: gameCopyPlaceDefaultsKey)
        }
    }

    // Refresh Game Files: the chosen game's own copy synced with Steam's folders again.
    @objc func refreshGameFiles() {
        guard !runner.isRunning else { return }
        result = nil
        runner.refreshOnly = true
        runner.game = selectedGame
        runner.lpStopped = ""
        takeGameCopyPlace()
        Task { @MainActor in
            await runner.run()
            updateUI()
            finished()
        }
    }

    // Say plainly what happened and where things are, instead of leaving it to the log: in the box above the
    // log (result), with what one needs to know before the first start; the rest, where everything is and how
    // to uninstall, is the log's last lines.
    private func finished() {
        let logPath = runner.logFileURL.map { ($0.path as NSString).abbreviatingWithTildeInPath } ?? logsDir
        let notes = runner.notes.isEmpty ? "" : "\n\n" + runner.notes.joined(separator: "\n")
        let shaders = { (ready: Bool) in ready ? "" : " The game's Metal shaders are not prepared: the first play "
            + "stalls while it compiles them. Build & Install again prepares them." }
        let mods = thirdPartyMods.isEmpty || thirdPartyMods.contains { m in moddedGames(m).contains { $0.mod != nil } }
            ? "" : "\n\nOptional extras from other projects are under Third-party mods…, above."
        var where_ = ""
        if runner.failed, let error = runner.failure {
            if error is CancellationError { return }
            if case InstallerError.userCancelled = error { return }
            // macOS's refusal in the step that failed, else the step's own reason
            var why = runner.lastError.isEmpty ? error.localizedDescription : runner.lastError
            if let path = runner.refused {
                why = deniedHelp(path, again: runner.refreshOnly ? "Refresh Game Files" : "Build & Install")
            }
            result = runner.refreshOnly
                ? RunResult(good: false, title: "The game files could not be refreshed",
                            text: "\(why)\n\nFiles copied so far are kept, and Try Again continues from there.",
                            primary: "Try Again", secondary: "Show Log File")
                : RunResult(good: false, title: "\(runner.stepTitle) didn't work",
                            text: "\(why)\n\nTry Again goes on from where it stopped: what is done is kept. If it "
                                + "stops at the same place again, the log says why; please attach it when you ask "
                                + "for help.",
                            primary: "Try Again", secondary: "Show Log File")
            where_ = "The full log is in \(logPath)."
        } else if !runner.isFinished {
            return
        } else if runner.refreshOnly {
            result = RunResult(good: true, title: "Game files refreshed",
                               text: "\((gameCopy(runner.game) as NSString).abbreviatingWithTildeInPath) now matches "
                                   + "the game folder it is copied from: new DLC, custom songs and updates are in, "
                                   + "and files the game folder no longer has are gone. Your settings and saves "
                                   + "were not touched.\(notes)")
            where_ = "The installer log is in \(logPath)."
        } else if runner.game == "learnplay" && !runner.lpStopped.isEmpty {
            let dlls = runner.repoRoot + "/" + lpDLLDir
            result = RunResult(good: false, title: "Stopped before the build",
                               text: "The Windows game and the libraries it needs are in place; this copy of the "
                                   + "installer has no seed.bin (the released installer has one), so the build needs "
                                   + "the game's code, captured once on a Windows PC (\(runner.lpStopped)). Run the "
                                   + "installer again with the harvest folder; what is done is kept.",
                               primary: "Show in Finder", reveal: dlls)
            where_ = "The libraries are in \((dlls as NSString).abbreviatingWithTildeInPath). The installer log is "
                + "in \(logPath)."
        } else if runner.game == "learnplay" {
            result = RunResult(good: true, title: "RS Re-ARMed Learn & Play is installed",
                               text: "Start it any time from Applications in your home folder, or with Launchpad or "
                                   + "Spotlight. It runs offline.\n\n\(macOSQuestions("learnplay"))"
                                   + "\(shaders(runner.shadersReady))\(notes)\(mods)",
                               primary: "Start the Game", secondary: "Show in Finder", reveal: lpApp)
            where_ = """
                The app is ~/Applications/RS Re-ARMed Learn & Play.app. Its own copy of the game files, your \
                settings, saves and logs are in ~/Library/Application Support/RS Re-ARMed/learn-play: the game no \
                longer needs Steam's download folder. After new DLC in Steam, click Refresh Game Files. To \
                uninstall, delete the app and that folder.\(gameCopyElsewhereNote("learnplay"))
                \(customSongsNote("learnplay"))
                The installer log is in \(logPath).
                """
        } else {
            result = RunResult(good: true, title: "RS Re-ARMed is installed",
                               text: "Start it any time from Applications in your home folder, or with Launchpad or "
                                   + "Spotlight.\n\n\(macOSQuestions("mac"))"
                                   + "\(shaders(runner.renderer != "metal" || runner.shadersReady))\(notes)\(mods)",
                               primary: "Start the Game", secondary: "Show in Finder", reveal: launcherApp)
            where_ = """
                The app is ~/Applications/RS Re-ARMed.app. The game build, its own copy of the game files and your \
                saves are in ~/Library/Application Support/RS Re-ARMed/: Steam updates or moving the Steam game do \
                not change it. After new DLC, or custom songs put in the Steam game's dlc folder, click Refresh Game \
                Files. To uninstall, delete both (keep the folder learn-play in there if you have Learn & \
                Play).\(gameCopyElsewhereNote("mac"))
                \(customSongsNote("mac"))
                The installer log is in \(logPath).
                """
        }
        runner.appendLog("\n" + where_)
        updateUI()
        // The installer may be behind other windows by now: the Dock icon says it is done.
        NSApp.requestUserAttention(.informationalRequest)
        if !runner.failed { checkBrokenMods() }
    }

    // The window after a run that did not happen (RS_INSTALLER_PREVIEW): for looking at it.
    func preview(_ what: String) {
        runner.game = selectedGame
        switch what {
        case "installed":
            runner.isFinished = true
            runner.shadersReady = true
            runner.progress = 1
        case "failed":
            runner.failed = true
            runner.failure = InstallerError.commandFailed("ninja", 1)
            runner.stepTitle = "Building the game"
            runner.lastError = "The build stopped: no space left on the disk."
        case "denied":
            runner.failed = true
            runner.failure = InstallerError.commandFailed("tools/play-native/install.sh", 64)
            runner.stepTitle = "Packaging"
            runner.refused = "/Volumes/Games/SteamLibrary/steamapps/common/Rocksmith2014/songs.psarc"
        case "update":
            showUpdate(Update(tag: "v99.0.0", page: repoWebURL + "/releases"))
            return
        case "updated":
            showUpdated(from: "1.0.0")
            return
        case "mods":
            openThirdPartyMods(ThirdPartyModsSheet.preview())
            return
        default:
            return
        }
        runner.log = "(a preview: nothing was run)\n"
        finished()
    }

    @objc func startGame() {
        let app = runner.game == "learnplay" ? lpApp : launcherApp
        NSWorkspace.shared.openApplication(at: URL(fileURLWithPath: app),
                                           configuration: NSWorkspace.OpenConfiguration())
    }

    @objc func revealLog() {
        if let url = runner.logFileURL {
            NSWorkspace.shared.activateFileViewerSelecting([url])
        }
    }
}

// MARK: - Settings and switches

// The built-in mods a player can switch off: KEY=0 lines in each edition's settings.env, which its launcher reads
// at every start (tools/play-native/launch.sh; Learn & Play: win-x86/app/lp_settings.c), so a change needs no
// reinstall, except the branding's Dock, menu and launcher names, which the installs write (the window title
// follows at the next start). The keys are switches of docs/mac/INSTALL.md and docs/windows/INSTALL.md, "Settings and switches",
// and the same list as both launchers' (tools/play-native/test_settings.py checks it); nothing that touches the
// offline layer can be set this way. No file is every mod on, as before there was one. Every other switch the
// sheet offers goes to options.env beside it (optionSpecs, readOptions, saveOptions).
struct BuiltInMod {
    let key: String
    let title: String
    let detail: String
    var lpDetail: String? = nil  // Learn & Play's, where it has less
}
let builtInMods: [BuiltInMod] = [
    BuiltInMod(key: "RS_MODS_BYPASS", title: "Custom songs (CDLC)",
               detail: "Songs without the game's signature load, as with RSBypass. Off: custom songs are not listed."),
    BuiltInMod(key: "RS_MODS_FIXES", title: "Faster loading and other fixes (rs-mac-fixes)",
               detail: "Large song libraries load faster; more keyboard keys, the End key in menus, more open files.",
               lpDetail: "Large song libraries load faster; more open files."),
    BuiltInMod(key: "RS_MODS_INTRO", title: "Skip the intro screens",
               detail: "The logos and the intro video at start-up."),
    BuiltInMod(key: "RS_MODS_AUTOSAVE", title: "Skip the Auto Save warning",
               detail: "The notice after choosing a profile."),
    BuiltInMod(key: "RS_MODS_OVERLAY", title: "Menu additions",
               detail: "DIRECT CONNECT for audio interfaces, ENUMERATE in place of SHOP, EXIT GAME in place of UPLAY."),
    BuiltInMod(key: "RS_MODS_MULTIPLAYER", title: "Two players on any input",
               detail: "Off: Player 2 needs a Real Tone cable, as in the original game."),
    BuiltInMod(key: "RS_MODS_GUITARCADE_SKIP", title: "Skip Tuner in the Guitarcade",
               detail: "Off: a Guitarcade game's tuner can't be skipped, as in the original game."),
    BuiltInMod(key: "RS_MODS_MENU_RETRY", title: "Menus that don't stay white while loading",
               detail: "Off: a menu can stay on the white loading screen for good, as in the original game."),
    BuiltInMod(key: "RS_MODS_ARRANGEMENTS", title: "Songs with more than five arrangements in Learn a Song",
               detail: "Off: the page crashes on such a song, as in the original game."),
    BuiltInMod(key: "RS_MODS_SOUND_LOCK", title: "No crash as a menu opens or closes",
               detail: "Off: the game can crash there now and then, as in the original game."),
    BuiltInMod(key: "RS_MODS_TONE_BANKS", title: "No empty main menu after Multiplayer",
               detail: "Off: the menu can wait for a guitar tone's sounds for good, as in the original game."),
    BuiltInMod(key: "RS_MODS_LONG_PLAY", title: "No crash in a very long sitting",
               detail: "Off: the original game's crash after some 110 songs or 35 sign-ins of a second player."),
    BuiltInMod(key: "RS_MODS_FRAME_RATE", title: "Calibration and the tuner the same at any frame rate",
               detail: "Off: they count in frames, as in the original game, which goes wrong above 60 Hz."),
    BuiltInMod(key: "RS_REARMED", title: "RS Re-ARMed branding",
               detail: "Off: the game's own title as the logo and app name, in the Dock, the menu, the window title and the launcher's icon. "
                   + "The window title changes at the next start; the Dock, menu and launcher names at the next install, "
                   + "so Build & Install again for a new name.",
               lpDetail: "Off: the game's own title as the logo and app name, in the Dock, the menu and the window title. "
                   + "The window title changes at the next start; the Dock and menu names at the next install, "
                   + "so Build & Install again for a new name."),
]

// The mods an edition's settings.env switches off, read as the launchers read it: whitespace ignored, # a comment,
// KEY=0 or KEY=1 of the keys above, the first of a key counts.
func modsSwitchedOff(_ game: String) -> Set<String> {
    guard let text = try? String(contentsOfFile: settingsFile(game), encoding: .utf8) else { return [] }
    var seen = Set<String>(), off = Set<String>()
    for raw in text.components(separatedBy: "\n") {
        let line = raw.filter { !$0.isWhitespace }
        guard !line.hasPrefix("#"), let eq = line.firstIndex(of: "=") else { continue }
        let key = String(line[..<eq]), value = String(line[line.index(after: eq)...])
        guard builtInMods.contains(where: { $0.key == key }), value == "0" || value == "1", !seen.contains(key)
        else { continue }
        seen.insert(key)
        if value == "0" { off.insert(key) }
    }
    return off
}

// The installer writes the whole file: the mods switched off, or no file when none is.
func saveModsSwitchedOff(_ game: String, _ off: Set<String>) throws {
    let path = settingsFile(game)
    if off.isEmpty {
        if FileManager.default.fileExists(atPath: path) { try FileManager.default.removeItem(atPath: path) }
        return
    }
    try FileManager.default.createDirectory(atPath: (path as NSString).deletingLastPathComponent,
                                            withIntermediateDirectories: true)
    let docs = game == "learnplay" ? "docs/windows/INSTALL.md" : "docs/mac/INSTALL.md"
    let text = """
        # The built-in mods switched off, written by the RS Re-ARMed Installer (Settings and switches…) and read at every
        # start of the game. KEY=0 is off; the switches are in \(docs), "Settings and switches".

        """ + builtInMods.filter { off.contains($0.key) }.map { "\($0.key)=0\n" }.joined()
    try text.write(toFile: path, atomically: true, encoding: .utf8)
}

// The options file each edition reads at every start beside settings.env: options.env in the edition's
// folder, one KEY=value line each. Toggles are 0 or 1; every other key takes any non-empty value. The first of
// a key counts, the environment (launchctl setenv) wins over the file, and the keys are the switches of
// docs/mac/INSTALL.md and docs/windows/INSTALL.md, "Settings and switches", that are safe to keep in a file:
// nothing that weakens the offline layer (tools/play-native/test_settings.py checks that).
func optionsFile(_ game: String) -> String { (game == "learnplay" ? lpHome : nativeHome) + "/options.env" }

struct OptionSpec {
    enum Kind {
        case toggle(defaultOn: Bool)  // a checkbox: default, or 0/1
        case choice([(title: String, value: String)])  // a popup: Default, then the values
        case text(check: ((String) -> Bool)?, hint: String)  // a field: empty is the default
    }
    let key: String
    let title: String
    let detail: String
    let kind: Kind
    var lpDetail: String? = nil  // Learn & Play's, where its words or its choices are others
    var lpKind: Kind? = nil
    let editions: String  // "both", "mac" or "lp"
    let group: String  // the common section; advanced options share one section
    let advanced: Bool

    // As the edition's page has it
    func on(learnPlay: Bool) -> OptionSpec {
        guard learnPlay else { return self }
        return OptionSpec(key: key, title: title, detail: lpDetail ?? detail, kind: lpKind ?? kind,
                          editions: editions, group: group, advanced: advanced)
    }
}

// In the same order as the Mac launcher's options_keys and Learn & Play's lp_options_keys.
func intRange(_ lo: Int, _ hi: Int) -> ((String) -> Bool) {
    { s in Int(s).map { $0 >= lo && $0 <= hi } ?? false }
}
func numRange(_ lo: Double, _ hi: Double) -> ((String) -> Bool) {
    { s in Double(s).map { $0 >= lo && $0 <= hi } ?? false }
}
func fullMatch(_ pattern: String) -> ((String) -> Bool) {
    { s in s.range(of: pattern, options: .regularExpression) != nil }
}
let optionSpecs: [OptionSpec] = [
    OptionSpec(key: "RS_AUDIO_FRAMES", title: "Output device buffer", detail: "Frames per callback, at least 32; 0 leaves the device's. Default 256, or a smaller sound engine block's number.",
               kind: .text(check: intRange(0, 8192), hint: "256"), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_LATENCY_BUFFER", title: "Latency buffer", detail: "The game's output buffer in steps of 256 frames, 1-16. Empty: the game's saved choice.",
               kind: .text(check: intRange(1, 16), hint: "1-16"), editions: "mac", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_RT", title: "Real-time audio thread", detail: "The audio thread runs in the device's workgroup. Off: as the original.",
               kind: .toggle(defaultOn: true), editions: "both", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_INPUT_TRIM", title: "Drop stale guitar input", detail: "Up to 8 ms of old input never reaches the speakers. Off: as the original.",
               kind: .toggle(defaultOn: true), editions: "both", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_WWISE_BLOCK", title: "Sound engine block (trial)", detail: "Frames of sound the game's sound engine makes at a time. Smaller: less guitar delay, with Lower guitar latency on. Output device buffer follows it if left empty. 32 may drop out.",
               kind: .choice([("256, as the original", ""), ("128", "128"), ("64", "64"), ("32", "32")]),
               lpKind: .choice([("128, as the original", ""), ("64", "64"), ("32", "32")]), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_INPUT_LEAN", title: "Lower guitar latency", detail: "No spare buffer of guitar input: 2.7 ms less delay, if the interface keeps up. Off: one spare.",
               kind: .toggle(defaultOn: false),
               lpDetail: "The game keeps no more guitar input waiting than its next block needs. Off: after a slow moment the guitar can stay up to 37 ms late.", editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_ONE_CALLBACK", title: "Render sound when it is needed (trial)", detail: "Each block of sound is made when the output asks for it, with the latest guitar input. Automatic: on with a smaller sound engine block. Off if the guitar ticks or drops out.",
               kind: .choice([("Automatic", ""), ("On", "1"), ("Off", "0")]), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_GUITAR_START", title: "Guitar delay: start on a whole block (trial)", detail: "2 ms less delay, and it sounds the same. Off: the game's own start, in the middle of one of the sound engine's blocks.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_GUITAR_LIMITERS", title: "Guitar delay: limiters without look-ahead (trial)", detail: "2 ms less delay. A hard pick stroke can start a little louder. Off: the game's own.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_GUITAR_GATE", title: "Guitar delay: a quicker noise gate (trial)", detail: "A note after a silence is heard about 2 ms sooner. A short click could come through. Off: the game's own.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_LAST_LIMITER", title: "Guitar delay: last limiter without look-ahead (trial)", detail: "1 ms less delay, for the song's sound too. Its loudest moments can sound a little different. Off: the game's own.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_INPUT", title: "Guitar input fixes", detail: "The channel, gain and list below. Off: the game's input as it is.",
               kind: .toggle(defaultOn: true), editions: "both", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_INPUT_CHANNEL", title: "Input channel", detail: "From 1, for every device. Empty: every channel is listed.",
               kind: .text(check: intRange(1, 256), hint: "1-256"), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_INPUT_GAIN_DB", title: "Input gain", detail: "Fixed gain in dB, -24 to 36. Empty: none.",
               kind: .text(check: numRange(-24, 36), hint: "dB"), editions: "both", group: "Audio and guitar input", advanced: false),
    OptionSpec(key: "RS_AUDIO_INPUT_FILE", title: "Guitar input file", detail: "Another per-device Channel and GainDb file. Empty: guitar-input.ini.",
               kind: .text(check: nil, hint: "path"), editions: "both", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_INPUT_LEVEL", title: "Calibration boost", detail: "Calibration can boost a quiet interface by up to 24 dB. Off: the level stays the device's own volume.",
               kind: .toggle(defaultOn: true), editions: "both", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_CHANNEL_ENTRIES", title: "Input list length", detail: "How many inputs are listed; 0: one entry per device. Default 10.",
               kind: .text(check: intRange(0, 256), hint: "10"), editions: "both", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_SET_RATE", title: "Set devices to 48 kHz", detail: "Off: devices keep their sample rate.",
               kind: .toggle(defaultOn: true), editions: "lp", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_RS_NAMES", title: "Rocksmith device names", detail: "Only the cable is called Rocksmith. Off: CoreAudio's names.",
               kind: .toggle(defaultOn: true), editions: "lp", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_STABLE_UIDS", title: "Stable device identities", detail: "An interface isn't lost when another device fails to open. Off: as the original.",
               kind: .toggle(defaultOn: true), editions: "mac", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_AUDIO_INPUTS_FIRST", title: "Inputs listed first", detail: "An unreadable output-only device can't end the device scan. Off: as the original.",
               kind: .toggle(defaultOn: true), editions: "mac", group: "Audio and guitar input", advanced: true),
    OptionSpec(key: "RS_FPS", title: "Frame rate", detail: "Frames per second; a fixed rate turns vsync off. Empty: follows the display.",
               kind: .text(check: intRange(1, 1000), hint: "60"), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_WINDOW_ANY_SHAPE", title: "Window takes any shape", detail: "Off: 16:9 with bars, as on Windows.",
               kind: .toggle(defaultOn: true), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_GL_MTENGINE", title: "Multithreaded GL engine", detail: "OpenGL only, off by default. On: Apple's multithreaded engine.",
               kind: .toggle(defaultOn: false), editions: "mac", group: "Picture", advanced: true),
    OptionSpec(key: "RS_METAL_RETINA", title: "Full Retina resolution", detail: "Renders every pixel, about 4x the GPU work. Off: scaled up with MetalFX.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_METAL_SCALE", title: "Render scale", detail: "Below 100%: less GPU work for a softer picture, menus and text too. Above: more pixels for a cleaner picture and more GPU work, scaled down with Full Retina or on a non-Retina screen.",
               kind: .choice([("Default (100%)", ""), ("200%", "200"), ("150%", "150"), ("90%", "90"), ("75%", "75"), ("50%", "50")]), editions: "both", group: "Picture", advanced: true),
    OptionSpec(key: "RS_METAL_UPSCALE", title: "MetalFX upscaling", detail: "Off: a softer picture on a Retina screen for clearly less GPU work (a plain bilinear scale).",
               kind: .toggle(defaultOn: true), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_METAL_COLORS", title: "Colour", detail: "Vivid leaves the picture untagged: more saturated on wide-colour screens.",
               kind: .choice([("Default (sRGB)", ""), ("Vivid", "vivid")]), editions: "both", group: "Picture", advanced: true),
    OptionSpec(key: "RS_METAL_ANISO", title: "Texture filtering", detail: "Least anisotropic filtering, 1-16; 1 keeps the game's.",
               kind: .choice([("Default (16x)", ""), ("1x (the game's)", "1"), ("2x", "2"), ("4x", "4"), ("8x", "8"), ("16x", "16")]), editions: "both", group: "Picture", advanced: true),
    OptionSpec(key: "RS_METAL_MSAA", title: "Anti-aliasing", detail: "MSAA on the game's 3D picture.",
               kind: .choice([("Default (4x)", ""), ("Off", "1"), ("2x", "2"), ("4x", "4"), ("8x", "8")]), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_METAL_SHARPEN", title: "Sharpening", detail: "Sharpens the picture on the screen, after any upscaling: 0-100%.",
               kind: .choice([("Off", ""), ("Low (30%)", "30"), ("Medium (60%)", "60"), ("High (100%)", "100")]), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_METAL_DRAWABLES", title: "Low-latency presentation", detail: "2 frames queued instead of 3: each one shows a refresh sooner, a late one as a repeat.",
               kind: .choice([("Default (3 with vsync)", ""), ("On (2)", "2")]), editions: "both", group: "Picture", advanced: true),
    OptionSpec(key: "RS_METAL_HUD", title: "Performance overlay", detail: "Apple's Metal HUD over the game (macOS 13 and later): frame rate, frame times, GPU memory.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Picture", advanced: false),
    OptionSpec(key: "RS_FULLSCREEN", title: "Window mode", detail: "Whatever the game's setting, or forced.",
               kind: .choice([("Default (the game's setting)", ""), ("Window", "0"), ("Full screen", "1")]), editions: "lp", group: "Picture", advanced: false),
    OptionSpec(key: "RS_D3D9_DISPLAY", title: "Desktop size", detail: "As in 1920x1080. Empty: the screen's.",
               kind: .text(check: fullMatch("^[0-9]+x[0-9]+$"), hint: "1920x1080"), editions: "lp", group: "Picture", advanced: true),
    OptionSpec(key: "RS_STEAM_DLC", title: "The game's DLC list (for tests)", detail: "AppIDs like 248750,258341 that count as the game's DLC, in place of the copy's list. Leave empty: the copy's list has your DLC and every song in the copy.",
               kind: .text(check: nil, hint: "AppIDs"), editions: "both", group: "Songs and Steam account", advanced: true),
    OptionSpec(key: "RS_STEAM_OWNED", title: "First Rocksmith DLC list (for tests)", detail: "AppIDs of first Rocksmith DLC that count as owned, added to the ones a copy or refresh found. Leave empty: the copy finds the DLC you own.",
               kind: .text(check: nil, hint: "AppIDs"), editions: "both", group: "Songs and Steam account", advanced: true),
    OptionSpec(key: "RS_STEAM_LANGUAGE", title: "Language", detail: "As in german. Empty: the copy's.",
               kind: .text(check: nil, hint: "english"), editions: "both", group: "Songs and Steam account", advanced: true),
    OptionSpec(key: "RS_STEAM_ID", title: "Steam account", detail: "The account whose saves and profiles play. Empty: the copy's.",
               kind: .text(check: fullMatch("^[0-9]+$"), hint: "Folder number or SteamID64"), editions: "both", group: "Songs and Steam account", advanced: true),
    OptionSpec(key: "RS_STEAM_PERSONA", title: "Player name", detail: "Empty: the name of the account Steam last logged in, else Player.",
               kind: .text(check: nil, hint: "Player"), editions: "both", group: "Songs and Steam account", advanced: true),
    OptionSpec(key: "RS_MODS_PLAYERS", title: "Players", detail: "Beta: up to four players on one screen, each with an input and a saved profile of their own. Choose 2 to turn it off, for the game's own two-player menus. Needs Menu additions and Two players on any input. The first start after a change takes some seconds longer.",
               kind: .choice([("Up to 4 (default, beta)", ""), ("Up to 3 (beta)", "3"), ("2 (off)", "2")]), editions: "both", group: "Multiplayer", advanced: false),
    OptionSpec(key: "RS_MODS_PLAYERS_VIEW", title: "Highways side by side", detail: "With three or four players. Optimized shows the frets being played closer, fills each player's part of the screen and moves as little as it can. Normal is the game's own view, whole and smaller.",
               kind: .choice([("Optimized (default)", ""), ("Normal", "normal")]), editions: "both", group: "Multiplayer", advanced: false),
    OptionSpec(key: "RS_MODS_BUDGET_MS", title: "DLC mounting budget", detail: "Ms per frame for mounting archives; 0 mounts one a frame. Default 50.",
               kind: .text(check: intRange(0, 1000), hint: "50"), editions: "both", group: "Startup and logging", advanced: false),
    OptionSpec(key: "RS_MODS_LOG", title: "Log the built-in fixes", detail: "To last-run.log.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Startup and logging", advanced: true),
    OptionSpec(key: "RS_LOAD_MODS", title: "Load mods at startup", detail: "Off: starts without the mods in mods/.",
               kind: .toggle(defaultOn: true), editions: "both", group: "Startup and logging", advanced: false),
    OptionSpec(key: "RS_MODS_OFF", title: "Mods turned off", detail: "Mods not to load: their file names, with commas between.",
               kind: .text(check: nil, hint: "name.dylib"), editions: "both", group: "Startup and logging", advanced: false),
    OptionSpec(key: "RS_FEED", title: "Companion feed", detail: "Lets stream overlays and other programs on this computer follow your song and notes.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Startup and logging", advanced: false),
    OptionSpec(key: "RS_AUDIO_LOG", title: "Log the audio setup", detail: "To last-run.log.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Startup and logging", advanced: true),
    OptionSpec(key: "RS_STEAM_LOG", title: "Log the Steam layer", detail: "To last-run.log.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Startup and logging", advanced: true),
    OptionSpec(key: "RS_FILE_LOG", title: "Log files mods serve", detail: "To last-run.log.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Startup and logging", advanced: true),
    OptionSpec(key: "RS_MODS_TIME", title: "Log mod speed", detail: "How long each mod takes in a frame, to last-run.log.",
               kind: .toggle(defaultOn: false), editions: "both", group: "Startup and logging", advanced: true),
]

// This edition's options.env, first of each key wins, as the launchers read it: ends trimmed, # a comment.
func readOptions(_ game: String) -> [String: String] {
    guard let text = try? String(contentsOfFile: optionsFile(game), encoding: .utf8) else { return [:] }
    let keys = Set(optionSpecs.map { $0.key })
    let toggles = Set(optionSpecs.filter { if case .toggle = $0.kind { return true } else { return false } }.map { $0.key })
    var seen = Set<String>(), out: [String: String] = [:]
    for raw in text.components(separatedBy: "\n") {
        let line = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !line.isEmpty, !line.hasPrefix("#"), let eq = line.firstIndex(of: "=") else { continue }
        let key = String(line[..<eq]).trimmingCharacters(in: .whitespaces)
        let value = String(line[line.index(after: eq)...]).trimmingCharacters(in: .whitespaces)
        guard keys.contains(key), !value.isEmpty, !seen.contains(key) else { continue }
        // A toggle is 0 or 1 to the launchers, which ignore any other value: so does the page, or saving it
        // would turn a line that did nothing into "off".
        if toggles.contains(key), value != "0", value != "1" { continue }
        seen.insert(key)
        out[key] = value
    }
    return out
}

// Whether the game installed on this Mac reads options.env (and settings.env's newest switches): the reader is part
// of the installed app, the launcher's script or Learn & Play's program, and the ones up to 1.16.0 have none. nil:
// no game is installed.
func installedGameReadsOptions(_ game: String) -> Bool? {
    if game == "learnplay" {
        guard let exe = Bundle(path: lpApp)?.executablePath,
              let data = try? Data(contentsOf: URL(fileURLWithPath: exe), options: .alwaysMapped) else { return nil }
        return data.range(of: Data("/options.env".utf8)) != nil
    }
    guard let script = try? String(contentsOfFile: launcherApp + "/Contents/Resources/launch.sh", encoding: .utf8)
    else { return nil }
    return script.contains("options.env")
}

// The installer writes the whole file: the options set to something other than their default, or no file.
func saveOptions(_ game: String, _ values: [String: String]) throws {
    let path = optionsFile(game)
    if values.isEmpty {
        if FileManager.default.fileExists(atPath: path) { try FileManager.default.removeItem(atPath: path) }
        return
    }
    try FileManager.default.createDirectory(atPath: (path as NSString).deletingLastPathComponent,
                                            withIntermediateDirectories: true)
    let docs = game == "learnplay" ? "docs/windows/INSTALL.md" : "docs/mac/INSTALL.md"
    let text = """
        # The options set in the RS Re-ARMed Installer (Settings and switches…) and read at every
        # start of the game. Each line is KEY=value; the switches are in \(docs), "Settings and switches".

        """ + optionSpecs.filter { values[$0.key] != nil }.map { "\($0.key)=\(values[$0.key]!)\n" }.joined()
    try text.write(toFile: path, atomically: true, encoding: .utf8)
}

// A value `launchctl setenv` gives every app started from now on: it wins over the file.
func launchctlValue(_ key: String) -> String? {
    let p = Process()
    p.executableURL = URL(fileURLWithPath: "/bin/launchctl")
    p.arguments = ["getenv", key]
    let out = Pipe()
    p.standardOutput = out
    p.standardError = FileHandle.nullDevice
    guard (try? p.run()) != nil else { return nil }
    let data = out.fileHandleForReading.readDataToEndOfFile()
    p.waitUntilExit()
    let value = String(data: data, encoding: .utf8)?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
    return value.isEmpty ? nil : value
}

// The sheet: the settings and switches of the game chosen in the window. Built-in mods and the common
// options show in grouped sections; the rest share one Advanced section, collapsed by default. Every control
// starts at what the installed app has (settings.env and options.env, which a previous install kept, or the
// defaults when there is none), Import copies the other edition's, and Reset to Defaults returns everything to them.
@MainActor
final class OptionsSheet: NSObject {
    let game: String
    let sheet = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 640, height: 200), styleMask: [.titled],
                         backing: .buffered, defer: false)
    private var modChecks: [(key: String, box: NSButton)] = []
    struct Row {
        let spec: OptionSpec
        var box: NSButton?
        var popup: NSPopUpButton?
        var values: [String] = []
        var field: NSTextField?
    }
    private var rows: [Row] = []
    private var advancedBox: NSStackView?
    private var advancedToggle = NSButton(checkboxWithTitle: "Show advanced options", target: nil, action: nil)
    private var optionsScroll: NSScrollView?
    private var overridesBox: NSStackView?
    private var overriddenKeys: [String] = []

    init(game: String) {
        self.game = game
        super.init()
        let lp = game == "learnplay"
        let width: CGFloat = 560  // inside the margins

        let stack = NSStackView()
        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 0
        stack.edgeInsets = NSEdgeInsets(top: 20, left: 20, bottom: 20, right: 20)
        stack.translatesAutoresizingMaskIntoConstraints = false

        func label(_ text: String, size: CGFloat, indent: CGFloat = 0, color: NSColor = .secondaryLabelColor) -> NSView {
            let l = NSTextField(wrappingLabelWithString: text)
            l.font = .systemFont(ofSize: size)
            l.textColor = color
            l.isSelectable = false
            l.translatesAutoresizingMaskIntoConstraints = false
            l.widthAnchor.constraint(equalToConstant: width - indent).isActive = true
            guard indent > 0 else { return l }
            let row = NSStackView(views: [l])
            row.edgeInsets = NSEdgeInsets(top: 0, left: indent, bottom: 0, right: 0)
            return row
        }

        func header(_ text: String) -> NSView {
            let l = NSTextField(labelWithString: text)
            l.font = .boldSystemFont(ofSize: 13)
            return l
        }

        var built: [Row] = []
        func addOption(_ spec: OptionSpec, to parent: NSStackView) -> NSStackView {
            let holder = NSStackView()
            holder.orientation = .vertical
            holder.alignment = .leading
            holder.spacing = 0
            var row = Row(spec: spec)
            switch spec.kind {
            case .toggle:
                let box = NSButton(checkboxWithTitle: spec.title, target: nil, action: nil)
                box.toolTip = "\(spec.key) in \((optionsFile(game) as NSString).abbreviatingWithTildeInPath)"
                holder.addArrangedSubview(box)
                holder.setCustomSpacing(2, after: box)
                row.box = box
            case .choice(let items):
                let line = NSStackView()
                line.orientation = .horizontal
                line.spacing = 8
                let name = NSTextField(labelWithString: spec.title + ":")
                name.font = .systemFont(ofSize: 13)
                line.addView(name, in: .leading)
                let popup = NSPopUpButton(frame: .zero, pullsDown: false)
                popup.addItems(withTitles: items.map { $0.title })
                popup.font = .systemFont(ofSize: 12)
                line.addView(popup, in: .leading)
                holder.addArrangedSubview(line)
                holder.setCustomSpacing(2, after: line)
                row.popup = popup
                row.values = items.map { $0.value }
            case .text(_, let hint):
                let line = NSStackView()
                line.orientation = .horizontal
                line.spacing = 8
                let name = NSTextField(labelWithString: spec.title + ":")
                name.font = .systemFont(ofSize: 13)
                line.addView(name, in: .leading)
                let field = NSTextField()
                field.placeholderString = hint
                field.font = .systemFont(ofSize: 12)
                field.translatesAutoresizingMaskIntoConstraints = false
                field.widthAnchor.constraint(equalToConstant: 200).isActive = true
                line.addView(field, in: .leading)
                holder.addArrangedSubview(line)
                holder.setCustomSpacing(2, after: line)
                row.field = field
            }
            holder.addArrangedSubview(label(spec.detail, size: 11, indent: 20))
            parent.addArrangedSubview(holder)
            parent.setCustomSpacing(10, after: holder)
            built.append(row)
            return holder
        }

        let title = NSTextField(labelWithString: "Settings and switches: \(lp ? gameLP : gameMac)")
        title.font = .boldSystemFont(ofSize: 14)
        stack.addArrangedSubview(title)
        stack.setCustomSpacing(6, after: title)
        let intro = label("Set what you want. A change takes effect the next time the game starts, with "
                          + "nothing to reinstall, except the branding's Dock, menu and launcher names, which wait for "
                          + "the next install: Build & Install again for a new name. Empty fields and Default popups are "
                          + "the game's own settings.", size: 12)
        stack.addArrangedSubview(intro)
        stack.setCustomSpacing(6, after: intro)
        let warning = label("The defaults are what RS Re-ARMed is tested with. Changing these can have unexpected "
                            + "effects, and problems with other values are not supported: Reset to Defaults before "
                            + "reporting one.", size: 12)
        stack.addArrangedSubview(warning)
        if installedGameReadsOptions(game) == false {
            stack.setCustomSpacing(6, after: warning)
            let old = label("The game installed on this Mac is from before this page: it takes only the first "
                            + "seven built-in mods from it. Build & Install once, and everything here takes effect.",
                            size: 12, color: .systemOrange)
            stack.addArrangedSubview(old)
            stack.setCustomSpacing(16, after: old)
        } else {
            stack.setCustomSpacing(16, after: warning)
        }

        stack.addArrangedSubview(header("Built-in mods"))
        stack.setCustomSpacing(8, after: stack.arrangedSubviews.last!)
        for mod in builtInMods {
            let box = NSButton(checkboxWithTitle: mod.title, target: nil, action: nil)
            box.toolTip = "\(mod.key) in \((settingsFile(game) as NSString).abbreviatingWithTildeInPath)"
            stack.addArrangedSubview(box)
            stack.setCustomSpacing(2, after: box)
            let detail = label((lp ? mod.lpDetail : nil) ?? mod.detail, size: 11, indent: 20)
            stack.addArrangedSubview(detail)
            stack.setCustomSpacing(10, after: detail)
            modChecks.append((mod.key, box))
        }
        stack.setCustomSpacing(16, after: stack.arrangedSubviews.last!)

        func shows(_ spec: OptionSpec) -> Bool { spec.editions == "both" || (spec.editions == "lp") == lp }
        for group in ["Audio and guitar input", "Picture", "Multiplayer", "Songs and Steam account", "Startup and logging"] {
            let common = optionSpecs.filter { $0.group == group && !$0.advanced && shows($0) }
            guard !common.isEmpty else { continue }
            stack.addArrangedSubview(header(group))
            stack.setCustomSpacing(8, after: stack.arrangedSubviews.last!)
            for spec in common { _ = addOption(spec.on(learnPlay: lp), to: stack) }
            stack.setCustomSpacing(16, after: stack.arrangedSubviews.last!)
        }

        // Advanced: one section, collapsed by default.
        let advanced = optionSpecs.filter { $0.advanced && shows($0) }
        if !advanced.isEmpty {
            stack.addArrangedSubview(header("Advanced"))
            stack.setCustomSpacing(8, after: stack.arrangedSubviews.last!)
            advancedToggle.target = self
            advancedToggle.action = #selector(toggleAdvanced)
            stack.addArrangedSubview(advancedToggle)
            stack.setCustomSpacing(8, after: advancedToggle)
            let box = NSStackView()
            box.orientation = .vertical
            box.alignment = .leading
            box.spacing = 0
            box.isHidden = true
            let advancedNote = label("These turn off fixes or change how the game is run. Leave them alone unless you "
                                     + "are tracking down a problem.", size: 11)
            box.addArrangedSubview(advancedNote)
            box.setCustomSpacing(10, after: advancedNote)
            for spec in advanced { _ = addOption(spec.on(learnPlay: lp), to: box) }
            stack.addArrangedSubview(box)
            stack.setCustomSpacing(16, after: box)
            advancedBox = box
        }
        rows = built

        // A switch set with launchctl setenv (the earlier way, docs' "Settings and switches") wins over this page;
        // the button clears them, after asking first.
        let pageKeys = builtInMods.map { $0.key } + optionSpecs.filter { shows($0) }.map { $0.key }
        let overridden = pageKeys.compactMap { key in launchctlValue(key).map { (key, $0) } }
        overriddenKeys = overridden.map { $0.0 }
        if !overriddenKeys.isEmpty {
            let set = overridden.map { "\($0.0)=\($0.1)" }
            let box = NSStackView()
            box.orientation = .vertical
            box.alignment = .leading
            box.spacing = 6
            box.addArrangedSubview(label("Set with launchctl setenv, which wins over this page until you log out: "
                                         + set.joined(separator: ", ") + ".", size: 11, color: .systemOrange))
            let clear = NSButton(title: "Clear overrides…", target: self, action: #selector(clearOverrides))
            clear.bezelStyle = .rounded
            clear.toolTip = overriddenKeys.map { "launchctl unsetenv \($0)" }.joined(separator: "; ")
            box.addArrangedSubview(clear)
            stack.addArrangedSubview(box)
            stack.setCustomSpacing(10, after: box)
            overridesBox = box
        }
        stack.setCustomSpacing(16, after: stack.arrangedSubviews.last!)

        // The installed app's files, kept by a reinstall: this page starts where the app is.
        show(modsSwitchedOff(game), readOptions(game))

        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.autohidesScrollers = true
        scroll.borderType = .noBorder
        scroll.translatesAutoresizingMaskIntoConstraints = false
        scroll.documentView = stack
        scroll.heightAnchor.constraint(equalToConstant: 440).isActive = true
        scroll.widthAnchor.constraint(equalToConstant: width + 40).isActive = true
        optionsScroll = scroll

        let importButton = NSButton(title: lp ? "Import from Mac" : "Import from Learn & Play",
                                    target: self, action: #selector(imported))
        importButton.toolTip = "Copy the other edition's settings and switches into this page (Save keeps them)."
        let clear = NSButton(title: "Reset to Defaults", target: self, action: #selector(cleared))
        clear.toolTip = "Every mod on and every other switch the game's own setting (Save keeps it)."
        let cancel = NSButton(title: "Cancel", target: self, action: #selector(cancelled))
        cancel.keyEquivalent = "\u{1b}"
        let save = NSButton(title: "Save", target: self, action: #selector(saved))
        save.keyEquivalent = "\r"
        for b in [importButton, clear, cancel, save] { b.bezelStyle = .rounded }
        let buttons = NSStackView()
        buttons.orientation = .horizontal
        buttons.spacing = 8
        buttons.addView(importButton, in: .leading)
        buttons.addView(clear, in: .leading)
        buttons.addView(cancel, in: .trailing)
        buttons.addView(save, in: .trailing)
        buttons.translatesAutoresizingMaskIntoConstraints = false
        buttons.widthAnchor.constraint(equalToConstant: width).isActive = true
        save.widthAnchor.constraint(greaterThanOrEqualToConstant: 90).isActive = true
        cancel.widthAnchor.constraint(equalTo: save.widthAnchor).isActive = true

        let column = NSStackView()
        column.orientation = .vertical
        column.alignment = .centerX
        column.spacing = 12
        column.edgeInsets = NSEdgeInsets(top: 0, left: 0, bottom: 20, right: 0)
        column.translatesAutoresizingMaskIntoConstraints = false
        column.addArrangedSubview(scroll)
        column.addArrangedSubview(buttons)

        let content = NSView()
        content.addSubview(column)
        NSLayoutConstraint.activate([
            column.topAnchor.constraint(equalTo: content.topAnchor),
            column.bottomAnchor.constraint(equalTo: content.bottomAnchor),
            column.leadingAnchor.constraint(equalTo: content.leadingAnchor),
            column.trailingAnchor.constraint(equalTo: content.trailingAnchor),
        ])
        sheet.contentView = content
        content.layoutSubtreeIfNeeded()
        // The stack is the scroll view's document view in an unflipped clip view, which opens at the bottom:
        // start at the top, with the title and Built-in mods in view.
        let top = stack.bounds.height - scroll.contentView.bounds.height
        if top > 0 {
            scroll.contentView.scroll(to: NSPoint(x: 0, y: top))
            scroll.reflectScrolledClipView(scroll.contentView)
        }
        sheet.setContentSize(content.fittingSize)
    }

    // What the page shows: the mods switched off, and the options set to other than their defaults.
    private func show(_ modsOff: Set<String>, _ opts: [String: String]) {
        for c in modChecks { c.box.state = modsOff.contains(c.key) ? .off : .on }
        for i in rows.indices {
            let spec = rows[i].spec, v = opts[spec.key]
            switch spec.kind {
            case .toggle(let dflt):
                rows[i].box?.state = v == nil ? (dflt ? .on : .off) : (v == "1" ? .on : .off)
            case .choice(let items):
                rows[i].popup?.removeAllItems()
                rows[i].popup?.addItems(withTitles: items.map { $0.title })
                rows[i].values = items.map { $0.value }
                if let v = v, let at = rows[i].values.firstIndex(of: v) {
                    rows[i].popup?.selectItem(at: at)
                } else if let v = v {
                    rows[i].popup?.addItem(withTitle: v)
                    rows[i].values.append(v)
                    rows[i].popup?.selectItem(at: rows[i].values.count - 1)
                } else {
                    rows[i].popup?.selectItem(at: 0)
                }
            case .text:
                rows[i].field?.stringValue = v ?? ""
            }
        }
        // An advanced option that is set is in effect: it is not left out of sight.
        if rows.contains(where: { $0.spec.advanced && opts[$0.spec.key] != nil }) { showAdvanced() }
    }

    private func showAdvanced() {
        guard advancedToggle.state != .on else { return }
        advancedToggle.state = .on
        toggleAdvanced()
    }

    // What the page says now: the mods switched off, the options set to other than their defaults, and the
    // first key whose field fails its check, if any.
    private func current(unchecked: Bool = false) -> (modsOff: Set<String>, opts: [String: String], bad: String?) {
        let modsOff = Set(modChecks.filter { $0.box.state == .off }.map { $0.key })
        var opts: [String: String] = [:]
        for r in rows {
            switch r.spec.kind {
            case .toggle(let dflt):
                let on = r.box?.state == .on
                if on != dflt { opts[r.spec.key] = on ? "1" : "0" }
            case .choice:
                let at = r.popup?.indexOfSelectedItem ?? 0
                if at > 0, at < r.values.count, !r.values[at].isEmpty { opts[r.spec.key] = r.values[at] }
            case .text(let check, _):
                let v = (r.field?.stringValue ?? "").trimmingCharacters(in: .whitespaces)
                if v.isEmpty { continue }
                if !unchecked, let check = check, !check(v) { return (modsOff, opts, r.spec.key) }
                opts[r.spec.key] = v
            }
        }
        return (modsOff, opts, nil)
    }

    @objc func toggleAdvanced() {
        advancedBox?.isHidden = advancedToggle.state != .on
        // Showing or hiding the section resizes the document in its unflipped clip view, which otherwise leaves
        // the sheet at the bottom: keep the checkbox in view instead.
        guard let scroll = optionsScroll else { return }
        scroll.contentView.layoutSubtreeIfNeeded()
        _ = advancedToggle.scrollToVisible(advancedToggle.bounds)
    }

    @objc func clearOverrides() {
        let commands = overriddenKeys.map { "launchctl unsetenv \($0)" }.joined(separator: "\n")
        guard showAlert(title: "Clear the launchctl overrides?",
                        message: "This runs, for this login session:\n\n\(commands)\n\n"
                            + "The page's own settings then take effect at the next start of the game.",
                        buttons: ["Clear", "Cancel"]) == "Clear" else { return }
        for key in overriddenKeys {
            let p = Process()
            p.executableURL = URL(fileURLWithPath: "/bin/launchctl")
            p.arguments = ["unsetenv", key]
            try? p.run()
            p.waitUntilExit()
        }
        overriddenKeys = overriddenKeys.filter { launchctlValue($0) != nil }
        if overriddenKeys.isEmpty { overridesBox?.isHidden = true }
    }

    @objc func imported() {
        let other = game == "learnplay" ? "mac" : "learnplay"
        guard FileManager.default.fileExists(atPath: settingsFile(other))
            || FileManager.default.fileExists(atPath: optionsFile(other)) else {
            _ = showAlert(title: "Nothing to import",
                          message: "\(other == "mac" ? gameMac : gameLP) has no settings of its own: everything "
                              + "there is at its default. This page is left as it is.",
                          buttons: ["OK"])
            return
        }
        // What only this game has stays as the page has it: the other game's files never hold those.
        var opts = readOptions(other)
        let mine = current(unchecked: true).opts
        for spec in optionSpecs where spec.editions != "both" { opts[spec.key] = mine[spec.key] }
        show(modsSwitchedOff(other), opts)
    }

    @objc func cleared() { show([], [:]) }

    @objc func cancelled() { sheet.sheetParent?.endSheet(sheet, returnCode: .cancel) }

    @objc func saved() {
        let cur = current()
        if let bad = cur.bad, let spec = optionSpecs.first(where: { $0.key == bad }) {
            if spec.advanced { showAdvanced() }
            _ = showAlert(title: "That \(spec.title.lowercased()) isn't valid",
                          message: "\(bad): \(spec.detail)",
                          buttons: ["OK"])
            return
        }
        do {
            try saveModsSwitchedOff(game, cur.modsOff)
        } catch {
            _ = showAlert(title: "The settings could not be saved",
                          message: "\((settingsFile(game) as NSString).abbreviatingWithTildeInPath): "
                              + error.localizedDescription,
                          buttons: ["OK"])
            return
        }
        do {
            try saveOptions(game, cur.opts)
        } catch {
            _ = showAlert(title: "The settings could not be saved",
                          message: "\((optionsFile(game) as NSString).abbreviatingWithTildeInPath): "
                              + error.localizedDescription,
                          buttons: ["OK"])
            return
        }
        sheet.sheetParent?.endSheet(sheet, returnCode: .OK)
    }
}

// MARK: - Update check and self-update

// A release newer than this installer.
struct Update {
    var tag: String    // "v1.17.0"
    var page: String   // the release's page
    var notes = ""     // the release's text
    var zip = ""       // its installer and that file's signature; "": the release has none this copy can check
    var sig = ""
    var version: String { tag.hasPrefix("v") ? String(tag.dropFirst()) : tag }
}

struct UpdateError: LocalizedError {
    let what: String
    init(_ what: String) { self.what = what }
    var errorDescription: String? { what }
}

func versionIsNewer(_ a: String, than b: String) -> Bool {
    let x = a.split(separator: ".").compactMap { Int($0) }
    let y = b.split(separator: ".").compactMap { Int($0) }
    for i in 0..<max(x.count, y.count) {
        let l = i < x.count ? x[i] : 0
        let r = i < y.count ? y[i] : 0
        if l != r { return l > r }
    }
    return false
}

// One answer from the network (a file, in a test), whole, or nil. It waits: not for the main thread of the window.
// STARTED gets its task, for whoever may want to cancel it.
func fetchData(_ address: String, timeout: TimeInterval, limit: Int, accept: String? = nil,
               started: (URLSessionTask) -> Void = { _ in }) -> Data? {
    guard let url = URL(string: address) else { return nil }
    var request = URLRequest(url: url, timeoutInterval: timeout)
    if let accept = accept { request.setValue(accept, forHTTPHeaderField: "Accept") }
    final class Box: @unchecked Sendable { var data: Data? }
    let box = Box()
    let done = DispatchSemaphore(value: 0)
    let task = URLSession.shared.dataTask(with: request) { data, response, error in
        let status = (response as? HTTPURLResponse)?.statusCode ?? 200  // a file has none
        if error == nil, status == 200, let data = data, data.count <= limit { box.data = data }
        done.signal()
    }
    started(task)
    task.resume()
    done.wait()
    return box.data
}

// The newest release, when it is newer than this installer.
func latestRelease() -> Update? {
    let testFeed = ProcessInfo.processInfo.environment["RS_UPDATE_URL"]
    guard let data = fetchData(testFeed ?? releasesURL, timeout: 10, limit: 4 << 20, accept: "application/vnd.github+json"),
          let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
          let tag = json["tag_name"] as? String,
          let htmlURL = json["html_url"] as? String else { return nil }
    // The page and the files are this project's own (a test's feed names its own).
    let ours = { (url: String) in testFeed != nil || url.hasPrefix(repoWebURL + "/releases/") }
    var update = Update(tag: tag, page: ours(htmlURL) ? htmlURL : repoWebURL + "/releases",
                        notes: json["body"] as? String ?? "")
    guard versionIsNewer(update.version, than: rsVersion) else { return nil }
    var files: [String: String] = [:]
    for asset in json["assets"] as? [[String: Any]] ?? [] {
        if let name = asset["name"] as? String, let url = asset["browser_download_url"] as? String, ours(url) {
            files[name] = url
        }
    }
    if let zip = files[updateZipName], let sig = files[updateSigName] {
        update.zip = zip
        update.sig = sig
    }
    return update
}

func checkForUpdate() async -> Update? {
    await Task.detached { latestRelease() }.value
}

// Is SIGNATURE (a .sig file's bytes) KEY's signature of DATA? (Ed25519; KEY is a public key in base64)
func signatureIsGood(_ data: Data, _ signature: Data, key: String) -> Bool {
    guard let raw = Data(base64Encoded: key),
          let publicKey = try? Curve25519.Signing.PublicKey(rawRepresentation: raw),
          let text = String(data: signature, encoding: .utf8),
          let sig = Data(base64Encoded: text.trimmingCharacters(in: .whitespacesAndNewlines)) else { return false }
    return publicKey.isValidSignature(sig, for: data)
}

// Why this copy cannot replace itself (nil: it can). The release's page is the way then.
func selfUpdateBlocked(inRepo: Bool) -> String? {
    let path = Bundle.main.bundlePath
    if inRepo {
        return "This copy was built in a checkout of the source and follows it: update the checkout and build it again."
    }
    if !path.hasSuffix(".app") { return "This copy is not running as an app." }
    // An app that has not been moved since it was unpacked can be run by macOS from a read-only copy elsewhere.
    if path.contains("/AppTranslocation/") {
        return "macOS is running this copy from a read-only place, as it can with an app that has not been moved since "
            + "it was unpacked. Move RS Re-ARMed Installer to another folder in Finder (Applications, say) and open it "
            + "again, or get the new one from the download page."
    }
    let fm = FileManager.default
    if !fm.isWritableFile(atPath: path) || !fm.isWritableFile(atPath: (path as NSString).deletingLastPathComponent) {
        return "This copy is in a folder that cannot be written to. Get the new one from the download page."
    }
    return nil
}

// A program run to its end, or stopped after LIMIT seconds: its status, and what it printed.
func runTool(_ tool: String, _ arguments: [String], limit: TimeInterval? = nil) -> (status: Int32, output: String) {
    let p = Process()
    p.executableURL = URL(fileURLWithPath: tool)
    p.arguments = arguments
    let out = Pipe()
    p.standardOutput = out
    p.standardError = out
    guard (try? p.run()) != nil else { return (-1, "\(tool) did not start") }
    if let limit = limit {
        DispatchQueue.global().asyncAfter(deadline: .now() + limit) { if p.isRunning { p.terminate() } }
    }
    let data = out.fileHandleForReading.readDataToEndOfFile()
    p.waitUntilExit()
    return (p.terminationStatus, (String(data: data, encoding: .utf8) ?? "").trimmingCharacters(in: .whitespacesAndNewlines))
}

// The update itself: the release's installer downloaded, checked, and put where this one is. Returns the folder
// that holds the bundle it replaced, for whoever opens the new one to remove. When it throws, this copy is as it
// was. It waits for the network: not for the main thread of the window.
func installUpdate(_ update: Update, over bundlePath: String) throws -> String {
    guard !update.zip.isEmpty else {
        throw UpdateError("Version \(update.version) has no installer on its page that this copy can check.")
    }
    guard let zip = fetchData(update.zip, timeout: 120, limit: 64 << 20),
          let sig = fetchData(update.sig, timeout: 30, limit: 4096) else {
        throw UpdateError("The download failed. Check that this Mac is on the internet.")
    }
    // Before anything of it is unpacked or run. A download is not marked as one, so macOS asks nothing about it:
    // this is the check there is.
    guard signatureIsGood(zip, sig, key: updatePublicKey) else {
        throw UpdateError("What was downloaded does not carry RS Re-ARMed's signature. Nothing of it was opened.")
    }
    let fm = FileManager.default
    let bundle = URL(fileURLWithPath: bundlePath)
    // On the bundle's own volume, so that the swap is two renames.
    let work = try fm.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: bundle, create: true)
    var keepWork = false
    defer { if !keepWork { try? fm.removeItem(at: work) } }

    let archive = work.appendingPathComponent(updateZipName)
    try zip.write(to: archive)
    let unpacked = work.appendingPathComponent("new")
    let ditto = runTool("/usr/bin/ditto", ["-x", "-k", archive.path, unpacked.path])
    guard ditto.status == 0 else { throw UpdateError("The download could not be unpacked: \(ditto.output)") }
    // The signature says the zip is the maintainer's, not which release it is: an installer of an earlier release
    // offered as a newer one is refused here.
    let new = unpacked.appendingPathComponent("RS Re-ARMed Installer.app")
    let info = NSDictionary(contentsOf: new.appendingPathComponent("Contents/Info.plist"))
    guard info?["CFBundleIdentifier"] as? String == installerBundleID,
          info?["CFBundleShortVersionString"] as? String == update.version else {
        throw UpdateError("What was downloaded is not version \(update.version) of RS Re-ARMed Installer.")
    }
    let signed = runTool("/usr/bin/codesign", ["--verify", "--strict", new.path])
    guard signed.status == 0 else { throw UpdateError("The downloaded app is damaged: \(signed.output)") }

    let old = work.appendingPathComponent("replaced.app")
    do {
        try fm.moveItem(at: bundle, to: old)
    } catch {
        throw UpdateError("macOS did not let this copy be replaced (\(error.localizedDescription)).")
    }
    do {
        try fm.moveItem(at: new, to: bundle)
    } catch {
        if (try? fm.moveItem(at: old, to: bundle)) == nil {
            keepWork = true
            throw UpdateError("The new installer could not be put in place (\(error.localizedDescription)), and this "
                + "one could not be put back: it is at \(old.path).")
        }
        throw UpdateError("The new installer could not be put in place (\(error.localizedDescription)).")
    }
    keepWork = true
    return work.path
}

// The new installer, opened once this one has gone (a second copy would only bring the first to the front). It is
// told what it replaced, and the folder with the old bundle goes.
func openUpdated(_ bundlePath: String, work: String) {
    let p = Process()
    p.executableURL = URL(fileURLWithPath: "/bin/sh")
    p.arguments = ["-c", #"""
        while kill -0 "$1" 2>/dev/null; do sleep 0.2; done
        [ -n "$3" ] && rm -rf "$3"
        exec /usr/bin/open "$2" --args -UpdatedFrom "$4"
        """#, "sh", String(ProcessInfo.processInfo.processIdentifier), bundlePath, work, rsVersion]
    try? p.run()
}

// --update-now: the update without the window, for tools/installer/test_update.sh. 0: this copy is the new
// release's now (it is not opened); 3: nothing newer; 1: refused, with the reason.
func updateNow() -> Int32 {
    guard let update = latestRelease() else {
        print("no newer release")
        return 3
    }
    if let why = selfUpdateBlocked(inRepo: detectRepoRoot() != nil) {
        print("refused: \(why)")
        return 1
    }
    do {
        let work = try installUpdate(update, over: Bundle.main.bundlePath)
        try? FileManager.default.removeItem(atPath: work)
        print("updated to \(update.version)")
        return 0
    } catch {
        print("refused: \(error.localizedDescription)")
        return 1
    }
}

// MARK: - App delegate & entry point

class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var window: InstallerWindow!

    func applicationDidFinishLaunching(_ notification: Notification) {
        // A second copy of the app would build in the same folders: go to the one that runs.
        if let id = Bundle.main.bundleIdentifier, let other = NSRunningApplication.runningApplications(
            withBundleIdentifier: id).first(where: { $0 != NSRunningApplication.current }) {
            other.activate(options: [])
            NSApp.terminate(nil)
            return
        }
        NSApp.mainMenu = makeMainMenu()
        window = InstallerWindow()
        // Ours to keep: by default a closed window releases itself, and the quit that follows reads this
        // property for the runner (applicationShouldTerminate) and crashes on the freed window.
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.makeKeyAndOrderFront(nil)

        // RS_INSTALLER_PREVIEW=installed|failed|update|updated|mods: the window as it is after such a run, with nothing run
        // (docs/mac/TESTING.md, Installer tests). No update check then.
        if let preview = ProcessInfo.processInfo.environment["RS_INSTALLER_PREVIEW"] {
            window.preview(preview)
            return
        }
        // What this installer replaced, when it was opened by the one that updated itself (openUpdated).
        if let from = UserDefaults.standard.string(forKey: "UpdatedFrom"), versionIsNewer(rsVersion, than: from) {
            window.showUpdated(from: from)
        }
        Task {
            if let update = await checkForUpdate() {
                // Asked once, since this installer builds its own version, not the newest; and it stays in the
                // window's title row for whoever chose Later.
                window.showUpdate(update)
                window.offerWhenFree { self.window.offerUpdate() }
            }
            window.checkBrokenMods()
            let mods = await Task.detached { modUpdates() }.value
            window.offerWhenFree { self.window.offerModUpdates(mods) }
        }
    }

    // Opened again while it runs, as the game does when it starts without a mod.
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows: Bool) -> Bool {
        window?.checkBrokenMods()
        return true
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    // Quitting mid-build stops the running command too: an orphaned warm-up (the game's executable)
    // would keep the launcher and install.sh saying "Rocksmith 2014 is already running".
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        // (seconds, and a bundle is being moved)
        if window?.selfUpdating == true || window?.thirdPartySheet?.placing == true { return .terminateCancel }
        guard let runner = window?.runner, runner.isRunning else { return .terminateNow }
        guard confirmQuit() else { return .terminateCancel }
        runner.stopCurrentCommand()
        return .terminateNow
    }

    // Closing the window quits, so it asks first too: a closed window can't be got back.
    func windowShouldClose(_ sender: NSWindow) -> Bool {
        if window?.selfUpdating == true || window?.thirdPartySheet?.placing == true { return false }
        guard let runner = window?.runner, runner.isRunning else { return true }
        guard confirmQuit() else { return false }
        runner.stopCurrentCommand()
        exit(0)
    }

    @MainActor private func confirmQuit() -> Bool {
        showAlert(
            title: "Stop the installation?",
            message: "RS Re-ARMed is still being built and installed. Quitting stops it; what is done is kept, "
                + "and Build & Install goes on from there later.",
            buttons: ["Continue", "Quit"]  // Return keeps it running
        ) == "Quit"
    }
}

// Main menu: without one there is no ⌘Q, and ⌘C/⌘A do nothing in the log and text fields.
@MainActor
func makeMainMenu() -> NSMenu {
    let main = NSMenu()

    let appMenu = NSMenu()
    appMenu.addItem(withTitle: "Settings and switches…", action: #selector(InstallerWindow.showOptions), keyEquivalent: ",")
    appMenu.addItem(withTitle: "Third-party mods…", action: #selector(InstallerWindow.showThirdPartyMods), keyEquivalent: "")
    appMenu.addItem(.separator())
    appMenu.addItem(withTitle: "Hide RS Re-ARMed Installer", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
    appMenu.addItem(.separator())
    appMenu.addItem(withTitle: "Quit RS Re-ARMed Installer", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
    let appItem = NSMenuItem()
    appItem.submenu = appMenu
    main.addItem(appItem)

    let editMenu = NSMenu(title: "Edit")
    editMenu.addItem(withTitle: "Cut", action: #selector(NSText.cut(_:)), keyEquivalent: "x")
    editMenu.addItem(withTitle: "Copy", action: #selector(NSText.copy(_:)), keyEquivalent: "c")
    editMenu.addItem(withTitle: "Paste", action: #selector(NSText.paste(_:)), keyEquivalent: "v")
    editMenu.addItem(withTitle: "Select All", action: #selector(NSText.selectAll(_:)), keyEquivalent: "a")
    let editItem = NSMenuItem(title: "Edit", action: nil, keyEquivalent: "")
    editItem.submenu = editMenu
    main.addItem(editItem)

    let windowMenu = NSMenu(title: "Window")
    windowMenu.addItem(withTitle: "Minimize", action: #selector(NSWindow.performMiniaturize(_:)), keyEquivalent: "m")
    windowMenu.addItem(withTitle: "Close", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
    let windowItem = NSMenuItem(title: "Window", action: nil, keyEquivalent: "")
    windowItem.submenu = windowMenu
    main.addItem(windowItem)

    return main
}

if CommandLine.arguments.contains("--update-now") { exit(updateNow()) }
if let status = modsCommand(CommandLine.arguments) { exit(status) }
if let i = CommandLine.arguments.firstIndex(of: "--parse-progress"), i + 1 < CommandLine.arguments.count {
    let a = CommandLine.arguments
    exit(parseProgressFile(a[i + 1], step: i + 2 < a.count ? a[i + 2] : "Preparing shaders"))
}

let delegate = AppDelegate()
let app = NSApplication.shared
app.delegate = delegate
app.setActivationPolicy(.regular)
app.activate(ignoringOtherApps: true)
app.run()
