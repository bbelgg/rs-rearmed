// The installer's Third-party mods page: optional mods from other projects (mods.json), installed and updated from
// their own releases. Nothing here runs unless the player asks for it, but for one question at the start: whether a
// mod that is installed has a newer release.
//
// A mod's "oldest" in mods.json is the oldest version that works from RS Re-ARMed "since" on (mods_known.py). The game
// starts without an older one (rc_mods.c), and the installer asks at its start and after a build: update, or remove.
//
// A mod's release has mod.json (its version, and each download's name, size and SHA-256) and mod.json.sig, the mod's
// signature of it. The download is the mod's own app, which puts its library into the games' mods folders itself:
// APP --install --home DIR. AGENTS.md ("What the installer takes of a mod's release") has what the mods hold to.

import AppKit
import CryptoKit

// (each of these is one line, which tools/installer/test_mods.sh replaces in the copy it builds)
let systemApplications = "/Applications"
let gameProcesses = "Rocksmith2014|rs2014_lp"
let trashFolder = ""  // the Trash; the test's is a folder of its own

let userApplications = NSHomeDirectory() + "/Applications"

// MARK: - The list, and a mod's release

struct ThirdPartyMod: Decodable {
    let id: String
    let name: String
    let text: String
    let page: String        // its project's page; its releases are under it
    let publicKey: String
    let library: String     // the library's name in a mods folder, without .dylib
    let versionTag: String  // what stands before the version in the library
    let app: String
    let bundleID: String
    let oldest: String?     // the oldest version that works with RS Re-ARMed `since` and later (nil: all do)
    let since: String?

    enum CodingKeys: String, CodingKey {
        case id, name, text, page, library, app, oldest, since
        case publicKey = "public_key", versionTag = "version_tag", bundleID = "bundle_id"
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        id = try c.decode(String.self, forKey: .id)
        name = try c.decode(String.self, forKey: .name)
        text = try c.decode(String.self, forKey: .text)
        page = try c.decode(String.self, forKey: .page)
        library = try c.decode(String.self, forKey: .library)
        versionTag = try c.decode(String.self, forKey: .versionTag)
        // (the list's "others" have none of these: they are known, and not installed from here)
        publicKey = try c.decodeIfPresent(String.self, forKey: .publicKey) ?? ""
        app = try c.decodeIfPresent(String.self, forKey: .app) ?? ""
        bundleID = try c.decodeIfPresent(String.self, forKey: .bundleID) ?? ""
        oldest = try c.decodeIfPresent(String.self, forKey: .oldest)
        since = try c.decodeIfPresent(String.self, forKey: .since)
    }

    var installable: Bool { !publicKey.isEmpty }

    // The version doesn't work with RS Re-ARMed from `since` on. "": the library doesn't say, so it is an old one.
    func isTooOld(_ version: String) -> Bool {
        guard let oldest = oldest else { return false }
        return version.isEmpty || versionIsNewer(oldest, than: version)
    }
}

private let modsList: (mods: [ThirdPartyMod], others: [ThirdPartyMod]) = {
    struct List: Decodable { let mods: [ThirdPartyMod]; let others: [ThirdPartyMod]? }
    guard let url = Bundle.main.url(forResource: "mods", withExtension: "json"), let data = try? Data(contentsOf: url),
          let list = try? JSONDecoder().decode(List.self, from: data) else { return ([], []) }
    return (list.mods, list.others ?? [])
}()
let thirdPartyMods = modsList.mods
let otherMods = modsList.others

// mod.json, as far as a Mac needs it.
struct ModRelease: Decodable {
    struct File: Decodable {
        let system: String
        let machine: String
        let name: String
        let app: String?
        let macos: String?
        let needs: [String: String]  // the oldest RS Re-ARMed it works with, by game: "mac", "learn-play"
        let size: Int
        let sha256: String
    }
    let format: Int
    let mod: String
    let version: String
    let files: [File]

    var file: File? { files.first { $0.system == "macos" && $0.machine == "arm64" } }
}

func isVersion(_ s: String) -> Bool { fullMatch(#"^[0-9]+(\.[0-9]+){1,3}$"#)(s) }

// The mod's newest release. The version is the one the mod's signature covers, not what the page says: an old release
// put in a new one's place is an old version here, and no update. It waits for the network.
func latestModRelease(_ mod: ThirdPartyMod) throws -> ModRelease {
    let at = mod.page + "/releases/latest/download/mod.json"
    guard let data = fetchData(at, timeout: 15, limit: 1 << 20),
          let sig = fetchData(at + ".sig", timeout: 15, limit: 4096) else {
        throw UpdateError("Its newest version could not be looked up. Check the internet connection, or try again later.")
    }
    guard signatureIsGood(data, sig, key: mod.publicKey) else {
        throw UpdateError("Its newest version could not be verified, so it can't be installed from here.")
    }
    guard let release = try? JSONDecoder().decode(ModRelease.self, from: data), release.format == 1,
          release.mod == mod.id, isVersion(release.version), let file = release.file, file.app == mod.app,
          !file.name.contains("/"), file.size > 0, file.size < 1 << 30 else {
        throw UpdateError("This installer can't install its newest version. Update the installer, or get the mod from its page.")
    }
    return release
}

// MARK: - What is installed

// A game of RS Re-ARMed's on this Mac, and the mod in it.
struct ModdedGame {
    let game: String      // "mac" or "learnplay"
    let version: String?  // the installed RS Re-ARMed's (nil: its app is not where the installer puts it)
    let mod: String?      // the mod's version; "" for a library that doesn't say; nil: the game doesn't have it
    let drive: String?    // the drive its files are on, when that is not connected

    var name: String { game == "learnplay" ? gameLP : gameMac }
    var needsKey: String { game == "learnplay" ? "learn-play" : "mac" }

    // The game starts without the mod it has. (A game built by an installer older than the change still runs it.)
    func isBroken(_ mod: ThirdPartyMod) -> Bool {
        guard let have = self.mod, let since = mod.since, mod.isTooOld(have) else { return false }
        return version.map { !versionIsNewer(since, than: $0) } ?? true
    }
}

func modLibraryPath(_ mod: ThirdPartyMod, _ home: String) -> String { "\(home)/mods/\(mod.library).dylib" }

func isBroken(_ mod: ThirdPartyMod) -> Bool { moddedGames(mod).contains { $0.isBroken(mod) } }

func appVersion(_ app: String) -> String? {
    NSDictionary(contentsOfFile: app + "/Contents/Info.plist")?["CFBundleShortVersionString"] as? String
}

func appBundleID(_ app: String) -> String? {
    NSDictionary(contentsOfFile: app + "/Contents/Info.plist")?["CFBundleIdentifier"] as? String
}

func libraryVersion(_ path: String, tag: String) -> String? {
    guard FileManager.default.fileExists(atPath: path) else { return nil }
    guard let data = try? Data(contentsOf: URL(fileURLWithPath: path), options: .mappedIfSafe),
          let at = data.range(of: Data(tag.utf8)) else { return "" }
    let version = String(decoding: data[at.upperBound...].prefix(32).prefix { $0 != 0 }, as: UTF8.self)
    return isVersion(version) ? version : ""
}

func moddedGames(_ mod: ThirdPartyMod) -> [ModdedGame] {
    [("mac", nativeHome, launcherApp), ("learnplay", lpHome, lpApp)].compactMap { game, home, app in
        // (a game on a drive that isn't connected is a link that leads nowhere: installed, but the mod's app can't see it)
        let drive = gameCopyDriveMissing(game)
        guard drive != nil || FileManager.default.fileExists(atPath: home + "/game") else { return nil }
        return ModdedGame(game: game, version: appVersion(app),
                          mod: libraryVersion(modLibraryPath(mod, home), tag: mod.versionTag), drive: drive)
    }
}

// The mod's app, in /Applications or the home's Applications: the newer when it is in both.
func modApp(_ mod: ThirdPartyMod) -> String? {
    let copies = ["\(systemApplications)/\(mod.app)", "\(userApplications)/\(mod.app)"].filter { appBundleID($0) == mod.bundleID }
    return copies.dropFirst().reduce(copies.first) {
        versionIsNewer(appVersion($1) ?? "0", than: appVersion($0!) ?? "0") ? $1 : $0
    }
}

// MARK: - What the page says of a mod

struct ModStatus {
    enum Action: String { case none = "", install = "Install", update = "Update", getApp = "Get the App" }
    let text: String
    let action: Action
    var blocked = false  // the action is what there is to do, but the text says what has to be done first
}

// RELEASE: the mod's newest (nil: not known, for the reason PROBLEM, or not asked yet).
func modStatus(_ mod: ThirdPartyMod, _ games: [ModdedGame], app: String?, release: ModRelease?, problem: String?) -> ModStatus {
    guard !games.isEmpty else {
        return ModStatus(text: "Install the game first, with Build & Install.", action: .none)
    }
    let have = games.filter { $0.mod != nil }
    let lack = games.filter { $0.mod == nil }
    let known = { (v: String) in v.isEmpty ? "An unknown version" : v }
    let installed: String  // (without its full stop)
    if have.isEmpty {
        installed = "Not installed"
    } else if lack.isEmpty, Set(have.map { $0.mod! }).count == 1 {
        installed = "\(known(have[0].mod!)) installed"
    } else {
        installed = have.map { "\(known($0.mod!)) installed in \($0.name)" }.joined(separator: ", ")
            + lack.map { ", not in \($0.name)" }.joined()
    }
    // (said of the installed version, before what there is to do about it)
    let broken = !games.contains { $0.isBroken(mod) } ? ""
        : " The installed version doesn't work with RS Re-ARMed \(mod.since!) or later, so the game starts without it."
    guard mod.installable else { return ModStatus(text: installed + "." + broken, action: .none) }
    guard let release = release, let file = release.file else {
        return ModStatus(text: installed + "." + broken + " " + (problem ?? "Looking for its newest version…"), action: .none)
    }
    let new = release.version
    // The mod's project has yet to release a version that works. (A newer one someone has got elsewhere is as below.)
    if mod.isTooOld(new), !have.contains(where: { versionIsNewer($0.mod!, than: new) }) {
        return ModStatus(text: installed + "." + (broken.isEmpty
            ? " Its newest version (\(new)) doesn't work with RS Re-ARMed \(mod.since!) or later."
            : broken + " No version that works is out yet."), action: .none)
    }
    // (a library newer than the release, which someone built or got elsewhere, stays: the mod's app leaves it too)
    let old = have.filter { $0.mod!.isEmpty || versionIsNewer(new, than: $0.mod!) }
    let newer = have.contains { !$0.mod!.isEmpty && versionIsNewer($0.mod!, than: new) }
    // (the library can be newer than its app: another copy of the app put it there)
    let oldApp = newer ? nil : app.flatMap(appVersion).flatMap { versionIsNewer(new, than: $0) ? $0 : nil }
    let action: ModStatus.Action = !old.isEmpty ? .update : !lack.isEmpty ? .install : app == nil ? .getApp
        : oldApp != nil ? .update : .none
    var text = installed
    if !old.isEmpty || !lack.isEmpty { text += ", \(new) available" }
    else if app == nil { text += ", but its app is missing" }
    else if newer { text += ", newer than the latest release (\(new))" }
    else if let oldApp = oldApp { text += ", but its app is version \(oldApp)" }
    else { text += ", the latest version" }
    text += "." + broken
    guard action != .none else { return ModStatus(text: text, action: action) }
    if let g = games.first(where: { $0.drive != nil }) {
        return ModStatus(text: text + " Connect the drive \(g.drive!) first: \(g.name) is on it.", action: action, blocked: true)
    }
    if let macos = file.macos, versionIsNewer(macos, than: macOSVersion()) {
        return ModStatus(text: text + " It needs macOS \(macos) or later.", action: action, blocked: true)
    }
    for g in old + lack {
        if let needs = file.needs[g.needsKey], let version = g.version, versionIsNewer(needs, than: version) {
            // (Build & Install installs this installer's own version)
            let first = versionIsNewer(needs, than: rsVersion) ? "update this installer, then click Build & Install."
                : "click Build & Install first."
            return ModStatus(text: text + " It needs RS Re-ARMed \(needs) or later. \(g.name) has \(version): " + first,
                             action: action, blocked: true)
        }
    }
    return ModStatus(text: text, action: action)
}

func macOSVersion() -> String {
    let v = ProcessInfo.processInfo.operatingSystemVersion
    return "\(v.majorVersion).\(v.minorVersion).\(v.patchVersion)"
}

// The mods that are installed and have a newer release this Mac can take: what the installer offers at its start.
// Without a mod installed nothing is asked of the network.
// Those the game starts without are asked about on their own (brokenMods).
func modUpdates() -> [(mod: ThirdPartyMod, release: ModRelease)] {
    thirdPartyMods.compactMap { mod in
        guard moddedGames(mod).contains(where: { $0.mod != nil }), !isBroken(mod), let release = try? latestModRelease(mod),
              modUpdateFits(mod, release) else { return nil }
        return (mod, release)
    }
}

func modUpdateFits(_ mod: ThirdPartyMod, _ release: ModRelease) -> Bool {
    let status = modStatus(mod, moddedGames(mod), app: modApp(mod), release: release, problem: nil)
    return status.action == .update && !status.blocked
}

// The installed mods the game starts without, each with the release that mends it, when there is one this Mac can take.
// With none, nothing is asked of the network.
func brokenMods() -> [(mod: ThirdPartyMod, release: ModRelease?)] {
    (thirdPartyMods + otherMods).filter(isBroken).map { mod in
        guard mod.installable, let release = try? latestModRelease(mod), modUpdateFits(mod, release) else { return (mod, nil) }
        return (mod, release)
    }
}

// MARK: - Installing

func gameIsRunning() -> Bool { runTool("/usr/bin/pgrep", ["-x", gameProcesses]).status == 0 }

// An install's download, for the page's Cancel.
final class ModDownload: @unchecked Sendable {
    private let lock = NSLock()
    private var task: URLSessionTask?
    private var stopped = false
    var cancelled: Bool { lock.lock(); defer { lock.unlock() }; return stopped }
    func started(_ t: URLSessionTask) {
        lock.lock()
        defer { lock.unlock() }
        task = t
        if stopped { t.cancel() }
    }
    func cancel() {
        lock.lock()
        defer { lock.unlock() }
        stopped = true
        task?.cancel()
    }
}

// The mod's app downloaded, checked, put into Applications and told to install its library. Returns what the app
// said. When it throws, the app that was there is back. PLACING is called when files start to move, and can throw to
// stop there. It waits for the network: not for the main thread of the window.
func installMod(_ mod: ThirdPartyMod, _ release: ModRelease, download: ModDownload = ModDownload(),
                placing: () throws -> Void = {}) throws -> String {
    guard let file = release.file else { throw UpdateError("This release has nothing for a Mac.") }
    // Asked before the download, and the mod's app again after it: the game can have started meanwhile.
    let refuseOpen = {
        if !NSRunningApplication.runningApplications(withBundleIdentifier: mod.bundleID).isEmpty {
            throw UpdateError("\(mod.name) is open. Quit it and try again.")
        }
    }
    if gameIsRunning() { throw UpdateError("The game is running. Quit it and try again.") }
    try refuseOpen()
    guard let zip = fetchData("\(mod.page)/releases/download/v\(release.version)/\(file.name)", timeout: 120,
                              limit: file.size, started: download.started)
    else {
        if download.cancelled { throw CancellationError() }
        throw UpdateError("The download failed. Check the internet connection, or try again later.")
    }
    // Before anything of it is unpacked or run: macOS asks nothing about a file the installer downloaded.
    guard zip.count == file.size,
          SHA256.hash(data: zip).map({ String(format: "%02x", $0) }).joined() == file.sha256.lowercased() else {
        throw UpdateError("The download is damaged or was changed, so it was not opened. Try again.")
    }
    let fm = FileManager.default
    let there = modApp(mod)
    // (a copy in /Applications this user can't change stays, and the home's Applications gets the new one)
    let place = there.flatMap { fm.isWritableFile(atPath: $0) && fm.isWritableFile(atPath: ($0 as NSString).deletingLastPathComponent) ? $0 : nil }
        ?? "\(userApplications)/\(mod.app)"
    try fm.createDirectory(atPath: (place as NSString).deletingLastPathComponent, withIntermediateDirectories: true)
    let target = URL(fileURLWithPath: place)
    let work = try fm.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: target.deletingLastPathComponent(),
                          create: true)
    var keepWork = false
    defer { if !keepWork { try? fm.removeItem(at: work) } }

    let archive = work.appendingPathComponent("mod.zip")
    try zip.write(to: archive)
    let unpacked = work.appendingPathComponent("new")
    let ditto = runTool("/usr/bin/ditto", ["-x", "-k", archive.path, unpacked.path])
    guard ditto.status == 0 else { throw UpdateError("The download could not be unpacked: \(ditto.output)") }
    let new = unpacked.appendingPathComponent(mod.app)
    guard appBundleID(new.path) == mod.bundleID, appVersion(new.path) == release.version,
          let program = Bundle(url: new)?.executableURL?.lastPathComponent else {
        throw UpdateError("What was downloaded is not \(mod.name) \(release.version).")
    }
    let signed = runTool("/usr/bin/codesign", ["--verify", "--strict", new.path])
    guard signed.status == 0 else { throw UpdateError("The downloaded app is damaged: \(signed.output)") }

    try placing()
    try refuseOpen()
    // A newer app than the release's stays where it is, and the release's installs from the scratch folder.
    let keep = fm.fileExists(atPath: place) && appBundleID(place) == mod.bundleID
        && versionIsNewer(appVersion(place) ?? "0", than: release.version)
    let old = work.appendingPathComponent("replaced.app")
    var replaced = false
    if !keep {
        if fm.fileExists(atPath: place) {
            guard appBundleID(place) == mod.bundleID else {
                throw UpdateError("\((place as NSString).abbreviatingWithTildeInPath) is another app. Move it away and try again.")
            }
            do {
                try fm.moveItem(at: target, to: old)
            } catch {
                throw UpdateError("macOS did not let \((place as NSString).abbreviatingWithTildeInPath) be replaced "
                    + "(\(error.localizedDescription)). Move it to the Trash and try again.")
            }
            replaced = true
        }
        do {
            try fm.moveItem(at: new, to: target)
        } catch {
            if replaced, (try? fm.moveItem(at: old, to: target)) == nil { keepWork = true }
            throw UpdateError("The app could not be put into Applications (\(error.localizedDescription))."
                + (keepWork ? " The one that was there is at \(old.path)." : ""))
        }
    }
    let run = runTool("\(keep ? new.path : place)/Contents/MacOS/\(program)", ["--install", "--home", nativeHome],
                      limit: 180)
    guard run.status == 0 else {
        if !keep {
            try? fm.removeItem(at: target)
            if replaced, (try? fm.moveItem(at: old, to: target)) == nil { keepWork = true }
        }
        throw UpdateError("\(mod.name) could not install itself: \(run.output.isEmpty ? "it did not finish." : run.output)"
            + (keepWork ? " The app that was there is at \(old.path)." : ""))
    }
    return run.output
}

// MARK: - Removing

// The mod's library in the Trash, from every game that has it. Its settings and its own app stay.
func removeMod(_ mod: ThirdPartyMod) throws {
    if gameIsRunning() { throw UpdateError("The game is running. Quit it and try again.") }
    for home in [nativeHome, lpHome] {
        let library = URL(fileURLWithPath: modLibraryPath(mod, home))
        guard FileManager.default.fileExists(atPath: library.path) else { continue }
        do {
            if trashFolder.isEmpty {
                try FileManager.default.trashItem(at: library, resultingItemURL: nil)
            } else {
                try FileManager.default.moveItem(atPath: library.path, toPath: "\(trashFolder)/\(UUID().uuidString)")
            }
        } catch {
            throw UpdateError("\((library.path as NSString).abbreviatingWithTildeInPath) could not be moved to the Trash: "
                + error.localizedDescription)
        }
    }
}

// MARK: - Without the window

// --mods-status and --mods-install ID, for tools/installer/test_mods.sh: what the page would say and do. 0: done;
// 3: nothing to do; 1: refused, with the reason. --mods-updates: what the start would offer; --mods-broken: what it
// would ask to update or remove; --mods-remove ID: the page's Remove.
func modsCommand(_ a: [String]) -> Int32? {
    if a.contains("--mods-updates") {
        for u in modUpdates() { print("\(u.mod.id) \(u.release.version)") }
        return 0
    }
    if a.contains("--mods-broken") {
        for b in brokenMods() { print("\(b.mod.id) \(b.release?.version ?? "-")") }
        return 0
    }
    if let i = a.firstIndex(of: "--mods-remove") {
        guard i + 1 < a.count, let mod = (thirdPartyMods + otherMods).first(where: { $0.id == a[i + 1] }) else {
            print("refused: no such mod")
            return 1
        }
        do { try removeMod(mod) } catch { print("refused: \(error.localizedDescription)"); return 1 }
        return 0
    }
    let install = a.firstIndex(of: "--mods-install")
    guard install != nil || a.contains("--mods-status") else { return nil }
    if let i = install {
        guard i + 1 < a.count, let mod = thirdPartyMods.first(where: { $0.id == a[i + 1] }) else {
            print("refused: no such mod")
            return 1
        }
        do {
            let release = try latestModRelease(mod)
            let status = modStatus(mod, moddedGames(mod), app: modApp(mod), release: release, problem: nil)
            if status.action == .none { print(status.text); return 3 }
            if status.blocked { print("refused: \(status.text)"); return 1 }
            print(try installMod(mod, release))
            return 0
        } catch {
            print("refused: \(error.localizedDescription)")
            return 1
        }
    }
    for mod in modsToShow() {
        var release: ModRelease?
        var problem: String?
        if mod.installable { do { release = try latestModRelease(mod) } catch { problem = error.localizedDescription } }
        let s = modStatus(mod, moddedGames(mod), app: modApp(mod), release: release, problem: problem)
        print("\(mod.id) [\(s.action.rawValue)\(s.blocked ? ", blocked" : "")] \(s.text)")
    }
    return 0
}

// The page's mods: the ones it installs, and another one only when the game starts without it.
func modsToShow() -> [ThirdPartyMod] { thirdPartyMods + otherMods.filter(isBroken) }

// MARK: - The page

@MainActor
final class ThirdPartyModsSheet: NSObject {
    let sheet = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 600, height: 200), styleMask: [.titled],
                         backing: .buffered, defer: false)
    @MainActor private final class Row {
        let mod: ThirdPartyMod
        let status = NSTextField(wrappingLabelWithString: "")
        let action = NSButton(title: "Install", target: nil, action: nil)
        let open = NSButton(title: "Open", target: nil, action: nil)
        let remove = NSButton(title: "Remove", target: nil, action: nil)
        let more = NSButton(title: "Read more on GitHub", target: nil, action: nil)
        let spinner = NSProgressIndicator()
        let cancel = NSButton(title: "Cancel", target: nil, action: nil)
        var release: ModRelease?
        var problem: String?
        var said: (text: String, good: Bool)?  // how the last install ended
        init(_ mod: ThirdPartyMod) { self.mod = mod }
    }
    private let rows = modsToShow().map { Row($0) }
    private let done = NSButton(title: "Done", target: nil, action: nil)
    private var queue: [Row] = []
    private var busy: Row?
    private var download: ModDownload?
    private(set) var placing = false  // files are being moved: the installer stays open for that moment

    // UPDATE: the mods to update at once (the offer at the start said yes to these). SHOWN: made-up releases, for a
    // look at the page with nothing asked of the network.
    init(update: [(mod: ThirdPartyMod, release: ModRelease)] = [], shown: [String: ModRelease]? = nil) {
        super.init()
        let width: CGFloat = 540
        func text(_ s: String, size: CGFloat, color: NSColor = .secondaryLabelColor) -> NSTextField {
            let l = NSTextField(wrappingLabelWithString: s)
            l.font = .systemFont(ofSize: size)
            l.textColor = color
            l.isSelectable = false
            return l
        }
        func fixWidth(_ v: NSView) {
            v.translatesAutoresizingMaskIntoConstraints = false
            v.widthAnchor.constraint(equalToConstant: width).isActive = true
        }
        let stack = NSStackView()
        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 6
        stack.edgeInsets = NSEdgeInsets(top: 20, left: 20, bottom: 20, right: 20)
        stack.translatesAutoresizingMaskIntoConstraints = false

        let title = NSTextField(labelWithString: "Third-party mods")
        title.font = .boldSystemFont(ofSize: 14)
        stack.addArrangedSubview(title)
        let intro = text("These are third-party mods, not part of RS Re-ARMed. The game works without them. Each has its "
                         + "own releases and support.", size: 12)
        fixWidth(intro)
        stack.addArrangedSubview(intro)
        stack.setCustomSpacing(16, after: intro)

        for (i, row) in rows.enumerated() {
            let line = NSBox()
            line.boxType = .separator
            fixWidth(line)
            stack.addArrangedSubview(line)
            stack.setCustomSpacing(12, after: line)
            let name = NSTextField(labelWithString: row.mod.name)
            name.font = .boldSystemFont(ofSize: 13)
            stack.addArrangedSubview(name)
            let what = text(row.mod.text, size: 12)
            fixWidth(what)
            stack.addArrangedSubview(what)
            row.status.font = .systemFont(ofSize: 12, weight: .medium)
            fixWidth(row.status)
            stack.addArrangedSubview(row.status)
            for (b, sel) in [(row.action, #selector(act(_:))), (row.open, #selector(openApp(_:))), (row.remove, #selector(removed(_:))),
                             (row.more, #selector(readMore(_:))), (row.cancel, #selector(cancelled(_:)))] {
                b.bezelStyle = .rounded
                b.target = self
                b.action = sel
                b.tag = i
                b.setAccessibilityLabel("\(b.title): \(row.mod.name)")
            }
            row.more.toolTip = row.mod.page
            row.spinner.style = .spinning
            row.spinner.controlSize = .small
            row.spinner.isDisplayedWhenStopped = false
            let buttons = NSStackView(views: [row.action, row.open, row.remove, row.more, row.cancel, row.spinner])
            buttons.orientation = .horizontal
            buttons.spacing = 8
            stack.addArrangedSubview(buttons)
            stack.setCustomSpacing(16, after: buttons)
        }

        done.bezelStyle = .rounded
        done.keyEquivalent = "\u{1b}"
        done.target = self
        done.action = #selector(closed)
        let bottom = NSStackView()
        bottom.orientation = .horizontal
        bottom.addView(done, in: .trailing)
        done.widthAnchor.constraint(greaterThanOrEqualToConstant: 90).isActive = true
        fixWidth(bottom)
        stack.addArrangedSubview(bottom)

        let content = NSView()
        content.addSubview(stack)
        NSLayoutConstraint.activate([
            stack.topAnchor.constraint(equalTo: content.topAnchor),
            stack.bottomAnchor.constraint(equalTo: content.bottomAnchor),
            stack.leadingAnchor.constraint(equalTo: content.leadingAnchor),
            stack.trailingAnchor.constraint(equalTo: content.trailingAnchor),
        ])
        sheet.contentView = content
        // Quitting works while the page is open, but for the moment files are moved (applicationShouldTerminate).
        sheet.preventsApplicationTerminationWhenModal = false
        // A mod's own app may have installed or removed something meanwhile.
        NotificationCenter.default.addObserver(self, selector: #selector(refresh), name: NSApplication.didBecomeActiveNotification,
                                               object: nil)

        for row in rows {
            if let shown = shown {
                row.release = shown[row.mod.id]
                if row.release == nil { row.problem = "(a preview: nothing was asked)" }
            } else if let u = update.first(where: { $0.mod.id == row.mod.id }) {
                row.release = u.release
                queue.append(row)
            } else if row.mod.installable {
                let mod = row.mod
                Task {
                    switch await Task.detached(operation: { Result { try latestModRelease(mod) } }).value {
                    case .success(let r): row.release = r
                    case .failure(let e): row.problem = e.localizedDescription
                    }
                    show(row)
                }
            }
            show(row)
        }
        next()
    }

    private func show(_ row: Row) {
        let app = modApp(row.mod)
        let games = moddedGames(row.mod)
        let s = modStatus(row.mod, games, app: app, release: row.release, problem: row.problem)
        if busy === row {
            let size = row.release?.file.map { ByteCountFormatter.string(fromByteCount: Int64($0.size), countStyle: .file) } ?? ""
            row.status.stringValue = placing ? "Installing \(row.release?.version ?? "")…"
                : "Downloading \(row.release?.version ?? "") (\(size))…"
            row.status.textColor = .labelColor
            row.spinner.startAnimation(nil)
        } else {
            row.status.stringValue = [s.text, row.said?.text ?? ""].filter { !$0.isEmpty }.joined(separator: "\n")
            row.status.textColor = s.blocked || row.said?.good == false
                || games.contains { $0.isBroken(row.mod) } ? .systemOrange : .labelColor
            row.spinner.stopAnimation(nil)
        }
        row.action.title = s.action.rawValue
        row.action.setAccessibilityLabel("\(s.action.rawValue): \(row.mod.name)")
        row.action.isHidden = s.action == .none
        row.action.isEnabled = busy == nil && !s.blocked
        row.open.isHidden = app == nil
        row.open.isEnabled = busy !== row
        row.remove.isHidden = !games.contains { $0.mod != nil }
        row.remove.isEnabled = busy == nil
        row.cancel.isHidden = busy !== row
        row.cancel.isEnabled = !placing && download?.cancelled == false
        done.isEnabled = busy == nil
        sheet.contentView?.layoutSubtreeIfNeeded()
        if let size = sheet.contentView?.fittingSize { sheet.setContentSize(size) }
    }

    // One at a time.
    private func next() {
        guard busy == nil, !queue.isEmpty else { return }
        let row = queue.removeFirst()
        guard let release = row.release else { return next() }
        busy = row
        let download = ModDownload()
        self.download = download
        row.said = nil
        rows.forEach(show)
        let mod = row.mod
        Task {
            let result = await Task.detached {
                Result {
                    try installMod(mod, release, download: download) {
                        try DispatchQueue.main.sync {
                            if download.cancelled { throw CancellationError() }
                            MainActor.assumeIsolated { self.placing = true; self.refresh() }
                        }
                    }
                }
            }.value
            busy = nil
            placing = false
            switch result {
            // (what the mod's app says of a good install is about its own window)
            case .success: row.said = ("Done. Click Open to set it up.", true)
            case .failure(is CancellationError): row.said = nil
            case .failure(let error): row.said = (error.localizedDescription, false)
            }
            rows.forEach(show)
            next()
        }
    }

    @objc private func refresh() { rows.forEach(show) }

    @objc private func cancelled(_ sender: NSButton) {
        queue = []
        download?.cancel()
        refresh()
    }

    @objc private func act(_ sender: NSButton) {
        queue.append(rows[sender.tag])
        next()
    }

    @objc private func openApp(_ sender: NSButton) {
        guard let app = modApp(rows[sender.tag].mod) else { return }
        NSWorkspace.shared.openApplication(at: URL(fileURLWithPath: app), configuration: NSWorkspace.OpenConfiguration())
    }

    @objc private func removed(_ sender: NSButton) {
        let row = rows[sender.tag]
        guard showAlert(title: "Remove \(row.mod.name)?", message: "The game starts without it. Its settings are kept.",
                        buttons: ["Remove", "Cancel"]) == "Remove" else { return }
        do {
            try removeMod(row.mod)
            row.said = ("Removed. It is in the Trash.", true)
        } catch {
            row.said = (error.localizedDescription, false)
        }
        show(row)
    }

    @objc private func readMore(_ sender: NSButton) {
        if let url = URL(string: rows[sender.tag].mod.page) { NSWorkspace.shared.open(url) }
    }

    @objc private func closed() { sheet.sheetParent?.endSheet(sheet) }

    // RS_INSTALLER_PREVIEW=mods: this Mac's own folders, against made-up releases.
    static func preview() -> ThirdPartyModsSheet {
        let made = { (id: String, app: String) in
            ModRelease(format: 1, mod: id, version: "99.0.0", files: [ModRelease.File(
                system: "macos", machine: "arm64", name: "none.zip", app: app, macos: nil, needs: [:], size: 1, sha256: "")])
        }
        return ThirdPartyModsSheet(shown: Dictionary(uniqueKeysWithValues: thirdPartyMods.map { ($0.id, made($0.id, $0.app)) }))
    }
}
