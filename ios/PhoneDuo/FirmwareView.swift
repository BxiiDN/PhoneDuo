import PhoneDuoKit
import SwiftUI
import UniformTypeIdentifiers

/// The firmware installer, and below it the versions kept on this device.
struct FirmwareView: View {
    @ObservedObject private var library = Library.shared
    @State private var importing = false

    var body: some View {
        NavigationStack {
            Page("Firmware") {
                FeatureNote("firmware-installer")
                if let name = library.installing { installing(name).padding(.top, 8) }
                if let problem = library.problem {
                    Trouble(text: problem).padding(.top, 10)
                    Button("Dismiss") { library.problem = nil }.font(.system(size: 14)).padding(.horizontal, 18).padding(.top, 6)
                }

                DeskHeading("Install from Apple")
                VStack(spacing: 10) { ForEach(Firmware.all) { FirmwareCard(item: $0) } }
                Button { importing = true } label: {
                    Row("Choose an IPSW from Files", detail: "It is read where it is. Only iPhone firmware is taken.", symbol: "folder")
                }
                .buttonStyle(.plain).deskCard().padding(.top, 10).disabled(library.installing != nil)

                DeskHeading("On this device")
                if library.versions.isEmpty { Note("No firmware yet.") } else {
                    Rows {
                        ForEach(library.versions) { v in
                            LinkRow(title: "iOS \(v.report.version)", detail: "\(v.id) · \(ByteText.string(v.bytes)) · \(v.summary)", symbol: v.ready ? "checkmark.seal" : "doc.text.magnifyingglass") {
                                VersionView(build: v.id)
                            }
                        }
                    }
                }
                Note("Apple's files are fetched from Apple's servers and kept exactly as they are. None come with this app.")
            }
        }
        .fileImporter(isPresented: $importing, allowedContentTypes: [UTType(filenameExtension: "ipsw") ?? .data, .zip, .data]) { result in
            switch result {
            case .success(let url): library.install(file: url)
            case .failure(let error): library.problem = error.localizedDescription
            }
        }
    }

    private func installing(_ name: String) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text(name).font(.system(size: 16, weight: .semibold)).foregroundStyle(Desk.text).lineLimit(1)
                Spacer()
                Button("Stop") { library.cancelInstall() }.font(.system(size: 15, weight: .medium))
            }
            DeskBar(fraction: library.progress)
            Text(library.detail).font(.system(size: 13)).foregroundStyle(Desk.dim).monospacedDigit()
        }
        .padding(16).deskCard()
    }
}

private struct FirmwareCard: View {
    let item: Firmware
    @ObservedObject private var library = Library.shared

    var body: some View {
        let have = library.version(item.id)
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline) {
                Text(item.name).font(.system(size: 18, weight: .semibold)).foregroundStyle(Desk.text)
                Spacer()
                Text(item.id).font(.system(size: 13)).foregroundStyle(Desk.dim)
            }
            Text(item.device).font(.system(size: 13)).foregroundStyle(Desk.dim)
            Text(item.note).font(.system(size: 14)).foregroundStyle(Desk.text.opacity(0.85)).fixedSize(horizontal: false, vertical: true)
            HStack {
                Text(item.use == .start ? "Fetches about 231 MB of \(ByteText.string(item.bytes))" : "Fetches the manifest only, a few MB")
                    .font(.system(size: 13)).foregroundStyle(Desk.dim)
                Spacer()
                if have != nil, item.use == .inspectOnly || have?.ready == true {
                    Label("On this device", systemImage: "checkmark").font(.system(size: 14, weight: .medium)).foregroundStyle(Desk.good)
                } else {
                    Button(item.use == .start ? "Install" : "Look into it") { library.install(item) }
                        .font(.system(size: 15, weight: .semibold)).disabled(library.installing != nil)
                }
            }
            .padding(.top, 2)
        }
        .padding(16).deskCard()
    }
}

extension FirmwareStore.Installed {
    var summary: String {
        switch report.verdict {
        case .startsRestoreSystem: return ready ? "Restore system starts" : "Not complete"
        case .notSigned: return "Apple doesn't sign it"
        case .realHardware: return "Can't start here"
        case .notIPhone: return "Not iPhone firmware"
        }
    }
}

/// One version: what it is, whether its files are whole, and removing it.
private struct VersionView: View {
    let build: String
    @ObservedObject private var library = Library.shared
    @ObservedObject private var session = PhoneSession.shared
    @Environment(\.dismiss) private var dismiss
    @State private var checking = false
    @State private var answer: String?
    @State private var confirming = false

    var body: some View {
        Page(library.version(build).map { "iOS \($0.report.version)" } ?? build) {
            if let v = library.version(build) {
                Rows {
                    ValueRow("Build", v.id)
                    ValueRow("Made for", v.report.products.joined(separator: ", "))
                    ValueRow("Boards", v.report.boards.joined(separator: ", "))
                    ValueRow("On this device", ByteText.string(v.bytes))
                }
                .padding(.top, 8)
                DeskHeading(v.summary)
                ForEach(v.report.reasons, id: \.self) { Note($0) }

                let users = library.all.filter { $0.firmware == build }
                if !users.isEmpty { Note("Used by \(users.map(\.name).formatted()).") }

                VStack(spacing: 10) {
                    if v.ready {
                        Button(checking ? "Checking…" : "Check the files") {
                            checking = true
                            Task {
                                answer = await library.verify(build)
                                checking = false
                            }
                        }
                        .buttonStyle(PrimaryButtonStyle(enabled: !checking)).disabled(checking)
                        if let answer { Note(answer) }
                    }
                    Button("Remove this version", role: .destructive) { confirming = true }
                        .font(.system(size: 16, weight: .medium)).foregroundStyle(Desk.bad).padding(.top, 6)
                        .disabled(session.isOn && session.phone?.firmware == build)
                }
                .padding(.top, 20)
                .confirmationDialog("Remove \(build)?", isPresented: $confirming, titleVisibility: .visible) {
                    Button("Remove", role: .destructive) {
                        library.removeFirmware(build)
                        dismiss()
                    }
                } message: { Text(users.isEmpty ? "You can install it again." : "\(users.map(\.name).formatted()) can't start until it is installed again.") }
            } else { Note("This version is no longer on the device.") }
        }
        .navigationBarTitleDisplayMode(.inline)
    }
}
