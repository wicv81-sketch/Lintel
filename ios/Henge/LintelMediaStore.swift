import Foundation

/// Imports raw boot media without ever replacing a previously imported image.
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
        guard ["iso", "img", "raw"].contains(url.pathExtension.lowercased()) else { throw ImportError.unsupportedFormat }
        guard url.isFileURL else { throw ImportError.invalidImage }
        // A reused URL may cache attributes from before a file was changed.
        let attributes = try FileManager.default.attributesOfItem(atPath: url.path)
        guard attributes[.type] as? FileAttributeType == FileAttributeType.typeRegular,
              let size = attributes[.size] as? NSNumber,
              size.int64Value > 0 else { throw ImportError.invalidImage }
    }
    static func importImage(from source: URL, into directory: URL,
                            copy: (URL, URL) throws -> Void = { try FileManager.default.copyItem(at: $0, to: $1) }) throws -> String {
        try validate(source)
        let fm = FileManager.default
        try fm.createDirectory(at: directory, withIntermediateDirectories: true)
        var destination = try imageURL(named: source.lastPathComponent, in: directory)
        if fm.fileExists(atPath: destination.path) {
            let stem = source.deletingPathExtension().lastPathComponent
            destination = directory.appendingPathComponent("\(stem)-\(UUID().uuidString).\(source.pathExtension)")
        }
        let staging = directory.appendingPathComponent(".\(UUID().uuidString).import")
        defer { try? fm.removeItem(at: staging) }
        try copy(source, staging)
        try fm.moveItem(at: staging, to: destination)
        return destination.lastPathComponent
    }
}

enum LintelSizing {
    static func cpus(_ requested: Int, available: Int) -> Int { min(max(requested, 1), min(max(available, 1), 8)) }
    /// Advanced mode removes the conservative app cap, not OS memory limits.
    /// Keep a finite, physical-memory-bounded ceiling and half-GiB increments.
    static func ramCeilingGB(physicalGB: Double, advanced: Bool = false) -> Double {
        let physical = physicalGB.isFinite ? min(max(physicalGB, 1), 64) : 1
        let ceiling = advanced ? physical : min(physical * 0.6, 8)
        return max((ceiling * 2).rounded(.down) / 2, 1)
    }
    static func ramGB(_ requested: Double, physicalGB: Double, advanced: Bool = false) -> Double {
        let ceiling = ramCeilingGB(physicalGB: physicalGB, advanced: advanced)
        let finite = requested.isFinite ? min(max(requested, 1), ceiling) : 1
        return (finite * 2).rounded(.down) / 2
    }
}

/// Convenience opt-in only: this public, in-app code is not authentication.
enum LintelRAMAccess {
    static let unlockCode = "LINTEL-RAM"
    static func accepts(_ code: String) -> Bool {
        code.trimmingCharacters(in: .whitespacesAndNewlines).uppercased() == unlockCode
    }
}
