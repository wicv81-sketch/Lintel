import Foundation

@main
struct LintelRAMAccessTests {
    static func main() {
        precondition(LintelRAMAccess.accepts("LINTEL-RAM"))
        precondition(LintelRAMAccess.accepts("  lintel-ram\n"))
        precondition(!LintelRAMAccess.accepts(""))
        precondition(!LintelRAMAccess.accepts("wrong"))
        precondition(!LintelRAMAccess.accepts("LINTEL RAM"))
        precondition(LintelSizing.ramCeilingGB(physicalGB: 8) == 4.5)
        precondition(LintelSizing.ramCeilingGB(physicalGB: 8, advanced: true) == 8)
        precondition(LintelSizing.ramGB(6, physicalGB: 8) == 4.5)
        precondition(LintelSizing.ramGB(6, physicalGB: 8, advanced: true) == 6)
        precondition(LintelSizing.ramGB(20, physicalGB: 8, advanced: true) == 8)
        precondition(LintelSizing.ramGB(6.49, physicalGB: 8, advanced: true) == 6)
        precondition(LintelSizing.ramCeilingGB(physicalGB: 16) == 8)
        precondition(LintelSizing.ramCeilingGB(physicalGB: 16, advanced: true) == 16)
        precondition(LintelSizing.ramCeilingGB(physicalGB: 12.7, advanced: true) == 12.5)
        precondition(LintelSizing.ramCeilingGB(physicalGB: 128, advanced: true) == 64)
        // Relocking clamps an oversized saved manual preference immediately.
        let previouslyUnlocked = LintelSizing.ramGB(7, physicalGB: 8, advanced: true)
        precondition(LintelSizing.ramGB(previouslyUnlocked, physicalGB: 8) == 4.5)
        // Automatic mode calls the default conservative policy regardless of unlock.
        precondition(LintelSizing.ramGB(8, physicalGB: 8) == 4.5)

        let physical: [Double] = [-1, 0, 1, 2, 4, 6, 8, 12, 16, 32, 64, 128, .nan, .infinity, -.infinity, .greatestFiniteMagnitude]
        let requests: [Double] = [-1, 0, 1, 1.25, 4, 6, 8, 16, 100, .nan, .infinity, -.infinity, .greatestFiniteMagnitude]
        var cases = 0
        for p in physical {
            let recommended = LintelSizing.ramCeilingGB(physicalGB: p)
            let unlocked = LintelSizing.ramCeilingGB(physicalGB: p, advanced: true)
            precondition(recommended.isFinite && recommended >= 1 && recommended <= 8)
            precondition(unlocked.isFinite && unlocked >= recommended && unlocked <= 64)
            for advanced in [false, true] {
                let ceiling = LintelSizing.ramCeilingGB(physicalGB: p, advanced: advanced)
                for requested in requests {
                    let result = LintelSizing.ramGB(requested, physicalGB: p, advanced: advanced)
                    precondition(result.isFinite && result >= 1 && result <= ceiling)
                    precondition(result * 2 == (result * 2).rounded(.down))
                    precondition(UInt64(result * 1024) <= 65_536)
                    cases += 1
                }
            }
        }
        precondition(LintelSizing.cpus(99, available: 2) == 2)
        print("RAM policy tests passed: code acceptance, conservative/advanced limits, relocking and \(cases) finite/bounds cases. This does not test iOS memory entitlement or allocation success.")
    }
}
