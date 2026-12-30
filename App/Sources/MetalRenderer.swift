import MetalKit
import SwiftUI

/// Draws the engine's 640-wide frame: optional field blend, FXAA at source size, then one upscale
/// with sharpening and colour. The shaders are compiled at launch from source so the project does
/// not depend on Xcode's separately installed Metal toolchain.
final class MetalRenderer: NSObject, MTKViewDelegate {
    private struct Uniforms {
        var sourceSize: SIMD2<Float> = .zero
        var scale: SIMD2<Float> = .zero
        var scaling: Int32 = 0
        var fxaa: Int32 = 0
        var deinterlace: Int32 = 0
        var clarity: Float = 0
        var vivid: Float = 0
    }

    var settings = Settings()
    private let device: MTLDevice
    private let queue: MTLCommandQueue
    private let clean: MTLRenderPipelineState
    private let present: MTLRenderPipelineState
    private var frame: MTLTexture?
    private var cleaned: MTLTexture?
    private var pixels = [UInt8](repeating: 0, count: 640 * 512 * 4)
    private var width: UInt32 = 0, height: UInt32 = 0, serial: UInt64 = 0

    init?(view: MTKView) {
        guard let device = view.device, let queue = device.makeCommandQueue() else { return nil }
        self.device = device
        self.queue = queue
        do {
            let library = try device.makeLibrary(source: Self.shaders, options: nil)
            func pipeline(_ fragment: String, _ format: MTLPixelFormat) throws -> MTLRenderPipelineState {
                let descriptor = MTLRenderPipelineDescriptor()
                descriptor.vertexFunction = library.makeFunction(name: "fullscreen")
                descriptor.fragmentFunction = library.makeFunction(name: fragment)
                descriptor.colorAttachments[0].pixelFormat = format
                return try device.makeRenderPipelineState(descriptor: descriptor)
            }
            clean = try pipeline("clean", .rgba8Unorm)
            present = try pipeline("present", view.colorPixelFormat)
        } catch {
            NSLog("metal: %@", error.localizedDescription)
            return nil
        }
    }

    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}

    private func upload() {
        guard port_video_copy(&pixels, pixels.count, &width, &height, &serial) else { return }
        let w = Int(width), h = Int(height)
        if frame?.width != w || frame?.height != h {
            let descriptor = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: w, height: h, mipmapped: false)
            descriptor.usage = [.shaderRead, .renderTarget]
            cleaned = device.makeTexture(descriptor: descriptor)
        }
        // A fresh texture per frame avoids writing one the GPU is still reading.
        let descriptor = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .rgba8Unorm, width: w, height: h, mipmapped: false)
        frame = device.makeTexture(descriptor: descriptor)
        frame?.replace(region: MTLRegionMake2D(0, 0, w, h), mipmapLevel: 0, withBytes: pixels, bytesPerRow: w * 4)
    }

    func draw(in view: MTKView) {
        upload()
        guard let pass = view.currentRenderPassDescriptor, let drawable = view.currentDrawable, let commands = queue.makeCommandBuffer() else { return }
        pass.colorAttachments[0].clearColor = MTLClearColor(red: 0, green: 0, blue: 0, alpha: 1)

        if let frame, let cleaned {
            let target = view.drawableSize
            let aspect = settings.wide ? 16.0 / 9.0 : 4.0 / 3.0 // PS2 pixels are not square
            let fitted = min(target.width, target.height * aspect)
            var uniforms = Uniforms()
            uniforms.sourceSize = SIMD2(Float(frame.width), Float(frame.height))
            uniforms.scale = SIMD2(Float(fitted / target.width), Float(fitted / aspect / target.height))
            uniforms.scaling = settings.scaling == .nearest ? 0 : settings.scaling == .bilinear ? 1 : 2
            uniforms.fxaa = settings.smoothing == .fxaa ? 1 : 0
            uniforms.deinterlace = settings.deinterlace ? 1 : 0
            uniforms.clarity = settings.clarity ? 0.35 : 0
            uniforms.vivid = settings.vivid ? 0.25 : 0

            func run(_ pass: MTLRenderPassDescriptor, _ pipeline: MTLRenderPipelineState, _ texture: MTLTexture) {
                guard let encoder = commands.makeRenderCommandEncoder(descriptor: pass) else { return }
                encoder.setRenderPipelineState(pipeline)
                encoder.setVertexBytes(&uniforms, length: MemoryLayout<Uniforms>.stride, index: 0)
                encoder.setFragmentBytes(&uniforms, length: MemoryLayout<Uniforms>.stride, index: 0)
                encoder.setFragmentTexture(texture, index: 0)
                encoder.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: 4)
                encoder.endEncoding()
            }
            var input = frame
            if uniforms.fxaa != 0 || uniforms.deinterlace != 0 {
                let first = MTLRenderPassDescriptor()
                first.colorAttachments[0].texture = cleaned
                first.colorAttachments[0].loadAction = .dontCare
                first.colorAttachments[0].storeAction = .store
                let scale = uniforms.scale
                uniforms.scale = SIMD2(1, 1)
                run(first, clean, frame)
                uniforms.scale = scale
                input = cleaned
            }
            run(pass, present, input)
        } else {
            commands.makeRenderCommandEncoder(descriptor: pass)?.endEncoding()
        }
        commands.present(drawable)
        commands.commit()
    }

    private static let shaders = """
    #include <metal_stdlib>
    using namespace metal;
    struct Uniforms { float2 sourceSize; float2 scale; int scaling; int fxaa; int deinterlace; float clarity; float vivid; };
    struct Varyings { float4 position [[position]]; float2 uv; };
    constexpr sampler smooth(filter::linear, address::clamp_to_edge);
    constexpr sampler blocky(filter::nearest, address::clamp_to_edge);

    vertex Varyings fullscreen(uint id [[vertex_id]], constant Uniforms &u [[buffer(0)]]) {
        float2 corner = float2(id & 1, id >> 1);
        Varyings out;
        out.position = float4((corner * 2 - 1) * u.scale, 0, 1);
        out.uv = float2(corner.x, 1 - corner.y);
        return out;
    }

    static float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }

    static float3 field(texture2d<float> t, float2 uv, constant Uniforms &u) {
        float3 c = t.sample(smooth, uv).rgb;
        if (u.deinterlace == 0) return c;
        float2 line = float2(0, 1 / u.sourceSize.y);
        return c * 0.5 + (t.sample(smooth, uv - line).rgb + t.sample(smooth, uv + line).rgb) * 0.25;
    }

    // Edge blend along the local gradient, limited to the neighbourhood's brightness range.
    fragment float4 clean(Varyings in [[stage_in]], constant Uniforms &u [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
        float2 px = 1 / u.sourceSize;
        float3 m = field(t, in.uv, u);
        if (u.fxaa == 0) return float4(m, 1);
        float nw = luma(field(t, in.uv + px * float2(-1, -1), u)), ne = luma(field(t, in.uv + px * float2(1, -1), u));
        float sw = luma(field(t, in.uv + px * float2(-1, 1), u)), se = luma(field(t, in.uv + px * float2(1, 1), u));
        float mid = luma(m);
        float low = min(mid, min(min(nw, ne), min(sw, se))), high = max(mid, max(max(nw, ne), max(sw, se)));
        if (high - low < max(0.03, high * 0.12)) return float4(m, 1);
        float2 dir = float2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
        float reduce = max((nw + ne + sw + se) * 0.03125, 0.0078125);
        dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8.0, 8.0) * px;
        float3 a = 0.5 * (field(t, in.uv - dir / 6, u) + field(t, in.uv + dir / 6, u));
        float3 b = a * 0.5 + 0.25 * (field(t, in.uv - dir / 2, u) + field(t, in.uv + dir / 2, u));
        float lb = luma(b);
        return float4(lb < low || lb > high ? a : b, 1);
    }

    fragment float4 present(Varyings in [[stage_in]], constant Uniforms &u [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
        float2 uv = in.uv;
        if (u.scaling == 2) { // bilinear only across the one output pixel where two texels meet
            float2 texel = uv * u.sourceSize - 0.5;
            float2 base = floor(texel);
            float2 f = clamp((texel - base - 0.5) / max(fwidth(texel), 1e-4) + 0.5, 0.0, 1.0);
            uv = (base + f + 0.5) / u.sourceSize;
        }
        float3 c = u.scaling == 0 ? t.sample(blocky, uv).rgb : t.sample(smooth, uv).rgb;
        if (u.clarity > 0) {
            float2 px = 1 / u.sourceSize;
            float3 n = t.sample(smooth, uv - float2(0, px.y)).rgb, s = t.sample(smooth, uv + float2(0, px.y)).rgb;
            float3 w = t.sample(smooth, uv - float2(px.x, 0)).rgb, e = t.sample(smooth, uv + float2(px.x, 0)).rgb;
            float3 low = min(c, min(min(n, s), min(w, e))), high = max(c, max(max(n, s), max(w, e)));
            c = clamp(c + (c - (n + s + w + e) * 0.25) * u.clarity, low, high); // no halos
        }
        if (u.vivid > 0) {
            float spread = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
            c = mix(float3(luma(c)), c, 1 + u.vivid * (1 - spread));
            c = mix(c, c * c * (3 - 2 * c), u.vivid);
        }
        return float4(saturate(c), 1);
    }
    """
}

struct MetalSurface: UIViewRepresentable {
    let settings: Settings

    func makeCoordinator() -> Coordinator { Coordinator() }
    final class Coordinator { var renderer: MetalRenderer? }

    func makeUIView(context: Context) -> ScaledMetalView {
        let view = ScaledMetalView(frame: .zero, device: MTLCreateSystemDefaultDevice())
        view.colorPixelFormat = .bgra8Unorm
        view.autoResizeDrawable = false
        view.isOpaque = true
        context.coordinator.renderer = MetalRenderer(view: view)
        view.delegate = context.coordinator.renderer
        return view
    }

    func updateUIView(_ view: ScaledMetalView, context: Context) {
        context.coordinator.renderer?.settings = settings
        view.outputScale = settings.outputScale
        view.preferredFramesPerSecond = settings.frameRate
        port_video_set_present_rate(UInt32(settings.frameRate))
    }
}

/// Renders at 1x to 4x of the PS2's 448 lines, never above the panel's own resolution.
final class ScaledMetalView: MTKView {
    var outputScale = 3 { didSet { setNeedsLayout() } }

    override func layoutSubviews() {
        super.layoutSubviews()
        guard bounds.height > 0 else { return }
        let native = bounds.height * (window?.screen.nativeScale ?? 2)
        let height = min(native, CGFloat(448 * outputScale))
        drawableSize = CGSize(width: (bounds.width / bounds.height * height).rounded(), height: height.rounded())
    }
}
