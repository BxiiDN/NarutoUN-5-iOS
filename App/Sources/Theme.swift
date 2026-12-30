import SwiftUI

enum Theme {
    static let ink = Color(red: 0.055, green: 0.075, blue: 0.161)
    static let panel = Color(red: 0.071, green: 0.098, blue: 0.204)
    static let raised = Color(red: 0.118, green: 0.149, blue: 0.275)
    static let line = Color(red: 0.220, green: 0.259, blue: 0.416)
    static let muted = Color(red: 0.620, green: 0.655, blue: 0.757)
    static let text = Color(red: 0.945, green: 0.953, blue: 0.980)
    static let orange = Color(red: 1.0, green: 0.408, blue: 0.039)
    static let ember = Color(red: 0.788, green: 0.314, blue: 0.055)
    static let gold = Color(red: 0.910, green: 0.725, blue: 0.247)
    static let paper = Color(red: 0.953, green: 0.902, blue: 0.784)
}

/// Every launcher size is written for a 734-point wide iPhone and multiplied by this on other screens.
private struct UnitKey: EnvironmentKey { static let defaultValue: CGFloat = 1 }
extension EnvironmentValues {
    var unit: CGFloat { get { self[UnitKey.self] } set { self[UnitKey.self] = newValue } }
}

/// A rectangle whose left or right side leans. `lean` is a share of the height.
struct LeaningShape: Shape {
    var left: CGFloat = 0
    var right: CGFloat = 0

    func path(in r: CGRect) -> Path {
        var path = Path()
        path.move(to: CGPoint(x: r.minX + left * r.height, y: r.minY))
        path.addLine(to: CGPoint(x: r.maxX, y: r.minY))
        path.addLine(to: CGPoint(x: r.maxX - right * r.height, y: r.maxY))
        path.addLine(to: CGPoint(x: r.minX, y: r.maxY))
        path.closeSubpath()
        return path
    }
}

/// Four gold brackets that sit on a panel's corners.
struct CornerBrackets: Shape {
    var length: CGFloat
    var thickness: CGFloat

    func path(in r: CGRect) -> Path {
        var path = Path()
        let long = length, thin = thickness
        for right in [false, true] {
            for bottom in [false, true] {
                let x = right ? r.maxX : r.minX, y = bottom ? r.maxY : r.minY
                let dx: CGFloat = right ? -1 : 1, dy: CGFloat = bottom ? -1 : 1
                path.move(to: CGPoint(x: x, y: y))
                path.addLine(to: CGPoint(x: x + dx * long, y: y))
                path.addLine(to: CGPoint(x: x + dx * (long - thin), y: y + dy * thin))
                path.addLine(to: CGPoint(x: x + dx * thin * 1.8, y: y + dy * thin))
                path.addLine(to: CGPoint(x: x + dx * thin, y: y + dy * thin * 1.8))
                path.addLine(to: CGPoint(x: x + dx * thin, y: y + dy * (long - thin)))
                path.addLine(to: CGPoint(x: x, y: y + dy * long))
                path.closeSubpath()
            }
        }
        return path
    }
}

/// Overlapping arcs, faint, for the panel headers.
struct WavePattern: Shape {
    var radius: CGFloat

    func path(in r: CGRect) -> Path {
        var path = Path()
        var row = 0
        var y = r.maxY
        while y > r.minY - radius {
            var x = r.minX + (row % 2 == 0 ? 0 : radius)
            while x < r.maxX + radius {
                for ring in 1...3 {
                    let size = radius * CGFloat(ring) / 3
                    path.addEllipse(in: CGRect(x: x - size, y: y - size, width: size * 2, height: size * 2))
                }
                x += radius * 2
            }
            y -= radius * 0.7
            row += 1
        }
        return path
    }
}
