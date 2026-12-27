import CoreGraphics
import CoreImage
import Darwin
import Foundation
import Observation
import MetalKit
import SwiftUI
import UIKit

// iPhone displays have substantially more physical pixels than a terminal
// window.  Keep the automatic grid legible instead of packing thousands of
// tiny glyphs into the Metal surface; users can still select a smaller value
// explicitly in Settings.
private let iosAutomaticRenderFontSize: Double = 112.0
private let iosMaximumRenderFontSize: Double = 160.0

private func iosComputeAutoFontSize(pixelWidth: Int, pixelHeight: Int) -> Double {
    // Guarantee at least the shared minimum media grid (64x28) in both
    // portrait and landscape so phone screens never fall into "Terminal too
    // small" while staying as large and legible as possible.
    let minCols: Double = 64.0
    let minRows: Double = 28.0
    let maxForWidth = Double(pixelWidth) / (minCols * 0.83)
    let maxForHeight = Double(pixelHeight) / (minRows * 1.67)
    let fit = floor(min(maxForWidth, maxForHeight))
    return min(max(fit, 8.0), 48.0)
}

private extension Notification.Name {
    static let iosStopSession = Notification.Name("ascii-chat.ios.stop-session")
    static let iosSessionStarted = Notification.Name("ascii-chat.ios.session-started")
    static let iosSessionEnded = Notification.Name("ascii-chat.ios.session-ended")
    static let iosRenderFontSizeChanged = Notification.Name("ascii-chat.ios.render-font-size-changed")
    static let iosRenderFPSChanged = Notification.Name("ascii-chat.ios.render-fps-changed")
    static let iosOptionsChanged = Notification.Name("ascii-chat.ios.options-changed")
    static let iosAudioDevicesChanged = Notification.Name("ascii-chat.ios.audio-devices-changed")
}

@_silgen_name("asciichat_ios_test_frame")
private func asciichat_ios_test_frame(
    _ pixels: UnsafeMutablePointer<UInt32>,
    _ capacity: Int,
    _ width: UnsafeMutablePointer<Int>,
    _ height: UnsafeMutablePointer<Int>
) -> Int32

@_silgen_name("asciichat_ios_main")
private func asciichat_ios_main(_ mode: Int32) -> Int32

@_silgen_name("asciichat_ios_set_session_string")
private func asciichat_ios_set_session_string(_ sessionString: UnsafePointer<CChar>?)
@_silgen_name("asciichat_ios_set_server_address")
private func asciichat_ios_set_server_address(_ address: UnsafePointer<CChar>?)
@_silgen_name("asciichat_ios_set_options_json")
private func asciichat_ios_set_options_json(_ json: UnsafePointer<CChar>?)

@_silgen_name("asciichat_ios_mode_available")
private func asciichat_ios_mode_available(_ mode: Int32) -> Int32

@_silgen_name("asciichat_ios_is_running")
private func asciichat_ios_is_running() -> Int32

@_silgen_name("asciichat_ios_last_result")
private func asciichat_ios_last_result() -> Int32
@_silgen_name("asciichat_ios_last_error")
private func asciichat_ios_last_error() -> UnsafePointer<CChar>?

@_silgen_name("asciichat_ios_request_stop")
private func asciichat_ios_request_stop()

@_silgen_name("asciichat_ios_toggle_help")
private func asciichat_ios_toggle_help()

@_silgen_name("asciichat_ios_clear_tui_surface")
private func asciichat_ios_clear_tui_surface()
@_silgen_name("asciichat_ios_redraw_tui")
private func asciichat_ios_redraw_tui()
@_silgen_name("asciichat_ios_deactivate_tui")
private func asciichat_ios_deactivate_tui()
@_silgen_name("asciichat_ios_activate_tui")
private func asciichat_ios_activate_tui(_ item: Int32)

@_silgen_name("ios_render_bridge_read_frame")
private func ios_render_bridge_read_frame(
    _ pixels: UnsafeMutablePointer<UInt8>,
    _ capacity: Int,
    _ width: UnsafeMutablePointer<Int32>,
    _ height: UnsafeMutablePointer<Int32>,
    _ pitch: UnsafeMutablePointer<Int32>
) -> Int32

@_silgen_name("ios_render_bridge_write")
private func ios_render_bridge_write(_ fd: Int32, _ data: UnsafeRawPointer, _ length: Int) -> Int

@_silgen_name("ios_render_bridge_reset")
private func ios_render_bridge_reset()

@_silgen_name("ios_render_bridge_configure")
private func ios_render_bridge_configure(_ cols: Int32, _ rows: Int32, _ fontSizePt: Double)
@_silgen_name("ios_render_bridge_configure_font")
private func ios_render_bridge_configure_font(_ cols: Int32, _ rows: Int32, _ fontSizePt: Double,
                                             _ fontSpec: UnsafePointer<CChar>?) -> Bool
@_silgen_name("ios_render_bridge_get_dimensions")
private func ios_render_bridge_get_dimensions(_ cols: UnsafeMutablePointer<Int32>,
                                             _ rows: UnsafeMutablePointer<Int32>)
#if targetEnvironment(simulator) && CMAKE_BUILD_TYPE_DEBUG
@_silgen_name("ios_render_bridge_fail_next_create_for_test")
private func ios_render_bridge_fail_next_create_for_test()
#endif
@_silgen_name("asciichat_ios_notify_resize")
private func asciichat_ios_notify_resize(_ cols: Int32, _ rows: Int32)

@_silgen_name("term_renderer_calculate_surface_grid")
private func term_renderer_calculate_surface_grid(_ pixelWidth: Int32, _ pixelHeight: Int32, _ fontSizePt: Double,
                                                  _ configuredCols: Int32, _ configuredRows: Int32,
                                                  _ outCols: UnsafeMutablePointer<Int32>,
                                                  _ outRows: UnsafeMutablePointer<Int32>) -> Int32

@_silgen_name("ios_render_bridge_sequence")
private func ios_render_bridge_sequence() -> UInt64
@_silgen_name("ios_render_bridge_flush")
private func ios_render_bridge_flush()

@_silgen_name("asciichat_ios_camera_authorized")
private func asciichat_ios_camera_authorized() -> Int32

@_silgen_name("asciichat_ios_camera_request_access")
private func asciichat_ios_camera_request_access()

@_silgen_name("asciichat_ios_camera_start")
private func asciichat_ios_camera_start(_ device: UInt16) -> Int32

@_silgen_name("asciichat_ios_camera_read")
private func asciichat_ios_camera_read(
    _ pixels: UnsafeMutablePointer<UInt32>, _ capacity: Int,
    _ width: UnsafeMutablePointer<Int>, _ height: UnsafeMutablePointer<Int>) -> Int32

@_silgen_name("asciichat_ios_camera_stop")
private func asciichat_ios_camera_stop()

@_silgen_name("asciichat_ios_audio_authorized")
private func asciichat_ios_audio_authorized() -> Int32

@_silgen_name("asciichat_ios_audio_request_access")
private func asciichat_ios_audio_request_access()

@_silgen_name("asciichat_ios_audio_device_count")
private func asciichat_ios_audio_device_count() -> Int32

@_silgen_name("asciichat_ios_audio_device_name")
private func asciichat_ios_audio_device_name(_ index: Int32) -> UnsafePointer<CChar>?

@_silgen_name("asciichat_ios_audio_select_device")
private func asciichat_ios_audio_select_device(_ index: Int32) -> Int32

@_silgen_name("platform_enable_keepawake")
private func platform_enable_keepawake() -> Int32

@_silgen_name("platform_disable_keepawake")
private func platform_disable_keepawake()

@_silgen_name("ios_stdin_bridge_push")
private func ios_stdin_bridge_push(_ data: UnsafeRawPointer, _ length: Int) -> Int

@_silgen_name("options_get")
private func options_get() -> UnsafeRawPointer

@_silgen_name("options_values_json")
private func options_values_json(_ values: UnsafeRawPointer, _ remoteOnly: Bool) -> UnsafeMutablePointer<CChar>?

@_silgen_name("options_apply_json")
private func options_apply_json(_ json: UnsafePointer<CChar>, _ length: Int,
                                _ expectedRevision: UInt64, _ origin: Int32,
                                _ result: UnsafeMutableRawPointer?) -> Int32

private struct TestFrameView: View {
    private let image: CGImage?

    init() {
        let capacity = 96 * 64
        var pixels = Array(repeating: UInt32(0), count: capacity)
        var width = 0
        var height = 0
        let emitted = pixels.withUnsafeMutableBufferPointer { buffer in
            asciichat_ios_test_frame(buffer.baseAddress!, capacity, &width, &height)
        }

        guard emitted != 0, width > 0, height > 0 else {
            image = nil
            return
        }

        let data = pixels.withUnsafeBytes { Data(bytes: $0.baseAddress!, count: width * height * 4) }
        guard let provider = CGDataProvider(data: data as CFData) else {
            image = nil
            return
        }

        image = CGImage(
            width: width,
            height: height,
            bitsPerComponent: 8,
            bitsPerPixel: 32,
            bytesPerRow: width * 4,
            space: CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: [.byteOrder32Little, CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedFirst.rawValue)],
            provider: provider,
            decode: nil,
            shouldInterpolate: false,
            intent: .defaultIntent
        )
    }

    var body: some View {
        Group {
            if let image {
                Image(decorative: image, scale: 1)
                    .interpolation(.none)
                    .resizable()
                    .aspectRatio(contentMode: .fit)
                    .padding()
            } else {
                Text("Unable to emit test frame")
            }
        }
    }
}

private final class CRenderView: MTKView {
    private var renderPixels = [UInt8](repeating: 0, count: 4096 * 2048 * 4)
    private var lastSequence: UInt64 = 0
    private var sourceTexture: MTLTexture?
    private var sourceTextureReady: MTLTexture?
    private var sourceWidth = 0
    private var sourceHeight = 0
    private var sourceBytesPerRow = 0
    private var renderPipeline: MTLRenderPipelineState?
    private var sampler: MTLSamplerState?
    private var displayTicks = 0
    private var displayedFrames = 0
    private var textureFrameIndex = 0
    private var lastFpsLog = CACurrentMediaTime()
    private var lastConfiguredCols: Int32 = 0
    private var lastConfiguredRows: Int32 = 0
    private var lastConfiguredFontSize: Double = 0
    private var displayLink: CADisplayLink?
    private let commandQueue: MTLCommandQueue?
    private let ciContext: CIContext?

    override init(frame: CGRect, device: MTLDevice?) {
        let metalDevice = device ?? MTLCreateSystemDefaultDevice()
        commandQueue = metalDevice?.makeCommandQueue()
        ciContext = metalDevice.map { CIContext(mtlDevice: $0) }
        super.init(frame: frame, device: metalDevice)
        framebufferOnly = false
        enableSetNeedsDisplay = false
        isPaused = true
        configureMetalPipeline(device: metalDevice)
        NotificationCenter.default.addObserver(self, selector: #selector(renderFontSizeChanged),
                                               name: .iosRenderFontSizeChanged, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(renderFPSChanged),
                                               name: .iosRenderFPSChanged, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(optionsChanged),
                                               name: .iosOptionsChanged, object: nil)
    }

    required init(coder: NSCoder) {
        let metalDevice = MTLCreateSystemDefaultDevice()
        commandQueue = metalDevice?.makeCommandQueue()
        ciContext = metalDevice.map { CIContext(mtlDevice: $0) }
        super.init(coder: coder)
        device = metalDevice
        framebufferOnly = false
        enableSetNeedsDisplay = false
        isPaused = true
        configureMetalPipeline(device: metalDevice)
        NotificationCenter.default.addObserver(self, selector: #selector(renderFontSizeChanged),
                                               name: .iosRenderFontSizeChanged, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(renderFPSChanged),
                                               name: .iosRenderFPSChanged, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(optionsChanged),
                                               name: .iosOptionsChanged, object: nil)
    }

    deinit {
        NotificationCenter.default.removeObserver(self)
        displayLink?.invalidate()
    }

    @objc private func renderFontSizeChanged() {
        setNeedsLayout()
        layoutIfNeeded()
    }

    @objc private func renderFPSChanged() {
        displayLink?.preferredFrameRateRange = CAFrameRateRange(minimum: 1, maximum: 120,
                                                                preferred: Self.configuredDisplayFPS())
    }

    @objc private func optionsChanged() {
        setNeedsLayout()
        layoutIfNeeded()
    }

    private func configureMetalPipeline(device: MTLDevice?) {
        guard let device else { return }
        let shaderSource = """
        #include <metal_stdlib>
        using namespace metal;
        struct VertexOut { float4 position [[position]]; float2 texCoord; };
        vertex VertexOut asciiChatVertex(uint vertexID [[vertex_id]]) {
            constexpr float2 positions[4] = { float2(-1,-1), float2(1,-1), float2(-1,1), float2(1,1) };
            constexpr float2 texCoords[4] = { float2(0,1), float2(1,1), float2(0,0), float2(1,0) };
            return VertexOut{float4(positions[vertexID], 0, 1), texCoords[vertexID]};
        }
        fragment float4 asciiChatFragment(VertexOut in [[stage_in]],
                                          texture2d<float, access::sample> frame [[texture(0)]],
                                          sampler frameSampler [[sampler(0)]]) {
            return frame.sample(frameSampler, in.texCoord);
        }
        """
        let library = try? device.makeLibrary(source: shaderSource, options: nil)
        let descriptor = MTLRenderPipelineDescriptor()
        descriptor.vertexFunction = library?.makeFunction(name: "asciiChatVertex")
        descriptor.fragmentFunction = library?.makeFunction(name: "asciiChatFragment")
        descriptor.colorAttachments[0].pixelFormat = colorPixelFormat
        renderPipeline = try? device.makeRenderPipelineState(descriptor: descriptor)
        let samplerDescriptor = MTLSamplerDescriptor()
        samplerDescriptor.minFilter = .nearest
        samplerDescriptor.magFilter = .nearest
        samplerDescriptor.sAddressMode = .clampToEdge
        samplerDescriptor.tAddressMode = .clampToEdge
        sampler = device.makeSamplerState(descriptor: samplerDescriptor)
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        displayLink?.invalidate()
        displayLink = nil
        guard window != nil else { return }
        let link = CADisplayLink(target: self, selector: #selector(displayFrame))
        let configuredFPS = Self.configuredDisplayFPS()
        link.preferredFrameRateRange = CAFrameRateRange(minimum: 1, maximum: 120, preferred: configuredFPS)
        link.add(to: .main, forMode: .common)
        displayLink = link
    }

    private static func configuredDisplayFPS() -> Float {
        guard let data = UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch"),
              let object = try? JSONSerialization.jsonObject(with: data),
              let patch = object as? [String: Any],
              let value = patch["fps"] as? NSNumber else {
            return 60
        }
        let fps = value.floatValue
        return fps > 0 ? min(max(fps, 1), 120) : 60
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        guard let screen = window?.screen ?? window?.windowScene?.screen else { return }
        let scale = screen.nativeScale
        // SwiftUI lays this view out in points, while the C renderer and the
        // Metal drawable operate in native pixels. Use the drawable's actual
        // pixel dimensions so high-DPI devices get a full-width grid instead
        // of a point-sized image stretched inside the display.
        let pixelWidth = max(1, Int(ceil(bounds.width * scale)))
        let pixelHeight = max(1, Int(ceil(bounds.height * scale)))
        // The bundled terminal font is rendered at 96 DPI. Match the OS
        // display scale so the C bitmap is generated at native pixel density.
        let configuredFontSize = UserDefaults.standard.object(forKey: "ascii-chat.ios.render-font-size") as? Double ?? 0
        // The iOS display is much denser than a terminal. Use the top of the
        // native readable range by default so glyphs have real visual weight;
        // users can still reduce this through the live settings slider.
        let fontSizePt = configuredFontSize > 0 ? configuredFontSize : iosComputeAutoFontSize(pixelWidth: pixelWidth, pixelHeight: pixelHeight)
        let persisted = UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch")
            .flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] } ?? [:]
        let configuredWidth = (persisted["width"] as? NSNumber)?.intValue ?? 0
        let configuredHeight = (persisted["height"] as? NSNumber)?.intValue ?? 0
        var cols: Int32 = 0
        var rows: Int32 = 0
        guard term_renderer_calculate_surface_grid(Int32(pixelWidth), Int32(pixelHeight), fontSizePt,
                                                   Int32(configuredWidth), Int32(configuredHeight), &cols, &rows) == 0 else {
            return
        }
        let sizeChanged = (cols != lastConfiguredCols || rows != lastConfiguredRows || fontSizePt != lastConfiguredFontSize)
        let fontSpec = (persisted["render_font"] as? String) ?? ""
        let configured = fontSpec.withCString { ios_render_bridge_configure_font(cols, rows, fontSizePt, $0) }
        var actualCols: Int32 = 0
        var actualRows: Int32 = 0
        ios_render_bridge_get_dimensions(&actualCols, &actualRows)
        if !configured {
            NSLog("iOS layout resize rejected px=(%d,%d) requested=(%d,%d) font=%.1f; keeping actual=(%d,%d)",
                  pixelWidth, pixelHeight, cols, rows, fontSizePt, actualCols, actualRows)
        } else if sizeChanged && actualCols == cols && actualRows == rows {
            lastConfiguredCols = actualCols
            lastConfiguredRows = actualRows
            lastConfiguredFontSize = fontSizePt
            // Release old-orientation Metal textures so displayFrame recreates them cleanly.
            sourceTexture = nil
            sourceTextureReady = nil
            sourceWidth = 0
            sourceHeight = 0
            sourceBytesPerRow = 0
            lastSequence = 0
            asciichat_ios_notify_resize(actualCols, actualRows)
            NSLog("iOS layout resize px=(%d,%d) font=%.1f grid=(%d,%d)",
                  pixelWidth, pixelHeight, fontSizePt, actualCols, actualRows)
        }
        layer.contentsScale = scale
    }

    @objc private func displayFrame() {
        ios_render_bridge_flush()
        displayTicks += 1
        let sequence = ios_render_bridge_sequence()
        guard sequence != lastSequence else { return }
        let capacity = renderPixels.count
        var width: Int32 = 0
        var height: Int32 = 0
        var pitch: Int32 = 0
        let emitted = renderPixels.withUnsafeMutableBufferPointer { buffer in
            ios_render_bridge_read_frame(buffer.baseAddress!, capacity, &width, &height, &pitch)
        }
        guard emitted != 0, width > 0, height > 0, pitch >= width * 4 else { return }
        // This view is driven by our own CADisplayLink rather than MTKView's
        // draw loop. Acquire a fresh layer drawable for each submitted frame;
        // MTKView.currentDrawable may still refer to the drawable presented
        // by the previous tick, which makes Core Animation reject subsequent
        // presents and leaves the remote client screen black.
        guard let metalLayer = layer as? CAMetalLayer,
              let drawable = metalLayer.nextDrawable(),
              let commandBuffer = commandQueue?.makeCommandBuffer(),
              let metalDevice = device else { return }

        let source = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm,
                                                               width: Int(width), height: Int(height), mipmapped: false)
        source.usage = [.shaderRead]
        if self.sourceTexture == nil || sourceWidth != Int(width) || sourceHeight != Int(height) {
            self.sourceTexture = metalDevice.makeTexture(descriptor: source)
            self.sourceTextureReady = metalDevice.makeTexture(descriptor: source)
            sourceWidth = Int(width)
            sourceHeight = Int(height)
            sourceBytesPerRow = Int(pitch)
        }
        // Keep the upload buffer selection independent from the FPS counter.
        // The counter is reset for reporting once per second; using it here
        // can reuse a texture while Metal is still sampling it.
        guard let sourceTexture = (textureFrameIndex % 2 == 0 ? sourceTexture : sourceTextureReady) else { return }
        renderPixels.withUnsafeBytes { rawPixels in
            guard let baseAddress = rawPixels.baseAddress else { return }
            sourceTexture.replace(region: MTLRegionMake2D(0, 0, Int(width), Int(height)),
                                  mipmapLevel: 0, withBytes: baseAddress, bytesPerRow: Int(pitch))
        }

        guard let renderPipeline, let sampler,
              let encoder = commandBuffer.makeRenderCommandEncoder(descriptor: {
                  let descriptor = MTLRenderPassDescriptor()
                  descriptor.colorAttachments[0].texture = drawable.texture
                  descriptor.colorAttachments[0].loadAction = .clear
                  descriptor.colorAttachments[0].storeAction = .store
                  descriptor.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)
                  return descriptor
              }()) else { return }
        encoder.setRenderPipelineState(renderPipeline)
        encoder.setFragmentTexture(sourceTexture, index: 0)
        encoder.setFragmentSamplerState(sampler, index: 0)
        encoder.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
        encoder.endEncoding()
        commandBuffer.present(drawable)
        commandBuffer.commit()
        lastSequence = sequence
        textureFrameIndex += 1
        displayedFrames += 1
        let now = CACurrentMediaTime()
        if now - lastFpsLog >= 1.0 {
            NSLog("iOS Metal FPS ticks=%d displayed=%d sequence=%llu", displayTicks, displayedFrames, sequence)
            displayTicks = 0
            displayedFrames = 0
            lastFpsLog = now
        }
    }
}

private struct CRenderRepresentable: UIViewRepresentable {
    func makeUIView(context: Context) -> CRenderView {
        let view = CRenderView(frame: .zero, device: MTLCreateSystemDefaultDevice())
        view.backgroundColor = .black
        return view
    }

    func updateUIView(_ view: CRenderView, context: Context) {}
}

private struct CameraAsciiView: View {
    var body: some View {
        CRenderRepresentable()
            .background(Color.black)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .ignoresSafeArea()
        .onAppear {
            if !ProcessInfo.processInfo.arguments.contains("--auto-start-mirror") {
                requestMediaPermissions()
            }
        }
    }

    private func requestMediaPermissions() {
#if !targetEnvironment(simulator)
        if asciichat_ios_camera_authorized() == 0 { asciichat_ios_camera_request_access() }
#endif
        // Automated simulator sessions use the synthetic mirror source and do
        // not need to interrupt the shared TUI test with an AVAudioSession
        // permission sheet. Interactive/device sessions still request access.
        if !ProcessInfo.processInfo.arguments.contains("--auto-start-mirror") &&
            asciichat_ios_audio_authorized() == 0 {
            asciichat_ios_audio_request_access()
        }
    }
}

extension IOSMode {
    var isImplemented: Bool { asciichat_ios_mode_available(rawValue) != 0 }
}

private enum IOSTheme {
    static let background = Color(red: 0.035, green: 0.047, blue: 0.10)
    static let panel = Color(red: 0.075, green: 0.08, blue: 0.16)
    static let cyan = Color(red: 0.13, green: 0.83, blue: 0.93)
    static let websiteCyan = Color(red: 0.133, green: 0.827, blue: 0.933) // Tailwind cyan-400 (#22d3ee)
    static let websiteGray = Color(red: 0.420, green: 0.447, blue: 0.502) // Tailwind gray-500 (#6b7280)
    static let websiteTeal = Color(red: 0.176, green: 0.831, blue: 0.749) // Tailwind teal-400 (#2dd4bf)
    static let purple = Color(red: 0.77, green: 0.45, blue: 0.98)
    static let teal = Color(red: 0.30, green: 0.90, blue: 0.78)
    static let pink = Color(red: 0.96, green: 0.45, blue: 0.82)
    static let red = Color(red: 0.95, green: 0.22, blue: 0.28)
    static let muted = Color(red: 0.68, green: 0.71, blue: 0.80)
}

private struct IOSSettingsView: View {
    let onClose: () -> Void
    let applyJSON: ([String: Any]) -> Void
    let renderFontSizeChanged: (Double) -> Void
    let audioDevices: [String]
    @Binding var selectedAudioDevice: Int32
    let refreshAudioDevices: () -> Void
    @State private var palette = "standard"
    @State private var colorFilter = "none"
    @State private var renderMode = "foreground"
    @State private var colorMode = "truecolor"
    @State private var fps = 0.0
    @State private var fpsCounter = false
    @State private var matrix = false
    @State private var faceFollow = false
    @State private var audioEnabled = true
    @State private var audioFFTSize = "1024"
    @State private var stretch = true
    @State private var stabilize = false
    @State private var address = "localhost"
    @State private var port = "27224"
    @State private var discoveryServiceURL = ""
    @State private var sessionString = ""
    @State private var webcamIndex = "0"
    @State private var microphoneIndex = "0"
    @State private var speakersIndex = "0"
    @State private var microphoneVolume = 1.0
    @State private var microphoneSensitivity = 1.0
    @State private var speakersVolume = 1.0
    @State private var compressionLevel = 6.0
    @State private var reconnectAttempts = 3.0
    @State private var webrtcReconnectAttempts = 3.0
    @State private var webrtcIceTimeout = 10.0
    @State private var renderFontSize = 0.0
    @State private var renderWidth = 0.0
    @State private var renderHeight = 0.0
    @State private var zalgo = 0.0
    @State private var snapshotDelay = 0.0
    @State private var waveform = false
    @State private var fft = false
    @State private var flipX = false
    @State private var flipY = false
    @State private var audioAnalysis = false
    @State private var noAudioPlayback = false
    @State private var encodeAudio = true
    @State private var noAudioMixer = false
    @State private var testPattern = false
    @State private var snapshotMode = false
    @State private var mediaLoop = false

    private let palettes = ["standard", "blocks", "digital", "minimal", "cool", "custom"]
    private let filters = ["none", "black", "white", "green", "magenta", "fuchsia", "orange", "teal", "cyan", "pink", "red", "yellow", "rainbow"]
    private let renderModes = ["foreground", "background", "half-block"]
    private let colorModes = ["auto", "none", "16", "256", "truecolor"]

    private func enumIndex(_ value: String, in values: [String]) -> Int {
        values.firstIndex(of: value) ?? 0
    }

    private func colorModeValue(_ value: String) -> Int {
        switch value {
        case "auto": return -1
        case "none": return 0
        case "16": return 1
        case "256": return 2
        case "truecolor": return 3
        default: return 3
        }
    }

    private func loadPersistedValues() {
        guard let data = UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch"),
              let values = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return }
        if let value = values["render_font_size"] as? NSNumber { renderFontSize = value.doubleValue }
        if let value = values["fps"] as? NSNumber { fps = value.doubleValue }
        if let value = values["palette_type"] as? NSNumber,
           palettes.indices.contains(value.intValue) { palette = palettes[value.intValue] }
        if let value = values["color_filter"] as? NSNumber,
           filters.indices.contains(value.intValue) { colorFilter = filters[value.intValue] }
        if let value = values["render_mode"] as? NSNumber,
           renderModes.indices.contains(value.intValue) { renderMode = renderModes[value.intValue] }
        if let value = values["color_mode"] as? NSNumber {
            let index = value.intValue + 1
            if colorModes.indices.contains(index) { colorMode = colorModes[index] }
        }
        if let value = values["fps_counter"] as? Bool { fpsCounter = value }
        if let value = values["matrix"] as? Bool { matrix = value }
        if let value = values["face_follow"] as? Bool { faceFollow = value }
        if let value = values["audio_enabled"] as? Bool { audioEnabled = value }
        if let value = values["audio_fft_size"] as? NSNumber { audioFFTSize = value.stringValue }
        if let value = values["stretch"] as? Bool { stretch = value }
        if let value = values["stabilize"] as? Bool { stabilize = value }
        if let value = values["address"] as? String { address = value }
        if let value = values["port"] as? NSNumber { port = value.stringValue }
        if let value = values["discovery_service_url"] as? String { discoveryServiceURL = value }
        if let value = values["webcam_index"] as? NSNumber { webcamIndex = value.stringValue }
        if let value = values["microphone_index"] as? NSNumber { microphoneIndex = value.stringValue }
        if let value = values["speakers_index"] as? NSNumber { speakersIndex = value.stringValue }
        if let value = values["microphone_volume"] as? NSNumber { microphoneVolume = value.doubleValue }
        if let value = values["microphone_sensitivity"] as? NSNumber { microphoneSensitivity = value.doubleValue }
        if let value = values["session_string"] as? String { sessionString = value }
        if let value = values["speakers_volume"] as? NSNumber { speakersVolume = value.doubleValue }
        if let value = values["compression_level"] as? NSNumber { compressionLevel = value.doubleValue }
        if let value = values["reconnect_attempts"] as? NSNumber { reconnectAttempts = value.doubleValue }
        if let value = values["webrtc_reconnect_attempts"] as? NSNumber { webrtcReconnectAttempts = value.doubleValue }
        if let value = values["webrtc_ice_timeout"] as? NSNumber { webrtcIceTimeout = value.doubleValue / 1000.0 }
        if let value = values["width"] as? NSNumber { renderWidth = value.doubleValue }
        if let value = values["height"] as? NSNumber { renderHeight = value.doubleValue }
        if let value = values["zalgo"] as? NSNumber { zalgo = value.doubleValue }
        if let value = values["snapshot_delay"] as? NSNumber { snapshotDelay = value.doubleValue }
        if let value = values["waveform"] as? Bool { waveform = value }
        if let value = values["fft"] as? Bool { fft = value }
        if let value = values["flip_x"] as? Bool { flipX = value }
        if let value = values["flip_y"] as? Bool { flipY = value }
        if let value = values["audio_analysis_enabled"] as? Bool { audioAnalysis = value }
        if let value = values["audio_no_playback"] as? Bool { noAudioPlayback = value }
        if let value = values["encode_audio"] as? Bool { encodeAudio = value }
        if let value = values["no_audio_mixer"] as? Bool { noAudioMixer = value }
        if let value = values["test_pattern"] as? Bool { testPattern = value }
        if let value = values["snapshot_mode"] as? Bool { snapshotMode = value }
        if let value = values["media_loop"] as? Bool { mediaLoop = value }
    }

    var body: some View {
        NavigationStack {
            Form {
                Section("Display") {
                    Picker("Palette", selection: $palette) { ForEach(palettes, id: \.self, content: Text.init) }
                        .onChange(of: palette) { _, value in applyJSON(["palette_type": enumIndex(value, in: palettes)]) }
                    Picker("Color filter", selection: $colorFilter) { ForEach(filters, id: \.self, content: Text.init) }
                        .onChange(of: colorFilter) { _, value in applyJSON(["color_filter": enumIndex(value, in: filters)]) }
                    Picker("Render mode", selection: $renderMode) { ForEach(renderModes, id: \.self, content: Text.init) }
                        .onChange(of: renderMode) { _, value in applyJSON(["render_mode": enumIndex(value, in: renderModes)]) }
                    Picker("Color mode", selection: $colorMode) { ForEach(colorModes, id: \.self, content: Text.init) }
                        .onChange(of: colorMode) { _, value in applyJSON(["color_mode": colorModeValue(value)]) }
                    Toggle("Stretch to fill", isOn: $stretch)
                        .onChange(of: stretch) { _, value in applyJSON(["stretch": value]) }
                    Toggle("Stabilize frames", isOn: $stabilize)
                        .onChange(of: stabilize) { _, value in applyJSON(["stabilize": value]) }
                    Toggle("FPS counter", isOn: $fpsCounter)
                        .onChange(of: fpsCounter) { _, value in applyJSON(["fps_counter": value]) }
                    Toggle("Matrix effect", isOn: $matrix)
                        .onChange(of: matrix) { _, value in applyJSON(["matrix": value]) }
                    Toggle("Follow face", isOn: $faceFollow)
                        .onChange(of: faceFollow) { _, value in applyJSON(["face_follow": value]) }
                    VStack(alignment: .leading) {
                        Text(fps == 0 ? "Frame rate: Auto (camera)" : "Frame rate: \(Int(fps)) FPS")
                        Slider(value: $fps, in: 0...144, step: 1)
                            .onChange(of: fps) { _, value in
                                applyJSON(["fps": Int(value)])
                            }
                    }
                    VStack(alignment: .leading) {
                        Text(renderFontSize <= 0 ? "Font size: Auto (112 pt on iOS)" : String(format: "Font size: %.1f pt", renderFontSize))
                        Slider(value: $renderFontSize, in: 0...iosMaximumRenderFontSize, step: 0.5)
                            .onChange(of: renderFontSize) { _, value in
                                applyJSON(["render_font_size": value])
                                renderFontSizeChanged(value)
                                NotificationCenter.default.post(name: .iosRenderFontSizeChanged, object: nil)
                            }
                    }
                    VStack(alignment: .leading) {
                        Text(renderWidth == 0 ? "Render width: Auto" : "Render width: \(Int(renderWidth)) cells")
                        Slider(value: $renderWidth, in: 0...400, step: 1)
                            .onChange(of: renderWidth) { _, value in applyJSON(["width": Int(value)]) }
                    }
                    VStack(alignment: .leading) {
                        Text(renderHeight == 0 ? "Render height: Auto" : "Render height: \(Int(renderHeight)) rows")
                        Slider(value: $renderHeight, in: 0...240, step: 1)
                            .onChange(of: renderHeight) { _, value in applyJSON(["height": Int(value)]) }
                    }
                    VStack(alignment: .leading) {
                        Text("Zalgo intensity: \(Int(zalgo))")
                        Slider(value: $zalgo, in: 0...10, step: 1)
                            .onChange(of: zalgo) { _, value in applyJSON(["zalgo": Int(value)]) }
                    }
                    Toggle("Flip horizontally", isOn: $flipX)
                        .onChange(of: flipX) { _, value in applyJSON(["flip_x": value]) }
                    Toggle("Flip vertically", isOn: $flipY)
                        .onChange(of: flipY) { _, value in applyJSON(["flip_y": value]) }
                    Toggle("Waveform", isOn: $waveform)
                        .onChange(of: waveform) { _, value in applyJSON(["waveform": value]) }
                    Toggle("FFT", isOn: $fft)
                        .onChange(of: fft) { _, value in applyJSON(["fft": value]) }
                    Toggle("Test pattern", isOn: $testPattern)
                        .onChange(of: testPattern) { _, value in applyJSON(["test_pattern": value]) }
                    Toggle("Snapshot mode", isOn: $snapshotMode)
                        .onChange(of: snapshotMode) { _, value in applyJSON(["snapshot_mode": value]) }
                    Toggle("Loop media", isOn: $mediaLoop)
                        .onChange(of: mediaLoop) { _, value in applyJSON(["media_loop": value]) }
                }
                Section("Audio") {
                    if !audioDevices.isEmpty {
                        VStack(alignment: .leading, spacing: 6) {
                            Text("Audio route")
                                .font(.subheadline.weight(.semibold))
                                .foregroundStyle(IOSTheme.muted)
                            Picker("Audio route", selection: $selectedAudioDevice) {
                                ForEach(audioDevices.indices, id: \.self) { index in
                                    Text(audioDevices[index]).tag(Int32(index))
                                }
                            }
                            .labelsHidden()
                            .pickerStyle(.menu)
                            .tint(IOSTheme.cyan)
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .onChange(of: selectedAudioDevice) { _, device in
                                guard asciichat_ios_audio_select_device(device) == 0 else { return }
                                UserDefaults.standard.set(Int(device), forKey: "ascii-chat.ios.audio-device-index")
                            }
                        }
                        Button {
                            refreshAudioDevices()
                        } label: {
                            Label("Refresh audio devices", systemImage: "arrow.clockwise")
                        }
                    }
                    Toggle("Audio", isOn: $audioEnabled)
                        .onChange(of: audioEnabled) { _, value in applyJSON(["audio_enabled": value]) }
                    Toggle("Audio analysis", isOn: $audioAnalysis)
                        .onChange(of: audioAnalysis) { _, value in applyJSON(["audio_analysis_enabled": value]) }
                    Toggle("Disable playback", isOn: $noAudioPlayback)
                        .onChange(of: noAudioPlayback) { _, value in applyJSON(["audio_no_playback": value]) }
                    Toggle("Encode audio", isOn: $encodeAudio)
                        .onChange(of: encodeAudio) { _, value in applyJSON(["encode_audio": value]) }
                    Toggle("Disable audio mixer", isOn: $noAudioMixer)
                        .onChange(of: noAudioMixer) { _, value in applyJSON(["no_audio_mixer": value]) }
                    Picker("FFT size", selection: $audioFFTSize) {
                        ForEach(["512", "1024", "2048"], id: \.self, content: Text.init)
                    }
                    .onChange(of: audioFFTSize) { _, value in applyJSON(["audio_fft_size": Int(value) ?? 1024]) }
                    LabeledContent("Microphone index") {
                        TextField("Index", text: $microphoneIndex).keyboardType(.numberPad)
                            .multilineTextAlignment(.trailing)
                            .onChange(of: microphoneIndex) { _, value in
                                if let index = Int(value) { applyJSON(["microphone_index": index]) }
                            }
                    }
                    LabeledContent("Speakers index") {
                        TextField("Index", text: $speakersIndex).keyboardType(.numberPad)
                            .multilineTextAlignment(.trailing)
                            .onChange(of: speakersIndex) { _, value in
                                if let index = Int(value) { applyJSON(["speakers_index": index]) }
                            }
                    }
                    VStack(alignment: .leading) {
                        Text("Microphone volume: \(microphoneVolume, specifier: "%.2f")")
                        Slider(value: $microphoneVolume, in: 0...1, step: 0.05)
                        .onChange(of: microphoneVolume) { _, value in
                                applyJSON(["microphone_volume": value])
                            }
                    }
                    VStack(alignment: .leading) {
                        Text("Microphone sensitivity: \(microphoneSensitivity, specifier: "%.2f")")
                        Slider(value: $microphoneSensitivity, in: 0...2, step: 0.05)
                            .onChange(of: microphoneSensitivity) { _, value in
                                applyJSON(["microphone_sensitivity": value])
                            }
                    }
                    VStack(alignment: .leading) {
                        Text("Speaker volume: \(speakersVolume, specifier: "%.2f")")
                        Slider(value: $speakersVolume, in: 0...1, step: 0.05)
                            .onChange(of: speakersVolume) { _, value in
                                applyJSON(["speakers_volume": value])
                            }
                    }
                }
                Section("Camera") {
                    LabeledContent("Webcam index") {
                        TextField("Index", text: $webcamIndex).keyboardType(.numberPad)
                            .multilineTextAlignment(.trailing)
                            .onChange(of: webcamIndex) { _, value in
                                if let index = Int(value) { applyJSON(["webcam_index": index]) }
                            }
                    }
                }
                Section("Connection") {
                    TextField("Server address", text: $address)
                        .textInputAutocapitalization(.never).autocorrectionDisabled()
                        .onChange(of: address) { _, value in applyJSON(["address": value]) }
                    TextField("Port", text: $port).keyboardType(.numberPad)
                        .onChange(of: port) { _, value in
                            if let port = Int(value), (1...65535).contains(port) {
                                applyJSON(["port": port])
                            }
                        }
                    TextField("Discovery service URL", text: $discoveryServiceURL)
                        .textInputAutocapitalization(.never).autocorrectionDisabled()
                        .onChange(of: discoveryServiceURL) { _, value in
                            applyJSON(["discovery_service_url": value])
                        }
                    TextField("Discovery session string (optional)", text: $sessionString)
                        .textInputAutocapitalization(.never).autocorrectionDisabled()
                        .onChange(of: sessionString) { _, value in applyJSON(["session_string": value]) }
                    if !sessionString.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
                        ShareLink(item: sessionString) {
                            Label("Share session string", systemImage: "square.and.arrow.up")
                        }
                        .tint(IOSTheme.websiteCyan)
                    }
                    VStack(alignment: .leading) {
                        Text("Reconnect attempts: \(Int(reconnectAttempts))")
                        Slider(value: $reconnectAttempts, in: 0...20, step: 1)
                            .onChange(of: reconnectAttempts) { _, value in
                                applyJSON(["reconnect_attempts": Int(value)])
                            }
                    }
                    VStack(alignment: .leading) {
                        Text("WebRTC reconnect attempts: \(Int(webrtcReconnectAttempts))")
                        Slider(value: $webrtcReconnectAttempts, in: 0...20, step: 1)
                            .onChange(of: webrtcReconnectAttempts) { _, value in
                                applyJSON(["webrtc_reconnect_attempts": Int(value)])
                            }
                    }
                    VStack(alignment: .leading) {
                        Text("WebRTC ICE timeout: \(Int(webrtcIceTimeout)) seconds")
                        Slider(value: $webrtcIceTimeout, in: 0...60, step: 1)
                            .onChange(of: webrtcIceTimeout) { _, value in
                                applyJSON(["webrtc_ice_timeout": Int((value * 1000.0).rounded())])
                            }
                    }
                }
                Section("Performance") {
                    VStack(alignment: .leading) {
                        Text("Compression level: \(Int(compressionLevel))")
                        Slider(value: $compressionLevel, in: 0...9, step: 1)
                            .onChange(of: compressionLevel) { _, value in
                                applyJSON(["compression_level": Int(value)])
                            }
                    }
                    VStack(alignment: .leading) {
                        Text("Snapshot delay: \(snapshotDelay, specifier: "%.1f") seconds")
                        Slider(value: $snapshotDelay, in: 0...60, step: 0.5)
                            .onChange(of: snapshotDelay) { _, value in applyJSON(["snapshot_delay": value]) }
                    }
                }
                Section("Advanced") {
                    NavigationLink("All ascii-chat options") {
                        IOSAllOptionsView(applyJSON: applyJSON, renderFontSizeChanged: renderFontSizeChanged)
                    }
                }
                Section {
                    Button("Apply settings") {
                        applyJSON(["palette_type": enumIndex(palette, in: palettes),
                                   "color_filter": enumIndex(colorFilter, in: filters),
                                   "render_mode": enumIndex(renderMode, in: renderModes),
                                   "color_mode": colorModeValue(colorMode), "fps": Int(fps), "stretch": stretch,
                                   "stabilize": stabilize, "fps_counter": fpsCounter,
                                   "matrix": matrix, "face_follow": faceFollow,
                                   "audio_enabled": audioEnabled, "audio_fft_size": Int(audioFFTSize) ?? 1024,
                                   "address": address, "port": Int(port) ?? 27224,
                                   "discovery_service_url": discoveryServiceURL,
                                   "session_string": sessionString,
                                   "webcam_index": Int(webcamIndex) ?? 0,
                                   "microphone_index": Int(microphoneIndex) ?? 0,
                                   "speakers_index": Int(speakersIndex) ?? 0,
                                   "microphone_volume": microphoneVolume,
                                   "microphone_sensitivity": microphoneSensitivity,
                                   "speakers_volume": speakersVolume,
                                   "compression_level": Int(compressionLevel),
                                   "reconnect_attempts": Int(reconnectAttempts),
                                   "webrtc_reconnect_attempts": Int(webrtcReconnectAttempts),
                                   "webrtc_ice_timeout": Int((webrtcIceTimeout * 1000.0).rounded()),
                                   "render_font_size": renderFontSize,
                                   "width": Int(renderWidth), "height": Int(renderHeight),
                                   "zalgo": Int(zalgo), "snapshot_delay": snapshotDelay,
                                   "waveform": waveform, "fft": fft, "flip_x": flipX,
                                   "flip_y": flipY, "test_pattern": testPattern,
                                   "snapshot_mode": snapshotMode, "media_loop": mediaLoop,
                                   "audio_analysis_enabled": audioAnalysis,
                                   "audio_no_playback": noAudioPlayback,
                                   "encode_audio": encodeAudio, "no_audio_mixer": noAudioMixer])
                    }
                    .foregroundStyle(IOSTheme.websiteCyan)
                }
            }
            .scrollContentBackground(.hidden)
            .background(IOSTheme.background)
            .navigationTitle("Settings")
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) { Button("Done", action: onClose).tint(IOSTheme.websiteTeal) }
            }
            .onAppear { loadPersistedValues() }
        }
        .preferredColorScheme(.dark)
    }
}

private struct IOSAllOptionsView: View {
    let applyJSON: ([String: Any]) -> Void
    let renderFontSizeChanged: (Double) -> Void
    @State private var values: [String: Any] = [:]
    @State private var changed = false

    private func loadSnapshot() {
        guard let jsonPointer = options_values_json(options_get(), false) else { return }
        defer { Darwin.free(jsonPointer) }
        let data = Data(bytes: jsonPointer, count: strlen(jsonPointer))
        if let object = try? JSONSerialization.jsonObject(with: data),
           let dictionary = object as? [String: Any] {
            values = dictionary
        }
    }

    var body: some View {
        List {
            ForEach(values.keys.sorted(), id: \.self) { key in
                if let value = values[key] as? Bool {
                    Toggle(key.replacingOccurrences(of: "_", with: " ").capitalized,
                           isOn: Binding(get: { (values[key] as? Bool) ?? value }, set: {
                               values[key] = $0
                               changed = true
                               applyJSON([key: $0])
                           }))
                } else if let value = values[key] as? String,
                          let choices = Self.enumValues(for: key) {
                    Picker(key.replacingOccurrences(of: "_", with: " ").capitalized,
                           selection: Binding(get: { (values[key] as? String) ?? value }, set: {
                               values[key] = $0
                               changed = true
                               applyJSON([key: $0])
                           })) {
                        ForEach(choices, id: \.self, content: Text.init)
                    }
                } else if let number = values[key] as? NSNumber,
                          let choices = Self.integerEnumValues(for: key) {
                    Picker(key.replacingOccurrences(of: "_", with: " ").capitalized,
                           selection: Binding(
                               get: { String((values[key] as? NSNumber)?.intValue ?? number.intValue) },
                               set: {
                                   let next = Int($0) ?? number.intValue
                                   values[key] = next
                                   changed = true
                                   applyJSON([key: next])
                               })) {
                               ForEach(choices, id: \.value) { choice in
                                   Text(choice.label).tag(String(choice.value))
                               }
                    }
                } else if let number = values[key] as? NSNumber,
                          let range = Self.sliderRange(for: key) {
                    VStack(alignment: .leading, spacing: 4) {
                        Text(key.replacingOccurrences(of: "_", with: " ").capitalized)
                            .font(.caption.weight(.semibold))
                            .foregroundStyle(IOSTheme.muted)
                        Text(Self.displayValue(number.doubleValue, for: key))
                            .font(.caption.monospacedDigit())
                        Slider(value: Binding(
                            get: { Self.sliderValue(number: (values[key] as? NSNumber)?.doubleValue ?? number.doubleValue, for: key) },
                            set: {
                                let storedValue = Self.storedSliderValue($0, for: key)
                                values[key] = storedValue
                                changed = true
                                applyJSON([key: storedValue])
                                if key == "render_font_size" {
                                    renderFontSizeChanged($0)
                                }
                            }),
                               in: range.lowerBound...range.upperBound, step: range.step)
                    }
                } else {
                    let currentValue = values[key] ?? ""
                    VStack(alignment: .leading, spacing: 4) {
                        Text(key.replacingOccurrences(of: "_", with: " ").capitalized)
                            .font(.caption.weight(.semibold))
                            .foregroundStyle(IOSTheme.muted)
                        Group {
                            if Self.isSensitiveOption(key) {
                                SecureField("Value", text: Binding(
                                    get: { String(describing: values[key] ?? "") },
                                    set: {
                                        let next = Self.coerce($0, key: key, like: currentValue)
                                        values[key] = next
                                        changed = true
                                        applyJSON([key: next])
                                    }))
                            } else {
                                TextField("Value", text: Binding(
                                    get: { String(describing: values[key] ?? "") },
                                    set: {
                                        let next = Self.coerce($0, key: key, like: currentValue)
                                        values[key] = next
                                        changed = true
                                        applyJSON([key: next])
                                    }))
                            }
                        }
                        .textFieldStyle(.roundedBorder)
                    }
                }
            }
            Section {
                Button("Apply all changes") { applyJSON(values); changed = false }
                    .disabled(!changed)
                    .foregroundStyle(IOSTheme.websiteCyan)
            }
        }
        .scrollContentBackground(.hidden)
        .background(IOSTheme.background)
        .navigationTitle("All options")
        .task { loadSnapshot() }
        .onReceive(NotificationCenter.default.publisher(for: .iosOptionsChanged)) { _ in
            loadSnapshot()
        }
    }

    private static func coerce(_ text: String, key: String, like value: Any) -> Any {
        if value is Int { return Int(text) ?? 0 }
        if value is Double { return Double(text) ?? 0 }
        if value is NSNumber {
            if integerOptionKeys.contains(key) { return Int(text) ?? 0 }
            return Double(text) ?? 0
        }
        return text
    }

    private static let integerOptionKeys: Set<String> = [
        "width", "height", "max_clients", "compression_level", "reconnect_attempts",
        "microphone_index", "speakers_index", "webcam_index", "microphone_channels",
        "microphone_channel", "audio_fft_size", "discovery_port", "port", "fps",
        "color_mode", "color_filter", "render_mode", "zalgo", "log_level", "palette_type",
        "renderer", "audio_source", "webrtc_ice_timeout_ms", "webrtc_reconnect_attempts"
    ]

    private static func isSensitiveOption(_ key: String) -> Bool {
        ["password", "turn_credential", "turn_secret", "encrypt_key", "encrypt_keyfile",
         "server_key", "client_keys", "discovery_service_key"].contains(key)
    }

    private static func sliderRange(for key: String) -> (lowerBound: Double, upperBound: Double, step: Double)? {
        switch key {
        case "width": return (40, 400, 1)
        case "height": return (20, 240, 1)
        case "zalgo": return (1, 10, 1)
        case "fps": return (0, 144, 1)
        case "render_font_size": return (0, iosMaximumRenderFontSize, 0.5)
        case "snapshot_delay": return (0, 60, 0.5)
        case "microphone_channels": return (1, 2, 1)
        case "microphone_channel": return (-1, 63, 1)
        case "microphone_volume", "speakers_volume", "volume": return (0, 1, 0.05)
        case "microphone_sensitivity": return (0, 2, 0.05)
        case "compression_level": return (0, 9, 1)
        case "reconnect_attempts", "webrtc_reconnect_attempts": return (0, 20, 1)
        case "webrtc_ice_timeout", "webrtc_ice_timeout_ms": return (0, 60, 1)
        default: return nil
        }
    }

    private static func displayValue(_ value: Double, for key: String) -> String {
        switch key {
        case "webrtc_ice_timeout", "webrtc_ice_timeout_ms":
            return String(format: "%.1f s", value / 1000.0)
        case "width", "height", "zalgo", "fps", "compression_level", "reconnect_attempts", "webrtc_reconnect_attempts":
            return String(Int(value.rounded()))
        case "microphone_volume", "speakers_volume", "volume", "microphone_sensitivity":
            return String(format: "%.2f", value)
        case "render_font_size":
            return value <= 0 ? "Auto" : String(format: "%.1f pt", value)
        default:
            return String(format: "%.1f", value)
        }
    }

    private static func sliderValue(number: Double, for key: String) -> Double {
        key == "webrtc_ice_timeout" || key == "webrtc_ice_timeout_ms" ? number / 1000.0 : number
    }

    private static func storedSliderValue(_ value: Double, for key: String) -> Any {
        if key == "webrtc_ice_timeout" || key == "webrtc_ice_timeout_ms" {
            return Int((value * 1000.0).rounded())
        }
        switch key {
        case "width", "height", "zalgo", "fps", "microphone_channels", "microphone_channel",
             "compression_level", "reconnect_attempts", "webrtc_reconnect_attempts":
            return Int(value.rounded())
        default:
            return value
        }
    }

    private static func enumValues(for key: String) -> [String]? {
        switch key {
        case "palette", "palette_type": return ["standard", "blocks", "digital", "minimal", "cool", "custom"]
        case "color_filter": return ["none", "black", "white", "green", "magenta", "fuchsia", "orange", "teal", "cyan", "pink", "red", "yellow", "rainbow"]
        case "render_mode": return ["foreground", "background", "half-block"]
        case "color_mode": return ["none", "16", "256", "truecolor"]
        case "utf8": return ["auto", "true", "false"]
        case "renderer": return ["luminance", "glyph"]
        case "audio_source": return ["all", "call", "mic", "media"]
        case "audio_capture_source": return ["auto", "mic", "media", "both", "remote"]
        case "audio_fft_size": return ["512", "1024", "2048"]
        case "video_codec": return ["auto", "hevc", "h264", "raw"]
        case "log_level": return ["DEV", "DEBUG", "INFO", "WARN", "ERROR", "FATAL"]
        case "render_theme": return ["dark", "light", "auto"]
        default: return nil
        }
    }

    private static func integerEnumValues(for key: String) -> [(label: String, value: Int)]? {
        switch key {
        case "color_mode":
            return [("Auto", -1), ("None", 0), ("16 colors", 1), ("256 colors", 2), ("Truecolor", 3)]
        case "color_filter":
            return ["none", "black", "white", "green", "magenta", "fuchsia", "orange", "teal", "cyan", "pink", "red", "yellow", "rainbow"].enumerated().map {
                (label: $0.element.capitalized, value: $0.offset)
            }
        case "render_mode":
            return [("Foreground", 0), ("Background", 1), ("Half-block", 2)]
        case "palette", "palette_type":
            return ["standard", "blocks", "digital", "minimal", "cool", "custom"].enumerated().map {
                (label: $0.element.capitalized, value: $0.offset)
            }
        case "renderer":
            return [("Luminance", 0), ("Glyph", 1)]
        case "audio_fft_size":
            return [("512", 512), ("1024", 1024), ("2048", 2048)]
        case "audio_source":
            return [("All", 0), ("Call", 1), ("Microphone", 2), ("Media", 3)]
        case "log_level":
            return [("Dev", 0), ("Debug", 1), ("Info", 2), ("Warn", 3), ("Error", 4), ("Fatal", 5)]
        default:
            return nil
        }
    }
}

private struct IOSModeButtonStyle: ButtonStyle {
    let selected: Bool
    let enabled: Bool

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(enabled ? (selected ? Color.white : IOSTheme.muted) : IOSTheme.muted.opacity(0.38))
            .background {
                RoundedRectangle(cornerRadius: 12)
                    .fill(selected ? AnyShapeStyle(LinearGradient(colors: [IOSTheme.cyan, IOSTheme.purple], startPoint: .leading, endPoint: .trailing)) : AnyShapeStyle(IOSTheme.panel))
            }
            .overlay { RoundedRectangle(cornerRadius: 12).stroke(selected ? IOSTheme.cyan.opacity(0.8) : Color.white.opacity(0.08), lineWidth: 1) }
            .opacity(configuration.isPressed ? 0.72 : 1)
    }
}

private enum TUISwitcherItem: String, CaseIterable, Identifiable {
    case help, logs, stats, sync, errors, update, media

    var id: String { rawValue }

    var title: String {
        switch self {
        case .help: return "Help"
        case .logs: return "Live logs"
        case .stats: return "Statistics"
        case .sync: return "Sync state"
        case .errors: return "Error stacks"
        case .update: return "Check updates"
        case .media: return "Open media"
        }
    }

    var subtitle: String {
        switch self {
        case .help: return "Keyboard shortcuts"
        case .logs: return "Search live output"
        case .stats: return "Runtime metrics"
        case .sync: return "C synchronization"
        case .errors: return "Diagnostic stacks"
        case .update: return "Version checker"
        case .media: return "Path or URL"
        }
    }

    var symbol: String {
        switch self {
        case .help: return "questionmark.circle.fill"
        case .logs: return "text.alignleft"
        case .stats: return "chart.xyaxis.line"
        case .sync: return "arrow.triangle.2.circlepath"
        case .errors: return "exclamationmark.triangle.fill"
        case .update: return "arrow.down.circle.fill"
        case .media: return "play.rectangle.fill"
        }
    }

    var keyBytes: String {
        switch self {
        case .help: return "?"
        case .logs: return "]"
        case .stats: return "="
        case .sync: return "0"
        case .errors: return "`"
        case .update: return "\u{1b}[24~"
        case .media: return "o"
        }
    }
}

private struct TUISwitcher: View {
    let onSelect: (TUISwitcherItem) -> Void
    let onClose: () -> Void

    private let columns = [GridItem(.flexible(), spacing: 12), GridItem(.flexible(), spacing: 12)]

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 20) {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("Choose a TUI")
                            .font(.system(size: 30, weight: .black, design: .rounded))
                            .foregroundStyle(Color.white)
                        Text("Open a native terminal view without leaving your session.")
                            .font(.subheadline)
                            .foregroundStyle(IOSTheme.muted)
                    }
                    LazyVGrid(columns: columns, spacing: 12) {
                        ForEach(TUISwitcherItem.allCases) { item in
                            Button { onSelect(item) } label: {
                                VStack(alignment: .leading, spacing: 10) {
                                    Image(systemName: item.symbol)
                                        .font(.system(size: 22, weight: .semibold))
                                        .foregroundStyle(item == .errors ? IOSTheme.red : IOSTheme.websiteCyan)
                                    Text(item.title)
                                        .font(.headline.weight(.bold))
                                        .foregroundStyle(Color.white)
                                        .lineLimit(1)
                                        .minimumScaleFactor(0.75)
                                    Text(item.subtitle)
                                        .font(.caption)
                                        .foregroundStyle(IOSTheme.muted)
                                        .lineLimit(1)
                                    Spacer(minLength: 0)
                                    Text(item.keyBytes == "\u{1b}[24~" ? "F12" : item.keyBytes)
                                        .font(.system(.caption, design: .monospaced).weight(.semibold))
                                        .foregroundStyle(IOSTheme.websiteTeal)
                                }
                                .frame(maxWidth: .infinity, minHeight: 116, alignment: .leading)
                                .padding(14)
                                .background(IOSTheme.panel, in: RoundedRectangle(cornerRadius: 16))
                                .overlay { RoundedRectangle(cornerRadius: 16).stroke(Color.white.opacity(0.08), lineWidth: 1) }
                            }
                            .buttonStyle(.plain)
                            .accessibilityLabel("Open \(item.title) TUI")
                            .accessibilityHint("Keyboard shortcut \(item.keyBytes == "\u{1b}[24~" ? "F12" : item.keyBytes)")
                        }
                    }
                }
                .padding(20)
            }
            .scrollContentBackground(.hidden)
            .background(IOSTheme.background)
            .toolbar {
                ToolbarItem(placement: .topBarTrailing) {
                    Button("Done", action: onClose).tint(IOSTheme.websiteTeal)
                }
            }
        }
        .preferredColorScheme(.dark)
    }
}

struct ContentView: View {
    @State private var sessionModel = IOSSessionModel()
    @Environment(\.scenePhase) private var scenePhase
    @State private var selectedMode: IOSMode = .mirror
    @State private var discoveryCode = UserDefaults.standard.string(forKey: "ascii-chat.ios.discovery-code") ?? ""
    @State private var launchMessage = ""
    @State private var didStart = false
    @State private var sessionStarted = false
    @State private var sessionStopping = false
    @State private var sessionEndPublished = false
    @State private var lifecycleTick = 0
    @State private var audioDevices: [String] = []
    @State private var selectedAudioDevice: Int32 = 0
    @State private var commandLine = ""
    @FocusState private var commandFieldFocused: Bool
    @State private var showSettings = false
    @State private var showTUISwitcher = false
    @State private var activeTUI: TUISwitcherItem?

    private func applySettings(_ values: [String: Any]) {
        var merged = (UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch")
            .flatMap { try? JSONSerialization.jsonObject(with: $0) } as? [String: Any]) ?? [:]
        values.forEach { merged[$0.key] = $0.value }
        guard JSONSerialization.isValidJSONObject(values),
              let updateData = try? JSONSerialization.data(withJSONObject: values),
              let updateJSON = String(data: updateData, encoding: .utf8),
              JSONSerialization.isValidJSONObject(merged),
              let persistedData = try? JSONSerialization.data(withJSONObject: merged) else { return }
        let result = updateJSON.withCString { pointer in
            options_apply_json(pointer, updateJSON.utf8.count, UInt64.max, 0, nil)
        }
        guard result == 0 else {
            launchMessage = "That setting could not be applied (error \(result))."
            return
        }
        UserDefaults.standard.set(persistedData, forKey: "ascii-chat.ios.options.patch")
        if let renderFontSize = merged["render_font_size"] as? NSNumber {
            UserDefaults.standard.set(renderFontSize.doubleValue, forKey: "ascii-chat.ios.render-font-size")
        }
        if values["render_font"] != nil || values["render_font_size"] != nil || values["width"] != nil ||
            values["height"] != nil {
            let fontSize = UserDefaults.standard.object(forKey: "ascii-chat.ios.render-font-size") as? Double
                ?? iosAutomaticRenderFontSize
            configureRenderBridge(fontSize: fontSize)
        }
        NotificationCenter.default.post(name: .iosOptionsChanged, object: nil)
        if values["fps"] != nil {
            NotificationCenter.default.post(name: .iosRenderFPSChanged, object: nil)
        }
    }

    private func configureRenderBridge(fontSize: Double) {
        let screen = UIScreen.main
        let scale = screen.nativeScale
        let width = max(1, Int(ceil(screen.bounds.width * scale)))
        let height = max(1, Int(ceil(screen.bounds.height * scale)))
        // Keep the native surface readable even when an older or malformed
        // persisted options value is missing. Match the automatic 96pt iOS
        // 112pt baseline used by the bridge.
        let effectiveFontSize = fontSize > 0 ? fontSize : iosComputeAutoFontSize(pixelWidth: width, pixelHeight: height)
        var cols: Int32 = 0
        var rows: Int32 = 0
        guard term_renderer_calculate_surface_grid(Int32(width), Int32(height), effectiveFontSize, 0, 0, &cols, &rows) == 0 else {
            return
        }
        let persisted = UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch")
            .flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] } ?? [:]
        let fontSpec = (persisted["render_font"] as? String) ?? ""
        _ = fontSpec.withCString { ios_render_bridge_configure_font(cols, rows, effectiveFontSize, $0) }
    }

    private func startSelectedSession() {
        if selectedMode == .discovery {
            guard sessionModel.beginDiscoveryJoin(code: discoveryCode) else {
                launchMessage = sessionModel.message
                return
            }
            UserDefaults.standard.set(discoveryCode.trimmingCharacters(in: .whitespacesAndNewlines), forKey: "ascii-chat.ios.discovery-code")
        }
        if ProcessInfo.processInfo.arguments.contains("--auto-start-mirror") {
            // Automated simulator runs use the synthetic mirror and must not
            // inherit a previously persisted device audio setting. Preserve
            // the rest of the options patch so persisted render settings are
            // still exercised by the same startup path.
            UserDefaults.standard.removeObject(forKey: "ascii-chat.ios.audio-device-index")
        }
#if targetEnvironment(simulator)
        // Automated simulator sessions cannot interact with the shared terminal
        // TOFU prompt. Keep this opt-in to the simulator harness; normal device
        // launches retain host identity verification and the native prompt path.
        if ProcessInfo.processInfo.arguments.contains("--auto-start-client") ||
           ProcessInfo.processInfo.arguments.contains("--auto-start-discovery") {
            setenv("ASCII_CHAT_INSECURE_NO_HOST_IDENTITY_CHECK", "1", 1)
        }
#endif
        let fontSizePt = UserDefaults.standard.object(forKey: "ascii-chat.ios.render-font-size") as? Double ?? iosAutomaticRenderFontSize
        configureRenderBridge(fontSize: fontSizePt)
        #if targetEnvironment(simulator)
        // The simulator cannot always resolve the Mac's loopback interface as
        // `localhost`. Test launches can provide the host endpoint without
        // changing the persisted production default or the shared C client.
        var simulatorOverrides: [String: Any] = [:]
        if let value = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--ios-address=") }) {
            simulatorOverrides["address"] = String(value.dropFirst("--ios-address=".count))
        }
        if let value = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--ios-port=") }),
           let port = Int(value.dropFirst("--ios-port=".count)) {
            simulatorOverrides["port"] = port
        }
        if let value = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--ios-password=") }) {
            simulatorOverrides["password"] = String(value.dropFirst("--ios-password=".count))
        }
        #endif
        var persistedValues = UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch")
            .flatMap { try? JSONSerialization.jsonObject(with: $0) } as? [String: Any]
            ?? [:]
        #if targetEnvironment(simulator)
        simulatorOverrides.forEach { persistedValues[$0.key] = $0.value }
        #endif
        if JSONSerialization.isValidJSONObject(persistedValues),
           let optionsData = try? JSONSerialization.data(withJSONObject: persistedValues),
           let optionsJSON = String(data: optionsData, encoding: .utf8) {
            optionsJSON.withCString { asciichat_ios_set_options_json($0) }
        }
        let launchAddress = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--ios-address=") })
            .map { String($0.dropFirst("--ios-address=".count)) }
        let launchPort = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--ios-port=") })
            .flatMap { Int($0.dropFirst("--ios-port=".count)) }
        let serverAddress = launchAddress ?? (persistedValues["address"] as? String ?? "")
        let serverPort = launchPort ?? ((persistedValues["port"] as? NSNumber)?.intValue ?? 27224)
        let endpoint: String
        if serverAddress.isEmpty {
            endpoint = ""
        } else if serverAddress.hasPrefix("tcp://") || serverAddress.hasPrefix("ws://") ||
                  serverAddress.hasPrefix("wss://") || serverAddress.hasPrefix("quic://") {
            // Explicit transport URLs carry their own endpoint. Appending the
            // numeric option here would produce an invalid host:port:port
            // endpoint and would destroy the requested transport selection.
            endpoint = serverAddress
        } else {
            endpoint = "\(serverAddress):\(serverPort)"
        }
        endpoint.withCString { asciichat_ios_set_server_address($0) }
        sessionModel.start(mode: selectedMode)
        let launchSession = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--ios-session=") })
            .map { String($0.dropFirst("--ios-session=".count)) }
        let sessionString = launchSession ?? (UserDefaults.standard.data(forKey: "ascii-chat.ios.options.patch")
            .flatMap { try? JSONSerialization.jsonObject(with: $0) } as? [String: Any])?["session_string"] as? String ?? ""
        let nativeSessionString = selectedMode == .discovery && !discoveryCode.isEmpty ? discoveryCode : sessionString
        nativeSessionString.withCString { asciichat_ios_set_session_string($0) }
        IOSRootViewController.sharedSessionActive = true
        NotificationCenter.default.post(name: .iosSessionStarted, object: nil)
        launchMessage = "Starting \(selectedMode.title.lowercased())…"
        didStart = true
        sessionStarted = true
        sessionStopping = false
        sessionEndPublished = false
        ios_render_bridge_reset()
        _ = platform_enable_keepawake()
        DispatchQueue.global(qos: .userInitiated).async {
            let result = asciichat_ios_main(selectedMode.rawValue)
            DispatchQueue.main.async {
                // A finished native mode must not leave its last frame in the
                // shared Metal bridge while the selector/settings view is
                // visible or when the next mode is launched.
                ios_render_bridge_reset()
                sessionModel.finish(result: Int32(result))
                if selectedMode == .discovery {
                    if result == 0 {
                        sessionModel.discoveryJoinSucceeded()
                    } else {
                        let error = asciichat_ios_last_error().map(String.init(cString:)) ?? "Discovery join failed."
                        sessionModel.discoveryJoinFailed(error)
                    }
                }
                if !sessionEndPublished {
                    sessionEndPublished = true
                    NotificationCenter.default.post(name: .iosSessionEnded, object: nil)
                }
                if result == 0 {
                    launchMessage = "Session ended"
                } else if let error = asciichat_ios_last_error() {
                    launchMessage = String(cString: error)
                } else {
                    launchMessage = "Session failed (\(result))"
                }
                sessionStarted = false
            }
        }
    }

#if ASCIICHAT_IOS_SIMULATOR
    private func startSimulatorSessionIfNeeded() {
        if !sessionStarted { startSelectedSession() }
    }
#endif

    private func stopSelectedSession() {
        guard sessionStarted, !sessionStopping else { return }
        sessionStopping = true
        sessionModel.stopRequested()
        launchMessage = "Stopping \(selectedMode.title.lowercased())…"
        asciichat_ios_request_stop()
        platform_disable_keepawake()
    }

    private func selectTUI(_ item: TUISwitcherItem) {
        activeTUI = item
        asciichat_ios_clear_tui_surface()
        let index: Int32
        switch item {
        case .help: index = 0
        case .logs: index = 1
        case .stats: index = 2
        case .sync: index = 3
        case .errors: index = 4
        case .update: index = 5
        case .media: index = 6
        }
        asciichat_ios_activate_tui(index)
        let bytes = item == .media ? Array(item.keyBytes.utf8) : []
        bytes.withUnsafeBytes { rawBuffer in
            guard let baseAddress = rawBuffer.baseAddress, !bytes.isEmpty else { return }
            _ = ios_stdin_bridge_push(baseAddress, bytes.count)
        }
        // Let the native input loop consume the shortcut and publish its first
        // frame before removing the selector from above the render bridge.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.12) {
            asciichat_ios_clear_tui_surface()
            asciichat_ios_redraw_tui()
            showTUISwitcher = false
        }
    }

    private func disableTUI() {
        asciichat_ios_deactivate_tui()
        activeTUI = nil
    }

    private var sessionView: some View {
        GeometryReader { proxy in
            ZStack {
                CameraAsciiView()
                    .frame(width: proxy.size.width, height: proxy.size.height)
                if let activeTUI {
                    VStack {
                        HStack {
                            Spacer()
                            Button("Disable TUI") { disableTUI() }
                                .font(.subheadline.weight(.bold))
                                .foregroundStyle(Color.white)
                                .padding(.horizontal, 14)
                                .frame(height: 42)
                                .background(IOSTheme.red, in: Capsule())
                                .accessibilityLabel("Disable \(activeTUI.title) TUI")
                        }
                        .padding(.top, 62)
                        .padding(.horizontal, 14)
                        Spacer()
                    }
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(Color.black)
        .ignoresSafeArea()
    }

    private var settingsView: some View {
        VStack(spacing: 0) {
            HStack(spacing: 0) {
                Text("ascii").foregroundStyle(IOSTheme.websiteCyan)
                Text("-").foregroundStyle(IOSTheme.websiteGray)
                Text("chat").foregroundStyle(IOSTheme.websiteTeal)
            }
            .font(.system(size: 48, weight: .black, design: .rounded))
            .shadow(color: IOSTheme.websiteCyan.opacity(0.22), radius: 12)
            Text("Video chat in your terminal")
                .font(.system(size: 18, weight: .medium, design: .rounded))
                .foregroundStyle(IOSTheme.muted)
                .padding(.top, 8)
            Text("Choose a mode to start")
                .font(.headline)
                .foregroundStyle(Color.white)
                .padding(.top, 30)
                .padding(.bottom, 14)
            HStack(spacing: 6) {
                ForEach(IOSMode.allCases) { mode in
                    Button { selectedMode = mode } label: {
                        Text(mode.title)
                            .font(.system(size: 14, weight: .semibold, design: .rounded))
                            .lineLimit(1)
                            .minimumScaleFactor(0.8)
                            .frame(maxWidth: .infinity, minHeight: 44)
                    }
                    .buttonStyle(IOSModeButtonStyle(selected: selectedMode == mode, enabled: mode.isImplemented))
                    .disabled(!mode.isImplemented)
                }
            }
            .accessibilityLabel("Session mode")
            .accessibilityHint("Choose mirror, client, or discovery mode")
            if selectedMode == .discovery {
                VStack(alignment: .leading, spacing: 8) {
                    Text("ACDS discovery code")
                        .font(.subheadline.weight(.semibold))
                        .foregroundStyle(IOSTheme.muted)
                    TextField("Enter code", text: $discoveryCode)
                        .textInputAutocapitalization(.characters)
                        .autocorrectionDisabled()
                        .textFieldStyle(.roundedBorder)
                        .onChange(of: discoveryCode) { _, value in
                            UserDefaults.standard.set(value, forKey: "ascii-chat.ios.discovery-code")
                        }
                    if case .failed = sessionModel.discoveryJoin {
                        Button("Retry joining") { startSelectedSession() }
                            .buttonStyle(.borderedProminent)
                    }
                }
                .padding(.top, 12)
            }
            if !audioDevices.isEmpty {
                VStack(alignment: .leading, spacing: 8) {
                    Text("Microphone")
                        .font(.subheadline.weight(.semibold))
                        .foregroundStyle(IOSTheme.muted)
                    Picker("Audio route", selection: $selectedAudioDevice) {
                        ForEach(audioDevices.indices, id: \.self) { index in
                            Text(audioDevices[index].hasPrefix("Microphone") ? String(audioDevices[index].dropFirst("Microphone".count)) : audioDevices[index])
                                .tag(Int32(index))
                        }
                    }
                    .labelsHidden()
                    .pickerStyle(.menu)
                    .tint(IOSTheme.cyan)
                    .onChange(of: selectedAudioDevice) { _, device in
                        guard asciichat_ios_audio_select_device(device) == 0 else { return }
                        UserDefaults.standard.set(Int(device), forKey: "ascii-chat.ios.audio-device-index")
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.top, 18)
            }
            Button("Start \(selectedMode.title.lowercased())") { startSelectedSession() }
                .font(.headline)
                .foregroundStyle(Color.white)
                .frame(maxWidth: .infinity, minHeight: 50)
                .background(LinearGradient(colors: [IOSTheme.teal, IOSTheme.cyan, IOSTheme.purple], startPoint: .leading, endPoint: .trailing), in: RoundedRectangle(cornerRadius: 14))
                .disabled(!selectedMode.isImplemented || sessionStarted || sessionStopping)
                .padding(.top, 22)
            if !launchMessage.isEmpty {
                Text(launchMessage)
                    .font(.caption)
                    .foregroundStyle(IOSTheme.muted)
                    .multilineTextAlignment(.center)
                    .lineLimit(4)
                    .fixedSize(horizontal: false, vertical: true)
                    .padding(.top, 10)
            }
            if didStart {
                Text(asciichat_ios_is_running() != 0 ? "Native session running" : "Native session stopped (\(asciichat_ios_last_result()))")
                    .font(.caption2)
                    .foregroundStyle(.secondary)
                    .id(lifecycleTick)
            }
        }
        .padding(.horizontal, 20)
        .padding(.vertical, 28)
    }

    private func refreshAudioDevices() {
        let count = max(0, Int(asciichat_ios_audio_device_count()))
        audioDevices = (0 ..< count).compactMap { index in
            guard let pointer = asciichat_ios_audio_device_name(Int32(index)) else { return nil }
            return String(cString: pointer)
        }
        let savedIndex = Int32(UserDefaults.standard.integer(forKey: "ascii-chat.ios.audio-device-index"))
        let nextIndex = audioDevices.isEmpty ? 0 : min(max(savedIndex, 0), Int32(audioDevices.count - 1))
        if selectedAudioDevice != nextIndex {
            selectedAudioDevice = nextIndex
        }
        _ = asciichat_ios_audio_select_device(nextIndex)
    }

    private var commandBar: some View {
        HStack(spacing: 10) {
            TextField("Send command or answer", text: $commandLine)
                .textFieldStyle(.roundedBorder)
                .focused($commandFieldFocused)
                .submitLabel(.send)
                .onSubmit(sendCommand)
            Button("Send", action: sendCommand)
                .buttonStyle(.borderedProminent)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
        .background(.ultraThinMaterial)
    }

    private func sendCommand() {
        let text = commandLine + "\n"
        text.withCString { pointer in
            _ = ios_stdin_bridge_push(pointer, text.utf8.count)
        }
        commandLine = ""
    }

    var body: some View {
        GeometryReader { proxy in
            ZStack {
                IOSTheme.background.ignoresSafeArea()
                    if sessionStarted || sessionStopping {
                        sessionView
                    } else {
                        settingsView
                    }
                }
            .frame(width: proxy.size.width, height: proxy.size.height)
        }
        .ignoresSafeArea()
        .safeAreaInset(edge: .bottom, spacing: 0) {
            if sessionStarted && !sessionStopping && activeTUI == .media {
                commandBar
            }
        }
        .onAppear {
            if ProcessInfo.processInfo.arguments.contains("--auto-open-settings") {
                // Present after the root view has entered a window. Setting a
                // sheet binding synchronously from onAppear can be dropped by
                // SwiftUI before the presentation host exists.
                DispatchQueue.main.async {
                    showSettings = true
                }
            }
            if ProcessInfo.processInfo.arguments.contains("--auto-start-mirror") && !didStart {
                selectedMode = .mirror
                // Let the Metal view complete its first layout pass so the C
                // terminal receives the actual drawable grid dimensions.
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
                    guard !didStart else { return }
                    startSelectedSession()
                    if let value = ProcessInfo.processInfo.arguments.first(where: { $0.hasPrefix("--auto-tui=") })?.split(separator: "=", maxSplits: 1).last,
                       let item = TUISwitcherItem(rawValue: String(value)) {
                        DispatchQueue.main.asyncAfter(deadline: .now() + 3.0) {
                            selectTUI(item)
                        }
                    }
                    if ProcessInfo.processInfo.arguments.contains("--auto-open-tui") {
                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) {
                            showTUISwitcher = true
                        }
                    }
                }
            }
            if ProcessInfo.processInfo.arguments.contains("--auto-start-client") && !didStart,
               IOSMode.client.isImplemented {
                selectedMode = .client
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
                    guard !didStart else { return }
                    startSelectedSession()
                }
            }
            if ProcessInfo.processInfo.arguments.contains("--auto-start-discovery") && !didStart,
               IOSMode.discovery.isImplemented {
                selectedMode = .discovery
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
                    guard !didStart else { return }
                    startSelectedSession()
                }
            }
        }
        .task {
            for await status in sessionModel.events() {
                if case .finished = status {
                    lifecycleTick &+= 1
                }
            }
        }
        .onReceive(Timer.publish(every: 0.25, on: .main, in: .common).autoconnect()) { _ in
            lifecycleTick &+= 1
            refreshAudioDevices()
            if sessionStarted && asciichat_ios_is_running() != 0 {
                sessionModel.markRunning()
            }
            if sessionStopping && asciichat_ios_is_running() == 0 {
                sessionStopping = false
                sessionStarted = false
                didStart = false
                launchMessage = ""
                if !sessionEndPublished {
                    sessionEndPublished = true
                    NotificationCenter.default.post(name: .iosSessionEnded, object: nil)
                }
            } else if sessionStarted && asciichat_ios_is_running() == 0 {
                sessionStarted = false
                launchMessage = "Session ended"
                if !sessionEndPublished {
                    sessionEndPublished = true
                    NotificationCenter.default.post(name: .iosSessionEnded, object: nil)
                }
            }
        }
        .onChange(of: scenePhase) { _, phase in
            switch phase {
            case .active:
                if sessionStarted { _ = platform_enable_keepawake() }
            case .background, .inactive:
                platform_disable_keepawake()
            @unknown default:
                break
            }
        }
        .onDisappear {
            platform_disable_keepawake()
        }
        .preferredColorScheme(.dark)
        .onReceive(NotificationCenter.default.publisher(for: .iosStopSession)) { _ in
            stopSelectedSession()
        }
        .onReceive(NotificationCenter.default.publisher(for: .iosAudioDevicesChanged)) { _ in
            refreshAudioDevices()
        }
        .overlay(alignment: .topLeading) {
            HStack(spacing: 4) {
                Button { showSettings = true } label: {
                    Image(systemName: "gearshape.fill")
                        .font(.system(size: 20, weight: .semibold))
                        .foregroundStyle(IOSTheme.websiteCyan.opacity(0.9))
                        .frame(width: 56, height: 56)
                        .contentShape(Rectangle())
                }
                .accessibilityLabel("Settings")
                if sessionStarted {
                    Button { showTUISwitcher = true } label: {
                        Image(systemName: "rectangle.3.group.fill")
                            .font(.system(size: 20, weight: .semibold))
                            .foregroundStyle(IOSTheme.websiteTeal.opacity(0.95))
                            .frame(width: 56, height: 56)
                            .contentShape(Rectangle())
                    }
                    .accessibilityLabel("TUI switcher")
                }
            }
            .padding(.top, 8)
            .padding(.leading, 8)
        }
        .sheet(isPresented: $showSettings) {
            IOSSettingsView(
                onClose: { showSettings = false },
                applyJSON: applySettings,
                renderFontSizeChanged: { fontSize in
                    UserDefaults.standard.set(fontSize, forKey: "ascii-chat.ios.render-font-size")
                    configureRenderBridge(fontSize: fontSize)
                },
                audioDevices: audioDevices,
                selectedAudioDevice: $selectedAudioDevice,
                refreshAudioDevices: refreshAudioDevices
            )
        }
        .fullScreenCover(isPresented: $showTUISwitcher) {
            TUISwitcher(onSelect: selectTUI, onClose: { showTUISwitcher = false })
        }
    }
}

@main
final class AsciiChatAppDelegate: UIResponder, UIApplicationDelegate {
    func application(_ application: UIApplication, supportedInterfaceOrientationsFor window: UIWindow?) -> UIInterfaceOrientationMask {
        return IOSRootViewController.sharedSessionActive ? [.portrait, .landscapeLeft, .landscapeRight] : .portrait
    }

    func application(_ application: UIApplication, configurationForConnecting connectingSceneSession: UISceneSession, options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let configuration = UISceneConfiguration(name: "Default Configuration", sessionRole: connectingSceneSession.role)
        configuration.delegateClass = AsciiChatSceneDelegate.self
        return configuration
    }
}

private final class IOSRootViewController: UIViewController {
    weak var closeButton: UIButton?
    static var sharedSessionActive = false
    private var sessionActive = false

    override var supportedInterfaceOrientations: UIInterfaceOrientationMask {
        return (sessionActive || Self.sharedSessionActive) ? [.portrait, .landscapeLeft, .landscapeRight] : .portrait
    }

    override var preferredInterfaceOrientationForPresentation: UIInterfaceOrientation {
        return .portrait
    }

    override func viewDidLoad() {
        super.viewDidLoad()
        if Self.sharedSessionActive {
            self.sessionActive = true
            self.closeButton?.isHidden = false
            self.setNeedsUpdateOfSupportedInterfaceOrientations()
        }
        NotificationCenter.default.addObserver(forName: .iosSessionStarted, object: nil, queue: .main) { [weak self] _ in
            guard let self else { return }
            self.sessionActive = true
            self.closeButton?.isHidden = false
            self.setNeedsUpdateOfSupportedInterfaceOrientations()
        }
#if targetEnvironment(simulator) && CMAKE_BUILD_TYPE_DEBUG
        CFNotificationCenterAddObserver(
            CFNotificationCenterGetDarwinNotifyCenter(),
            Unmanaged.passUnretained(self).toOpaque(),
            { _, _, _, _, _ in
                ios_render_bridge_fail_next_create_for_test()
                NSLog("iOS test hook armed: fail next renderer allocation")
            },
            "com.ascii-chat.ios.fail-next-resize" as CFString,
            nil,
            .deliverImmediately
        )
#endif
#if targetEnvironment(simulator)
        for (name, mask) in [
            ("com.ascii-chat.ios.rotate-landscape", UIInterfaceOrientationMask.landscapeLeft),
            ("com.ascii-chat.ios.rotate-portrait", UIInterfaceOrientationMask.portrait),
        ] {
            CFNotificationCenterAddObserver(
                CFNotificationCenterGetDarwinNotifyCenter(),
                Unmanaged.passUnretained(self).toOpaque(),
                { _, observer, name, _, _ in
                    guard let observer, let name else { return }
                    let vc = Unmanaged<IOSRootViewController>.fromOpaque(observer).takeUnretainedValue()
                    let isLandscape = (name.rawValue as String).hasSuffix("landscape")
                    DispatchQueue.main.async {
                        vc.setNeedsUpdateOfSupportedInterfaceOrientations()
                        if #available(iOS 16.0, *), let scene = vc.view.window?.windowScene {
                            let targetMask: UIInterfaceOrientationMask = isLandscape ? .landscapeLeft : .portrait
                            scene.requestGeometryUpdate(.iOS(interfaceOrientations: targetMask)) { error in
                                NSLog("iOS sim rotate error: %@", error.localizedDescription)
                            }
                        }
                    }
                },
                name as CFString,
                nil,
                .deliverImmediately
            )
            _ = mask
        }
#endif
        NotificationCenter.default.addObserver(forName: .iosSessionEnded, object: nil, queue: .main) { [weak self] _ in
            guard let self else { return }
            Self.sharedSessionActive = false
            self.sessionActive = false
            self.closeButton?.isHidden = true
            self.setNeedsUpdateOfSupportedInterfaceOrientations()
            if #available(iOS 16.0, *), let scene = self.view.window?.windowScene {
                scene.requestGeometryUpdate(.iOS(interfaceOrientations: .portrait)) { error in
                    NSLog("iOS return-to-portrait error: %@", error.localizedDescription)
                }
            }
        }
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        if let closeButton {
            let statusHeight = view.window?.windowScene?.statusBarManager?.statusBarFrame.height ?? 0
            closeButton.frame = CGRect(x: view.bounds.maxX - 64,
                                        y: statusHeight + 4,
                                        width: 56,
                                        height: 56)
            NSLog("iOS root bounds=(%.1f,%.1f) safeArea=(%.1f,%.1f,%.1f,%.1f) close=(%.1f,%.1f,%.1f,%.1f)",
                  view.bounds.width, view.bounds.height, view.safeAreaInsets.top, view.safeAreaInsets.left,
                  view.safeAreaInsets.bottom, view.safeAreaInsets.right, closeButton.frame.origin.x,
                  closeButton.frame.origin.y, closeButton.frame.width, closeButton.frame.height)
        }
    }
}

final class AsciiChatSceneDelegate: UIResponder, UIWindowSceneDelegate {
    var window: UIWindow?

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options connectionOptions: UIScene.ConnectionOptions) {
        guard let windowScene = scene as? UIWindowScene else { return }
        let window = UIWindow(windowScene: windowScene)
        NSLog("iOS scene coordinate=(%.1f,%.1f) screen=(%.1f,%.1f) native=(%.1f,%.1f) scale=%.2f idiom=%ld",
              windowScene.coordinateSpace.bounds.width, windowScene.coordinateSpace.bounds.height,
              windowScene.screen.bounds.width, windowScene.screen.bounds.height,
              windowScene.screen.nativeBounds.width, windowScene.screen.nativeBounds.height,
              windowScene.screen.scale,
              windowScene.traitCollection.userInterfaceIdiom.rawValue)
        window.backgroundColor = UIColor(red: 0.035, green: 0.047, blue: 0.10, alpha: 1)
        let root = IOSRootViewController()
        root.view.backgroundColor = window.backgroundColor
        window.rootViewController = root
        self.window = window
        window.makeKeyAndVisible()

        let hosting = UIHostingController(rootView: ContentView())
        hosting.view.backgroundColor = window.backgroundColor
        root.addChild(hosting)
        hosting.view.translatesAutoresizingMaskIntoConstraints = false
        hosting.edgesForExtendedLayout = [.top, .bottom, .left, .right]
        hosting.additionalSafeAreaInsets = .zero
        let keyboardHandler = IOSKeyboardHandler(frame: .zero)
        keyboardHandler.translatesAutoresizingMaskIntoConstraints = false
        keyboardHandler.isAccessibilityElement = false
        root.view.addSubview(keyboardHandler)
        root.view.addSubview(hosting.view)
        NSLayoutConstraint.activate([
            keyboardHandler.leadingAnchor.constraint(equalTo: root.view.leadingAnchor),
            keyboardHandler.trailingAnchor.constraint(equalTo: root.view.trailingAnchor),
            keyboardHandler.topAnchor.constraint(equalTo: root.view.topAnchor),
            keyboardHandler.bottomAnchor.constraint(equalTo: root.view.bottomAnchor),
            hosting.view.leadingAnchor.constraint(equalTo: root.view.leadingAnchor),
            hosting.view.trailingAnchor.constraint(equalTo: root.view.trailingAnchor),
            hosting.view.topAnchor.constraint(equalTo: root.view.topAnchor),
            hosting.view.bottomAnchor.constraint(equalTo: root.view.bottomAnchor),
        ])
        hosting.didMove(toParent: root)

        let closeButton = UIButton(type: .system)
        closeButton.translatesAutoresizingMaskIntoConstraints = false
        closeButton.setImage(UIImage(systemName: "xmark"), for: .normal)
        closeButton.tintColor = UIColor.red.withAlphaComponent(0.5)
        closeButton.isHidden = true
        closeButton.accessibilityLabel = "Stop session"
        closeButton.addAction(UIAction { _ in
            NotificationCenter.default.post(name: .iosStopSession, object: nil)
        }, for: .primaryActionTriggered)
        window.addSubview(closeButton)
        root.closeButton = closeButton
        NSLayoutConstraint.activate([
            closeButton.topAnchor.constraint(equalTo: window.safeAreaLayoutGuide.topAnchor, constant: 4),
            closeButton.trailingAnchor.constraint(equalTo: window.trailingAnchor, constant: -8),
            closeButton.widthAnchor.constraint(equalToConstant: 56),
            closeButton.heightAnchor.constraint(equalToConstant: 56),
        ])
        window.setNeedsLayout()
        NSLog("iOS final window frame=(%.1f,%.1f,%.1f,%.1f) root frame=(%.1f,%.1f,%.1f,%.1f)",
              window.frame.origin.x, window.frame.origin.y, window.frame.width, window.frame.height,
              root.view.frame.origin.x, root.view.frame.origin.y, root.view.frame.width, root.view.frame.height)
    }
}
