import AVFoundation
import SwiftUI

/// Owns the engine thread and the audio output.
@MainActor
final class GameSession: ObservableObject {
    @Published private(set) var isPresented = false
    @Published private(set) var isPaused = false
    @Published var notice: Notice?
    private let audio = AudioOutput()
    private var running = false

    /// True while a paused game can be continued from the launcher.
    var canResume: Bool { running && !isPresented }

    func start(elf: URL) {
        guard !running else { resume(); return }
        running = true
        isPaused = false
        isPresented = true
        UIApplication.shared.isIdleTimerDisabled = true
        audio.start()
        let thread = Thread { [weak self] in
            let state = elf.path.withCString { elf in
                AppPaths.disc.path.withCString { disc in
                    AppPaths.card.path.withCString { card in
                        var paths = port_boot_paths(elf_path: elf, disc_root: disc, card_root: card, disc_image: nil)
                        return port_engine_run(&paths)
                    }
                }
            }
            let message = String(cString: port_engine_last_error())
            Task { @MainActor in self?.ended(state, message) }
        }
        thread.name = "Engine"
        thread.stackSize = 8 << 20
        thread.qualityOfService = .userInteractive
        thread.start()
    }

    func pause() {
        guard running else { return }
        port_engine_set_paused(true)
        audio.stop()
        isPaused = true
    }

    func resume() {
        guard running else { return }
        audio.start()
        port_engine_set_paused(false)
        isPaused = false
        isPresented = true
        UIApplication.shared.isIdleTimerDisabled = true
    }

    /// Back to the launcher with the game parked in memory.
    func minimize() {
        pause()
        isPresented = false
        UIApplication.shared.isIdleTimerDisabled = false
    }

    func stop() { port_engine_request_stop() }

    private func ended(_ state: port_state, _ message: String) {
        audio.stop()
        running = false
        isPaused = false
        isPresented = false
        UIApplication.shared.isIdleTimerDisabled = false
        if state == PORT_STATE_FAILED {
            notice = Notice(title: "Game berhenti", message: message + "\nDetailnya ada di engine.log.")
        }
    }
}

final class AudioOutput {
    private let engine = AVAudioEngine()
    private let source: AVAudioSourceNode
    private var observers: [NSObjectProtocol] = []
    private var wanted = false

    init() {
        let format = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 48_000, channels: 2, interleaved: true)!
        source = AVAudioSourceNode(format: format) { _, _, frames, buffers in
            let list = UnsafeMutableAudioBufferListPointer(buffers)
            if let data = list[0].mData { port_audio_render(data.assumingMemoryBound(to: Float.self), frames) }
            return noErr
        }
        engine.attach(source)
        // Node connections use the deinterleaved layout; the source node converts from the block's format.
        engine.connect(source, to: engine.mainMixerNode, format: AVAudioFormat(standardFormatWithSampleRate: 48_000, channels: 2))
        let center = NotificationCenter.default
        observers = [
            center.addObserver(forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main) { [weak self] _ in self?.restart() },
            center.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
                let type = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt
                if type == AVAudioSession.InterruptionType.ended.rawValue { self?.restart() }
            },
        ]
    }

    deinit { observers.forEach(NotificationCenter.default.removeObserver) }

    func start() {
        wanted = true
        restart()
    }

    func stop() {
        wanted = false
        engine.pause()
    }

    private func restart() {
        guard wanted, !engine.isRunning else { return }
        do {
            let session = AVAudioSession.sharedInstance()
            try session.setCategory(.playback)
            try session.setPreferredIOBufferDuration(0.01)
            try session.setActive(true)
            try engine.start()
        } catch {
            NSLog("audio: %@", error.localizedDescription) // play on, silently
        }
    }
}
