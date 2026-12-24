import CoreGraphics
import QuartzCore
import SwiftUI

/// What the display is set to. The GPU settings screen changes these.
enum GPUSettings {
    static let modeKey = "gpu.mode", colorsKey = "gpu.matchColors", brightnessKey = "gpu.brightness"

    struct Mode: Identifiable, Hashable {
        let id: String, title: String, width: UInt32, height: UInt32
    }
    /// Sizes the paravirtual GPU offers the guest: a phone's shape, and an unfolded one's. They are not the figures of
    /// a real iPhone Duo's panels.
    static let modes = [
        Mode(id: "phone", title: "Phone, 1170 × 2532", width: 1170, height: 2532),
        Mode(id: "small", title: "Small, 750 × 1334", width: 750, height: 1334),
        Mode(id: "open", title: "Unfolded, 1600 × 1200", width: 1600, height: 1200),
    ]
    static var mode: Mode { modes.first { $0.id == UserDefaults.standard.string(forKey: modeKey) } ?? modes[0] }

    static func apply() {
        henge_vm_set_display(mode.width, mode.height)
        henge_vm_set_display_mm(0, 0)
    }
}

/// The guest's screen: what its GPU draws, and before that the boot framebuffer. Nothing is drawn in their place, so a
/// guest that shows nothing shows black.
struct PhoneScreen: View {
    @State private var image: CGImage?
    @State private var gpuLive = false
    @AppStorage(GPUSettings.colorsKey) private var matchColors = true
    @AppStorage(GPUSettings.brightnessKey) private var brightness = 1.0

    var body: some View {
        ZStack {
            Color.black
            if !gpuLive, let image {
                Image(decorative: image, scale: 1).resizable().interpolation(.medium).aspectRatio(contentMode: .fit)
            }
            GPULayer(matchColors: matchColors, brightness: brightness).allowsHitTesting(false)
        }
        .accessibilityLabel(gpuLive ? "The guest's screen" : "The guest's boot screen")
        .task {
            while !Task.isCancelled {
                gpuLive = henge_vm_gpu_frames() > 0
                image = gpuLive ? nil : await Task.detached(priority: .utility) { Self.snapshot() }.value
                try? await Task.sleep(nanoseconds: 500_000_000)
            }
        }
    }

    nonisolated static func snapshot() -> CGImage? {
        var px: UnsafePointer<UInt8>?
        var w: Int32 = 0, h: Int32 = 0, stride: Int32 = 0
        guard henge_vm_boot_display(&px, &w, &h, &stride) == 0, let px else { return nil }
        defer { henge_vm_free_display(px) }
        let data = Data(bytes: px, count: Int(stride) * Int(h))
        guard let provider = CGDataProvider(data: data as CFData) else { return nil }
        let info = CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipFirst.rawValue | CGBitmapInfo.byteOrder32Little.rawValue)
        return CGImage(width: Int(w), height: Int(h), bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: Int(stride),
                       space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: info, provider: provider, decode: nil,
                       shouldInterpolate: true, intent: .defaultIntent)
    }
}

/// A layer the engine draws the guest's frames into, with the GPU, without the main thread.
private struct GPULayer: UIViewRepresentable {
    let matchColors: Bool
    let brightness: Double

    final class Screen: UIView {
        /// The view whose layer the engine has. Views come and go; the last one shown wins.
        private static weak var owner: Screen?
        override class var layerClass: AnyClass { CAMetalLayer.self }

        override func didMoveToWindow() {
            super.didMoveToWindow()
            if window != nil {
                Self.owner = self
                henge_vm_set_display_layer(Unmanaged.passUnretained(layer).toOpaque())
            } else {
                detach()
            }
        }
        func detach() {
            guard Self.owner === self else { return }
            Self.owner = nil
            henge_vm_set_display_layer(nil)
        }
    }

    func makeUIView(context: Context) -> Screen {
        let view = Screen()
        view.backgroundColor = .clear
        view.isOpaque = false
        view.layer.isOpaque = false
        view.layer.contentsGravity = .resizeAspect
        return view
    }
    func updateUIView(_ view: Screen, context: Context) {
        // The guest's display profile is sRGB, and the presenter writes sRGB values.
        (view.layer as? CAMetalLayer)?.colorspace = matchColors ? CGColorSpace(name: CGColorSpace.sRGB) : nil
        view.alpha = CGFloat(min(max(brightness, 0.4), 1))
    }
    static func dismantleUIView(_ view: Screen, coordinator: ()) { view.detach() }
}
