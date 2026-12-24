import PhoneDuoKit
import SwiftUI

/// The first screen: the iPhone that is on, or the one to start next.
struct DashboardView: View {
    @Binding var tab: RootView.Tab
    @ObservedObject private var library = Library.shared
    @ObservedObject private var session = PhoneSession.shared
    @ObservedObject private var jit = JITCoordinator.shared

    /// The one that is on, or was last started.
    private var phone: VirtualPhone? {
        if session.isOn, let on = session.phone { return on }
        return library.all.max { ($0.lastStarted ?? $0.created) < ($1.lastStarted ?? $1.created) }
    }

    var body: some View {
        NavigationStack {
            Page("iPhone Duo") {
                hero.padding(.top, 6)
                if let phone {
                    PowerButtons(phone: phone).padding(.top, 14)
                    if session.phone?.id == phone.id, let problem = session.problem { Trouble(text: problem).padding(.top, 12) }
                } else {
                    firstSteps.padding(.top, 14)
                }

                DeskHeading("This device")
                Rows {
                    Row(HostPhone.this.name, detail: hostDetail, symbol: "iphone") { EmptyView() }
                    Button { jit.showSetup = !JITBootstrap.ready } label: {
                        Row("JIT", detail: jit.status ?? jit.error, symbol: "bolt") {
                            Text(JITBootstrap.ready ? "On" : "Off").foregroundStyle(JITBootstrap.ready ? Desk.good : Desk.warn).font(.system(size: 15, weight: .semibold))
                        }
                    }
                    .buttonStyle(.plain)
                    ValueRow("Firmware versions", "\(library.versions.count)")
                    ValueRow("Virtual iPhones", "\(library.all.count)")
                    ValueRow("Free space", ByteText.string(library.free))
                }

                DeskHeading("What to expect")
                Note("The firmware that starts today is Apple's iOS 26.1 restore system for its own virtual iPhone. It has no Home Screen, and its display stays black: the kernel's log is where you see it run. The real iPhone Duo's firmware can be looked into but can't start.")
                NavigationLink { StatusView() } label: {
                    Text("See the status of every feature").font(.system(size: 15, weight: .semibold))
                }
                .padding(.horizontal, 18).padding(.top, 10)
            }
        }
    }

    private var hero: some View {
        DuoFrame {
            if let phone, session.isCurrent(phone) { PhoneScreen() } else {
                Image(systemName: "iphone").font(.system(size: 40, weight: .light)).foregroundStyle(.white.opacity(0.35))
            }
        } right: {
            VStack(alignment: .leading, spacing: 6) {
                Text(phone?.name ?? "No iPhone yet").font(.system(size: 19, weight: .semibold)).foregroundStyle(.white).lineLimit(2)
                Text(line).font(.system(size: 13)).foregroundStyle(.white.opacity(0.65))
                Spacer(minLength: 0)
                if let phone, session.isCurrent(phone) {
                    ForEach(Milestone.allCases, id: \.self) { m in
                        let done = session.furthest.map { m <= $0 } ?? false
                        Label(m.title, systemImage: done ? "checkmark.circle.fill" : "circle").font(.system(size: 12))
                            .foregroundStyle(done ? Color(red: 0.35, green: 0.85, blue: 0.6) : .white.opacity(0.35))
                    }
                } else if let f = phone?.furthest {
                    Text("Furthest so far").font(.system(size: 12)).foregroundStyle(.white.opacity(0.5))
                    Text(f.title).font(.system(size: 14, weight: .medium)).foregroundStyle(.white)
                }
            }
            .padding(14).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        }
        .frame(height: 290)
        .environment(\.colorScheme, .dark)
    }

    private var hostDetail: String {
        let host = HostPhone.this
        if host.tooOld { return "Too old for the engine. It needs an iPhone 12 or later." }
        let system = "iOS \(UIDevice.current.systemVersion)"
        return host.isTarget ? "\(system). One of the iPhones this app is made for." : system
    }

    private var line: String {
        guard let phone else { return "Install firmware, then make one." }
        guard session.isCurrent(phone) else { return session.phone?.id == phone.id ? session.ending ?? "Off" : "Off" }
        switch session.power {
        case .paused: return "Paused"
        case .stopping: return "Turning off…"
        default: return session.step.isEmpty ? "Running" : session.step
        }
    }

    private var firstSteps: some View {
        VStack(spacing: 10) {
            if library.startable.isEmpty {
                Button("Install firmware") { tab = .firmware }.buttonStyle(DeskButtonStyle())
            } else {
                Button("Make a virtual iPhone") { tab = .phones }.buttonStyle(DeskButtonStyle())
            }
        }
    }
}

/// Start, pause and turn off, wherever a phone is shown.
struct PowerButtons: View {
    let phone: VirtualPhone
    @ObservedObject private var session = PhoneSession.shared
    @ObservedObject private var library = Library.shared
    @ObservedObject private var jit = JITCoordinator.shared
    @State private var confirming = false

    var body: some View {
        if session.isCurrent(phone) {
            HStack(spacing: 10) {
                Button(session.power == .paused ? "Resume" : "Pause") { session.power == .paused ? session.resume() : session.pause() }
                    .buttonStyle(PrimaryButtonStyle(enabled: session.power == .paused || (session.power == .running && session.step.isEmpty)))
                    .disabled(!(session.power == .paused || (session.power == .running && session.step.isEmpty)))
                Button("Turn off") { confirming = true }
                    .buttonStyle(PrimaryButtonStyle(enabled: session.power == .running || session.power == .paused))
                    .disabled(session.power != .running && session.power != .paused)
            }
            .confirmationDialog("Turn off \(phone.name)?", isPresented: $confirming, titleVisibility: .visible) {
                Button("Turn off", role: .destructive) { session.stop() }
            } message: { Text("This is like pulling the plug: the guest isn't asked to shut down first.") }
        } else {
            let why = session.obstacle(phone)
            let needsJIT = why == "JIT is off."
            Button(needsJIT ? "Turn on JIT" : "Start") { needsJIT ? jit.enable() : session.start(phone) }
                .buttonStyle(DeskButtonStyle(enabled: why == nil || needsJIT))
                .disabled(why != nil && !needsJIT)
            if let why, !needsJIT { Note(why) }
        }
    }
}
