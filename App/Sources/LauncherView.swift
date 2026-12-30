import PhotosUI
import SwiftUI
import UniformTypeIdentifiers

struct LauncherView: View {
    @EnvironmentObject private var library: GameLibrary
    @EnvironmentObject private var saves: SaveManager
    @EnvironmentObject private var session: GameSession

    var body: some View {
        GeometryReader { area in
            let wide = area.size.width > 820
            ScrollView {
                VStack(spacing: 16) {
                    Hero().frame(height: wide ? max(230, area.size.height * 0.52) : 300)
                    if wide {
                        HStack(alignment: .top, spacing: 14) {
                            PicturePanel().frame(width: area.size.width * 0.40)
                            ControlPanel()
                            StoragePanel()
                        }
                        .fixedSize(horizontal: false, vertical: true)
                        .padding(.horizontal, 16)
                    } else {
                        VStack(spacing: 14) { PicturePanel(); ControlPanel(); StoragePanel() }.padding(.horizontal, 16)
                    }
                }
                .padding(.bottom, 24)
            }
        }
        .background(Theme.abyss.ignoresSafeArea())
        .foregroundStyle(Theme.sand)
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

private struct Hero: View {
    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var library: GameLibrary
    @EnvironmentObject private var session: GameSession
    @State private var picture = UIImage(contentsOfFile: AppPaths.hero.path)
    @State private var photo: PhotosPickerItem?
    @State private var pickingDisc = false
    private let identity = BuildIdentity.current

    var body: some View {
        ZStack(alignment: .bottomLeading) {
            Group {
                if let picture {
                    Color.clear.overlay(Image(uiImage: picture).resizable().scaledToFill()).clipped()
                } else {
                    HeroArt()
                }
            }
            LinearGradient(colors: [Theme.abyss.opacity(0.95), Theme.abyss.opacity(0.55), .clear], startPoint: .leading, endPoint: .trailing)
            VStack(alignment: .leading, spacing: 12) {
                HStack(spacing: 10) {
                    Text("NarutoUN5").font(Theme.title(20)).foregroundStyle(Theme.ember)
                    Text(identity.hasGame ? identity.serial : "Tanpa game")
                        .font(.caption.weight(.bold)).foregroundStyle(Theme.abyss)
                        .padding(.horizontal, 10).padding(.vertical, 5)
                        .background(Theme.ember, in: SailShape(sweep: 8, radius: 3))
                }
                Text(identity.hasGame ? identity.title : "Launcher siap, game belum dirakit")
                    .font(Theme.title(34)).lineLimit(2).minimumScaleFactor(0.6)
                actions
            }
            .padding(20)
            .frame(maxWidth: 560, alignment: .leading)
        }
        .overlay(alignment: .topTrailing) { pictureMenu.padding(14) }
        .fileImporter(isPresented: $pickingDisc, allowedContentTypes: [UTType(filenameExtension: "iso") ?? .data, .diskImage, .data]) { result in
            if case .success(let url) = result { library.importDisc(from: url) }
        }
        .onChange(of: photo) { _, item in
            guard let item else { return }
            Task {
                if let data = try? await item.loadTransferable(type: Data.self), let image = UIImage(data: data),
                   let jpeg = image.jpegData(compressionQuality: 0.9) {
                    try? jpeg.write(to: AppPaths.hero, options: .atomic)
                    picture = image
                }
                photo = nil
            }
        }
    }

    @ViewBuilder private var actions: some View {
        switch library.state {
        case .importing(let fraction):
            VStack(alignment: .leading, spacing: 8) {
                ProgressView(value: fraction) { Text("Menyalin disc \(Int(fraction * 100))%").monospacedDigit() }
                Button("Batalkan") { library.cancel() }.buttonStyle(PanelButtonStyle()).frame(maxWidth: 160)
            }
        case .missing:
            HStack(spacing: 12) {
                mainButton("Pilih ISO", subtitle: identity.hasGame ? "Dari disc \(identity.serial) milik Anda" : "Butuh IPA dengan game", symbol: "opticaldisc") { pickingDisc = true }
                    .disabled(!identity.hasGame)
            }
        case .ready:
            HStack(spacing: 12) {
                if session.canResume {
                    mainButton("Lanjutkan", subtitle: "Sesi masih di memori", symbol: "play.fill") { session.resume() }
                } else {
                    mainButton("Mulai Game", subtitle: "Tampilan \(settings.value.frameRate) FPS, skala \(settings.value.outputScale)x", symbol: "play.fill") {
                        session.start(elf: library.elfPath)
                    }
                }
            }
        }
    }

    private func mainButton(_ title: String, subtitle: String, symbol: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            HStack(spacing: 14) {
                Image(systemName: symbol).font(.title2)
                VStack(alignment: .leading, spacing: 2) {
                    Text(title).font(.title3.weight(.bold))
                    Text(subtitle).font(.caption)
                }
            }
            .padding(.vertical, 12).padding(.leading, 18).padding(.trailing, 30)
            .foregroundStyle(Theme.abyss)
            .background(Theme.coral, in: SailShape())
        }
        .buttonStyle(.plain)
    }

    private var pictureMenu: some View {
        HStack(spacing: 8) {
            if picture != nil {
                Button { try? FileManager.default.removeItem(at: AppPaths.hero); picture = nil } label: { icon("arrow.uturn.backward") }
                    .accessibilityLabel("Pakai gambar bawaan")
            }
            PhotosPicker(selection: $photo, matching: .images) { icon("photo") }.accessibilityLabel("Ganti gambar latar")
        }
    }

    private func icon(_ name: String) -> some View {
        Image(systemName: name).frame(width: 44, height: 44).foregroundStyle(Theme.sand).background(Theme.abyss.opacity(0.6), in: Circle())
    }
}

private struct PicturePanel: View {
    @EnvironmentObject private var settings: SettingsStore

    var body: some View {
        Panel(title: "Grafis & Tampilan", symbol: "sparkles.tv") {
            ChoiceRow(title: "Skala keluaran", options: [(1, "1x"), (2, "2x"), (3, "3x"), (4, "4x")], selection: $settings.value.outputScale)
            ChoiceRow(title: "Laju tampilan", options: [(30, "30 FPS"), (60, "60 FPS")], selection: $settings.value.frameRate)
            ChoiceRow(title: "Penghalus tepi", options: [(.off, "Mati"), (.fxaa, "FXAA")], selection: $settings.value.smoothing)
            ChoiceRow(title: "Filter gambar", options: [(.nearest, "Piksel"), (.bilinear, "Halus"), (.sharp, "Tajam")], selection: $settings.value.scaling)
            ToggleRow(title: "Kejelasan teks & HUD", isOn: $settings.value.clarity)
            ToggleRow(title: "Warna lebih hidup", isOn: $settings.value.vivid)
            ToggleRow(title: "Kurangi garis interlace", isOn: $settings.value.deinterlace)
            ToggleRow(title: "Rentangkan ke 16:9", isOn: $settings.value.wide)
            DisclosureGroup("Belum didukung mesin") {
                Text("Render internal di atas resolusi PS2, SMAA, anisotropic 16x, akurasi blending, tekstur AI, dan cutscene AI. Perender PS2Recomp saat ini berjalan di CPU pada resolusi asli.")
                    .font(.caption).foregroundStyle(Theme.foam).frame(maxWidth: .infinity, alignment: .leading).padding(.top, 6)
            }
            .font(.subheadline)
        }
    }
}

private struct ControlPanel: View {
    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var input: InputHub
    @State private var editing = false

    var body: some View {
        Panel(title: "Kontrol", symbol: "gamecontroller.fill", accent: Theme.ember) {
            Button { editing = true } label: { Label("Atur posisi & ukuran tombol", systemImage: "hand.draw") }.buttonStyle(PanelButtonStyle())
            ToggleRow(title: "Kontrol sentuh", isOn: $settings.value.touchOverlay)
            ToggleRow(title: "Umpan balik haptic", isOn: $settings.value.haptics)
            ToggleRow(title: "Miringkan untuk bergerak", isOn: $settings.value.tilt)
            HStack(spacing: 8) {
                Image(systemName: input.controllerName == nil ? "gamecontroller" : "checkmark.circle.fill")
                Text(input.controllerName.map { name in input.battery.map { "\(name), baterai \($0)%" } ?? name } ?? "Belum ada controller Bluetooth")
            }
            .font(.caption).foregroundStyle(Theme.foam)
            Text("Getaran dari game belum diteruskan oleh mesin.").font(.caption).foregroundStyle(Theme.foam)
        }
        .fullScreenCover(isPresented: $editing) { LayoutEditor().foregroundStyle(Theme.sand) }
    }
}

private struct StoragePanel: View {
    private enum Picker { case card, folder }

    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var saves: SaveManager
    @EnvironmentObject private var library: GameLibrary
    @EnvironmentObject private var session: GameSession
    @State private var picker = Picker.card
    @State private var picking = false
    @State private var restoring = false
    @State private var confirmRemove = false
    @State private var exported: ExportedCard?

    var body: some View {
        Panel(title: "Penyimpanan & Memori", symbol: "sdcard.fill", accent: Theme.foam) {
            ToggleRow(title: "Cadangkan save saat jeda", isOn: $settings.value.backupOnPause)
            ToggleRow(title: "Cadangkan save saat keluar", isOn: $settings.value.backupOnExit)
            HStack {
                Button { picker = .card; picking = true } label: { Label("Impor .ps2", systemImage: "square.and.arrow.down") }
                    .disabled(session.canResume)
                Button { exported = saves.exportCard().map(ExportedCard.init) } label: { Label("Ekspor .ps2", systemImage: "square.and.arrow.up") }
            }
            .buttonStyle(PanelButtonStyle())
            ToggleRow(title: "Salin cadangan ke iCloud Drive", note: saves.externalFolderName.map { "Folder: \($0)" } ?? "Anda memilih foldernya sendiri", isOn: external)
            Button { saves.refresh(); restoring = true } label: { Label("Pulihkan save", systemImage: "clock.arrow.circlepath") }
                .buttonStyle(PanelButtonStyle()).disabled(session.canResume)
            Button(action: openFiles) { Label("Buka di aplikasi File", systemImage: "folder") }.buttonStyle(PanelButtonStyle())
            if library.state == .ready {
                Button("Hapus data disc", role: .destructive) { confirmRemove = true }.buttonStyle(PanelButtonStyle(accent: Theme.coral)).disabled(session.canResume)
            }
        }
        .fileImporter(isPresented: $picking, allowedContentTypes: picker == .card ? [.data] : [.folder]) { result in
            guard case .success(let url) = result else { return }
            if picker == .card {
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

    private var external: Binding<Bool> {
        Binding { settings.value.externalBackup } set: { on in
            if on && saves.externalFolderName == nil {
                picker = .folder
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
