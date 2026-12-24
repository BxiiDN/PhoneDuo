import AVFAudio
import SwiftUI

@main
struct PhoneDuoApp: App {
    init() {
        // Order matters: HengeLog takes over stderr, so the engine's and the JIT allocator's first lines are kept too.
        HengeLog.start()
        EngineTuning.apply()
        HengeLog.logFootprint("app-launch")
        JITBootstrap.noteLaunchState()
        HengeLog.log("app", "increased memory limit: \(Entitlements.increasedMemory ? "yes" : "no"); extended addressing: \(Entitlements.extendedAddressing ? "yes" : "no"); limit \(Entitlements.memoryLimitAtLaunch >> 20) MB")
        // Without the guard, a brk no debugger answers kills the app instead of failing.
        JITBootstrap.installTrapGuard()
        try? AVAudioSession.sharedInstance().setCategory(.playback, options: [.mixWithOthers])
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .onOpenURL { url in HengeLog.log("app", "opened by \(url.scheme ?? "?")://") } // back from LocalDevVPN
        }
    }
}

struct RootView: View {
    enum Tab: Hashable { case dashboard, firmware, phones, system }

    @ObservedObject private var jit = JITCoordinator.shared
    @Environment(\.scenePhase) private var scenePhase
    @State private var tab = Tab.dashboard
    @AppStorage(DeskAppearance.key) private var appearance = DeskAppearance.system

    var body: some View {
        TabView(selection: $tab) {
            DashboardView(tab: $tab)
                .tabItem { Label("Dashboard", systemImage: "square.split.2x1") }
                .tag(Tab.dashboard)
            FirmwareView()
                .tabItem { Label("Firmware", systemImage: "shippingbox") }
                .tag(Tab.firmware)
            PhonesView()
                .tabItem { Label("iPhones", systemImage: "iphone") }
                .tag(Tab.phones)
            SystemView()
                .tabItem { Label("System", systemImage: "gearshape") }
                .tag(Tab.system)
        }
        .tint(Desk.accentLight)
        .background(WindowStyle(style: appearance.style))
        .sheet(isPresented: $jit.showSetup) { JITSetupFlow() }
        .task(id: scenePhase) {
            guard scenePhase == .active else { return }
            Library.shared.reload()
            jit.enableAtLaunchIfAsked()
            // StikDebug can launch the app before it attaches. A task also runs on the first appearance, when there may
            // be no phase change.
            for _ in 0..<100 {
                guard !Task.isCancelled else { return }
                if JITBootstrap.prewarmed || JITBootstrap.isLive {
                    jit.objectWillChange.send()
                    return
                }
                if JITBootstrap.debuggedFlag || JITBootstrap.canGrantOwnJIT {
                    JITBootstrap.prewarm()
                    jit.objectWillChange.send() // readiness lives outside the observable coordinator
                    return
                }
                do { try await Task.sleep(nanoseconds: 100_000_000) } catch { return }
            }
        }
        .onChange(of: scenePhase) { _, now in
            if now == .background { PhoneSession.shared.appLeft() } else if now == .active { PhoneSession.shared.appReturned() }
        }
        .onChange(of: jit.attachGeneration) { _, _ in JITBootstrap.prewarm() } // the built-in helper attached
    }
}
