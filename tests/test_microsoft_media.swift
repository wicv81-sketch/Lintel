import Foundation
@main struct MicrosoftMediaTests {
    static func main() throws {
        func url(_ s: String) -> URL { URL(string: s)! }
        precondition(LintelMicrosoftMedia.allowsPage(LintelMicrosoftMedia.page))
        precondition(LintelMicrosoftMedia.allowsDownloadHost(url("https://software.download.prss.microsoft.com/db/Windows.iso?t=temporary")))
        for bad in ["http://download.microsoft.com/a.iso", "https://download.microsoft.com.evil.test/a.iso", "https://evil.test/?microsoft.com/a.iso", "https://user:pass@download.microsoft.com/a.iso", "https://download.microsoft.com:8443/a.iso", "file:///tmp/a.iso"] {
            precondition(!LintelMicrosoftMedia.allowsDownloadHost(url(bad)), bad)
        }
        precondition(!LintelMicrosoftMedia.allowsDownloadHost(url("https://www.microsoft.com/anything.iso")))
        precondition(LintelMicrosoftMedia.filename("../windows-system.raw") == "Windows11-ARM64.iso")
        precondition(LintelMicrosoftMedia.filename("bad\\name.iso") == "Windows11-ARM64.iso")
        precondition(LintelMicrosoftMedia.filename("Win11.iso") == "Win11.iso")
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let staging = root.appendingPathComponent("stage.iso")
        let old = root.appendingPathComponent("Win11.iso")
        try Data([1,2,3,4]).write(to: old)
        try Data([5,6,7,8]).write(to: staging)
        // Warm the URL cache deliberately. Later this same path is rewritten
        // with one byte; completeness must use its current size, not this one.
        let cached = try staging.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey])
        precondition(cached.fileSize == 4)
        var checked = false
        let saved = try LintelMicrosoftMedia.finish(staging: staging, suggested: "Win11.iso", expected: 4, directory: root, minimumBytes: 4) { _ in checked = true }
        precondition(checked && saved != "Win11.iso")
        let preserved = try Data(contentsOf: old)
        precondition(preserved == Data([1,2,3,4]))
        precondition(!fm.fileExists(atPath: staging.path))
        try Data([1]).write(to: staging)
        do {
            _ = try LintelMicrosoftMedia.finish(staging: staging, suggested: "bad.iso", expected: 4, directory: root, minimumBytes: 1) { _ in }
            fatalError("Incomplete download accepted")
        } catch LintelMicrosoftMedia.Failure.incompleteDownload {}
        precondition(!fm.fileExists(atPath: root.appendingPathComponent("bad.iso").path))
        do {
            _ = try LintelMicrosoftMedia.finish(staging: staging, suggested: "rejected.iso", expected: 1, directory: root, minimumBytes: 1) { _ in throw LintelMicrosoftMedia.Failure.invalidResponse }
            fatalError("Validation failure was ignored")
        } catch LintelMicrosoftMedia.Failure.invalidResponse {}
        precondition(fm.fileExists(atPath: staging.path))
        precondition(!fm.fileExists(atPath: root.appendingPathComponent("rejected.iso").path))
        let link = root.appendingPathComponent("symlink.iso")
        try fm.createSymbolicLink(at: link, withDestinationURL: old)
        do {
            _ = try LintelMicrosoftMedia.finish(staging: link, suggested: "link.iso", expected: 4, directory: root, minimumBytes: 1) { _ in }
            fatalError("Symlink accepted")
        } catch LintelMicrosoftMedia.Failure.invalidFile {}
        print("Microsoft media policy/adoption tests passed; no network or Windows boot was tested")
    }
}
