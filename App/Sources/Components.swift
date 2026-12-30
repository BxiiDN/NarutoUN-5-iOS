import SwiftUI

struct Panel<Content: View>: View {
    enum Look { case navy, orange, gold }

    let title: String
    let symbol: String
    let look: Look
    @ViewBuilder var content: Content
    @Environment(\.unit) private var u

    var body: some View {
        VStack(spacing: 0) {
            header
            Rectangle().fill(border).frame(height: 1)
            VStack(alignment: .leading, spacing: 7 * u) { content }
                .padding(.horizontal, 9 * u)
                .padding(.vertical, 9 * u)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
        .background(Theme.panel)
        .overlay(Rectangle().strokeBorder(border, lineWidth: 1.2))
        .overlay(CornerBrackets(length: 12 * u, thickness: 3 * u).fill(Theme.gold).padding(-2 * u))
    }

    private var border: Color { look == .gold ? Theme.gold : Theme.orange }
    private var titleColor: Color {
        switch look {
        case .navy: return Theme.orange
        case .orange: return Theme.paper
        case .gold: return Theme.ink
        }
    }
    private var fill: Color {
        switch look {
        case .navy: return Theme.raised
        case .orange: return Theme.ember
        case .gold: return Theme.gold
        }
    }

    private var header: some View {
        HStack(spacing: 6 * u) {
            Image(systemName: symbol)
            Text(title.uppercased()).lineLimit(1).minimumScaleFactor(0.7)
            Spacer(minLength: 0)
        }
        .font(.system(size: 13 * u, weight: .bold))
        .foregroundStyle(titleColor)
        .padding(.horizontal, 10 * u)
        .frame(height: 27 * u)
        .background(alignment: .trailing) {
            WavePattern(radius: 11 * u).stroke(titleColor.opacity(0.22), lineWidth: 0.6).frame(width: 90 * u).clipped()
                .mask(LinearGradient(colors: [.clear, .black], startPoint: .leading, endPoint: .trailing))
        }
        .background(fill)
        .accessibilityElement(children: .combine)
        .accessibilityAddTraits(.isHeader)
    }
}

/// Compact orange switch. `isOn` is nil for options the engine does not have yet.
struct ToggleRow: View {
    let title: String
    var isOn: Binding<Bool>?
    @Environment(\.unit) private var u

    var body: some View {
        Toggle(isOn: isOn ?? .constant(false)) {
            Text(title).font(.system(size: 11.5 * u)).lineLimit(2).minimumScaleFactor(0.75)
        }
        .toggleStyle(CapsuleToggle())
        .disabled(isOn == nil)
        .accessibilityHint(isOn == nil ? "Belum didukung mesin" : "")
    }
}

struct CapsuleToggle: ToggleStyle {
    @Environment(\.unit) private var u
    @Environment(\.isEnabled) private var isEnabled

    func makeBody(configuration: Configuration) -> some View {
        Button { configuration.isOn.toggle() } label: {
            HStack(spacing: 6 * u) {
                configuration.label.multilineTextAlignment(.leading)
                Spacer(minLength: 2)
                Capsule()
                    .fill(configuration.isOn ? Theme.orange : Theme.line)
                    .frame(width: 32 * u, height: 18 * u)
                    .overlay(alignment: configuration.isOn ? .trailing : .leading) {
                        Circle().fill(Color.white).padding(2 * u)
                    }
            }
            .frame(minHeight: 26 * u)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .opacity(isEnabled ? 1 : 0.4)
        .animation(.easeOut(duration: 0.15), value: configuration.isOn)
        .accessibilityRepresentation { Toggle(isOn: configuration.$isOn) { configuration.label } }
    }
}

/// A setting name, a thin arrow and its control, as one line.
struct SettingLine<Control: View>: View {
    let title: String
    @ViewBuilder var control: Control
    @Environment(\.unit) private var u

    var body: some View {
        HStack(spacing: 6 * u) {
            Text(title).font(.system(size: 11.5 * u)).lineLimit(1).minimumScaleFactor(0.75).layoutPriority(1)
            HStack(spacing: 0) {
                Rectangle().fill(Theme.line).frame(height: 1)
                Image(systemName: "chevron.right").font(.system(size: 6 * u, weight: .bold)).foregroundStyle(Theme.line)
            }
            .frame(minWidth: 8 * u)
            .accessibilityHidden(true)
            control.frame(width: 178 * u, height: 27 * u)
        }
    }
}

struct Choice<Value: Hashable>: Identifiable {
    let value: Value
    let label: String
    var detail: String?
    var available = true
    var id: String { label }
}

/// Segments with the selected one filled orange. Unavailable segments stay visible but dimmed.
struct ChoiceBar<Value: Hashable>: View {
    let options: [Choice<Value>]
    @Binding var selection: Value
    @Environment(\.unit) private var u
    @Environment(\.isEnabled) private var isEnabled

    var body: some View {
        HStack(spacing: 0) {
            ForEach(options) { option in
                Button { selection = option.value } label: { segment(option) }
                    .buttonStyle(.plain)
                    .disabled(!option.available)
                    .accessibilityAddTraits(isPicked(option) ? .isSelected : [])
                    .accessibilityHint(option.available ? "" : "Belum didukung mesin")
            }
        }
        .padding(2 * u)
        .background(Theme.raised.opacity(0.6), in: RoundedRectangle(cornerRadius: 5 * u))
        .overlay(RoundedRectangle(cornerRadius: 5 * u).strokeBorder(Theme.line, lineWidth: 1))
        .opacity(isEnabled ? 1 : 0.4)
    }

    private func isPicked(_ option: Choice<Value>) -> Bool { option.available && option.value == selection }

    private func segment(_ option: Choice<Value>) -> some View {
        let picked = isPicked(option)
        return VStack(spacing: 0) {
            Text(option.label).font(.system(size: 10.5 * u, weight: picked ? .bold : .regular))
            if let detail = option.detail { Text(detail).font(.system(size: 7.5 * u)) }
        }
        .lineLimit(1)
        .minimumScaleFactor(0.8)
        .foregroundStyle(picked ? Color.white : Theme.muted)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(picked ? Theme.orange : Color.clear, in: RoundedRectangle(cornerRadius: 4 * u))
        .opacity(option.available ? 1 : 0.4)
        .contentShape(Rectangle())
    }
}

struct PanelButtonStyle: ButtonStyle {
    var accent = Theme.gold
    var height: CGFloat = 28
    @Environment(\.isEnabled) private var isEnabled
    @Environment(\.unit) private var u

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 11 * u, weight: .semibold))
            .lineLimit(1)
            .minimumScaleFactor(0.7)
            .padding(.horizontal, 6 * u)
            .frame(maxWidth: .infinity, minHeight: height * u)
            .foregroundStyle(accent)
            .background(accent.opacity(configuration.isPressed ? 0.32 : 0.12), in: RoundedRectangle(cornerRadius: 5 * u))
            .overlay(RoundedRectangle(cornerRadius: 5 * u).strokeBorder(accent.opacity(0.7), lineWidth: 1))
            .contentShape(Rectangle())
            .opacity(isEnabled ? 1 : 0.4)
    }
}

struct Notice: Identifiable {
    let id = UUID()
    let title: String
    let message: String
}
