import SwiftUI

/// A deliberate opt-in, not authentication or an iOS memory-limit bypass.
struct LintelRAMUnlockView: View {
    let recommendedGB: Double
    let maximumGB: Double
    let onUnlock: () -> Void
    @Environment(\.dismiss) private var dismiss
    @State private var code = ""
    @State private var acceptsRisk = false
    @State private var error: String?

    var body: some View {
        NavigationStack {
            Form {
                Section("Advanced memory") {
                    Text("Unlock higher manual RAM allocations in Lintel. Automatic mode will keep using the recommended amount.")
                    LabeledContent("Recommended maximum", value: amount(recommendedGB))
                    LabeledContent("Unlocked maximum", value: amount(maximumGB))
                    Text("The unlocked maximum is based on physical RAM, not memory available to this app. iOS, graphics and the emulator also need RAM. Selecting too much can make iOS terminate Lintel and lose unsaved guest work.")
                        .foregroundStyle(.orange)
                }
                Section("Secret code") {
                    SecureField("Enter RAM unlock code", text: $code)
                        .textInputAutocapitalization(.characters)
                        .autocorrectionDisabled()
                        .keyboardType(.asciiCapable)
                        .submitLabel(.done)
                        .onSubmit { unlock() }
                    Toggle("I understand the risk of termination and unsaved data loss", isOn: $acceptsRisk)
                    if let error {
                        Text(error).foregroundStyle(.red).accessibilityLabel("Error: \(error)")
                    }
                    Button("Unlock higher RAM") { unlock() }
                        .disabled(!acceptsRisk || code.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
                }
                Section {
                    Text("This code only changes Lintel settings. It does not add physical memory, change signing entitlements, or bypass iOS memory limits. You can restore the recommended limit from Memory settings.")
                        .font(.footnote)
                }
            }
            .onDisappear { code = ""; acceptsRisk = false }
            .navigationTitle("RAM unlock")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") { code = ""; dismiss() }
                }
            }
        }
    }

    private func amount(_ value: Double) -> String { String(format: "%.1f GiB", value) }
    private func unlock() {
        guard acceptsRisk else { return }
        guard LintelRAMAccess.accepts(code) else {
            error = "Incorrect RAM unlock code."
            return
        }
        code = ""
        onUnlock()
        dismiss()
    }
}
