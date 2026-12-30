import PhotosUI
import SwiftUI
import UniformTypeIdentifiers

/// The banner: title bar, logo and start buttons on the left, the picture behind a leaning edge on the right.
struct HeroView: View {
    /// Keeps the text clear of the notch while the banner itself runs edge to edge.
    let inset: CGFloat

    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var library: GameLibrary
    @EnvironmentObject private var session: GameSession
    @Environment(\.unit) private var u
    @State private var picture = UIImage(contentsOfFile: AppPaths.hero.path)
    @State private var photo: PhotosPickerItem?
    @State private var pickingDisc = false
    private let identity = BuildIdentity.current
    private let lean: CGFloat = 0.344

    var body: some View {
        GeometryReader { area in
            let size = area.size
            ZStack(alignment: .topLeading) {
                LinearGradient(colors: [Theme.panel, Theme.panel, Theme.ember, Theme.orange], startPoint: .leading, endPoint: UnitPoint(x: 0.44, y: 0.5))
                artwork(width: size.width * 0.606).frame(maxWidth: .infinity, alignment: .trailing)
                VStack(alignment: .leading, spacing: 0) {
                    titleBar.frame(width: size.width * 0.435, height: 34 * u)
                    VStack(alignment: .leading, spacing: 4 * u) {
                        logo
                        actions
                    }
                    .padding(.leading, inset)
                    .padding(.vertical, 6 * u)
                    .frame(width: size.width * 0.44, alignment: .leading)
                }
            }
        }
        .clipped()
        .overlay(alignment: .top) { Rectangle().fill(Theme.orange).frame(height: 1.5) }
        .overlay(alignment: .bottom) { Rectangle().fill(Theme.orange).frame(height: 1.5) }
        .overlay(alignment: .topTrailing) { pictureMenu.padding(.top, 6 * u).padding(.trailing, max(inset, 8 * u)) }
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

    private func artwork(width: CGFloat) -> some View {
        Color.clear
            .overlay {
                if let picture {
                    Image(uiImage: picture).resizable().scaledToFill()
                } else {
                    Image("HeroArt").resizable().scaledToFill()
                }
            }
            .frame(width: width)
            .clipShape(LeaningShape(left: lean))
            .background(alignment: .leading) {
                LeaningShape(left: lean, right: lean).fill(Theme.ink).frame(maxWidth: .infinity).offset(x: -5 * u)
            }
            .accessibilityHidden(true)
    }

    private var titleBar: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("NARUTO SHIPPUDEN: ULTIMATE NINJA 5").font(.system(size: 13 * u, weight: .bold))
            Text("iOS LAUNCHER & SETTINGS • PAL VERSION").font(.system(size: 8.5 * u)).foregroundStyle(Theme.muted)
        }
        .lineLimit(1)
        .minimumScaleFactor(0.6)
        .padding(.leading, inset)
        .padding(.trailing, 18 * u)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
        .background(Theme.ink, in: LeaningShape(right: lean))
        .overlay(alignment: .bottomLeading) { Rectangle().fill(Theme.orange).frame(height: 1.5).padding(.trailing, 34 * lean * u) }
    }

    private var logo: some View {
        ZStack(alignment: .topLeading) {
            Image("HeroLogo").resizable().scaledToFit()
                .padding(.top, 5 * u)
                .accessibilityLabel(identity.hasGame ? identity.title : "Ultimate Ninja 5")
            Text(identity.hasGame ? identity.serial : "PS2 • PAL")
                .font(.system(size: 9.5 * u, weight: .bold))
                .foregroundStyle(Theme.ink)
                .padding(.horizontal, 7 * u).padding(.vertical, 3 * u)
                .background(Theme.gold, in: RoundedRectangle(cornerRadius: 3 * u))
        }
        .frame(maxHeight: .infinity, alignment: .leading)
    }

    @ViewBuilder private var actions: some View {
        if case .importing(let fraction) = library.state {
            HStack(spacing: 10 * u) {
                ProgressView(value: fraction) { Text("Menyalin disc \(Int(fraction * 100))%").font(.system(size: 11 * u)).monospacedDigit() }
                Button("Batalkan") { library.cancel() }.buttonStyle(PanelButtonStyle(accent: Theme.paper)).frame(width: 80 * u)
            }
            .frame(width: 262 * u, height: 40 * u)
        } else {
            HStack(spacing: 12 * u) {
                if library.state == .ready {
                    mainButton("MULAI GAME", detail: "\(settings.value.frameRate) FPS • Skala \(settings.value.outputScale)x", symbol: "play.fill") {
                        session.start(elf: library.elfPath)
                    }
                    .disabled(session.canResume)
                } else {
                    mainButton("PILIH ISO", detail: identity.hasGame ? "Disc \(identity.serial) milik Anda" : "Game belum ada di IPA ini", symbol: "opticaldisc.fill") {
                        if identity.hasGame { pickingDisc = true } else { library.explainMissingGame() }
                    }
                }
                quickResume
            }
        }
    }

    private func mainButton(_ title: String, detail: String, symbol: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            HStack(spacing: 9 * u) {
                Image(systemName: symbol).font(.system(size: 17 * u))
                VStack(alignment: .leading, spacing: 0) {
                    Text(title).font(.system(size: 14 * u, weight: .bold))
                    Text(detail).font(.system(size: 9 * u))
                }
                .lineLimit(1)
                .minimumScaleFactor(0.7)
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 12 * u)
            .frame(width: 160 * u, height: 40 * u)
            .foregroundStyle(Color.white)
            .background(Theme.orange, in: RoundedRectangle(cornerRadius: 6 * u))
            .overlay(RoundedRectangle(cornerRadius: 6 * u).strokeBorder(Theme.gold, lineWidth: 2))
            .shadow(color: Theme.gold.opacity(0.5), radius: 5 * u)
        }
        .buttonStyle(.plain)
    }

    private var quickResume: some View {
        Button { session.resume() } label: {
            HStack(spacing: 4 * u) {
                Image(systemName: "bolt.fill")
                Text("Quick Resume").lineLimit(1).minimumScaleFactor(0.7)
            }
            .font(.system(size: 11 * u, weight: .semibold))
            .foregroundStyle(Theme.ink)
            .padding(.horizontal, 9 * u)
            .frame(width: 104 * u, height: 28 * u)
            .background(Theme.paper)
            .overlay(alignment: .leading) { roller }
            .overlay(alignment: .trailing) { roller }
            .opacity(session.canResume ? 1 : 0.85)
        }
        .buttonStyle(.plain)
        .disabled(!session.canResume)
        .accessibilityHint("Melanjutkan sesi yang masih di memori")
    }

    private var roller: some View {
        Capsule().fill(Theme.ember).frame(width: 6 * u, height: 35 * u)
            .overlay(Capsule().strokeBorder(Theme.ink.opacity(0.5), lineWidth: 1))
    }

    private var pictureMenu: some View {
        HStack(spacing: 6 * u) {
            if picture != nil {
                Button { try? FileManager.default.removeItem(at: AppPaths.hero); picture = nil } label: { icon("arrow.uturn.backward") }
                    .accessibilityLabel("Pakai gambar bawaan")
            }
            PhotosPicker(selection: $photo, matching: .images) { icon("photo") }.accessibilityLabel("Ganti gambar latar")
        }
    }

    private func icon(_ name: String) -> some View {
        Image(systemName: name).font(.system(size: 13 * u)).frame(width: 32 * u, height: 32 * u)
            .foregroundStyle(Theme.text).background(Theme.ink.opacity(0.6), in: RoundedRectangle(cornerRadius: 7 * u))
    }
}
