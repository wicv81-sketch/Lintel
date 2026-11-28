import Foundation
import Combine
import WebKit

@MainActor final class LintelMicrosoftDownload: NSObject, ObservableObject, WKNavigationDelegate, WKDownloadDelegate {
    @Published var status = "Choose the ARM64 edition and language on Microsoft's page."
    @Published var errorMessage: String?
    @Published var receiving = false
    @Published var checking = false
    @Published var importedName: String?
    private var current: WKDownload?
    private var folder: URL?
    private var destination: URL?
    private var suggestedName = "Windows11-ARM64.iso"
    private var expectedBytes: Int64 = -1
    private let directory: URL
    private let validate: (URL) throws -> String
    var isBusy: Bool { receiving || checking }

    init(directory: URL, validate: @escaping (URL) throws -> String) {
        self.directory = directory
        self.validate = validate
        super.init()
    }
    func cancel() {
        guard !checking else { return }
        let old = current, path = folder
        current = nil; folder = nil; destination = nil; receiving = false
        status = "Download cancelled; no ISO was attached."
        old?.cancel { _ in if let path { try? FileManager.default.removeItem(at: path) } }
        if old == nil, let path { try? FileManager.default.removeItem(at: path) }
    }
    func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction,
                 decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
        guard !isBusy else { decisionHandler(.cancel); return }
        if action.targetFrame?.isMainFrame == false { decisionHandler(.allow); return }
        guard let url = action.request.url, LintelMicrosoftMedia.allowsPage(url) else {
            errorMessage = "This flow stays on Microsoft's HTTPS site. Use Choose image for media downloaded separately."
            decisionHandler(.cancel); return
        }
        if action.shouldPerformDownload {
            decisionHandler(LintelMicrosoftMedia.allowsDownloadHost(url) ? .download : .cancel)
        } else if action.targetFrame == nil {
            decisionHandler(.cancel); webView.load(action.request)
        } else { decisionHandler(.allow) }
    }
    func webView(_ webView: WKWebView, decidePolicyFor response: WKNavigationResponse,
                 decisionHandler: @escaping (WKNavigationResponsePolicy) -> Void) {
        guard response.isForMainFrame else { decisionHandler(.allow); return }
        guard let url = response.response.url, LintelMicrosoftMedia.allowsPage(url) else { decisionHandler(.cancel); return }
        if LintelMicrosoftMedia.isISO(url) || !response.canShowMIMEType {
            decisionHandler(!isBusy && LintelMicrosoftMedia.allowsDownloadHost(url) ? .download : .cancel)
        } else { decisionHandler(.allow) }
    }
    func webView(_ webView: WKWebView, navigationAction: WKNavigationAction, didBecome download: WKDownload) { accept(download) }
    func webView(_ webView: WKWebView, navigationResponse: WKNavigationResponse, didBecome download: WKDownload) { accept(download) }
    private func accept(_ download: WKDownload) {
        guard !isBusy else { download.cancel(nil); return }
        current = download; download.delegate = self; receiving = true; errorMessage = nil
        status = "Downloading from Microsoft. Keep Lintel open; a Windows ISO is several gigabytes."
    }
    func download(_ download: WKDownload, willPerformHTTPRedirection response: HTTPURLResponse,
                  newRequest request: URLRequest, decisionHandler: @escaping (WKDownload.RedirectPolicy) -> Void) {
        let allowed = request.url.map(LintelMicrosoftMedia.allowsDownloadHost) ?? false
        if !allowed { errorMessage = LintelMicrosoftMedia.Failure.untrustedSource.localizedDescription }
        decisionHandler(allowed ? .allow : .cancel)
    }
    func download(_ download: WKDownload, decideDestinationUsing response: URLResponse, suggestedFilename: String,
                  completionHandler: @escaping (URL?) -> Void) {
        guard current === download else { completionHandler(nil); return }
        do {
            guard let url = response.url, LintelMicrosoftMedia.allowsDownloadHost(url) else { throw LintelMicrosoftMedia.Failure.untrustedSource }
            guard let http = response as? HTTPURLResponse, http.statusCode == 200,
                  LintelMicrosoftMedia.isISO(url) || (suggestedFilename as NSString).pathExtension.lowercased() == "iso",
                  !(response.mimeType?.lowercased().hasPrefix("text/") ?? false),
                  response.expectedContentLength != 0, response.expectedContentLength <= 32 * 1_073_741_824
            else { throw LintelMicrosoftMedia.Failure.invalidResponse }
            try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
            try LintelMicrosoftMedia.checkStorage(in: directory, expected: response.expectedContentLength)
            let temporary = directory.appendingPathComponent(".windows-download-\(UUID().uuidString)", isDirectory: true)
            try FileManager.default.createDirectory(at: temporary, withIntermediateDirectories: false)
            folder = temporary
            destination = temporary.appendingPathComponent("Windows11-ARM64.iso")
            suggestedName = LintelMicrosoftMedia.filename(suggestedFilename)
            expectedBytes = response.expectedContentLength
            completionHandler(destination)
        } catch {
            errorMessage = error.localizedDescription; receiving = false; current = nil
            status = "No ISO was attached."
            completionHandler(nil)
            if let folder { try? FileManager.default.removeItem(at: folder) }
            folder = nil; destination = nil
        }
    }
    func downloadDidFinish(_ download: WKDownload) {
        guard current === download, let source = destination, let stagingFolder = folder else { return }
        current = nil; receiving = false; checking = true
        status = "Checking the completed file and attaching it without a second ISO copy…"
        let target = directory, name = suggestedName, expected = expectedBytes, validator = validate
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            defer { try? FileManager.default.removeItem(at: stagingFolder) }
            let result = Result { () throws -> (String, String) in
                var note = ""
                let saved = try LintelMicrosoftMedia.finish(staging: source, suggested: name, expected: expected, directory: target) {
                    note = try validator($0)
                }
                return (saved, note)
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.checking = false; self.folder = nil; self.destination = nil
                switch result {
                case .success(let value): self.status = value.1; self.importedName = value.0
                case .failure(let error): self.status = "File checks failed; no ISO was attached."; self.errorMessage = error.localizedDescription
                }
            }
        }
    }
    func download(_ download: WKDownload, didFailWithError error: Error, resumeData: Data?) {
        guard current === download else { return }
        let oldFolder = folder
        current = nil; receiving = false; folder = nil; destination = nil
        if let oldFolder { try? FileManager.default.removeItem(at: oldFolder) }
        status = "Download stopped; no ISO was attached."
        errorMessage = "Download failed: \(error.localizedDescription) Generate a fresh Microsoft link and try again."
    }
    func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!, withError error: Error) {
        if (error as NSError).code != NSURLErrorCancelled { errorMessage = error.localizedDescription }
    }
}
