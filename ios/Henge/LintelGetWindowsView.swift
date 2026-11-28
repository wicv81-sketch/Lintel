import SwiftUI
import WebKit

@MainActor struct LintelGetWindowsView: View {
    @Environment(\.dismiss) private var dismiss
    @StateObject private var download: LintelMicrosoftDownload
    @State private var browserOpened = false
    @State private var startAfterDownload = true
    @State private var jitReady = false
    let firmwareReady: Bool
    let ramGB: Double
    let cpus: Int
    let checkJIT: () -> Bool
    let onReady: (String, Bool) -> Void

    init(directory: URL, firmwareReady: Bool, ramGB: Double, cpus: Int, checkJIT: @escaping () -> Bool,
         validate: @escaping (URL) throws -> String, onReady: @escaping (String, Bool) -> Void) {
        _download = StateObject(wrappedValue: LintelMicrosoftDownload(directory: directory, validate: validate))
        self.firmwareReady = firmwareReady; self.ramGB = ramGB; self.cpus = cpus
        self.checkJIT = checkJIT; self.onReady = onReady
    }
    private var canStart: Bool { firmwareReady && jitReady && ramGB >= 4 && cpus >= 2 }
    var body: some View {
        NavigationStack {
            Group {
                if browserOpened {
                    VStack(spacing: 12) {
                        Text("On Microsoft's page: choose Windows ARM64 → choose a language → select the download link. Lintel saves and attaches the ISO automatically.")
                            .font(.footnote).padding(.horizontal)
                        LintelMicrosoftBrowser(download: download)
                            .allowsHitTesting(!download.isBusy)
                        VStack(alignment: .leading, spacing: 8) {
                            if download.isBusy { ProgressView().accessibilityLabel(download.status) }
                            Text(download.status).font(.footnote)
                            if let error = download.errorMessage { Text(error).font(.footnote).foregroundStyle(.red) }
                            if !download.isBusy && download.errorMessage != nil {
                                Text("You can also download in Safari and use Choose image. No third-party Windows mirror is used.")
                                    .font(.footnote).foregroundStyle(.secondary)
                            }
                        }.frame(maxWidth: .infinity, alignment: .leading).padding()
                    }
                } else {
                    Form {
                        Section("Official Windows 11 ARM64") {
                            Text("Get the current installer directly from Microsoft—not Tiny11 or a repacked image. Microsoft still asks you to choose the edition/language and confirm its download.")
                            Toggle("Start Windows Setup after download", isOn: $startAfterDownload)
                            Text("The ISO stays read-only. Lintel creates or reuses windows-system.raw, a sparse 64 GiB virtual disk. Existing disks are never automatically formatted.")
                                .font(.footnote).foregroundStyle(.secondary)
                        }
                        Section("Dependencies") {
                            Label(firmwareReady ? "EDK2 UEFI bundled" : "UEFI missing: rebuild with the Windows firmware step", systemImage: firmwareReady ? "checkmark.circle" : "exclamationmark.triangle")
                            Label(jitReady ? "JIT available" : "Enable JIT in Lintel first; iOS approval cannot be skipped", systemImage: jitReady ? "checkmark.circle" : "exclamationmark.triangle")
                            Label("Guest CPU cores: \(cpus) (Windows minimum: 2)", systemImage: cpus >= 2 ? "checkmark.circle" : "exclamationmark.triangle")
                            Label(String(format: "Guest RAM: %.1f GiB (Windows minimum: 4)", ramGB), systemImage: ramGB >= 4 ? "checkmark.circle" : "exclamationmark.triangle")
                            Text("Allow space for a multi-gigabyte ISO plus the system disk as it grows toward 64 GiB. Keep Lintel open during download. Emulator libraries and UEFI are prepared by the IPA build—not downloaded from random driver sites.")
                                .font(.footnote).foregroundStyle(.secondary)
                        }
                        Section("Experimental—not a completed installation") {
                            Text("TPM 2.0, Secure Boot and a Windows guest network adapter are not implemented. Standard Windows Setup may reject this VM or stop. Storage/display compatibility is still unverified on a real Windows installation.")
                            Text("You handle Windows Setup choices, license terms, account and activation. This button does not bypass requirements or accept license terms for you.")
                                .font(.footnote).foregroundStyle(.secondary)
                        }
                        Section {
                            Button(startAfterDownload ? "Download and start Setup" : "Download and attach ISO") { browserOpened = true }
                                .disabled(startAfterDownload && !canStart)
                            if startAfterDownload && !canStart {
                                Text("Resolve the dependency warnings above, or turn off automatic start to download only.")
                                    .font(.footnote).foregroundStyle(.secondary)
                            }
                        }
                    }
                }
            }
            .navigationTitle("Get Windows")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button(download.receiving ? "Cancel download" : "Close") { download.cancel(); dismiss() }
                        .disabled(download.checking)
                }
            }
            .interactiveDismissDisabled(download.isBusy)
            .task {
                while !Task.isCancelled && !browserOpened {
                    jitReady = checkJIT()
                    do { try await Task.sleep(nanoseconds: 1_000_000_000) } catch { break }
                }
            }
            .onChange(of: download.importedName) { _, name in
                if let name { onReady(name, startAfterDownload); dismiss() }
            }
            .onDisappear { download.cancel() }
        }
    }
}

@MainActor private struct LintelMicrosoftBrowser: UIViewRepresentable {
    let download: LintelMicrosoftDownload
    func makeUIView(context: Context) -> WKWebView {
        let configuration = WKWebViewConfiguration()
        configuration.websiteDataStore = .nonPersistent()
        let web = WKWebView(frame: .zero, configuration: configuration)
        web.navigationDelegate = download
        web.load(URLRequest(url: LintelMicrosoftMedia.page))
        return web
    }
    func updateUIView(_ uiView: WKWebView, context: Context) {}
}
