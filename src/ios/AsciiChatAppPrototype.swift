import CoreGraphics
import Foundation
import SwiftUI

@_silgen_name("asciichat_ios_test_frame")
private func asciichat_ios_test_frame(
    _ pixels: UnsafeMutablePointer<UInt32>,
    _ capacity: Int,
    _ width: UnsafeMutablePointer<Int32>,
    _ height: UnsafeMutablePointer<Int32>
) -> Int32

private struct RenderPreview: View {
    @State private var image: CGImage?

    var body: some View {
        ZStack {
            Color.black.ignoresSafeArea()
            if let image {
                Image(decorative: image, scale: 1)
                    .interpolation(.none)
                    .resizable()
                    .aspectRatio(contentMode: .fit)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Color.black)
            } else {
                VStack(spacing: 16) {
                    Text("ascii-chat")
                        .font(.system(size: 42, weight: .bold, design: .rounded))
                        .foregroundStyle(.cyan)
                    Text("Video chat in your terminal")
                        .foregroundStyle(.pink)
                    Button("Render test pattern") { image = makeTestFrame() }
                        .buttonStyle(.borderedProminent)
                }
            }
        }
        .task { image = makeTestFrame() }
    }

    private func makeTestFrame() -> CGImage? {
        let capacity = 160 * 100
        var pixels = Array(repeating: UInt32(0), count: capacity)
        var width: Int32 = 0
        var height: Int32 = 0
        let emitted = pixels.withUnsafeMutableBufferPointer {
            asciichat_ios_test_frame($0.baseAddress!, capacity, &width, &height)
        }
        guard emitted != 0, width > 0, height > 0 else { return nil }
        let bytes = pixels.withUnsafeBytes { Data($0.prefix(Int(width * height * 4))) }
        guard let provider = CGDataProvider(data: bytes as CFData) else { return nil }
        return CGImage(
            width: Int(width), height: Int(height), bitsPerComponent: 8,
            bitsPerPixel: 32, bytesPerRow: Int(width) * 4,
            space: CGColorSpaceCreateDeviceRGB(),
            bitmapInfo: [.byteOrder32Little, CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedFirst.rawValue)],
            provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent)
    }
}

@main
struct AsciiChatApp: App {
    var body: some Scene {
        WindowGroup { RenderPreview() }
    }
}
