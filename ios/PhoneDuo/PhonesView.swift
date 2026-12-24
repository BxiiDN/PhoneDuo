import PhoneDuoKit
import SwiftUI

/// The virtual iPhones: making them, and opening one.
struct PhonesView: View {
    @ObservedObject private var library = Library.shared
    @ObservedObject private var session = PhoneSession.shared
    @State private var creating = false

    var body: some View {
        NavigationStack {
            Page("iPhones") {
                FeatureNote("phones")
                if library.all.isEmpty { Note("A virtual iPhone is a disk, an identity and its settings. Make one here once its firmware is installed.") } else {
                    Rows {
                        ForEach(library.all) { p in
                            LinkRow(title: p.name, detail: "\(p.firmware) · \(VirtualPhone.memoryText(p.memoryMB)) memory · \(session.isCurrent(p) ? "On" : "Off")", symbol: "iphone") { PhoneView(id: p.id) }
                        }
                    }
                    .padding(.top, 8)
                }
                Button("New virtual iPhone") { creating = true }
                    .buttonStyle(DeskButtonStyle(enabled: !library.startable.isEmpty)).disabled(library.startable.isEmpty).padding(.top, 18)
                if library.startable.isEmpty { Note("Install firmware that can start first, in Firmware.") }
            }
        }
        .sheet(isPresented: $creating) { NewPhoneView() }
    }
}

private struct NewPhoneView: View {
    @ObservedObject private var library = Library.shared
    @Environment(\.dismiss) private var dismiss
    @State private var name = "iPhone"
    @State private var firmware = ""
    @State private var memory = HostPhone.this.suggestedMemoryMB
    @State private var disk = 32
    @State private var network = true

    var body: some View {
        NavigationStack {
            Form {
                Section("Name") { TextField("Name", text: $name).submitLabel(.done) }
                Section {
                    Picker("Firmware", selection: $firmware) {
                        ForEach(library.startable) { Text("iOS \($0.report.version) (\($0.id))").tag($0.id) }
                    }
                    Picker("Memory", selection: $memory) { ForEach(VirtualPhone.memoryChoices, id: \.self) { Text(VirtualPhone.memoryText($0)).tag($0) } }
                    Picker("Disk", selection: $disk) { ForEach(VirtualPhone.diskChoices, id: \.self) { Text("\($0) GB").tag($0) } }
                    Toggle("Network", isOn: $network)
                } footer: { Text("The disk starts blank and takes up almost no space. Installing iOS onto it isn't possible yet.") }
            }
            .navigationTitle("New virtual iPhone").navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) { Button("Cancel") { dismiss() } }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Make") {
                        let title = name.trimmingCharacters(in: .whitespaces)
                        if library.create(VirtualPhone(name: title, firmware: firmware, memoryMB: memory, diskGB: disk, network: network)) { dismiss() }
                    }
                    .disabled(name.trimmingCharacters(in: .whitespaces).isEmpty || firmware.isEmpty)
                }
            }
        }
        .onAppear { firmware = library.startable.last?.id ?? "" }
    }
}

/// One virtual iPhone: boot and shutdown, what it does now, its settings.
struct PhoneView: View {
    let id: UUID
    @ObservedObject private var library = Library.shared
    @ObservedObject private var session = PhoneSession.shared
    @Environment(\.dismiss) private var dismiss
    @State private var renaming = false
    @State private var name = ""
    @State private var confirming = false

    var body: some View {
        if let p = library.all.first(where: { $0.id == id }) {
            let on = session.isCurrent(p)
            Page(p.name) {
                FeatureNote("power")
                if on {
                    PhoneScreen().aspectRatio(CGFloat(GPUSettings.mode.width) / CGFloat(GPUSettings.mode.height), contentMode: .fit)
                        .frame(maxHeight: 340).clipShape(RoundedRectangle(cornerRadius: 18, style: .continuous)).frame(maxWidth: .infinity).padding(.vertical, 10)
                }
                PowerButtons(phone: p).padding(.top, 8)
                if session.phone?.id == p.id {
                    if let problem = session.problem { Trouble(text: problem).padding(.top, 12) }
                    if !on, let ending = session.ending { Note(ending) }
                }
                if on { running }

                DeskHeading("Settings")
                Rows {
                    choice("Memory", p.memoryMB, VirtualPhone.memoryChoices, on) { VirtualPhone.memoryText($0) } set: { v in change(p) { $0.memoryMB = v } }
                    choice("Processors", p.cpus, VirtualPhone.cpuChoices, on) { "\($0)" } set: { v in change(p) { $0.cpus = v } }
                    Row("Network", detail: "Through this iPhone's own connection") {
                        Toggle("Network", isOn: Binding(get: { p.network }, set: { v in change(p) { $0.network = v } })).labelsHidden().disabled(on)
                    }
                    if library.startable.contains(where: { $0.id == p.firmware }) || !library.startable.isEmpty {
                        choice("Firmware", p.firmware, Array(Set(library.startable.map(\.id) + [p.firmware])).sorted(), on) { $0 } set: { v in change(p) { $0.firmware = v } }
                    }
                }
                if p.cpus > 1 { Note("More than one processor is experimental.") }

                DeskHeading("About it")
                Rows {
                    ValueRow("Identity (ECID)", String(format: "%016llX", p.ecid))
                    ValueRow("Disk", "\(p.diskGB) GB, \(ByteText.string(library.used[p.id] ?? 0)) used here")
                    ValueRow("Furthest it got", p.furthest?.title ?? "Not started yet")
                    if let last = p.lastStarted { ValueRow("Last started", last.formatted(date: .abbreviated, time: .shortened)) }
                }
                Button("Delete this iPhone", role: .destructive) { confirming = true }
                    .font(.system(size: 16, weight: .medium)).foregroundStyle(on ? Desk.dim : Desk.bad).disabled(on)
                    .frame(maxWidth: .infinity).padding(.top, 24)
            }
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { Button("Rename") { (name, renaming) = (p.name, true) } }
            .alert("Rename", isPresented: $renaming) {
                TextField("Name", text: $name)
                Button("Cancel", role: .cancel) {}
                Button("Rename") {
                    let title = name.trimmingCharacters(in: .whitespaces)
                    if !title.isEmpty { change(p) { $0.name = title } }
                }
            }
            .confirmationDialog("Delete \(p.name)?", isPresented: $confirming, titleVisibility: .visible) {
                Button("Delete", role: .destructive) {
                    library.delete(p)
                    dismiss()
                }
            } message: { Text("Its disk and identity are gone for good.") }
        } else { Note("This iPhone was deleted.") }
    }

    private var running: some View {
        VStack(spacing: 0) {
            DeskHeading("Now")
            Rows {
                ValueRow("Doing", session.step.isEmpty ? session.furthest?.title ?? "Starting" : session.step)
                ValueRow("Processors on", "\(session.figures.cpusOn)")
                ValueRow("Code blocks entered", "\(Int(session.figures.blocksPerSecond).formatted()) a second")
                ValueRow("Frames from its GPU", "\(session.figures.frames)")
                ValueRow("Network frames", "\(session.figures.sent) out, \(session.figures.received) in")
                LinkRow(title: "Its kernel's log", detail: nil, symbol: "text.alignleft") { LogsView(source: .kernel) }
            }
        }
    }

    private func change(_ p: VirtualPhone, _ edit: (inout VirtualPhone) -> Void) {
        var q = p
        edit(&q)
        library.save(q)
    }

    private func choice<T: Hashable>(_ title: String, _ value: T, _ options: [T], _ disabled: Bool, label: @escaping (T) -> String, set: @escaping (T) -> Void) -> some View {
        Row(title) {
            Picker(title, selection: Binding(get: { value }, set: set)) { ForEach(options, id: \.self) { Text(label($0)).tag($0) } }
                .labelsHidden().disabled(disabled)
        }
    }
}
