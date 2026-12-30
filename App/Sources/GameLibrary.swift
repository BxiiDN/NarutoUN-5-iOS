import Combine
import Foundation

/// What this binary was recompiled from.
struct BuildIdentity {
    let hasGame: Bool
    let title: String
    let serial: String
    let elfName: String
    let elfHash: String

    static let current: BuildIdentity = {
        let raw = port_engine_identity().pointee
        return BuildIdentity(hasGame: raw.has_game, title: String(cString: raw.title), serial: String(cString: raw.serial),
                             elfName: String(cString: raw.elf_name), elfHash: String(cString: raw.elf_sha256))
    }()
}

@MainActor
final class GameLibrary: ObservableObject {
    enum State: Equatable {
        case missing
        case importing(Double)
        case ready
    }

    @Published private(set) var state = State.missing
    @Published var notice: Notice?
    private var cancellation: CancelFlag?

    init() { refresh() }

    var elfPath: URL { AppPaths.disc.appendingPathComponent(BuildIdentity.current.elfName) }

    func refresh() {
        let identity = BuildIdentity.current
        // Extraction verifies the hash and only then renames the folder into place.
        let present = identity.hasGame && FileManager.default.fileExists(atPath: elfPath.path)
        state = present ? .ready : .missing
    }

    func cancel() { cancellation?.cancel() }

    func explainMissingGame() {
        notice = Notice(title: "IPA ini belum berisi game",
                        message: "Kode game harus dirakit dulu di komputer dari ISO Anda. Setelah IPA berisi game terpasang, pilih ISO yang sama di sini. Langkahnya ada di docs/BUILD.md.")
    }

    func importDisc(from url: URL) {
        if case .importing = state { return }
        let identity = BuildIdentity.current
        guard identity.hasGame else {
            explainMissingGame()
            return
        }
        let flag = CancelFlag()
        cancellation = flag
        state = .importing(0)
        Task {
            let result = await Task.detached(priority: .userInitiated) {
                DiscImporter.run(source: url, identity: identity, flag: flag) { fraction in
                    Task { @MainActor [weak self] in
                        guard let self, case .importing = self.state else { return }
                        self.state = .importing(fraction)
                    }
                }
            }.value
            cancellation = nil
            state = .missing
            refresh()
            if case .failure(let error) = result, !flag.isCancelled {
                notice = Notice(title: "Impor gagal", message: error.message)
            }
        }
    }

    func removeDisc() {
        do {
            try FileManager.default.removeItem(at: AppPaths.disc)
        } catch {
            notice = Notice(title: "Data disc tidak terhapus", message: error.localizedDescription)
        }
        refresh()
    }
}

final class CancelFlag: @unchecked Sendable {
    private let lock = NSLock()
    private var cancelled = false
    var isCancelled: Bool { lock.withLock { cancelled } }
    func cancel() { lock.withLock { cancelled = true } }
}

struct ImportError: Error {
    let message: String
}

enum DiscImporter {
    private final class Progress {
        let flag: CancelFlag
        let report: (Double) -> Void
        var lastPercent = -1
        init(flag: CancelFlag, report: @escaping (Double) -> Void) { self.flag = flag; self.report = report }
    }

    static func run(source: URL, identity: BuildIdentity, flag: CancelFlag, report: @escaping (Double) -> Void) -> Result<Void, ImportError> {
        let scoped = source.startAccessingSecurityScopedResource()
        defer { if scoped { source.stopAccessingSecurityScopedResource() } }

        // Coordination makes iCloud Drive download the image before it is read.
        var coordination: NSError?
        var result: Result<Void, ImportError> = .failure(ImportError(message: "File tidak bisa dibuka."))
        NSFileCoordinator().coordinate(readingItemAt: source, options: [], error: &coordination) { url in
            result = extract(url, identity: identity, flag: flag, report: report)
        }
        if let coordination { return .failure(ImportError(message: coordination.localizedDescription)) }
        return result
    }

    private static func extract(_ url: URL, identity: BuildIdentity, flag: CancelFlag, report: @escaping (Double) -> Void) -> Result<Void, ImportError> {
        var info = port_disc_info()
        var error = [CChar](repeating: 0, count: 256)
        guard port_disc_inspect(url.path, &info, &error, error.count) else {
            return .failure(ImportError(message: String(cString: error)))
        }
        let hash = withUnsafeBytes(of: &info.elf_sha256) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
        let serial = withUnsafeBytes(of: &info.serial) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
        guard hash == identity.elfHash else {
            return .failure(ImportError(message: "Disc ini (\(serial)) berbeda dari disc yang dipakai saat membangun IPA (\(identity.serial)). Region dan revisinya harus sama persis."))
        }

        let volume = try? AppPaths.support.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
        if let free = volume?.volumeAvailableCapacityForImportantUsage, free < Int64(info.total_bytes) + 500_000_000 {
            let need = ByteCountFormatter.string(fromByteCount: Int64(info.total_bytes) + 500_000_000, countStyle: .file)
            return .failure(ImportError(message: "Penyimpanan kurang. Sediakan sekitar \(need)."))
        }

        let files = FileManager.default
        try? files.removeItem(at: AppPaths.discStaging)
        let progress = Progress(flag: flag, report: report)
        let done = port_disc_extract(url.path, AppPaths.discStaging.path, { user, done, total in
            let progress = Unmanaged<Progress>.fromOpaque(user!).takeUnretainedValue()
            let percent = total == 0 ? 0 : Int(done * 100 / total)
            if percent != progress.lastPercent {
                progress.lastPercent = percent
                progress.report(Double(percent) / 100)
            }
            return !progress.flag.isCancelled
        }, Unmanaged.passUnretained(progress).toOpaque(), &error, error.count)
        withExtendedLifetime(progress) {}
        guard done else { return .failure(ImportError(message: String(cString: error))) }

        do {
            if files.fileExists(atPath: AppPaths.disc.path) { try files.removeItem(at: AppPaths.disc) }
            try files.moveItem(at: AppPaths.discStaging, to: AppPaths.disc)
            var values = URLResourceValues()
            values.isExcludedFromBackup = true
            var folder = AppPaths.disc
            try folder.setResourceValues(values)
            return .success(())
        } catch {
            return .failure(ImportError(message: error.localizedDescription))
        }
    }
}
