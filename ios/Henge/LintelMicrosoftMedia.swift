import Foundation

/// No signed ISO URLs are persisted: Microsoft generates short-lived links
/// after the user chooses an edition and language on its own page.
enum LintelMicrosoftMedia {
    static let page = URL(string: "https://www.microsoft.com/en-us/software-download/windows11ARM64")!
    static let downloadHosts: Set<String> = [
        "software.download.prss.microsoft.com", "software-download.microsoft.com", "download.microsoft.com"
    ]
    enum Failure: LocalizedError {
        case untrustedSource, invalidResponse, incompleteDownload, storage, invalidFile
        var errorDescription: String? {
            switch self {
            case .untrustedSource: return "Only HTTPS ISO downloads from Microsoft's approved download hosts are accepted."
            case .invalidResponse: return "Microsoft did not return an ISO download. Generate a fresh link on the Microsoft page; links normally expire after 24 hours."
            case .incompleteDownload: return "The ISO is incomplete or outside the expected Windows ISO size range. Nothing was attached. Download it again."
            case .storage: return "There is not enough free storage for the ISO plus a 2 GiB safety margin. The Windows system disk needs additional space as it grows."
            case .invalidFile: return "The completed download is not a regular ISO file. Nothing was attached."
            }
        }
    }
    private static func httpsHost(_ url: URL) -> String? {
        guard url.scheme?.lowercased() == "https", url.user == nil, url.password == nil,
              url.port == nil || url.port == 443 else { return nil }
        return url.host?.lowercased()
    }
    static func allowsPage(_ url: URL) -> Bool {
        guard let host = httpsHost(url) else { return false }
        return host == "microsoft.com" || host.hasSuffix(".microsoft.com")
    }
    static func allowsDownloadHost(_ url: URL) -> Bool {
        guard let host = httpsHost(url) else { return false }
        return downloadHosts.contains(host)
    }
    static func isISO(_ url: URL) -> Bool { url.pathExtension.lowercased() == "iso" }
    static func filename(_ suggested: String) -> String {
        guard !suggested.isEmpty, suggested.count <= 160,
              !suggested.contains("/"), !suggested.contains("\\"),
              !suggested.unicodeScalars.contains(where: { $0.value < 32 || $0.value == 127 }),
              (suggested as NSString).pathExtension.lowercased() == "iso", !suggested.hasPrefix(".")
        else { return "Windows11-ARM64.iso" }
        return suggested
    }
    static func checkStorage(in directory: URL, expected: Int64) throws {
        let attrs = try FileManager.default.attributesOfFileSystem(forPath: directory.path)
        guard let free = attrs[.systemFreeSize] as? NSNumber,
              free.int64Value >= max(expected, 8 * 1_073_741_824) + 2 * 1_073_741_824
        else { throw Failure.storage }
    }
    static func finish(staging: URL, suggested: String, expected: Int64, directory: URL,
                       minimumBytes: Int64 = 1_073_741_824,
                       validate: (URL) throws -> Void) throws -> String {
        let fm = FileManager.default
        guard staging.isFileURL else { throw Failure.invalidFile }
        // URL resource values can retain a previous file's size/type after a
        // move or rewrite. Query the filesystem afresh; never trust that cache
        // for download completeness or symbolic-link rejection.
        let attributes = try fm.attributesOfItem(atPath: staging.path)
        guard attributes[.type] as? FileAttributeType == FileAttributeType.typeRegular,
              staging.pathExtension.lowercased() == "iso",
              let count = attributes[.size] as? NSNumber else { throw Failure.invalidFile }
        let bytes = count.int64Value
        guard bytes >= minimumBytes, bytes <= 32 * 1_073_741_824,
              expected <= 0 || bytes == expected else { throw Failure.incompleteDownload }
        try validate(staging)
        try fm.createDirectory(at: directory, withIntermediateDirectories: true)
        let name = filename(suggested)
        var destination = directory.appendingPathComponent(name)
        if fm.fileExists(atPath: destination.path) {
            destination = directory.appendingPathComponent("\((name as NSString).deletingPathExtension)-\(UUID().uuidString).iso")
        }
        // Same-volume rename, not a second multi-gigabyte copy. FileManager's
        // move fails if the destination appeared concurrently; never overwrite.
        try fm.moveItem(at: staging, to: destination)
        return destination.lastPathComponent
    }
}
