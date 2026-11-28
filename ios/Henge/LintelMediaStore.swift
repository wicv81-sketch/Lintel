import Foundation

/// Imports raw boot media without ever replacing a previously imported image.
/// Keep this Foundation-only so the destructive failure paths can be tested without iOS.
enum LintelMediaStore {
    enum ImportError: LocalizedError {
        case unsupportedFormat, invalidImage, invalidName

        var errorDescription: String? {
            switch self {
            case .unsupportedFormat:
                return "Choose an ISO or raw disk image (.iso, .img, .raw). Compressed and virtual disk formats must be converted to raw first."
            case .invalidImage:
                return "The disk image must be a non-empty, regular file."
            case .invalidName:
                return "The saved disk image name is invalid. Choose the image again."
            }
        }
    }

    static func imageURL(named name: String, in directory: URL) throws -> URL {
        guard !name.isEmpty, name != ".", name != "..",
              !name.contains("/"), !name.contains("\\") else { throw ImportError.invalidName }
        return directory.appendingPathComponent(name, isDirectory: false)
    }

    static func validate(_ url: URL) throws {
        guard ["iso", "img", "raw"].contains(url.pathExtension.lowercased()) else {
            throw ImportError.unsupportedFormat
        }
        let values = try url.resourceValues(forKeys: [.isRegularFileKey, .isSymbolicLinkKey, .fileSizeKey])
        guard values.isRegularFile == true, values.isSymbolicLink != true,
              let size = values.fileSize, size > 0 else { throw ImportError.invalidImage }
    }

    /// Stage on the destination volume, then publish with a rename. A failed copy
    /// leaves the old selection intact and removes the partial temporary file.
    /// The injectable copy operation exercises partial-copy failures in tests.
    static func importImage(from source: URL, into directory: URL,
                            copy: (URL, URL) throws -> Void = { try FileManager.default.copyItem(at: $0, to: $1) }) throws -> String {
        try validate(source)
        let fm = FileManager.default
        try fm.createDirectory(at: directory, withIntermediateDirectories: true)
        let original = try imageURL(named: source.lastPathComponent, in: directory)
        var destination = original
        if fm.fileExists(atPath: destination.path) {
            let stem = source.deletingPathExtension().lastPathComponent
            destination = directory.appendingPathComponent("\(stem)-\(UUID().uuidString).\(source.pathExtension)")
        }
        let staging = directory.appendingPathComponent(".\(UUID().uuidString).import")
        defer { try? fm.removeItem(at: staging) }
        try copy(source, staging)
        // moveItem does not overwrite an existing destination, even if another
        // import publishes the same original filename while this copy runs.
        try fm.moveItem(at: staging, to: destination)
        return destination.lastPathComponent
    }
}

/// Stored preferences may be stale, out of range, or non-finite. Never pass
/// those values to UInt64/Int32 conversions or native memory allocation.
enum LintelSizing {
    static func cpus(_ requested: Int, available: Int) -> Int {
        min(max(requested, 1), min(max(available, 1), 8))
    }

    static func ramGB(_ requested: Double, physicalGB: Double) -> Double {
        let physical = physicalGB.isFinite ? physicalGB : 1
        let ceiling = min(max((physical * 0.6 * 2).rounded(.down) / 2, 1), 8)
        let finite = requested.isFinite ? requested : 1
        return min(max((finite * 2).rounded(.down) / 2, 1), ceiling)
    }
}
