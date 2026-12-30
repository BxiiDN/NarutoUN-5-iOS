import Combine
import Foundation

struct SaveBackup: Identifiable, Hashable {
    let url: URL
    let date: Date
    var id: URL { url }
}

/// Memory card imports, exports and dated folder copies of the card.
@MainActor
final class SaveManager: ObservableObject {
    @Published private(set) var backups: [SaveBackup] = []
    @Published private(set) var externalFolderName: String?
    @Published var notice: Notice?

    private static let bookmarkKey = "backup.folder"
    private static let keep = 20
    private let files = FileManager.default

    init() {
        refresh()
        externalFolderName = externalFolder()?.lastPathComponent
    }

    func refresh() {
        let found = (try? files.contentsOfDirectory(at: AppPaths.backups, includingPropertiesForKeys: [.creationDateKey], options: .skipsHiddenFiles)) ?? []
        backups = found.filter(\.hasDirectoryPath).map {
            SaveBackup(url: $0, date: (try? $0.resourceValues(forKeys: [.creationDateKey]).creationDate) ?? .distantPast)
        }.sorted { $0.date > $1.date }
    }

    private var cardHasSaves: Bool {
        !((try? files.contentsOfDirectory(atPath: AppPaths.card.path).filter { !$0.hasPrefix(".") }) ?? []).isEmpty
    }

    @discardableResult
    func backup(reason: String, settings: Settings) -> Bool {
        guard cardHasSaves else { return false }
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyy-MM-dd HH.mm.ss"
        let stamp = formatter.string(from: Date())
        let target = AppPaths.backups.appendingPathComponent("\(stamp) \(reason)", isDirectory: true)
        do {
            if files.fileExists(atPath: target.path) { return true }
            try files.copyItem(at: AppPaths.card, to: target)
            if settings.externalBackup { try copyOutside(target) }
        } catch {
            notice = Notice(title: "Cadangan gagal", message: error.localizedDescription)
        }
        refresh()
        // Only automatic copies are trimmed; ones the player made stay.
        for old in backups.filter({ !$0.url.lastPathComponent.hasSuffix("manual") }).dropFirst(Self.keep) {
            try? files.removeItem(at: old.url)
        }
        refresh()
        return true
    }

    func restore(_ backup: SaveBackup, settings: Settings) {
        self.backup(reason: "sebelum pulihkan", settings: settings)
        let staging = AppPaths.card.deletingLastPathComponent().appendingPathComponent(".restore", isDirectory: true)
        do {
            try? files.removeItem(at: staging)
            try files.copyItem(at: backup.url, to: staging)
            _ = try files.replaceItemAt(AppPaths.card, withItemAt: staging)
            notice = Notice(title: "Save dipulihkan", message: "Isi sebelumnya disimpan sebagai cadangan baru.")
        } catch {
            notice = Notice(title: "Pemulihan gagal", message: error.localizedDescription)
        }
    }

    // MARK: .ps2 images

    func importCard(from url: URL, settings: Settings) {
        backup(reason: "sebelum impor", settings: settings)
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        var coordination: NSError?
        NSFileCoordinator().coordinate(readingItemAt: url, options: [], error: &coordination) { url in
            var imported: UInt32 = 0, skipped: UInt32 = 0
            var error = [CChar](repeating: 0, count: 256)
            if port_card_import(url.path, AppPaths.card.path, false, &imported, &skipped, &error, error.count) {
                let kept = skipped > 0 ? " \(skipped) save yang sudah ada tidak ditimpa." : ""
                notice = Notice(title: "Impor selesai", message: "\(imported) save ditambahkan.\(kept)")
            } else {
                notice = Notice(title: "Impor gagal", message: String(cString: error))
            }
        }
        if let coordination { notice = Notice(title: "Impor gagal", message: coordination.localizedDescription) }
    }

    func exportCard() -> URL? {
        let target = files.temporaryDirectory.appendingPathComponent("MemoryCard.ps2")
        var count: UInt32 = 0
        var error = [CChar](repeating: 0, count: 256)
        if port_card_export(AppPaths.card.path, target.path, &count, &error, error.count) { return target }
        notice = Notice(title: "Ekspor gagal", message: String(cString: error))
        return nil
    }

    // MARK: iCloud Drive or any other Files folder
    // Sideloaded apps cannot count on the iCloud entitlement, so the player picks the folder.

    func setExternalFolder(_ url: URL) -> Bool {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        do {
            UserDefaults.standard.set(try url.bookmarkData(), forKey: Self.bookmarkKey)
            externalFolderName = url.lastPathComponent
            return true
        } catch {
            notice = Notice(title: "Folder tidak bisa dipakai", message: error.localizedDescription)
            return false
        }
    }

    private func externalFolder() -> URL? {
        guard let data = UserDefaults.standard.data(forKey: Self.bookmarkKey) else { return nil }
        var stale = false
        return try? URL(resolvingBookmarkData: data, bookmarkDataIsStale: &stale)
    }

    private func copyOutside(_ backup: URL) throws {
        guard let folder = externalFolder() else { throw ImportError(message: "Folder cadangan perlu dipilih ulang.") }
        let scoped = folder.startAccessingSecurityScopedResource()
        defer { if scoped { folder.stopAccessingSecurityScopedResource() } }
        var coordination: NSError?
        var failure: Error?
        NSFileCoordinator().coordinate(writingItemAt: folder.appendingPathComponent(backup.lastPathComponent), options: .forReplacing, error: &coordination) { target in
            do { try files.copyItem(at: backup, to: target) } catch { failure = error }
        }
        if let error = coordination ?? failure { throw error }
    }
}

extension ImportError: LocalizedError {
    var errorDescription: String? { message }
}
