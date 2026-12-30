import CoreMotion
import GameController
import SwiftUI


/// Merges touch, tilt and physical controllers into the engine's single pad.
@MainActor
final class InputHub: ObservableObject {
    @Published private(set) var controllerName: String?
    @Published private(set) var battery: Int?

    private var touchButtons: UInt32 = 0
    private var touchStick = CGPoint.zero
    private var padButtons: UInt32 = 0
    private var padLeft = CGPoint.zero
    private var padRight = CGPoint.zero
    private var tiltX: Double = 0
    private let motion = CMMotionManager()
    private let haptic = UIImpactFeedbackGenerator(style: .light)
    private var settings = Settings()

    init() {
        let center = NotificationCenter.default
        for name in [Notification.Name.GCControllerDidConnect, .GCControllerDidDisconnect] {
            _ = center.addObserver(forName: name, object: nil, queue: .main) { [weak self] _ in
                MainActor.assumeIsolated { self?.attach() }
            }
        }
        attach()
    }

    func apply(_ settings: Settings) {
        self.settings = settings
        if settings.tilt, motion.isDeviceMotionAvailable, !motion.isDeviceMotionActive {
            motion.deviceMotionUpdateInterval = 1 / 60
            motion.startDeviceMotionUpdates(to: .main) { [weak self] data, _ in
                guard let gravity = data?.gravity else { return }
                MainActor.assumeIsolated { self?.tilted(gravity) }
            }
        } else if !settings.tilt, motion.isDeviceMotionActive {
            motion.stopDeviceMotionUpdates()
            tiltX = 0
            push()
        }
    }

    func setTouch(buttons: UInt32) {
        if settings.haptics, buttons & ~touchButtons != 0 { haptic.impactOccurred() }
        touchButtons = buttons
        push()
    }

    func setTouch(stick: CGPoint) {
        touchStick = stick
        push()
    }

    func releaseTouch() {
        touchButtons = 0
        touchStick = .zero
        push()
    }

    private func tilted(_ gravity: CMAcceleration) {
        let scene = UIApplication.shared.connectedScenes.first as? UIWindowScene
        let side = scene?.interfaceOrientation == .landscapeLeft ? 1.0 : -1.0
        let raw = gravity.y * side / 0.45 // full lock near 27 degrees
        tiltX = abs(raw) < 0.12 ? 0 : max(-1, min(1, raw))
        push()
    }

    private func attach() {
        let controller = GCController.controllers().first { $0.extendedGamepad != nil }
        controllerName = controller?.vendorName
        battery = controller?.battery.map { Int(($0.batteryLevel * 100).rounded()) }
        guard let pad = controller?.extendedGamepad else {
            padButtons = 0
            padLeft = .zero
            padRight = .zero
            push()
            return
        }
        controller?.handlerQueue = .main
        pad.valueChangedHandler = { [weak self] pad, _ in
            MainActor.assumeIsolated { self?.read(pad) }
        }
    }

    private func read(_ pad: GCExtendedGamepad) {
        let map: [(GCControllerButtonInput?, UInt32)] = [
            (pad.dpad.up, PadMask.up), (pad.dpad.down, PadMask.down), (pad.dpad.left, PadMask.left), (pad.dpad.right, PadMask.right),
            (pad.buttonA, PadMask.cross), (pad.buttonB, PadMask.circle), (pad.buttonX, PadMask.square), (pad.buttonY, PadMask.triangle),
            (pad.leftShoulder, PadMask.l1), (pad.rightShoulder, PadMask.r1), (pad.leftTrigger, PadMask.l2), (pad.rightTrigger, PadMask.r2),
            (pad.leftThumbstickButton, PadMask.l3), (pad.rightThumbstickButton, PadMask.r3),
            (pad.buttonMenu, PadMask.start), (pad.buttonOptions, PadMask.select),
        ]
        padButtons = map.reduce(0) { $0 | ($1.0?.isPressed == true ? $1.1 : 0) }
        // GameController's Y points up, the PS2's points down.
        padLeft = CGPoint(x: Double(pad.leftThumbstick.xAxis.value), y: -Double(pad.leftThumbstick.yAxis.value))
        padRight = CGPoint(x: Double(pad.rightThumbstick.xAxis.value), y: -Double(pad.rightThumbstick.yAxis.value))
        push()
    }

    private func push() {
        func strongest(_ values: Double...) -> Float { Float(values.max { abs($0) < abs($1) } ?? 0) }
        port_pad_set(touchButtons | padButtons,
                     strongest(touchStick.x, padLeft.x, tiltX), strongest(touchStick.y, padLeft.y),
                     Float(padRight.x), Float(padRight.y))
    }
}

/// The PORT_BTN_* bits. C enumerators from an anonymous enum import as Int, so they are converted once.
enum PadMask {
    static let up = UInt32(PORT_BTN_UP), down = UInt32(PORT_BTN_DOWN), left = UInt32(PORT_BTN_LEFT), right = UInt32(PORT_BTN_RIGHT)
    static let cross = UInt32(PORT_BTN_CROSS), circle = UInt32(PORT_BTN_CIRCLE), square = UInt32(PORT_BTN_SQUARE), triangle = UInt32(PORT_BTN_TRIANGLE)
    static let l1 = UInt32(PORT_BTN_L1), r1 = UInt32(PORT_BTN_R1), l2 = UInt32(PORT_BTN_L2), r2 = UInt32(PORT_BTN_R2)
    static let l3 = UInt32(PORT_BTN_L3), r3 = UInt32(PORT_BTN_R3), start = UInt32(PORT_BTN_START), select = UInt32(PORT_BTN_SELECT)
}
