import Foundation

@main struct LintelMediaValidationTests {
    static func main() throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let image = root.appendingPathComponent("disk.raw")
        try Data([1, 2, 3, 4]).write(to: image)
        try LintelMediaStore.validate(image)
        let cached = try image.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey])
        precondition(cached.fileSize == 4)
        try Data().write(to: image)
        do {
            try LintelMediaStore.validate(image)
            fatalError("Empty rewritten image accepted through cached metadata")
        } catch LintelMediaStore.ImportError.invalidImage {}
        try Data([5]).write(to: image)
        try LintelMediaStore.validate(image)
        let link = root.appendingPathComponent("alias.raw")
        try fm.createSymbolicLink(at: link, withDestinationURL: image)
        do {
            try LintelMediaStore.validate(link)
            fatalError("Symbolic-link image accepted")
        } catch LintelMediaStore.ImportError.invalidImage {}
        let directory = root.appendingPathComponent("directory.iso")
        try fm.createDirectory(at: directory, withIntermediateDirectories: true)
        do {
            try LintelMediaStore.validate(directory)
            fatalError("Directory accepted as a disk image")
        } catch LintelMediaStore.ImportError.invalidImage {}
        print("Media validation tests passed: fresh size after cached URL rewrite, empty-file, symlink and directory rejection")
    }
}
