import SwiftUI
import CoreGraphics
import UniformTypeIdentifiers

/// Experimental Windows session. Native VM state controls safe operations.
struct LintelView: View {
    @AppStorage("lintel.auto") private var auto = true
    @AppStorage("lintel.cpus") private var manualCPUs = 4
    @AppStorage("lintel.ramGB") private var manualRAM = 2.0
    @AppStorage("lintel.advancedRAMUnlocked") private var advancedRAMUnlocked = false
    @AppStorage("lintel.diskName") private var diskName = ""
    @State private var status = "Stopped"
    @State private var busy = false
    @State private var engineCanStart = false
    @State private var engineState: Int32 = 0
    @State private var sessionGeneration: UInt64?
    @State private var message: String?
    @State private var frame: CGImage?
    @State private var showImporter = false
    @State private var fullScreen = false
    @State private var showOfficialWindows = false
    @State private var showRAMUnlock = false
    @State private var diagnostics = LintelBootDiagnostics()
    @State private var mediaNotice: String?

    private static let cores = max(ProcessInfo.processInfo.activeProcessorCount, 1)
    private static let deviceGB = Double(ProcessInfo.processInfo.physicalMemory) / 1_073_741_824
    static var autoCPUs: Int { LintelSizing.cpus(cores, available: cores) }
    static var autoRAM: Double { LintelSizing.ramGB(deviceGB, physicalGB: deviceGB) }
    private var cpus: Int { LintelSizing.cpus(auto ? Self.autoCPUs : manualCPUs, available: Self.cores) }
    private var ram: Double {
        LintelSizing.ramGB(auto ? Self.autoRAM : manualRAM, physicalGB: Self.deviceGB,
                          advanced: !auto && advancedRAMUnlocked)
    }
    private var manualRAMCeiling: Double {
        LintelSizing.ramCeilingGB(physicalGB: Self.deviceGB, advanced: advancedRAMUnlocked)
    }
    private var manualRAMBinding: Binding<Double> {
        Binding(get: { LintelSizing.ramGB(manualRAM, physicalGB: Self.deviceGB, advanced: advancedRAMUnlocked) },
                set: { manualRAM = LintelSizing.ramGB($0, physicalGB: Self.deviceGB, advanced: advancedRAMUnlocked) })
    }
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
            .fullScreenCover(isPresented: $fullScreen) {
                NavigationStack {
                    ScrollView { screenCard }.padding()
                        .background(Desk.page).navigationTitle("Windows display")
                        .toolbar { ToolbarItem(placement: .topBarTrailing) { Button("Close") { fullScreen = false } } }
                }
            }
            .sheet(isPresented: $showRAMUnlock) {
                LintelRAMUnlockView(recommendedGB: Self.autoRAM,
                    maximumGB: LintelSizing.ramCeilingGB(physicalGB: Self.deviceGB, advanced: true)) {
                    guard !busy && engineCanStart else { return }
                    advancedRAMUnlocked = true
                    auto = false
                    manualRAM = LintelSizing.ramGB(manualRAM, physicalGB: Self.deviceGB, advanced: true)
                }
            }
            .sheet(isPresented: $showOfficialWindows) {
                LintelGetWindowsView(directory: Self.diskStorageDir,
                    firmwareReady: Bundle.main.path(forResource: "QEMU_EFI", ofType: "fd") != nil,
                    ramGB: ram, cpus: cpus, checkJIT: { henge_ios_jit_is_available() },
                    validate: { url in
                        var text = [CChar](repeating: 0, count: 512)
                        let architecture = url.path.withCString { henge_windows_probe_iso($0, &text, 512) }
                        let detail = String(cString: text)
                        if architecture == 2 {
                            throw NSError(domain: "Lintel.WindowsMedia", code: 2,
                                userInfo: [NSLocalizedDescriptionKey: detail])
                        }
                        return detail
                    }, onReady: { name, shouldStart in
                        diskName = name
                        message = nil
                        mediaNotice = "Downloaded from Microsoft and attached. Windows installation is not yet confirmed."
                        if shouldStart { start(bootMediaName: name) }
                    })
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
            Text("Boot diagnostics v2").font(.footnote.monospaced()).foregroundStyle(Desk.dim)
            Text("Experimental Windows ARM64 installation. An ISO is attached read-only alongside a persistent 64 GiB system disk. This new device path still needs an on-device Windows Setup test.")
                .font(.footnote).foregroundStyle(Desk.dim)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(16).background(Desk.card, in: RoundedRectangle(cornerRadius: 20))
    }

    private var screenCard: some View {
        VStack(spacing: 12) {
            displayPanel
            if !busy && engineState == 1 && ownsSession {
                VStack(alignment: .leading, spacing: 8) {
                    Text(diagnostics.displayMessage)
                    Text(diagnostics.executionMessage).monospacedDigit()
                    Text("If the screen stays blank, share the log even when a framebuffer is reported.")
                    ShareLink(item: HengeLog.logFileURL) { Label("Share henge.log", systemImage: "square.and.arrow.up") }
                }
                .font(.footnote).foregroundStyle(Desk.dim)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(12).background(Desk.card, in: RoundedRectangle(cornerRadius: 12))
            }
            ScrollView(.horizontal) {
                HStack(spacing: 8) {
                    key("Esc", 0x29); key("Tab", 0x2b); key("Enter", 0x28)
                    key("↑", 0x52); key("↓", 0x51); key("←", 0x50); key("→", 0x4f)
                    key("Space", 0x2c)
                }
            }
            .disabled(engineState != 1 || !ownsSession || busy)
            if !fullScreen { Button("Expand display") { fullScreen = true }.buttonStyle(.bordered) }
        }
    }

    private func key(_ label: String, _ usage: UInt8) -> some View {
        Button(label) {
            hv_winvirt_send_key(usage, 1)
            hv_winvirt_send_key(usage, 0)
        }
        .frame(minWidth: 44, minHeight: 44).buttonStyle(.bordered)
    }

    private var displayPanel: some View {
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
                Stepper(value: manualRAMBinding, in: 1...manualRAMCeiling, step: 0.5) {
                    Text("Memory: \(Self.fmt(ram)) GB").foregroundStyle(Desk.text)
                }
                if advancedRAMUnlocked {
                    Text("Advanced RAM: up to \(Self.fmt(manualRAMCeiling)) GB. This is physical RAM, not RAM available to Lintel. iOS may terminate the app and unsaved guest work may be lost. Leave room for iOS, graphics and the emulator.")
                        .font(.footnote).foregroundStyle(.orange)
                } else {
                    Text("Memory is capped at about 60% of physical RAM (up to 8 GB). iOS may still close the app under memory pressure.")
                        .font(.footnote).foregroundStyle(Desk.dim)
                }
            }
            if advancedRAMUnlocked {
                Label("Advanced RAM unlocked", systemImage: "lock.open")
                    .font(.footnote).foregroundStyle(Desk.dim)
                Button("Restore recommended RAM limit") {
                    advancedRAMUnlocked = false
                    manualRAM = LintelSizing.ramGB(manualRAM, physicalGB: Self.deviceGB)
                }
                .buttonStyle(.bordered)
            } else {
                Button("Enter RAM unlock code…") { showRAMUnlock = true }
                    .buttonStyle(.bordered)
            }
            Text("Windows 11 normally requires at least 4 GB guest RAM. Devices with little available memory may not be able to run Setup.")
                .font(.footnote).foregroundStyle(Desk.dim)
        }
        .onAppear {
            manualCPUs = LintelSizing.cpus(manualCPUs, available: Self.cores)
            manualRAM = LintelSizing.ramGB(manualRAM, physicalGB: Self.deviceGB, advanced: advancedRAMUnlocked)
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
            if let mediaNotice {
                Text(mediaNotice).font(.footnote).foregroundStyle(Desk.dim)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            if let message {
                Text(message).font(.footnote).foregroundStyle(Desk.bad)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .accessibilityLabel("Error: \(message)")
            }
            HStack(spacing: 10) {
                Button { start() } label: {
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
            Button("Boot installed Windows (without ISO)") { start(installed: true) }
                .buttonStyle(.bordered).disabled(busy || !engineCanStart)
            ShareLink(item: HengeLog.logFileURL) { Label("Share henge.log", systemImage: "square.and.arrow.up") }
                .font(.footnote)
        }
        .padding(16).background(Desk.card, in: RoundedRectangle(cornerRadius: 20))
    }

    private var diskCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("Boot media (read-only ISO)").font(.headline)
            Button { showOfficialWindows = true } label: {
                Label("Get Windows from Microsoft", systemImage: "arrow.down.circle")
            }
            .buttonStyle(.borderedProminent)
            .disabled(busy || !engineCanStart)
            Text(diskName.isEmpty ? "No image attached. You can still start the UEFI firmware." : diskName)
                .font(.footnote).foregroundStyle(.secondary).lineLimit(2)
            Text("Choose a Windows ARM64 ISO, not x64. Installation creates or reuses Files › Henge › disks › windows-system.raw. It grows as Windows writes data; allow at least 64 GiB for the finished disk. Existing system disks are never reset or resized.")
                .font(.footnote).foregroundStyle(.secondary)
            HStack {
                Button(diskName.isEmpty ? "Choose image…" : "Change…") { showImporter = true }
                    .buttonStyle(.bordered)
                if !diskName.isEmpty {
                    Button("Detach", role: .destructive) { diskName = ""; message = nil; mediaNotice = nil }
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
        mediaNotice = nil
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
            frame = BootDisplay.snapshot() ?? frame
            diagnostics.observe(blocks: henge_vm_blocks(), width: frame?.width, height: frame?.height)
            status = frame == nil ? "VM running — no framebuffer yet" : "VM running — framebuffer available (Windows not verified)"
        case 2:
            status = "Stopped: " + String(cString: henge_vm_exit_reason())
            frame = nil
        case 3: status = "Starting or stopping…"
        case 4: status = "Paused"
        default: status = "Stopped"; frame = nil
        }
    }

    private func start(installed: Bool = false, bootMediaName: String? = nil) {
        guard !busy, henge_vm_can_start() != 0 else { return }
        guard let fw = Bundle.main.path(forResource: "QEMU_EFI", ofType: "fd") else {
            message = "This build has no bundled firmware (QEMU_EFI.fd)."
            return
        }
        let disk: String?
        let selectedMedia = bootMediaName ?? diskName
        do {
            if !installed && selectedMedia.isEmpty { disk = nil }
            else {
                let url = try LintelMediaStore.imageURL(named: installed ? "windows-system.raw" : selectedMedia, in: Self.diskStorageDir)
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
        mediaNotice = nil
        diagnostics.reset()
        status = "Checking media and starting \(cpus) cores, \(Self.fmt(ram)) GB…"
        let c = cpus, mb = UInt64(ram * 1024)
        DispatchQueue.global(qos: .userInitiated).async {
            var notice: String?
            if let disk, URL(fileURLWithPath: disk).pathExtension.lowercased() == "iso" {
                var text = [CChar](repeating: 0, count: 512)
                let architecture = disk.withCString { henge_windows_probe_iso($0, &text, 512) }
                let detail = String(cString: text)
                // Only confirmed incompatible loader evidence blocks this start.
                // Unknown layouts and incomplete checks remain advisory.
                if architecture == 2 {
                    DispatchQueue.main.async {
                        busy = false
                        message = detail
                        refreshSession()
                    }
                    return
                }
                notice = detail
            }
            let checkedMediaNotice = notice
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
                mediaNotice = checkedMediaNotice
                if result == 0 { sessionGeneration = generation }
                else { message = "Start failed: " + reason }
                refreshSession()
            }
        }
    }
}
