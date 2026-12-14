// Filament's Java API, as the app calls it, over Filament's own WebAssembly build of the same
// version (1.81.1). Each class holds the JavaScript object and forwards; where the two APIs
// differ (entities, enums, buffers, option objects) the difference is made up here.
@file:Suppress("unused", "UNUSED_PARAMETER", "MemberVisibilityCanBePrivate")
package com.google.android.filament

import java.nio.ByteBuffer
import org.w3c.dom.HTMLCanvasElement
import org.truehorizon.web.jvm.Runnable

@JsName("Filament") external val FilamentJs: dynamic

object Filament {
    /** Filament.init has been run by the page before anything here is made. */
    fun init() {}
    /** The canvas the engine draws into, set by the page first. */
    lateinit var canvas: HTMLCanvasElement
}

private fun obj(): dynamic = js("({})")
internal inline fun <T> guard(name: String, block: () -> T): T = try { block() } catch (e: dynamic) { console.error("filament: $name failed", e); throw e }
private fun enumOf(group: String, name: String): dynamic = FilamentJs[group][name]
private fun array(f: FloatArray): dynamic { val a = js("[]"); for (v in f) a.push(v); return a }
private fun array(d: DoubleArray): dynamic { val a = js("[]"); for (v in d) a.push(v); return a }

// ---- Entities: Ints in Java, objects in JavaScript ---------------------------------------------
class EntityManager private constructor() {
    private val made = HashMap<Int, dynamic>()
    private var next = 1
    fun create(): Int { val id = next++; made[id] = FilamentJs.EntityManager.get().create(); return id }
    fun destroy(entity: Int) { made.remove(entity) }
    internal fun js(entity: Int): dynamic = made[entity]
    companion object {
        private val one = EntityManager()
        fun get() = one
    }
}
private fun entity(e: Int): dynamic = EntityManager.get().js(e)

class Engine internal constructor(val js: dynamic) {
    class Builder { fun build() = Engine(FilamentJs.Engine.create(Filament.canvas)) }
    val entityManager get() = EntityManager.get()
    val renderableManager = RenderableManager(js.getRenderableManager())
    val transformManager = TransformManager(js.getTransformManager())
    fun createRenderer() = Renderer(js.createRenderer())
    fun createScene() = Scene(js.createScene())
    fun createView() = View(js.createView())
    fun createCamera(e: Int) = Camera(js.createCamera(entity(e)))
    fun createSwapChain(surface: Any) = SwapChain(js.createSwapChain())
    fun destroySwapChain(s: SwapChain) { js.destroySwapChain(s.js) }
    fun flushAndWait() {}
    fun destroyEntity(e: Int) { val x = entity(e); if (x != null) js.destroyEntity(x) }
    fun destroyVertexBuffer(b: VertexBuffer) { js.destroyVertexBuffer(b.js) }
    fun destroyIndexBuffer(b: IndexBuffer) { js.destroyIndexBuffer(b.js) }
    fun destroyTexture(t: Texture) { js.destroyTexture(t.js) }
    fun destroyRenderTarget(t: RenderTarget) { js.destroyRenderTarget(t.js) }
    fun destroyMaterialInstance(m: MaterialInstance) { js.destroyMaterialInstance(m.js) }
    fun destroyMaterial(m: Material) { js.destroyMaterial(m.js) }
    fun destroy() { FilamentJs.Engine.destroy(js) }
}

class SwapChain internal constructor(val js: dynamic)

class Renderer internal constructor(val js: dynamic) {
    class ClearOptions { var clear = false; var discard = true; var clearColor = floatArrayOf(0f, 0f, 0f, 0f) }
    var clearOptions = ClearOptions()
        set(v) { field = v; val o = obj(); o.clear = v.clear; o.discard = v.discard; o.clearColor = array(v.clearColor); js.setClearOptions(o) }
    fun beginFrame(chain: SwapChain, frameTimeNanos: Long): Boolean = js.beginFrame(chain.js) as Boolean
    fun render(view: View) { guard("renderView") { js.renderView(view.js) } }
    fun endFrame() { guard("endFrame") { js.endFrame() } }
}

class Scene internal constructor(val js: dynamic) {
    fun addEntity(e: Int) { js.addEntity(entity(e)) }
    fun remove(e: Int) { val x = entity(e); if (x != null) js.remove(x) }
}

class Camera internal constructor(val js: dynamic) {
    enum class Projection { PERSPECTIVE, ORTHO }
    fun setProjection(p: Projection, left: Double, right: Double, bottom: Double, top: Double, near: Double, far: Double) {
        js.setProjection(enumOf("Camera\$Projection", p.name), left, right, bottom, top, near, far)
    }
    fun setModelMatrix(m: FloatArray) { guard("setModelMatrix") { js.setModelMatrix(array(m)) } }
    fun setCustomProjection(p: DoubleArray, near: Double, far: Double) { guard("setCustomProjection") { js.setCustomProjection(array(p), near, far) } }
}

open class ToneMapper { class Linear : ToneMapper() }

class ColorGrading internal constructor(val js: dynamic) {
    enum class QualityLevel { LOW, MEDIUM, HIGH, ULTRA }
    class Builder {
        private val b: dynamic = FilamentJs.ColorGrading.Builder()
        fun quality(q: QualityLevel): Builder { b.quality(enumOf("ColorGrading\$QualityLevel", q.name)); return this }
        fun toneMapper(t: ToneMapper): Builder { b.toneMapping(enumOf("ColorGrading\$ToneMapping", "LINEAR")); return this }
        fun build(engine: Engine) = ColorGrading(b.build(engine.js))
    }
}

class Viewport(val left: Int, val bottom: Int, val width: Int, val height: Int)

class View internal constructor(val js: dynamic) {
    enum class AntiAliasing { NONE, FXAA }
    enum class Dithering { NONE, TEMPORAL }
    class MultiSampleAntiAliasingOptions { var enabled = false; var sampleCount = 4 }
    class BloomOptions { var enabled = false; var threshold = true; var strength = .1f; var levels = 6; var resolution = 384 }
    var scene: Scene? = null; set(v) { field = v; js.setScene(v!!.js) }
    var camera: Camera? = null; set(v) { field = v; js.setCamera(v!!.js) }
    var colorGrading: ColorGrading? = null; set(v) { field = v; js.setColorGrading(v!!.js) }
    var isPostProcessingEnabled = true; set(v) { field = v; js.setPostProcessingEnabled(v) }
    var antiAliasing = AntiAliasing.FXAA; set(v) { field = v; js.setAntiAliasing(enumOf("View\$AntiAliasing", v.name)) }
    var dithering = Dithering.TEMPORAL; set(v) { field = v; js.setDithering(enumOf("View\$Dithering", v.name)) }
    var multiSampleAntiAliasingOptions = MultiSampleAntiAliasingOptions()
        set(v) { field = v; val o = obj(); o.enabled = v.enabled; o.sampleCount = v.sampleCount; js.setMultiSampleAntiAliasingOptions(o) }
    var bloomOptions = BloomOptions()
        set(v) {
            field = v
            val o = obj(); o.enabled = v.enabled; o.threshold = v.threshold; o.strength = v.strength; o.levels = v.levels; o.resolution = v.resolution
            js.setBloomOptions(o)
        }
    var viewport = Viewport(0, 0, 1, 1); set(v) { field = v; js.setViewport(arrayOf(v.left, v.bottom, v.width, v.height)) }
    var renderTarget: RenderTarget? = null; set(v) { field = v; js.setRenderTarget(v?.js) }
    fun setShadowingEnabled(on: Boolean) { js.setShadowingEnabled(on) }
}

class Box(cx: Float, cy: Float, cz: Float, hx: Float, hy: Float, hz: Float) {
    val js: dynamic = obj()
    init { js.center = arrayOf(cx, cy, cz); js.halfExtent = arrayOf(hx, hy, hz) }
}

class VertexBuffer internal constructor(val js: dynamic) {
    enum class VertexAttribute { POSITION, TANGENTS, COLOR, UV0, UV1, BONE_INDICES, BONE_WEIGHTS, UNUSED, CUSTOM0, CUSTOM1, CUSTOM2, CUSTOM3, CUSTOM4, CUSTOM5, CUSTOM6, CUSTOM7 }
    enum class AttributeType { BYTE, BYTE2, BYTE3, BYTE4, UBYTE, UBYTE2, UBYTE3, UBYTE4, SHORT, SHORT2, SHORT3, SHORT4, USHORT, USHORT2, USHORT3, USHORT4, INT, UINT, FLOAT, FLOAT2, FLOAT3, FLOAT4, HALF, HALF2, HALF3, HALF4 }
    class Builder {
        private val b: dynamic = FilamentJs.VertexBuffer.Builder()
        fun bufferCount(n: Int): Builder { b.bufferCount(n); return this }
        fun vertexCount(n: Int): Builder { b.vertexCount(n); return this }
        fun attribute(a: VertexAttribute, buffer: Int, t: AttributeType, offset: Int, stride: Int): Builder {
            b.attribute(enumOf("VertexAttribute", a.name), buffer, enumOf("VertexBuffer\$AttributeType", t.name), offset, stride); return this
        }
        fun normalized(a: VertexAttribute): Builder { b.normalized(enumOf("VertexAttribute", a.name)); return this }
        fun build(engine: Engine) = VertexBuffer(b.build(engine.js))
    }
    /** Copied into the engine at once, so whoever waits for the bytes to be let go of is told at once. */
    fun setBufferAt(engine: Engine, i: Int, buffer: ByteBuffer, destOffset: Int = 0, count: Int = buffer.remaining(), handler: Any? = null, callback: Runnable? = null) {
        val all = buffer.window()
        guard("setBufferAt") { js.setBufferAt(engine.js, i, all.subarray(0, count), destOffset) }
        callback?.run()
    }
}

class IndexBuffer internal constructor(val js: dynamic) {
    class Builder {
        enum class IndexType { USHORT, UINT }
        private val b: dynamic = FilamentJs.IndexBuffer.Builder()
        fun indexCount(n: Int): Builder { b.indexCount(n); return this }
        fun bufferType(t: IndexType): Builder { b.bufferType(enumOf("IndexBuffer\$IndexType", t.name)); return this }
        fun build(engine: Engine) = IndexBuffer(b.build(engine.js))
    }
    fun setBuffer(engine: Engine, buffer: ByteBuffer, destOffset: Int = 0, count: Int = buffer.remaining(), handler: Any? = null, callback: Runnable? = null) {
        guard("setBuffer") { js.setBuffer(engine.js, buffer.window().subarray(0, count), destOffset) }
        callback?.run()
    }
}

class Texture internal constructor(val js: dynamic) {
    enum class Sampler { SAMPLER_2D }
    enum class InternalFormat { R8, RGBA8, DEPTH24 }
    enum class Format { R, RGBA }
    enum class Type { UBYTE }
    /** Filament's TextureUsage bits, as the Java API and the engine number them. */
    object Usage {
        const val COLOR_ATTACHMENT = 1; const val DEPTH_ATTACHMENT = 2; const val STENCIL_ATTACHMENT = 4; const val UPLOADABLE = 8
        const val SAMPLEABLE = 16; const val BLIT_SRC = 64; const val BLIT_DST = 128; const val GEN_MIPMAPPABLE = 512; const val DEFAULT = 24
    }
    class PixelBufferDescriptor(val buffer: ByteBuffer, val format: Format, val type: Type)
    class Builder {
        private val b: dynamic = FilamentJs.Texture.Builder()
        private var usage = Usage.UPLOADABLE or Usage.SAMPLEABLE
        fun width(n: Int): Builder { b.width(n); return this }
        fun height(n: Int): Builder { b.height(n); return this }
        fun levels(n: Int): Builder { b.levels(n); return this }
        fun sampler(s: Sampler): Builder { b.sampler(enumOf("Texture\$Sampler", s.name)); return this }
        fun format(f: InternalFormat): Builder { b.format(enumOf("Texture\$InternalFormat", f.name)); return this }
        fun usage(u: Int): Builder { usage = u; return this }
        fun build(engine: Engine): Texture {
            b.usage(usage)
            return Texture(b.build(engine.js))
        }
    }
    fun setImage(engine: Engine, level: Int, p: PixelBufferDescriptor) {
        val data = p.buffer.window()
        js.setImage(engine.js, level, FilamentJs.PixelBuffer(data, enumOf("PixelDataFormat", if (p.format == Format.R) "R" else "RGBA"), enumOf("PixelDataType", "UBYTE")))
    }
    fun generateMipmaps(engine: Engine) { guard("generateMipmaps") { js.generateMipmaps(engine.js) } }
}

class TextureSampler(min: MinFilter = MinFilter.LINEAR, mag: MagFilter = MagFilter.LINEAR, wrap: WrapMode = WrapMode.CLAMP_TO_EDGE) {
    enum class MinFilter { NEAREST, LINEAR, NEAREST_MIPMAP_NEAREST, LINEAR_MIPMAP_NEAREST, NEAREST_MIPMAP_LINEAR, LINEAR_MIPMAP_LINEAR }
    enum class MagFilter { NEAREST, LINEAR }
    enum class WrapMode { CLAMP_TO_EDGE, REPEAT, MIRRORED_REPEAT }
    val js: dynamic = construct(FilamentJs.TextureSampler, enumOf("MinFilter", min.name), enumOf("MagFilter", mag.name), enumOf("WrapMode", wrap.name))
}

private fun construct(type: dynamic, vararg args: dynamic): dynamic = js("Reflect").construct(type, args)

class RenderTarget internal constructor(val js: dynamic) {
    enum class AttachmentPoint { COLOR, DEPTH }
    class Builder {
        private val b: dynamic = FilamentJs.RenderTarget.Builder()
        fun texture(a: AttachmentPoint, t: Texture): Builder { b.texture(enumOf("RenderTarget\$AttachmentPoint", a.name), t.js); return this }
        fun build(engine: Engine) = RenderTarget(b.build(engine.js))
    }
}

class Material internal constructor(val js: dynamic) {
    class Builder {
        private var payload: ByteBuffer? = null
        fun payload(buffer: ByteBuffer, size: Int): Builder { payload = buffer; return this }
        fun build(engine: Engine) = Material(engine.js.createMaterial(payload!!.window()))
    }
    fun createInstance() = MaterialInstance(js.createInstance())
}

class MaterialInstance internal constructor(val js: dynamic) {
    fun setParameter(name: String, x: Float) { js.setFloatParameter(name, x) }
    fun setParameter(name: String, x: Float, y: Float) { js.setFloat2Parameter(name, arrayOf(x, y)) }
    fun setParameter(name: String, x: Float, y: Float, z: Float) { js.setFloat3Parameter(name, arrayOf(x, y, z)) }
    fun setParameter(name: String, x: Float, y: Float, z: Float, w: Float) { js.setFloat4Parameter(name, arrayOf(x, y, z, w)) }
    fun setParameter(name: String, t: Texture, s: TextureSampler) { js.setTextureParameter(name, t.js, s.js) }
    fun setScissor(left: Int, bottom: Int, width: Int, height: Int) { guard("setScissor") { js.setScissor(left, bottom, width, height) } }
    fun unsetScissor() { guard("unsetScissor") { js.unsetScissor() } }
}

class RenderableManager internal constructor(val js: dynamic) {
    enum class PrimitiveType { POINTS, LINES, LINE_STRIP, TRIANGLES, TRIANGLE_STRIP }
    class Builder(count: Int) {
        private val b: dynamic = FilamentJs.RenderableManager.Builder(count)
        private fun type(t: PrimitiveType): dynamic = enumOf("RenderableManager\$PrimitiveType", t.name)
        fun geometry(i: Int, t: PrimitiveType, vb: VertexBuffer, ib: IndexBuffer): Builder { b.geometry(i, type(t), vb.js, ib.js); return this }
        fun geometry(i: Int, t: PrimitiveType, vb: VertexBuffer, ib: IndexBuffer, offset: Int, count: Int): Builder { b.geometryOffset(i, type(t), vb.js, ib.js, offset, count); return this }
        fun material(i: Int, m: MaterialInstance): Builder { b.material(i, m.js); return this }
        fun blendOrder(i: Int, order: Int): Builder { b.blendOrder(i, order); return this }
        fun boundingBox(box: Box): Builder { b.boundingBox(box.js); return this }
        fun priority(p: Int): Builder { b.priority(p); return this }
        fun culling(on: Boolean): Builder { b.culling(on); return this }
        fun castShadows(on: Boolean): Builder { b.castShadows(on); return this }
        fun receiveShadows(on: Boolean): Builder { b.receiveShadows(on); return this }
        fun build(engine: Engine, e: Int) { guard("build") { b.build(engine.js, entity(e)) } }
    }
    fun getInstance(e: Int): dynamic = js.getInstance(entity(e))
    fun setGeometryAt(instance: dynamic, i: Int, t: PrimitiveType, vb: VertexBuffer, ib: IndexBuffer, offset: Int, count: Int) {
        guard("setGeometryAt") { js.setGeometryAt(instance, i, enumOf("RenderableManager\$PrimitiveType", t.name), vb.js, ib.js, offset, count) }
    }
    fun setAxisAlignedBoundingBox(instance: dynamic, box: Box) { guard("setAxisAlignedBoundingBox") { js.setAxisAlignedBoundingBox(instance, box.js) } }
}

class TransformManager internal constructor(val js: dynamic) {
    fun create(e: Int) { js.create(entity(e)) }
    fun getInstance(e: Int): dynamic = js.getInstance(entity(e))
    fun setTransform(instance: dynamic, m: FloatArray) { guard("setTransform") { js.setTransform(instance, array(m)) } }
}
