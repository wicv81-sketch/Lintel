import SwiftUI
import CoreGraphics
import UniformTypeIdentifiers

/// Experimental Windows firmware session. Native VM state, not label text,
/// controls which operations are safe.
struct LintelView: View {
    @AppStorage("lintel.auto") private var auto = true
    @AppStorage("lintel.cpus") private var manualCPUs = 4
    @AppStorage("lintel.ramGB") private var manualRAM = 2.0
    @AppStorage("lintel.diskName") private var diskName = ""
    @State private var status = "Stopped"
    @State private var busy = false
    @State private var engineCanStart = false
    @State private var engineState: Int32 = 0
    @State private var sessionGeneration: UInt64?
    @State private var message: String?
    @State private var frame: CGImage?
    @State private var showImporter = false

    private static let cores = max(ProcessInfo.processInfo.activeProcessorCount, 1)
    private static let deviceGB = Double(ProcessInfo.processInfo.physicalMemory) / 1_073_741_824
    static var autoCPUs: Int { LintelSizing.cpus(cores, available: cores) }
    static var autoRAM: Double { LintelSizing.ramGB(deviceGB, physicalGB: deviceGB) }
    private var cpus: Int { LintelSizing.cpus(auto ? Self.autoCPUs : manualCPUs, available: Self.cores) }
    private var ram: Double { LintelSizing.ramGB(auto ? Self.autoRAM : manualRAM, physicalGB: Self.deviceGB) }
    private var ownsSession: Bool { sessionGeneration == henge_vm_generation() }
    private var canStop: Bool { !busy && ownsSession && (engineState == 1 || engineState == 4) }

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 16) {
                    hero
                    screenCard
                    sizeCard.disabled(busy || !engineCanStart)
                    diskCard
                    startCard
                    Text("Lintel is a fork of Henge by Leviidev (GPL-2.0-or-later).")
                        .font(.caption2).foregroundStyle(Desk.faint)
                        .multilineTextAlignment(.center).padding(.top, 4)
                }
                .padding(16)
            }
            .background(Desk.page)
            .navigationTitle("Lintel")
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Text("Credits: Leviidev").font(.system(size: 9)).foregroundStyle(Desk.faint)
                }
            }
            .task {
                while !Task.isCancelled {
                    refreshSession()
                    do { try await Task.sleep(nanoseconds: 250_000_000) }
                    catch { break }
                }
            }
        }
    }

    private var hero: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Windows on your \(Device.name)").font(.title2.bold()).foregroundStyle(Desk.text)
            Text("Experimental UEFI boot with a framebuffer and read-only boot media. This is not yet a complete Windows installer: there is no separate writable system disk.")
                .font(.footnote).foregroundStyle(Desk.dim)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(16).background(Desk.card, in: RoundedRectangle(cornerRadius: 20))
    }

    private var screenCard: some View {
        ZStack {
            Color.black
            if let frame {
                Image(decorative: frame, scale: 1).resizable().interpolation(.medium).aspectRatio(contentMode: .fit)
            } else {
                Text(engineState == 1 && ownsSession ? "Waiting for the firmware display…" : "No active display")
                    .font(.footnote).foregroundStyle(.gray)
            }
        }
        .aspectRatio(16.0 / 10.0, contentMode: .fit)
        .clipShape(RoundedRectangle(cornerRadius: 20))
        .accessibilityLabel("Windows firmware display")
    }

    private var sizeCard: some View {
        VStack(alignment: .leading, spacing: 14) {
            Toggle(isOn: $auto) {
                VStack(alignment: .leading) {
                    Text("Automatic").font(.headline).foregroundStyle(Desk.text)
                    Text("\(Self.autoCPUs) cores, \(Self.fmt(Self.autoRAM)) GB")
                        .font(.footnote).foregroundStyle(Desk.dim)
                }
            }
            .tint(Desk.accentLight)
            if !auto {
                Stepper(value: $manualCPUs, in: 1...min(Self.cores, 8)) {
                    Text("CPU cores: \(cpus)").foregroundStyle(Desk.text)
                }
                Stepper(value: $manualRAM, in: 1...Self.autoRAM, step: 0.5) {
                    Text("Memory: \(Self.fmt(ram)) GB").foregroundStyle(Desk.text)
                }
                Text("Memory is capped at about 60% of physical RAM (up to 8 GB). iOS may still close the app under memory pressure.")
                    .font(.footnote).foregroundStyle(Desk.dim)
            }
        }
        .onAppear {
            manualCPUs = LintelSizing.cpus(manualCPUs, available: Self.cores)
            manualRAM = LintelSizing.ramGB(manualRAM, physicalGB: Self.deviceGB)
        }
        .padding(16).background(Desk.card, in: RoundedRectangle(cornerRadius: 20))
    }

    private var startCard: some View {
        VStack(spacing: 12) {
            HStack {
                Circle().fill(engineState == 1 && ownsSession ? Desk.good : Desk.faint)
                    .frame(width: 10, height: 10)
                Text(status).font(.footnote).foregroundStyle(Desk.dim)
                Spacer()
            }
            if let message {
                Text(message).font(.footnote).foregroundStyle(Desk.bad)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .accessibilityLabel("Error: \(message)")
            }
            HStack(spacing: 10) {
                Button(action: start) {
                    Text("Start").frame(maxWidth: .infinity).padding(.vertical, 12)
                }
                .buttonStyle(.borderedProminent).tint(Desk.accentLight)
                .disabled(busy || !engineCanStart)
                Button(role: .destructive) {
                    status = "Stopping…"
                    engineState = 3
                    henge_vm_stop()
                } label: {
                    Text("Stop").frame(maxWidth: .infinity).padding(.vertical, 12)
                }
                .buttonStyle(.bordered).disabled(!canStop)
            }
            ShareLink(item: HengeLog.logFileURL) { Label("Share henge.log", systemImage: "square.and.arrow.up") }
                .font(.footnote)
        }
        .padding(16).background(Desk.card, in: RoundedRectangle(cornerRadius: 20))
    }

    private var diskCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Boot media (read-only)").font(.headline)
            Text(diskName.isEmpty ? "No image attached. You can still start the UEFI firmware." : diskName)
                .font(.footnote).foregroundStyle(.secondary).lineLimit(2)
            Text("ISO and raw .img/.raw files only. Use ARM64 installation media, not x64. Import makes a local copy; previous images are kept in Files › Henge › disks.")
                .font(.footnote).foregroundStyle(.secondary)
            HStack {
                Button(diskName.isEmpty ? "Choose image…" : "Change…") { showImporter = true }
                    .buttonStyle(.bordered)
                if !diskName.isEmpty {
                    Button("Detach", role: .destructive) { diskName = ""; message = nil }
                        .buttonStyle(.bordered)
                }
            }
            .disabled(busy || !engineCanStart)
            if busy { ProgressView().accessibilityLabel("Working") }
        }
        .padding(16).background(Desk.card, in: RoundedRectangle(cornerRadius: 20))
        .fileImporter(isPresented: $showImporter, allowedContentTypes: [.item], allowsMultipleSelection: false) { result in
            switch result {
            case .success(let urls):
                if let source = urls.first { importImage(source) }
            case .failure(let error):
                if (error as NSError).code != NSUserCancelledError { message = error.localizedDescription }
            }
        }
    }

    private static var diskStorageDir: URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("disks", isDirectory: true)
    }

    private static func fmt(_ g: Double) -> String { g == g.rounded() ? String(Int(g)) : String(format: "%.1f", g) }

    private func importImage(_ source: URL) {
        guard !busy, henge_vm_can_start() != 0 else { return }
        let accessed = source.startAccessingSecurityScopedResource()
        busy = true
        message = nil
        DispatchQueue.global(qos: .userInitiated).async {
            defer { if accessed { source.stopAccessingSecurityScopedResource() } }
            let result = Result { try LintelMediaStore.importImage(from: source, into: Self.diskStorageDir) }
            DispatchQueue.main.async {
                busy = false
                switch result {
                case .success(let name): diskName = name
                case .failure(let error): message = "Import failed: \(error.localizedDescription)"
                }
            }
        }
    }

    private func refreshSession() {
        // Creation holds the native API lock: never wait on it from the main
        // thread while our background boot/import operation is in flight.
        guard !busy else { return }
        engineState = henge_vm_state()
        engineCanStart = henge_vm_can_start() != 0
        guard ownsSession else {
            frame = nil
            status = engineCanStart ? "Stopped" : "Another VM is active or finishing shutdown."
            return
        }
        switch engineState {
        case 1:
            status = "Running — experimental UEFI session"
            frame = BootDisplay.snapshot() ?? frame
        case 2:
            status = "Stopped: " + String(cString: henge_vm_exit_reason())
            frame = nil
        case 3: status = "Starting or stopping…"
        case 4: status = "Paused"
        default: status = "Stopped"; frame = nil
        }
    }

    private func start() {
        guard !busy, henge_vm_can_start() != 0 else { return }
        guard let fw = Bundle.main.path(forResource: "QEMU_EFI", ofType: "fd") else {
            message = "This build has no bundled firmware (QEMU_EFI.fd)."
            return
        }
        let disk: String?
        do {
            if diskName.isEmpty { disk = nil }
            else {
                let url = try LintelMediaStore.imageURL(named: diskName, in: Self.diskStorageDir)
                try LintelMediaStore.validate(url)
                disk = url.path
            }
        } catch {
            message = "Cannot open boot media: \(error.localizedDescription)"
            return
        }
        busy = true
        message = nil
        frame = nil
        status = "Starting \(cpus) cores, \(Self.fmt(ram)) GB…"
        let c = cpus, mb = UInt64(ram * 1024)
        DispatchQueue.global(qos: .userInitiated).async {
            var err = [CChar](repeating: 0, count: 512)
            let result: Int32
            if let disk {
                result = disk.withCString { henge_vm_boot_windows(fw, $0, mb, Int32(c), &err, err.count) }
            } else {
                result = henge_vm_boot_windows(fw, nil, mb, Int32(c), &err, err.count)
            }
            let reason = String(cString: err)
            let generation = henge_vm_generation()
            DispatchQueue.main.async {
                busy = false
                if result == 0 { sessionGeneration = generation }
                else { message = "Start failed: " + reason }
                refreshSession()
            }
        }
    }
}
