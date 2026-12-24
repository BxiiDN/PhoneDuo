import Metal
import PhoneDuoKit
import SwiftUI

/// Everything that isn't about one iPhone.
struct SystemView: View {
    @AppStorage(DeskAppearance.key) private var appearance = DeskAppearance.system

    var body: some View {
        NavigationStack {
            Page("System") {
                Rows {
                    LinkRow(title: "Storage", detail: "Disks and firmware on this device", symbol: "internaldrive") { StorageView() }
                    LinkRow(title: "Performance", detail: "The code cache and the engine", symbol: "speedometer") { PerformanceView() }
                    LinkRow(title: "GPU", detail: "The guest's display and Metal", symbol: "display") { GPUView() }
                    LinkRow(title: "JIT", detail: JITBootstrap.ready ? "On" : "Off", symbol: "bolt") { JITView() }
                    LinkRow(title: "Logs", detail: "The engine's, and the guest kernel's", symbol: "text.alignleft") { LogsView(source: .engine) }
                }
                .padding(.top, 8)
                DeskHeading("About")
                Rows {
                    LinkRow(title: "Feature status", detail: "What works and what doesn't", symbol: "checklist") { StatusView() }
                    LinkRow(title: "About and licences", detail: nil, symbol: "info.circle") { AboutView() }
                    Row("Appearance", symbol: "circle.lefthalf.filled") {
                        Picker("Appearance", selection: $appearance) { ForEach(DeskAppearance.allCases) { Text($0.title).tag($0) } }.labelsHidden()
                    }
                }
            }
        }
    }
}

// MARK: Storage

struct StorageView: View {
    @ObservedObject private var library = Library.shared
    @ObservedObject private var session = PhoneSession.shared
    @State private var erasing: VirtualPhone?

    var body: some View {
        Page("Storage") {
            FeatureNote("storage")
            Rows {
                ValueRow("Virtual iPhones", ByteText.string(library.used.values.reduce(0, +)))
                ValueRow("Firmware", ByteText.string(library.versions.reduce(0) { $0 + $1.bytes }))
                ValueRow("Free on this device", ByteText.string(library.free))
            }
            .padding(.top, 8)
            DeskHeading("Disks")
            if library.all.isEmpty { Note("No virtual iPhones yet.") }
            VStack(spacing: 10) {
                ForEach(library.all) { p in
                    let on = session.isCurrent(p), used = library.used[p.id] ?? 0
                    VStack(alignment: .leading, spacing: 10) {
                        HStack {
                            Text(p.name).font(.system(size: 17, weight: .semibold)).foregroundStyle(Desk.text)
                            Spacer()
                            Text("\(p.diskGB) GB").foregroundStyle(Desk.dim).font(.system(size: 15))
                        }
                        DeskBar(fraction: Double(used) / Double(Int64(p.diskGB) << 30))
                        Text("\(ByteText.string(used)) taken up here").font(.system(size: 13)).foregroundStyle(Desk.dim)
                        HStack {
                            Menu("Make bigger") {
                                ForEach(VirtualPhone.diskChoices.filter { $0 > p.diskGB }, id: \.self) { gb in Button("\(gb) GB") { library.grow(p, toGB: gb) } }
                            }
                            .disabled(on || p.diskGB >= (VirtualPhone.diskChoices.last ?? 0))
                            Spacer()
                            Button("Erase", role: .destructive) { erasing = p }.disabled(on)
                        }
                        .font(.system(size: 15, weight: .medium))
                    }
                    .padding(16).deskCard()
                }
            }
            Note("A disk only takes up what is written to it. While an iPhone is on, its disk can't be changed.")
        }
        .confirmationDialog("Erase \(erasing?.name ?? "")'s disk?", isPresented: Binding(get: { erasing != nil }, set: { if !$0 { erasing = nil } }), titleVisibility: .visible) {
            Button("Erase", role: .destructive) { if let p = erasing { library.erase(p) } }
        } message: { Text("Everything on it is gone for good. Its identity and settings stay.") }
        .onAppear { library.reload() }
        .refreshable { library.reload() }
    }
}

// MARK: Performance

struct PerformanceView: View {
    @AppStorage(JITBootstrap.codeCacheKey) private var cache = 0
    @AppStorage(EngineTuning.superblocksKey) private var superblocks = false
    @AppStorage(EngineTuning.wfiSpinKey) private var spin = false
    @AppStorage(EngineTuning.fastFlushKey) private var fastFlush = true
    @ObservedObject private var session = PhoneSession.shared

    var body: some View {
        Page("Performance") {
            FeatureNote("performance")
            if session.isOn {
                DeskHeading("Now")
                Rows {
                    ValueRow("Processors on", "\(session.figures.cpusOn)")
                    ValueRow("Code blocks entered", "\(Int(session.figures.blocksPerSecond).formatted()) a second")
                    ValueRow("Memory left for this app", ByteText.string(UInt64(henge_available_memory())))
                }
            }
            DeskHeading("Translated code")
            Rows {
                Row("Code cache", detail: "Room for translated guest code. Takes effect the next time the app opens.") {
                    Picker("Code cache", selection: $cache) {
                        Text("Default, \(JITBootstrap.defaultCodeCacheMB) MB").tag(0)
                        ForEach([512, 1024, 1536], id: \.self) { Text("\($0) MB").tag($0) }
                    }
                    .labelsHidden()
                }
                Row("Bigger blocks", detail: "Follow the usual way through a branch into one block. Experimental.") { Toggle("Bigger blocks", isOn: $superblocks).labelsHidden() }
            }
            DeskHeading("Waiting and writing")
            Rows {
                Row("Watch briefly before sleeping", detail: "Idle processors answer sooner and use more power.") { Toggle("Watch briefly before sleeping", isOn: $spin).labelsHidden() }
                Row("Fast disk writes", detail: "Keeps writes in order without waiting for each to reach the storage.") { Toggle("Fast disk writes", isOn: $fastFlush).labelsHidden() }
            }
            Note("These take effect the next time an iPhone starts. Memory and processors are set for each iPhone.")
        }
        .navigationBarTitleDisplayMode(.inline)
    }
}

// MARK: GPU

struct GPUView: View {
    @AppStorage(GPUSettings.modeKey) private var mode = GPUSettings.modes[0].id
    @AppStorage(EngineTuning.refreshKey) private var refresh = 60
    @AppStorage(GPUSettings.colorsKey) private var colors = true
    @AppStorage(GPUSettings.brightnessKey) private var brightness = 1.0
    @ObservedObject private var session = PhoneSession.shared
    private let device = MTLCreateSystemDefaultDevice()

    var body: some View {
        Page("GPU") {
            FeatureNote("gpu")
            Rows {
                ValueRow("This device's GPU", device?.name ?? "None")
                ValueRow("Guest's GPU", "Apple paravirtual")
                ValueRow("Frames drawn", session.isOn ? "\(session.figures.frames)" : "Off")
            }
            .padding(.top, 8)
            DeskHeading("The guest's display")
            Rows {
                Row("Size", detail: "Offered to the guest when it starts") {
                    Picker("Size", selection: $mode) { ForEach(GPUSettings.modes) { Text($0.title).tag($0.id) } }.labelsHidden()
                }
                Row("Refresh rate", detail: "Every frame is work for the emulator") {
                    Picker("Refresh rate", selection: $refresh) { ForEach([30, 60, 120], id: \.self) { Text("\($0) Hz").tag($0) } }.labelsHidden()
                }
            }
            Note("Takes effect the next time an iPhone starts.")
            DeskHeading("How it is shown")
            Rows {
                Row("Match colours", detail: "Show the guest's colours as sRGB") { Toggle("Match colours", isOn: $colors).labelsHidden() }
                Row("Brightness") { Slider(value: $brightness, in: 0.4...1).frame(width: 150).accessibilityLabel("Brightness") }
            }
        }
        .navigationBarTitleDisplayMode(.inline)
    }
}

// MARK: JIT

struct JITView: View {
    @ObservedObject private var jit = JITCoordinator.shared
    @AppStorage(JITCoordinator.autoEnableKey) private var atLaunch = false
    @AppStorage(JITCoordinator.trollStoreAutoKey) private var trollStoreAuto = true

    var body: some View {
        Page("JIT") {
            FeatureNote("jit")
            Rows {
                ValueRow("JIT", JITBootstrap.ready ? "On" : "Off")
                ValueRow("Code cache", JITBootstrap.isLive ? "\(JITBootstrap.jitBytes >> 20) MB" : "Not set up")
                ValueRow("Debugger attached", JITBootstrap.isDebuggerAttached ? "Yes" : "No")
                ValueRow("Needs a debugger's help (TXM)", JITBootstrap.deviceEnforcesTXM ? "Yes" : "No")
            }
            .padding(.top, 8)
            if let status = jit.status { Note(status) }
            if let error = jit.error ?? JITBootstrap.lastFailure, !JITBootstrap.ready { Trouble(text: error).padding(.top, 10) }
            VStack(spacing: 10) {
                if !JITBootstrap.ready {
                    Button(jit.busy ? "Turning on…" : "Turn on JIT") { jit.enable() }.buttonStyle(DeskButtonStyle(enabled: !jit.busy)).disabled(jit.busy)
                }
                Button("Set up JIT") { jit.showSetup = true }.buttonStyle(PrimaryButtonStyle())
            }
            .padding(.top, 16)
            DeskHeading("How")
            Rows {
                Row("Method", detail: jit.method == .automatic ? jit.automaticDescription : nil) {
                    Picker("Method", selection: $jit.method) { ForEach(JITMethod.allCases) { Text($0.title).tag($0) } }.labelsHidden()
                }
                Row("Turn on when the app opens", detail: "With the built-in helper, once it is paired") { Toggle("Turn on when the app opens", isOn: $atLaunch).labelsHidden() }
                if JITBootstrap.isInstalledWithTrollStore {
                    Row("Ask TrollStore when the app opens") { Toggle("Ask TrollStore when the app opens", isOn: $trollStoreAuto).labelsHidden() }
                }
            }
            Note("iOS lets an app run code it wrote only while a debugger allows it. Without JIT nothing can start.")
        }
        .navigationBarTitleDisplayMode(.inline)
    }
}

// MARK: Logs

struct LogsView: View {
    enum Source: Hashable { case engine, kernel }
    @State var source: Source
    @ObservedObject private var session = PhoneSession.shared
    @ObservedObject private var library = Library.shared
    @State private var engine: [String] = []
    @State private var search = ""

    /// The kernel's log now, or what was kept of the last run.
    private var kernel: (title: String, text: String) {
        if !session.kernelLog.isEmpty { return ("\(session.phone?.name ?? "iPhone"), \(session.isOn ? "now" : "last run")", session.kernelLog) }
        let last = library.all.filter { $0.lastStarted != nil }.max { $0.lastStarted! < $1.lastStarted! }
        guard let last, let text = try? String(contentsOf: library.phones.kernelLog(last), encoding: .utf8) else { return ("", "") }
        return ("\(last.name), last run", text)
    }
    private var lines: [String] {
        let all = source == .engine ? engine : kernel.text.split(separator: "\n").map(String.init)
        return search.isEmpty ? all : all.filter { $0.localizedCaseInsensitiveContains(search) }
    }

    var body: some View {
        let shown = lines
        VStack(spacing: 0) {
            Picker("Log", selection: $source) {
                Text("Engine").tag(Source.engine)
                Text("iOS kernel").tag(Source.kernel)
            }
            .pickerStyle(.segmented).padding(.horizontal, 16).padding(.vertical, 8)
            if source == .kernel, !kernel.title.isEmpty { Note(kernel.title).padding(.bottom, 6) }
            if shown.isEmpty {
                ContentUnavailableView(search.isEmpty ? "Nothing here yet" : "No line has “\(search)”", systemImage: "text.alignleft",
                                       description: Text(source == .kernel && search.isEmpty ? "The kernel's log appears once iOS's kernel runs. It holds the last 16 KB." : ""))
            } else {
                ScrollView {
                    LazyVStack(alignment: .leading, spacing: 3) {
                        ForEach(Array(shown.enumerated()), id: \.offset) { _, line in
                            Text(line).font(.system(size: 11, design: .monospaced)).foregroundStyle(Desk.text).textSelection(.enabled)
                                .frame(maxWidth: .infinity, alignment: .leading)
                        }
                    }
                    .padding(.horizontal, 14).padding(.bottom, 20)
                }
                .defaultScrollAnchor(.bottom)
            }
        }
        .background(Desk.page.ignoresSafeArea())
        .navigationTitle("Logs").navigationBarTitleDisplayMode(.inline)
        .searchable(text: $search)
        .toolbar { ShareLink(item: shown.joined(separator: "\n"), preview: SharePreview(source == .engine ? "Engine log" : "iOS kernel log")).disabled(shown.isEmpty) }
        .task {
            while !Task.isCancelled {
                engine = HengeLog.recentLines(1500)
                try? await Task.sleep(nanoseconds: 1_000_000_000)
            }
        }
    }
}

// MARK: Status and about

struct StatusView: View {
    private var areas: [String] { Feature.all.map(\.area).reduce(into: []) { if !$0.contains($1) { $0.append($1) } } }

    var body: some View {
        Page("Feature status") {
            ForEach(areas, id: \.self) { area in
                DeskHeading(area)
                Rows {
                    ForEach(Feature.all.filter { $0.area == area }) { f in Row(f.name, detail: f.evidence) { StatusBadge(status: f.status) } }
                }
            }
            Note("Tested means automated tests or a real run showed it, where the note says. Implemented means it is written and compiles, and hasn't been run where it is meant to run.")
        }
        .navigationBarTitleDisplayMode(.inline)
    }
}

struct AboutView: View {
    private let info = Bundle.main.infoDictionary ?? [:]
    private var licences: [URL] { (Bundle.main.urls(forResourcesWithExtension: "txt", subdirectory: nil) ?? []).filter { $0.lastPathComponent.hasPrefix("LICENSE") }.sorted { $0.path < $1.path } }

    var body: some View {
        Page("About") {
            Rows {
                ValueRow("Version", "\(info["CFBundleShortVersionString"] as? String ?? "?") (\(info["CFBundleVersion"] as? String ?? "?"))")
                ValueRow("Commit", info["HengeBuildCommit"] as? String ?? "Unstamped")
            }
            .padding(.top, 8)
            DeskHeading("Unofficial")
            Note("This is an independent, open-source emulator. It isn't made, approved or supported by Apple. iPhone, iPhone Duo and iOS are Apple's trademarks, and iOS is Apple's software: this app contains none of it.")
            DeskHeading("Where it comes from")
            Note("Built on Henge by Leviidev and its contributors, with JIT code from Husk. GPL-2.0-or-later. The combined app also has libslirp, glib, StikJIT, idevice and others, under their own licences.")
            Rows {
                link("This project's source", "https://github.com/BxiiDN/PhoneDuo")
                link("Henge", "https://github.com/Leviidev/Henge")
                link("Husk", "https://github.com/Leviidev/Husk")
            }
            .padding(.top, 12)
            if !licences.isEmpty {
                DeskHeading("Licences")
                Rows {
                    ForEach(licences, id: \.self) { url in
                        LinkRow(title: url.deletingPathExtension().lastPathComponent, detail: nil, symbol: "doc.text") {
                            ScrollView { Text((try? String(contentsOf: url, encoding: .utf8)) ?? "").font(.system(size: 11, design: .monospaced)).padding().textSelection(.enabled) }
                        }
                    }
                }
            }
        }
        .navigationBarTitleDisplayMode(.inline)
    }

    @ViewBuilder private func link(_ title: String, _ address: String) -> some View {
        if let url = URL(string: address) {
            Link(destination: url) { Row(title, symbol: "arrow.up.right.square") }.buttonStyle(.plain)
        }
    }
}
