import Foundation

/// These are observations, not inferred Windows boot stages or percentages.
struct LintelBootDiagnostics {
    private var startedAt = Date()
    private(set) var elapsedSeconds = 0
    private(set) var blocks: UInt64 = 0
    private(set) var framebuffer: String?

    mutating func reset(at now: Date = Date()) {
        startedAt = now
        elapsedSeconds = 0
        blocks = 0
        framebuffer = nil
    }

    mutating func observe(blocks: UInt64, width: Int?, height: Int?, at now: Date = Date()) {
        // Wall-clock adjustment must not make the displayed elapsed time negative.
        elapsedSeconds = max(elapsedSeconds, Int(max(0, now.timeIntervalSince(startedAt))))
        self.blocks = blocks
        if let width, let height, width > 0, height > 0 { framebuffer = "\(width) × \(height)" }
    }

    var waitingForDisplayTooLong: Bool { framebuffer == nil && elapsedSeconds >= 45 }

    var displayMessage: String {
        if let framebuffer {
            return "Guest framebuffer received: \(framebuffer). A framebuffer is not proof that Windows Setup has started."
        }
        if waitingForDisplayTooLong {
            return "No guest framebuffer after \(elapsedSeconds)s. The VM may still be initializing; share henge.log to locate the failure. Switching ISOs alone may not fix missing firmware output."
        }
        return "Waiting for a guest framebuffer: \(elapsedSeconds)s. No Windows boot stage has been confirmed."
    }

    var executionMessage: String {
        "Translated blocks: \(blocks). This measures emulator activity, not successful Windows progress."
    }
}
