import SwiftUI

struct GameView: View {
    @EnvironmentObject private var settings: SettingsStore
    @EnvironmentObject private var saves: SaveManager
    @EnvironmentObject private var session: GameSession
    @EnvironmentObject private var input: InputHub
    @State private var confirmExit = false

    var body: some View {
        ZStack(alignment: .top) {
            MetalSurface(settings: settings.value).ignoresSafeArea()
            if settings.value.touchOverlay && input.controllerName == nil && !session.isPaused {
                TouchOverlay(layout: settings.value.layout, opacity: settings.value.overlayOpacity, input: input).ignoresSafeArea()
            }
            if session.isPaused { menu } else { pauseButton }
        }
        .background(Color.black.ignoresSafeArea())
        .statusBarHidden()
        .persistentSystemOverlays(.hidden)
        .defersSystemGestures(on: .all)
    }

    private var pauseButton: some View {
        Button { session.pause() } label: {
            Image(systemName: "pause.fill").frame(width: 44, height: 44)
                .background(Theme.ink.opacity(0.5), in: Circle())
        }
        .foregroundStyle(Theme.text.opacity(0.8))
        .accessibilityLabel("Jeda")
    }

    private var menu: some View {
        ZStack {
            Theme.ink.opacity(0.8).ignoresSafeArea()
            VStack(spacing: 12) {
                Text("Dijeda").font(.system(size: 24, weight: .bold)).foregroundStyle(Theme.text)
                Button("Lanjutkan") { session.resume() }.buttonStyle(PanelButtonStyle(accent: Theme.orange, height: 44))
                Button("Kembali ke launcher") { session.minimize() }.buttonStyle(PanelButtonStyle(height: 44))
                Button("Tutup game") { confirmExit = true }.buttonStyle(PanelButtonStyle(accent: Theme.muted, height: 44))
            }
            .padding(24)
            .frame(maxWidth: 320)
            .background(Theme.panel, in: RoundedRectangle(cornerRadius: 10))
        }
        .confirmationDialog("Tutup game? Progres yang belum disimpan di memory card akan hilang.", isPresented: $confirmExit, titleVisibility: .visible) {
            Button("Tutup game", role: .destructive) {
                if settings.value.backupOnExit { saves.backup(reason: "keluar", settings: settings.value) }
                session.stop()
            }
        }
    }
}
