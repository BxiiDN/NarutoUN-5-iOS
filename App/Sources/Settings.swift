import SwiftUI

enum Smoothing: String, Codable, CaseIterable { case off, fxaa }
enum Scaling: String, Codable, CaseIterable {
    case nearest, bilinear, sharp

    var title: String {
        switch self {
        case .nearest: return "Piksel asli"
        case .bilinear: return "Bilinear halus"
        case .sharp: return "Bilinear tajam"
        }
    }
}

struct ButtonPlacement: Codable, Equatable {
    var x: Double  // centre, 0...1 of the screen
    var y: Double
    var scale: Double = 1
}

struct Settings: Codable, Equatable {
    // Picture
    var outputScale = 3
    var frameRate = 60
    var smoothing = Smoothing.off
    var scaling = Scaling.sharp
    var vivid = false
    var clarity = true
    var deinterlace = false
    var wide = false
    // Controls
    var touchOverlay = true
    var haptics = true
    var tilt = false
    var overlayOpacity = 0.55
    var layout: [String: ButtonPlacement] = TouchLayout.standard
    // Storage
    var backupOnPause = true
    var backupOnExit = true
    var externalBackup = false
}

@MainActor
final class SettingsStore: ObservableObject {
    @Published var value: Settings {
        didSet {
            if let data = try? JSONEncoder().encode(value) { UserDefaults.standard.set(data, forKey: Self.key) }
        }
    }
    private static let key = "settings.v1"

    init() {
        let stored = UserDefaults.standard.data(forKey: Self.key)
        value = stored.flatMap { try? JSONDecoder().decode(Settings.self, from: $0) } ?? Settings()
    }
}
