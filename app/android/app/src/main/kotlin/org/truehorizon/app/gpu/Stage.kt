package org.truehorizon.app.gpu

import android.content.res.AssetManager
import android.os.Handler
import android.os.Looper
import android.view.Choreographer
import android.view.Surface
import android.view.SurfaceView
import com.google.android.filament.Camera
import com.google.android.filament.ColorGrading
import com.google.android.filament.Engine
import com.google.android.filament.EntityManager
import com.google.android.filament.Filament
import com.google.android.filament.IndexBuffer
import com.google.android.filament.Material
import com.google.android.filament.MaterialInstance
import com.google.android.filament.RenderTarget
import com.google.android.filament.RenderableManager
import com.google.android.filament.Renderer
import com.google.android.filament.Scene
import com.google.android.filament.SwapChain
import com.google.android.filament.Texture
import com.google.android.filament.TextureSampler
import com.google.android.filament.ToneMapper
import com.google.android.filament.VertexBuffer
import com.google.android.filament.View
import com.google.android.filament.Viewport
import com.google.android.filament.android.DisplayHelper
import com.google.android.filament.android.UiHelper
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.max

/**
 * The one drawing loop. Each frame of the screen: the outside view is drawn in three dimensions
 * into a picture, then the instruments are drawn over that picture, and the result is shown.
 * Both happen in the same frame, so the horizon line and the ground beneath it never part.
 */
class Stage(private val surfaceView: SurfaceView, val assets: AssetManager) : Choreographer.FrameCallback {
    companion object {
        init { Filament.init() }
    }

    val engine: Engine = Engine.Builder().build()
    // Every material and everything made from one, so the shutdown can take them away in order: the
    // engine refuses to close while an instance of a material is left.
    private val materials = ArrayList<Material>()
    private val instances = ArrayList<MaterialInstance>()
    /** Run before the engine closes: each owner of something in the scenes stops its threads and takes it out. */
    val closers = ArrayList<() -> Unit>()
    val renderer: Renderer = engine.createRenderer()
    /** The outside view. */
    val scene: Scene = engine.createScene()
    val camera: Camera = engine.createCamera(engine.entityManager.create())
    val sceneView: View = engine.createView()
    private val uiScene: Scene = engine.createScene()
    private val uiCamera: Camera = engine.createCamera(engine.entityManager.create())
    private val uiView: View = engine.createView()
    val batch = Batch()
    val glyphs = Glyphs(assets)

    private val uiHelper = UiHelper(UiHelper.ContextErrorPolicy.DONT_CHECK)
    private val displayHelper = DisplayHelper(surfaceView.context)
    private var swapChain: SwapChain? = null
    private val choreographer = Choreographer.getInstance()
    private var running = false

    var width = 0; private set
    var height = 0; private set
    /** The outside view's sharpness: its picture is this fraction of the screen's size each way. */
    var sceneScale = 1f
        set(v) { if (v != field) { field = v; targetStale = true } }
    /**
     * The outside view's picture is made again at its new size before the next frame begins, never
     * in the middle of one: a picture destroyed and replaced between beginFrame and render ended
     * the app a few seconds later on Filament's own thread (use-after-free of a texture handle).
     * The sharpness changes from inside the frame, when the phone gets warm or the GPU falls behind.
     */
    private var targetStale = false
    private var sceneColor: Texture? = null
    private var sceneDepth: Texture? = null
    private var target: RenderTarget? = null
    private var sceneWidth = 0
    private var sceneHeight = 0
    /** Glass blurs the outside view behind it. Off: glass is a plain tint, and a little work is saved. */
    var blurGlass = true
    /** 0..1: the whole instrument layer's brightness, for night. */
    var dim = 1f

    private val uiMaterial: Material = material("ui")
    private val uiInstances = Array(Batch.MAX_RANGES) { instance(uiMaterial) }
    private val uiVertices: VertexBuffer
    private val uiIndices: IndexBuffer
    private val uiEntity = EntityManager.get().create()
    private val blank: Texture

    /** Called each frame before drawing: move the camera, change the scene, fill the batch. */
    var onFrame: ((frameNanos: Long) -> Unit)? = null
    /** Frame times, for the latency overlay: the last frame's work on this thread, in ms. */
    var workMs = 0f; private set
    var frames = 0L; private set
    /** Frames in which the outside view was drawn. */
    var sceneFrames = 0L; private set
    /** Pictures really drawn in the last second, and how many the screen asked for. Fewer drawn than asked: the GPU cannot keep up. */
    var drawnPerSecond = 0f; private set
    var askedPerSecond = 0f; private set
    private var asked = 0
    private var countedAt = 0L
    private var countedFrames = 0L
    /** Seconds counted so far: goes up each time the two figures above are worked out again. */
    var seconds = 0; private set
    /** False: the outside view is not drawn this frame (it is hidden, at the start). */
    var drawScene = true
    /** Called once, when the first few pictures have been given to the screen. */
    var onFirstFrame: (() -> Unit)? = null
    /** Frames left out because the GPU had not finished the ones before. */
    var skipped = 0L; private set
    private val mainHandler = Handler(Looper.getMainLooper())

    init {
        val colorGrading = ColorGrading.Builder().quality(ColorGrading.QualityLevel.ULTRA).toneMapper(ToneMapper.Linear()).build(engine)
        sceneView.scene = scene
        sceneView.camera = camera
        sceneView.colorGrading = colorGrading
        sceneView.isPostProcessingEnabled = true
        sceneView.antiAliasing = View.AntiAliasing.FXAA
        sceneView.multiSampleAntiAliasingOptions = sceneView.multiSampleAntiAliasingOptions.apply { enabled = true; sampleCount = 4 }
        // Only what is brighter than white blooms: the sun, its glitter on water, and lights. The world's
        // materials bring their own light to the screen's range (materials/sky.glsl, `tone`), so the tone
        // mapper here is left plain and the terrain warning's amber and red reach the screen as they are.
        sceneView.bloomOptions = sceneView.bloomOptions.apply { enabled = true; threshold = true; strength = .34f; levels = 6; resolution = 480 }
        sceneView.setShadowingEnabled(false)
        sceneView.dithering = View.Dithering.TEMPORAL

        uiView.scene = uiScene
        uiView.camera = uiCamera
        uiView.isPostProcessingEnabled = false
        uiView.setShadowingEnabled(false)
        uiCamera.setProjection(Camera.Projection.ORTHO, -1.0, 1.0, -1.0, 1.0, 0.0, 1.0)
        renderer.clearOptions = renderer.clearOptions.apply { clear = true }

        uiVertices = VertexBuffer.Builder().bufferCount(1).vertexCount(60000)
            .attribute(VertexBuffer.VertexAttribute.POSITION, 0, VertexBuffer.AttributeType.FLOAT2, 0, Batch.STRIDE)
            .attribute(VertexBuffer.VertexAttribute.UV0, 0, VertexBuffer.AttributeType.FLOAT2, 8, Batch.STRIDE)
            .attribute(VertexBuffer.VertexAttribute.UV1, 0, VertexBuffer.AttributeType.FLOAT2, 16, Batch.STRIDE)
            .attribute(VertexBuffer.VertexAttribute.COLOR, 0, VertexBuffer.AttributeType.UBYTE4, 24, Batch.STRIDE)
            .normalized(VertexBuffer.VertexAttribute.COLOR)
            .attribute(VertexBuffer.VertexAttribute.CUSTOM0, 0, VertexBuffer.AttributeType.FLOAT4, 28, Batch.STRIDE)
            .build(engine)
        uiIndices = IndexBuffer.Builder().indexCount(120000).bufferType(IndexBuffer.Builder.IndexType.UINT).build(engine)
        // Something for the samplers to hold before the first frame.
        blank = Texture.Builder().width(1).height(1).levels(1).sampler(Texture.Sampler.SAMPLER_2D).format(Texture.InternalFormat.RGBA8).build(engine)
        val one = ByteBuffer.allocateDirect(4).order(ByteOrder.nativeOrder())
        one.putInt(0).flip()
        blank.setImage(engine, 0, Texture.PixelBufferDescriptor(one, Texture.Format.RGBA, Texture.Type.UBYTE))
        val builder = RenderableManager.Builder(Batch.MAX_RANGES).culling(false).castShadows(false).receiveShadows(false)
        for (i in 0 until Batch.MAX_RANGES) {
            uiInstances[i].setParameter("atlas", blank, TextureSampler())
            uiInstances[i].setParameter("scene", blank, TextureSampler())
            builder.geometry(i, RenderableManager.PrimitiveType.TRIANGLES, uiVertices, uiIndices, 0, 0)
            builder.material(i, uiInstances[i])
            builder.blendOrder(i, i)
        }
        builder.build(engine, uiEntity)
        uiScene.addEntity(uiEntity)

        uiHelper.renderCallback = object : UiHelper.RendererCallback {
            override fun onNativeWindowChanged(surface: Surface) {
                swapChain?.let { engine.destroySwapChain(it) }
                swapChain = engine.createSwapChain(surface)
                displayHelper.attach(renderer, surfaceView.display)
            }

            override fun onDetachedFromSurface() {
                displayHelper.detach()
                swapChain?.let {
                    engine.destroySwapChain(it)
                    engine.flushAndWait()
                    swapChain = null
                }
            }

            override fun onResized(w: Int, h: Int) {
                width = w
                height = h
                uiView.viewport = Viewport(0, 0, w, h)
                makeTarget()
            }
        }
        uiHelper.attachTo(surfaceView)
    }

    fun material(name: String): Material {
        val bytes = assets.open("materials/$name.filamat").use { it.readBytes() }
        val buffer = ByteBuffer.allocateDirect(bytes.size).order(ByteOrder.nativeOrder())
        buffer.put(bytes).flip()
        return Material.Builder().payload(buffer, buffer.remaining()).build(engine).also { materials += it }
    }

    /** A material's instance. Always made here, never with createInstance, so the shutdown knows of it. */
    fun instance(material: Material): MaterialInstance = material.createInstance().also { instances += it }

    /** A new instance of the material `name`, let go of with the stage. */
    fun instance(name: String): MaterialInstance = instance(material(name))

    private fun makeTarget() {
        val w = max(16, (width * sceneScale).toInt())
        val h = max(16, (height * sceneScale).toInt())
        if (w == sceneWidth && h == sceneHeight && target != null) return
        // The old picture is let go of only once nothing points at it any more (at the end).
        val oldTarget = target; val oldColor = sceneColor; val oldDepth = sceneDepth
        sceneWidth = w
        sceneHeight = h
        var levels = 1
        while ((max(w, h) shr levels) > 8) levels++
        val color = Texture.Builder().width(w).height(h).levels(levels).sampler(Texture.Sampler.SAMPLER_2D)
            .format(Texture.InternalFormat.RGBA8)
            .usage(Texture.Usage.COLOR_ATTACHMENT or Texture.Usage.SAMPLEABLE or Texture.Usage.GEN_MIPMAPPABLE).build(engine)
        val depth = Texture.Builder().width(w).height(h).levels(1).sampler(Texture.Sampler.SAMPLER_2D)
            .format(Texture.InternalFormat.DEPTH24).usage(Texture.Usage.DEPTH_ATTACHMENT).build(engine)
        target = RenderTarget.Builder()
            .texture(RenderTarget.AttachmentPoint.COLOR, color)
            .texture(RenderTarget.AttachmentPoint.DEPTH, depth).build(engine)
        sceneColor = color
        sceneDepth = depth
        sceneView.renderTarget = target
        sceneView.viewport = Viewport(0, 0, w, h)
        val sampler = TextureSampler(TextureSampler.MinFilter.LINEAR_MIPMAP_LINEAR, TextureSampler.MagFilter.LINEAR, TextureSampler.WrapMode.CLAMP_TO_EDGE)
        for (m in uiInstances) m.setParameter("scene", color, sampler)
        oldTarget?.let { engine.destroyRenderTarget(it) }
        oldColor?.let { engine.destroyTexture(it) }
        oldDepth?.let { engine.destroyTexture(it) }
    }

    fun start() {
        if (running) return
        running = true
        choreographer.postFrameCallback(this)
    }

    fun stop() {
        running = false
        choreographer.removeFrameCallback(this)
    }

    override fun doFrame(frameTimeNanos: Long) {
        if (!running) return
        choreographer.postFrameCallback(this)
        val chain = swapChain ?: return
        if (!uiHelper.isReadyToRender || width == 0 || target == null) return
        val began = System.nanoTime()
        // When the GPU is behind, this frame is left out whole: nothing is worked out for a picture that would not be shown.
        // How many pictures a second are really drawn, and how many the screen asked for: counted over each second.
        asked++
        if (began - countedAt >= 1_000_000_000L) {
            val span = (began - countedAt) / 1e9f
            if (countedAt != 0L) { drawnPerSecond = ((frames - countedFrames) / span); askedPerSecond = asked / span }
            countedAt = began; countedFrames = frames; asked = 0
            if (++seconds % 30 == 0) android.util.Log.i("TrueHorizon", "picture: ${drawnPerSecond.toInt()} drawn a second of ${askedPerSecond.toInt()} asked, scale $sceneScale")
        }
        if (targetStale) { targetStale = false; makeTarget() }
        if (!renderer.beginFrame(chain, frameTimeNanos)) { skipped++; return }
        batch.blurred = blurGlass
        batch.begin(width, height)
        onFrame?.invoke(frameTimeNanos)
        batch.end()
        flush()
        if (drawScene) {
            renderer.render(sceneView)
            if (blurGlass) sceneColor?.generateMipmaps(engine)
            sceneFrames++
        }
        renderer.render(uiView)
        renderer.endFrame()
        // Three pictures given: the first of them has been through the GPU and is on the screen.
        if (frames == 2L) { android.util.Log.i("TrueHorizon", "start: first picture on the screen"); onFirstFrame?.invoke(); onFirstFrame = null }
        frames++
        workMs = (System.nanoTime() - began) / 1e6f
    }

    /** The batch goes to the GPU: its triangles, and the part of the screen each range may draw in. */
    private fun flush() {
        if (glyphs.dirty) {
            glyphs.upload(engine)
            val sampler = TextureSampler(TextureSampler.MinFilter.LINEAR, TextureSampler.MagFilter.LINEAR, TextureSampler.WrapMode.CLAMP_TO_EDGE)
            for (m in uiInstances) m.setParameter("atlas", glyphs.texture!!, sampler)
        }
        // The GPU reads these lists later, from where they lie. Each is held until it says it has, so the
        // next frames write other lists and what is drawn is never a mix of two frames.
        val sheet = batch.sheet
        if (batch.vertices.remaining() > 0) {
            sheet.held++
            uiVertices.setBufferAt(engine, 0, batch.vertices, 0, batch.vertices.remaining(), mainHandler, sheet.release)
        }
        if (batch.indices.remaining() > 0) {
            sheet.held++
            uiIndices.setBuffer(engine, batch.indices, 0, batch.indices.remaining(), mainHandler, sheet.release)
        }
        val rm = engine.renderableManager
        val instance = rm.getInstance(uiEntity)
        for (i in 0 until Batch.MAX_RANGES) {
            val used = i < batch.ranges
            val m = uiInstances[i]
            m.setParameter("frame", 1f / width, 1f / height, 1f, dim)
            if (used && batch.rangeClip[4 * i + 2] > 0) {
                val x = batch.rangeClip[4 * i]; val y = batch.rangeClip[4 * i + 1]
                val w = batch.rangeClip[4 * i + 2]; val h = batch.rangeClip[4 * i + 3]
                m.setScissor(max(0, x), max(0, height - y - h), w, h)
            } else m.unsetScissor()
            rm.setGeometryAt(instance, i, RenderableManager.PrimitiveType.TRIANGLES, uiVertices, uiIndices,
                if (used) batch.rangeStart[i] else 0, if (used) batch.rangeCount[i] else 0)
        }
    }

    /**
     * Lets go of the GPU. Filament checks, even in a release build, that nothing still uses what is
     * destroyed, and ends the app when something does: a material with an instance alive, or an
     * instance a renderable still draws with. So the renderables go first (the outside view's in
     * FlightDisplay.destroy, which is called before this), then the instances, then the materials,
     * then the engine with whatever else is left.
     */
    fun destroy() {
        stop()
        onFrame = null
        onFirstFrame = null
        for (c in closers) c()
        closers.clear()
        uiHelper.detach()
        uiScene.remove(uiEntity)
        engine.destroyEntity(uiEntity)
        EntityManager.get().destroy(uiEntity)
        for (m in instances) engine.destroyMaterialInstance(m)
        instances.clear()
        for (m in materials) engine.destroyMaterial(m)
        materials.clear()
        engine.destroy()
    }
}
