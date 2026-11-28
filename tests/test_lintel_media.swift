import Foundation

@main
struct LintelMediaTests {
    static func main() throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("lintel-tests-\(UUID().uuidString)")
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let source = root.appendingPathComponent("Windows ARM64.ISO")
        let store = root.appendingPathComponent("disks", isDirectory: true)
        let original = Data("original boot media".utf8)
        try original.write(to: source)

        let first = try LintelMediaStore.importImage(from: source, into: store)
        let firstURL = try LintelMediaStore.imageURL(named: first, in: store)
        check(try fm.contentsOfDirectory(atPath: store.path) == [first])
        check(try Data(contentsOf: firstURL) == original)

        // A duplicate basename must not overwrite a previous (possibly installed) image.
        let replacement = Data("replacement boot media".utf8)
        try replacement.write(to: source)
        let second = try LintelMediaStore.importImage(from: source, into: store)
        check(first != second)
        check(try Data(contentsOf: firstURL) == original)
        check(try Data(contentsOf: store.appendingPathComponent(second)) == replacement)

        // Choosing an image already in Files/Henge/disks must not delete its source.
        let third = try LintelMediaStore.importImage(from: firstURL, into: store)
        check(third != first)
        check(try Data(contentsOf: firstURL) == original)

        let before = Set(try fm.contentsOfDirectory(atPath: store.path))
        enum CopyFailure: Error { case simulated }
        expectThrows("partial copy") {
            _ = try LintelMediaStore.importImage(from: source, into: store) { _, staging in
                try Data("partial".utf8).write(to: staging)
                throw CopyFailure.simulated
            }
        }
        check(Set(try fm.contentsOfDirectory(atPath: store.path)) == before)
        check(try Data(contentsOf: firstURL) == original)

        let empty = root.appendingPathComponent("empty.img")
        try Data().write(to: empty)
        expectThrows("empty file") { try LintelMediaStore.validate(empty) }
        let directory = root.appendingPathComponent("folder.raw")
        try fm.createDirectory(at: directory, withIntermediateDirectories: true)
        expectThrows("directory") { try LintelMediaStore.validate(directory) }
        let unsupported = root.appendingPathComponent("disk.qcow2")
        try original.write(to: unsupported)
        expectThrows("unsupported format") { try LintelMediaStore.validate(unsupported) }
        expectThrows("missing image") { try LintelMediaStore.validate(root.appendingPathComponent("missing.iso")) }
        let symlink = root.appendingPathComponent("link.iso")
        try fm.createSymbolicLink(at: symlink, withDestinationURL: source)
        expectThrows("symbolic link") { try LintelMediaStore.validate(symlink) }
        for name in ["", ".", "..", "../outside.iso", "sub/image.iso", "sub\\image.iso"] {
            expectThrows("invalid stored name") { _ = try LintelMediaStore.imageURL(named: name, in: store) }
        }
        check(LintelSizing.cpus(-1, available: 6) == 1)
        check(LintelSizing.cpus(100, available: 6) == 6)
        check(LintelSizing.cpus(100, available: 32) == 8)
        check(LintelSizing.cpus(4, available: 0) == 1)
        check(LintelSizing.ramGB(.nan, physicalGB: 8) == 1)
        check(LintelSizing.ramGB(.infinity, physicalGB: 8) == 1)
        check(LintelSizing.ramGB(-10, physicalGB: 8) == 1)
        check(LintelSizing.ramGB(100, physicalGB: 8) == 4.5)
        check(LintelSizing.ramGB(100, physicalGB: 64) == 8)
        check(LintelSizing.ramGB(2.9, physicalGB: 8) == 2.5)
        check(LintelSizing.ramGB(2, physicalGB: .nan) == 1)
        print("Lintel media safety and configuration tests passed")
    }

    private static func check(_ condition: Bool, file: StaticString = #filePath, line: UInt = #line) {
        precondition(condition, "Check failed", file: file, line: line)
    }

    private static func expectThrows(_ label: String, _ operation: () throws -> Void) {
        do {
            try operation()
            fatalError("Expected an error: \(label)")
        } catch { /* expected */ }
    }
}
