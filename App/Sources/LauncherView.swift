import SwiftUI
import UniformTypeIdentifiers

struct LauncherView: View {
    @EnvironmentObject private var library: GameLibrary
    @EnvironmentObject private var saves: SaveManager
    @EnvironmentObject private var session: GameSession

    var body: some View {
        GeometryReader { area in
            let sides = max(area.safeAreaInsets.leading, area.safeAreaInsets.trailing, 14)
            let full = area.size.width + area.safeAreaInsets.leading + area.safeAreaInsets.trailing
            let inner = full - sides * 2
            let unit = min(1.7, max(0.86, inner / 734))
            ScrollView {
                VStack(spacing: 14 * unit) {
                    HeroView(inset: sides).frame(width: full, height: max(205 * unit, full * 0.24))
                    HStack(alignment: .top, spacing: 11 * unit) {
                        PicturePanel().frame(width: inner * 0.455)
                        ControlPanel()
                        StoragePanel().frame(width: inner * 0.275)
                    }
                    .fixedSize(horizontal: false, vertical: true)
                    .frame(width: inner)
                }
                .padding(.bottom, 20)
            }
            // tools/screenshots.sh starts the app with this to photograph the lower half.
            .defaultScrollAnchor(UserDefaults.standard.bool(forKey: "screenshotBottom") ? .bottom : .top)
            .frame(width: full)
            .ignoresSafeArea(edges: .horizontal)
            .environment(\.unit, unit)
        }
        .background(Theme.ink.ignoresSafeArea())
        .foregroundStyle(Theme.text)
        .noticeAlert($library.notice)
        .noticeAlert($saves.notice)
        .noticeAlert($session.notice)
    }
}

extension View {
    func noticeAlert(_ notice: Binding<Notice?>) -> some View {
        alert(notice.wrappedValue?.title ?? "", isPresented: Binding { notice.wrappedValue != nil } set: { if !$0 { notice.wrappedValue = nil } }) {
            Button("OK") {}
        } message: {
            Text(notice.wrappedValue?.message ?? "")
        }
    }
}

private struct PicturePanel: View {
    @EnvironmentObject private var settings: SettingsStore
    @Environment(\.unit) private var u

    var body: some View {
        Panel(title: "Grafis & Tampilan", symbol: "sparkles.tv.fill", look: .navy) {
            SettingLine(title: "Resolusi & Scaling") {
                ChoiceBar(options: [Choice(value: 1, label: "1x", detail: "Native"), Choice(value: 2, label: "2x", detail: "896p"),
                                    Choice(value: 3, label: "3x", detail: "1344p"), Choice(value: 4, label: "4x", detail: "1792p")],
                          selection: $settings.value.outputScale)
            }
            SettingLine(title: "Frame Rate Target") {
                ChoiceBar(options: [Choice(value: 30, label: "30 FPS"), Choice(value: 60, label: "60 FPS")], selection: $settings.value.frameRate)
            }
            SettingLine(title: "Edge Smoothing") {
                ChoiceBar(options: [Choice(value: Smoothing?.some(.off), label: "Mati"), Choice(value: .some(.fxaa), label: "FXAA"),
                                    Choice(value: .none, label: "SMAA", available: false)],
                          selection: smoothing)
            }
            SettingLine(title: "Texture Filtering") { filterMenu }
            SettingLine(title: "Blending Accuracy") {
                ChoiceBar(options: [Choice(value: 0, label: "Dasar"), Choice(value: 1, label: "Sedang"), Choice(value: 2, label: "Tinggi")],
                          selection: .constant(-1)).disabled(true)
            }
            HStack(alignment: .top, spacing: 14 * u) {
                VStack(spacing: 2 * u) {
                    ToggleRow(title: "Warna Lebih Hidup", isOn: $settings.value.vivid)
                    ToggleRow(title: "AI & HD Cutscenes", isOn: nil)
                    ToggleRow(title: "Text & HUD Clarity", isOn: $settings.value.clarity)
                }
                VStack(spacing: 2 * u) {
                    ToggleRow(title: "AI Textures", isOn: nil)
                    ToggleRow(title: "No Interlacing", isOn: $settings.value.deinterlace)
                    ToggleRow(title: "Rentangkan ke 16:9", isOn: $settings.value.wide)
                }
            }
            Text("Opsi yang redup belum didukung mesin.").font(.system(size: 9 * u)).foregroundStyle(Theme.muted)
        }
    }

    private var smoothing: Binding<Smoothing?> {
        Binding { settings.value.smoothing } set: { if let value = $0 { settings.value.smoothing = value } }
    }

    private var filterMenu: some View {
        Menu {
            ForEach(Scaling.allCases, id: \.self) { option in
                Button(option.title) { settings.value.scaling = option }
            }
        } label: {
            HStack {
                Text(settings.value.scaling.title)
                Spacer(minLength: 0)
                Image(systemName: "chevron.down").foregroundStyle(Theme.muted)
            }
            .font(.system(size: 10.5 * u))
            .foregroundStyle(Theme.text)
            .padding(.horizontal, 8 * u)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(Theme.raised.opacity(0.6), in: RoundedRectangle(cornerRadius: 5 * u))
            .overlay(RoundedRectangle(cornerRadius: 5 * u).strokeBorder(Theme.line, lineWidth: 1))
            .contentShape(Rectangle())
        }
    }
}

private struct ControlPanel: View {
    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var input: InputHub
    @Environment(\.unit) private var u
    @State private var editing = false

    var body: some View {
        Panel(title: "Kontrol", symbol: "gamecontroller.fill", look: .orange) {
            PadDiagram().frame(height: 62 * u).frame(maxWidth: .infinity)
            Button { editing = true } label: { Label("Atur & Ubah Ukuran Tombol", systemImage: "gearshape.fill") }
                .buttonStyle(PanelButtonStyle(accent: Theme.orange))
            VStack(spacing: 2 * u) {
                ToggleRow(title: "Kontrol Sentuh", isOn: $settings.value.touchOverlay)
                ToggleRow(title: "Haptic Feedback", isOn: $settings.value.haptics)
                ToggleRow(title: "Phone Rumble", isOn: nil)
                ToggleRow(title: "Tilt to Steer (Gyro)", isOn: $settings.value.tilt)
            }
            Text(status)
                .font(.system(size: 9 * u)).foregroundStyle(Theme.muted).lineLimit(2).minimumScaleFactor(0.8)
                .frame(maxWidth: .infinity, minHeight: 26 * u)
                .background(Theme.raised, in: RoundedRectangle(cornerRadius: 4 * u))
        }
        .fullScreenCover(isPresented: $editing) { LayoutEditor().foregroundStyle(Theme.text) }
    }

    private var status: String {
        guard let name = input.controllerName else { return "Bluetooth Controller: belum terhubung" }
        guard let battery = input.battery else { return "Controller: \(name)" }
        return "Controller: \(name) \(battery)%"
    }
}

/// A small picture of the pad above the control settings.
private struct PadDiagram: View {
    @Environment(\.unit) private var u

    var body: some View {
        HStack(spacing: 8 * u) {
            ZStack {
                Circle().strokeBorder(Theme.line, lineWidth: 1.5)
                Image(systemName: "dpad.fill").font(.system(size: 29 * u)).foregroundStyle(Theme.line)
            }
            .frame(width: 48 * u, height: 48 * u)
            HStack(spacing: 5 * u) {
                RoundedRectangle(cornerRadius: 2 * u).fill(Theme.line).frame(width: 13 * u, height: 8 * u)
                Image(systemName: "play.fill").font(.system(size: 9 * u)).foregroundStyle(Theme.line)
            }
            .frame(maxHeight: .infinity, alignment: .bottom)
            ZStack {
                key("triangle", .green).offset(y: -18 * u)
                key("square", .pink).offset(x: -18 * u)
                key("circle", .red).offset(x: 18 * u)
                key("xmark", .blue).offset(y: 18 * u)
            }
            .frame(width: 56 * u, height: 56 * u)
        }
        .accessibilityHidden(true)
    }

    private func key(_ symbol: String, _ color: Color) -> some View {
        Image(systemName: symbol).font(.system(size: 9 * u, weight: .bold)).foregroundStyle(color)
            .frame(width: 20 * u, height: 20 * u)
            .background(Theme.raised, in: Circle())
            .overlay(Circle().strokeBorder(Theme.line, lineWidth: 1))
    }
}

private struct StoragePanel: View {
    private enum Target { case card, folder }

    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var saves: SaveManager
    @EnvironmentObject private var library: GameLibrary
    @EnvironmentObject private var session: GameSession
    @Environment(\.unit) private var u
    @State private var target = Target.card
    @State private var picking = false
    @State private var restoring = false
    @State private var confirmRemove = false
    @State private var exported: ExportedCard?

    var body: some View {
        Panel(title: "Penyimpanan & Memori", symbol: "sdcard.fill", look: .gold) {
            VStack(spacing: 2 * u) {
                ToggleRow(title: "Auto-Save Saat Jeda", isOn: $settings.value.backupOnPause)
                ToggleRow(title: "Auto-Save Saat Keluar", isOn: $settings.value.backupOnExit)
            }
            divider
            heading("Memory Card (.ps2)")
            HStack(spacing: 6 * u) {
                Button { target = .card; picking = true } label: { Label("Impor", systemImage: "square.and.arrow.down.fill") }
                    .disabled(session.canResume)
                Button { exported = saves.exportCard().map(ExportedCard.init) } label: { Label("Ekspor", systemImage: "square.and.arrow.up") }
            }
            divider
            heading("iCloud & Backup")
            ToggleRow(title: saves.externalFolderName.map { "Cadangkan ke \($0)" } ?? "Cadangkan ke iCloud Drive", isOn: external)
            Button { saves.refresh(); restoring = true } label: { Label("Pulihkan Save", systemImage: "arrow.clockwise") }
                .disabled(session.canResume)
            Button(action: openFiles) { Label("Buka di Aplikasi Files", systemImage: "folder.fill") }
            if library.state == .ready {
                Button("Hapus Data Disc", role: .destructive) { confirmRemove = true }
                    .buttonStyle(PanelButtonStyle(accent: Theme.orange)).disabled(session.canResume)
            }
        }
        .buttonStyle(PanelButtonStyle())
        .fileImporter(isPresented: $picking, allowedContentTypes: target == .card ? [.data] : [.folder]) { result in
            guard case .success(let url) = result else { return }
            if target == .card {
                saves.importCard(from: url, settings: settings.value)
            } else {
                settings.value.externalBackup = saves.setExternalFolder(url)
            }
        }
        .sheet(item: $exported) { ShareSheet(url: $0.url) }
        .sheet(isPresented: $restoring) { RestoreSheet() }
        .confirmationDialog("Hapus salinan disc? Save Anda tidak ikut terhapus.", isPresented: $confirmRemove, titleVisibility: .visible) {
            Button("Hapus data disc", role: .destructive) { library.removeDisc() }
        }
    }

    private var divider: some View { Rectangle().fill(Theme.line).frame(height: 1) }
    private func heading(_ text: String) -> some View {
        Text(text).font(.system(size: 11.5 * u, weight: .bold)).accessibilityAddTraits(.isHeader)
    }

    private var external: Binding<Bool> {
        Binding { settings.value.externalBackup } set: { on in
            if on && saves.externalFolderName == nil {
                target = .folder
                picking = true
            } else {
                settings.value.externalBackup = on
            }
        }
    }

    private func openFiles() {
        if let url = URL(string: "shareddocuments://" + AppPaths.documents.path.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed)!) {
            UIApplication.shared.open(url)
        }
    }
}

private struct ExportedCard: Identifiable {
    let url: URL
    var id: URL { url }
}

private struct ShareSheet: UIViewControllerRepresentable {
    let url: URL
    func makeUIViewController(context: Context) -> UIActivityViewController { UIActivityViewController(activityItems: [url], applicationActivities: nil) }
    func updateUIViewController(_ controller: UIActivityViewController, context: Context) {}
}

private struct RestoreSheet: View {
    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var saves: SaveManager
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            List {
                Section {
                    ForEach(saves.backups) { backup in
                        Button {
                            saves.restore(backup, settings: settings.value)
                            dismiss()
                        } label: {
                            VStack(alignment: .leading) {
                                Text(backup.date.formatted(date: .abbreviated, time: .shortened))
                                Text(backup.url.lastPathComponent).font(.caption).foregroundStyle(.secondary)
                            }
                        }
                    }
                } footer: {
                    Text(saves.backups.isEmpty ? "Belum ada cadangan. Cadangan dibuat saat game dijeda atau ditutup." : "Isi memory card sekarang dicadangkan dulu sebelum diganti.")
                }
            }
            .navigationTitle("Pulihkan save")
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Tutup") { dismiss() } }
                ToolbarItem(placement: .primaryAction) { Button("Cadangkan sekarang") { saves.backup(reason: "manual", settings: settings.value) } }
            }
        }
    }
}
