import SwiftUI

@main
struct NarutoUN5App: App {
    @StateObject private var settings = SettingsStore()
    @StateObject private var library = GameLibrary()
    @StateObject private var saves = SaveManager()
    @StateObject private var session = GameSession()
    @StateObject private var input = InputHub()

    init() {
        AppPaths.prepare()
        _ = port_engine_redirect_logs(AppPaths.log.path)
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(settings)
                .environmentObject(library)
                .environmentObject(saves)
                .environmentObject(session)
                .environmentObject(input)
                .preferredColorScheme(.dark)
                .tint(Theme.orange)
        }
    }
}

struct RootView: View {
    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var saves: SaveManager
    @EnvironmentObject private var session: GameSession
    @EnvironmentObject private var input: InputHub
    @Environment(\.scenePhase) private var phase

    var body: some View {
        ZStack {
            LauncherView()
            if session.isPresented {
                GameView().transition(.opacity)
            }
        }
        .onAppear { input.apply(settings.value) }
        .onChange(of: settings.value) { _, value in input.apply(value) }
        .onChange(of: phase) { _, phase in
            // iOS suspends the process in the background; the EE must be parked before that.
            guard phase != .active, session.isPresented else { return }
            session.pause()
            if settings.value.backupOnPause { saves.backup(reason: "jeda", settings: settings.value) }
        }
    }
}

enum AppPaths {
    static let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    static let support = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
    // The disc copy is large and can be imported again, so it stays out of device backups.
    static let disc = support.appendingPathComponent("Disc", isDirectory: true)
    static let discStaging = support.appendingPathComponent("Disc.importing", isDirectory: true)
    // Saves sit in Documents, where the Files app can reach them.
    static let card = documents.appendingPathComponent("MemoryCard/mc0", isDirectory: true)
    static let backups = documents.appendingPathComponent("Backups", isDirectory: true)
    static let log = documents.appendingPathComponent("engine.log")
    static let hero = support.appendingPathComponent("hero.jpg")

    static func prepare() {
        let files = FileManager.default
        for folder in [support, card, backups] {
            try? files.createDirectory(at: folder, withIntermediateDirectories: true)
        }
        // An import interrupted by a crash leaves its staging folder behind.
        try? files.removeItem(at: discStaging)
        // One log per launch, keeping the previous one for crash reports.
        let previous = documents.appendingPathComponent("engine.previous.log")
        try? files.removeItem(at: previous)
        try? files.moveItem(at: log, to: previous)
    }
}
