import SwiftUI
import UIKit

struct TouchControl {
    let id: String
    let label: String
    let mask: UInt32
    let size: CGFloat
}

enum TouchLayout {
    static let stick = "stick"
    static let controls: [TouchControl] = [
        TouchControl(id: stick, label: "", mask: 0, size: 132),
        TouchControl(id: "up", label: "▲", mask: PadMask.up, size: 46),
        TouchControl(id: "down", label: "▼", mask: PadMask.down, size: 46),
        TouchControl(id: "left", label: "◀", mask: PadMask.left, size: 46),
        TouchControl(id: "right", label: "▶", mask: PadMask.right, size: 46),
        TouchControl(id: "triangle", label: "△", mask: PadMask.triangle, size: 58),
        TouchControl(id: "circle", label: "○", mask: PadMask.circle, size: 58),
        TouchControl(id: "cross", label: "✕", mask: PadMask.cross, size: 58),
        TouchControl(id: "square", label: "□", mask: PadMask.square, size: 58),
        TouchControl(id: "l1", label: "L1", mask: PadMask.l1, size: 50),
        TouchControl(id: "l2", label: "L2", mask: PadMask.l2, size: 50),
        TouchControl(id: "r1", label: "R1", mask: PadMask.r1, size: 50),
        TouchControl(id: "r2", label: "R2", mask: PadMask.r2, size: 50),
        TouchControl(id: "select", label: "SEL", mask: PadMask.select, size: 40),
        TouchControl(id: "start", label: "STA", mask: PadMask.start, size: 40),
    ]
    static let standard: [String: ButtonPlacement] = [
        stick: .init(x: 0.13, y: 0.70),
        "up": .init(x: 0.29, y: 0.62), "down": .init(x: 0.29, y: 0.90), "left": .init(x: 0.24, y: 0.76), "right": .init(x: 0.34, y: 0.76),
        "triangle": .init(x: 0.87, y: 0.46), "circle": .init(x: 0.94, y: 0.63), "cross": .init(x: 0.87, y: 0.80), "square": .init(x: 0.80, y: 0.63),
        "l1": .init(x: 0.08, y: 0.32), "l2": .init(x: 0.08, y: 0.14), "r1": .init(x: 0.92, y: 0.27), "r2": .init(x: 0.92, y: 0.10),
        "select": .init(x: 0.45, y: 0.93), "start": .init(x: 0.55, y: 0.93),
    ]
}

/// UIKit handles the touches because a fighting game needs several fingers sliding between buttons.
struct TouchOverlay: UIViewRepresentable {
    let layout: [String: ButtonPlacement]
    let opacity: Double
    let input: InputHub

    func makeUIView(context: Context) -> TouchPadView { TouchPadView(input: input) }
    func updateUIView(_ view: TouchPadView, context: Context) {
        view.placements = layout
        view.alpha = opacity
    }
    static func dismantleUIView(_ view: TouchPadView, coordinator: ()) { view.releaseAll() }
}

final class TouchPadView: UIView {
    var placements: [String: ButtonPlacement] = [:] { didSet { setNeedsLayout() } }
    private let input: InputHub
    private var labels: [String: UILabel] = [:]
    private let knob = UIView()
    private var stickTouch: UITouch?
    private var active: Set<UITouch> = []

    init(input: InputHub) {
        self.input = input
        super.init(frame: .zero)
        isMultipleTouchEnabled = true
        for control in TouchLayout.controls {
            let label = UILabel()
            label.text = control.label
            label.textAlignment = .center
            label.textColor = UIColor(Theme.text)
            label.backgroundColor = UIColor(Theme.ink).withAlphaComponent(0.55)
            label.layer.borderColor = UIColor(Theme.muted).cgColor
            label.layer.borderWidth = 1.5
            label.clipsToBounds = true
            labels[control.id] = label
            addSubview(label)
        }
        knob.backgroundColor = UIColor(Theme.orange)
        knob.isUserInteractionEnabled = false
        addSubview(knob)
    }
    required init?(coder: NSCoder) { fatalError("not used") }

    private func frame(of control: TouchControl) -> CGRect {
        let place = placements[control.id] ?? TouchLayout.standard[control.id]!
        let size = control.size * place.scale
        return CGRect(x: place.x * bounds.width - size / 2, y: place.y * bounds.height - size / 2, width: size, height: size)
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        for control in TouchLayout.controls {
            guard let label = labels[control.id] else { continue }
            label.frame = frame(of: control)
            label.layer.cornerRadius = label.bounds.width / 2
            label.font = .systemFont(ofSize: label.bounds.width * (control.label.count > 1 ? 0.3 : 0.45), weight: .semibold)
        }
        moveKnob(.zero)
    }

    private func moveKnob(_ value: CGPoint) {
        let base = frame(of: TouchLayout.controls[0])
        let size = base.width * 0.42
        knob.bounds = CGRect(x: 0, y: 0, width: size, height: size)
        knob.layer.cornerRadius = size / 2
        knob.center = CGPoint(x: base.midX + value.x * base.width * 0.32, y: base.midY + value.y * base.width * 0.32)
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        let base = frame(of: TouchLayout.controls[0]).insetBy(dx: -20, dy: -20)
        for touch in touches {
            if stickTouch == nil, base.contains(touch.location(in: self)) { stickTouch = touch } else { active.insert(touch) }
        }
        update()
    }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) { update() }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { end(touches) }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { end(touches) }

    private func end(_ touches: Set<UITouch>) {
        active.subtract(touches)
        if let stick = stickTouch, touches.contains(stick) { stickTouch = nil }
        update()
    }

    func releaseAll() {
        active.removeAll()
        stickTouch = nil
        input.releaseTouch()
    }

    private func update() {
        var mask: UInt32 = 0
        for control in TouchLayout.controls.dropFirst() {
            let area = frame(of: control).insetBy(dx: -8, dy: -8)
            let pressed = active.contains { area.contains($0.location(in: self)) }
            if pressed { mask |= control.mask }
            labels[control.id]?.backgroundColor = UIColor(pressed ? Theme.orange : Theme.ink).withAlphaComponent(pressed ? 0.9 : 0.55)
        }
        input.setTouch(buttons: mask)

        var value = CGPoint.zero
        if let touch = stickTouch {
            let base = frame(of: TouchLayout.controls[0])
            let point = touch.location(in: self)
            value = CGPoint(x: (point.x - base.midX) / (base.width * 0.45), y: (point.y - base.midY) / (base.width * 0.45))
            let length = hypot(value.x, value.y)
            if length > 1 { value = CGPoint(x: value.x / length, y: value.y / length) }
        }
        moveKnob(value)
        input.setTouch(stick: value)
    }
}

/// Drag to move, slider to resize.
struct LayoutEditor: View {
    @EnvironmentObject private var settings: SettingsStore
    @Environment(\.dismiss) private var dismiss
    @State private var selected = "cross"

    var body: some View {
        GeometryReader { area in
            ZStack {
                Theme.ink
                ForEach(TouchLayout.controls, id: \.id) { control in
                    let place = settings.value.layout[control.id] ?? TouchLayout.standard[control.id]!
                    Circle()
                        .fill(selected == control.id ? Theme.orange : Theme.raised)
                        .overlay(Text(control.label.isEmpty ? "Stik" : control.label).foregroundStyle(Theme.text))
                        .frame(width: control.size * place.scale, height: control.size * place.scale)
                        .position(x: place.x * area.size.width, y: place.y * area.size.height)
                        .gesture(DragGesture(minimumDistance: 0, coordinateSpace: .named("editor")).onChanged { drag in
                            selected = control.id
                            var place = place
                            place.x = min(0.98, max(0.02, drag.location.x / area.size.width))
                            place.y = min(0.96, max(0.04, drag.location.y / area.size.height))
                            settings.value.layout[control.id] = place
                        })
                        .accessibilityLabel("Tombol \(control.id)")
                }
                VStack(spacing: 10) {
                    Text("Geser tombol untuk memindahkan").font(.headline)
                    LabeledContent("Ukuran") { Slider(value: scale, in: 0.6...1.8) }
                    LabeledContent("Transparansi") { Slider(value: $settings.value.overlayOpacity, in: 0.15...1) }
                    HStack {
                        Button("Kembalikan bawaan") { settings.value.layout = TouchLayout.standard }
                        Button("Selesai") { dismiss() }
                    }
                    .buttonStyle(PanelButtonStyle(height: 44))
                }
                .padding(16)
                .frame(width: min(360, area.size.width * 0.5))
                .background(Theme.panel, in: RoundedRectangle(cornerRadius: 10))
                .position(x: area.size.width / 2, y: area.size.height * 0.36)
            }
            .coordinateSpace(name: "editor")
        }
        .ignoresSafeArea()
    }

    private var scale: Binding<Double> {
        Binding {
            settings.value.layout[selected]?.scale ?? 1
        } set: { value in
            var place = settings.value.layout[selected] ?? TouchLayout.standard[selected]!
            place.scale = value
            settings.value.layout[selected] = place
        }
    }
}
