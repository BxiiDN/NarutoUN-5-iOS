import SwiftUI

enum Theme {
    static let abyss = Color(red: 0.027, green: 0.086, blue: 0.098)
    static let pine = Color(red: 0.047, green: 0.153, blue: 0.165)
    static let kelp = Color(red: 0.090, green: 0.251, blue: 0.259)
    static let foam = Color(red: 0.698, green: 0.812, blue: 0.784)
    static let sand = Color(red: 0.957, green: 0.898, blue: 0.788)
    static let coral = Color(red: 0.945, green: 0.420, blue: 0.341)
    static let ember = Color(red: 0.973, green: 0.682, blue: 0.424)

    static func title(_ size: CGFloat) -> Font { .system(size: size, weight: .heavy, design: .serif) }
}

/// A sail: one corner swept back. Used for panels and the main button.
struct SailShape: InsettableShape {
    var sweep: CGFloat = 22
    var radius: CGFloat = 6
    var inset: CGFloat = 0

    func path(in bounds: CGRect) -> Path {
        let r = bounds.insetBy(dx: inset, dy: inset)
        let sweep = min(self.sweep, r.width / 2, r.height / 2)
        var path = Path()
        path.move(to: CGPoint(x: r.minX + radius, y: r.minY))
        path.addLine(to: CGPoint(x: r.maxX - sweep, y: r.minY))
        path.addQuadCurve(to: CGPoint(x: r.maxX, y: r.minY + sweep), control: CGPoint(x: r.maxX - sweep * 0.2, y: r.minY + sweep * 0.2))
        path.addLine(to: CGPoint(x: r.maxX, y: r.maxY - radius))
        path.addQuadCurve(to: CGPoint(x: r.maxX - radius, y: r.maxY), control: CGPoint(x: r.maxX, y: r.maxY))
        path.addLine(to: CGPoint(x: r.minX + radius, y: r.maxY))
        path.addQuadCurve(to: CGPoint(x: r.minX, y: r.maxY - radius), control: CGPoint(x: r.minX, y: r.maxY))
        path.addLine(to: CGPoint(x: r.minX, y: r.minY + radius))
        path.addQuadCurve(to: CGPoint(x: r.minX + radius, y: r.minY), control: CGPoint(x: r.minX, y: r.minY))
        path.closeSubpath()
        return path
    }
    func inset(by amount: CGFloat) -> SailShape { var copy = self; copy.inset += amount; return copy }
}

/// Original cover art: a raft with a patched sail under a low moon. Drawn, not bundled.
struct HeroArt: View {
    @Environment(\.accessibilityReduceMotion) private var reduceMotion

    var body: some View {
        TimelineView(.animation(minimumInterval: 1 / 20, paused: reduceMotion)) { timeline in
            Canvas { context, size in
                draw(&context, size, reduceMotion ? 0 : timeline.date.timeIntervalSinceReferenceDate)
            }
        }
        .accessibilityHidden(true)
    }

    private func draw(_ context: inout GraphicsContext, _ size: CGSize, _ time: Double) {
        let bounds = CGRect(origin: .zero, size: size)
        context.fill(Path(bounds), with: .linearGradient(
            Gradient(colors: [Theme.abyss, Theme.kelp, Theme.coral.opacity(0.85), Theme.ember]),
            startPoint: .zero, endPoint: CGPoint(x: 0, y: size.height * 0.78)))

        let moon = min(size.width, size.height) * 0.30
        let moonCentre = CGPoint(x: size.width * 0.68, y: size.height * 0.44)
        context.fill(Path(ellipseIn: CGRect(x: moonCentre.x - moon, y: moonCentre.y - moon, width: moon * 2, height: moon * 2)),
                     with: .color(Theme.sand.opacity(0.92)))

        let bob = sin(time * 0.8) * size.height * 0.008
        var raft = context
        raft.translateBy(x: size.width * 0.64, y: size.height * 0.66 + bob)
        raft.rotate(by: .degrees(sin(time * 0.6) * 1.5))
        let u = min(size.width, size.height) * 0.01
        var sail = Path()
        sail.move(to: CGPoint(x: 0, y: -48 * u))
        sail.addQuadCurve(to: CGPoint(x: 27 * u, y: -9 * u), control: CGPoint(x: 26 * u, y: -32 * u))
        sail.addLine(to: CGPoint(x: 0, y: -6 * u))
        sail.closeSubpath()
        raft.fill(sail, with: .color(Theme.coral))
        var patch = Path()
        patch.addRect(CGRect(x: 5 * u, y: -24 * u, width: 8 * u, height: 7 * u))
        raft.fill(patch, with: .color(Theme.ember))
        raft.fill(Path(CGRect(x: -1 * u, y: -50 * u, width: 1.6 * u, height: 52 * u)), with: .color(Theme.abyss))
        for log in 0..<6 {
            let x = CGFloat(log) * 8 * u - 24 * u
            raft.fill(Path(ellipseIn: CGRect(x: x, y: 0, width: 8.6 * u, height: 6 * u)), with: .color(Theme.abyss))
            raft.fill(Path(ellipseIn: CGRect(x: x + 2 * u, y: 1.6 * u, width: 4 * u, height: 2.8 * u)), with: .color(Theme.kelp))
        }

        for layer in 0..<4 {
            let depth = Double(layer)
            let base = size.height * (0.68 + depth * 0.085)
            var wave = Path()
            wave.move(to: CGPoint(x: 0, y: size.height))
            for x in stride(from: 0.0, through: Double(size.width) + 8, by: 8) {
                let y = Double(base) + sin(x * 0.012 + time * (0.35 + depth * 0.12) + depth * 1.7) * (5 + depth * 3)
                wave.addLine(to: CGPoint(x: x, y: y))
            }
            wave.addLine(to: CGPoint(x: size.width, y: size.height))
            wave.closeSubpath()
            context.fill(wave, with: .color([Theme.kelp, Theme.pine, Theme.pine, Theme.abyss][layer].opacity(0.75 + depth * 0.08)))
        }
    }
}
