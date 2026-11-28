import Foundation
@main struct BootDiagnosticsTests {
    static func main() {
        var d = LintelBootDiagnostics()
        let start = Date(timeIntervalSince1970: 1000)
        d.reset(at: start)
        precondition(!d.waitingForDisplayTooLong)
        d.observe(blocks: 10, width: nil, height: nil, at: start.addingTimeInterval(44))
        precondition(d.elapsedSeconds == 44 && !d.waitingForDisplayTooLong)
        d.observe(blocks: 20, width: nil, height: nil, at: start.addingTimeInterval(45))
        precondition(d.waitingForDisplayTooLong && d.displayMessage.contains("henge.log"))
        d.observe(blocks: 20, width: nil, height: nil, at: start.addingTimeInterval(-10))
        precondition(d.elapsedSeconds == 45)
        d.observe(blocks: 21, width: 800, height: 600, at: start.addingTimeInterval(46))
        precondition(d.framebuffer == "800 × 600" && !d.waitingForDisplayTooLong)
        precondition(d.displayMessage.contains("not proof"))
        d.reset(at: start)
        precondition(d.framebuffer == nil && d.blocks == 0 && d.elapsedSeconds == 0)
        print("Boot diagnostic state tests passed (not an iOS rendering test)")
    }
}
