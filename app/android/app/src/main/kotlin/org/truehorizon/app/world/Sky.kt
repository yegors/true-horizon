package org.truehorizon.app.world

import com.google.android.filament.Box
import com.google.android.filament.EntityManager
import com.google.android.filament.IndexBuffer
import com.google.android.filament.MaterialInstance
import com.google.android.filament.RenderableManager
import com.google.android.filament.VertexBuffer
import org.truehorizon.app.gpu.Stage
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** The sky: a box around the eye, drawn before everything else and coloured by its material. */
class Sky(private val stage: Stage) {
    val material: MaterialInstance = stage.instance("sky")
    private val entity = EntityManager.get().create()
    private val engine = stage.engine
    private val scene = stage.scene

    init {
        val e = stage.engine
        val s = 1000f
        val corners = floatArrayOf(-s, -s, -s, s, -s, -s, s, s, -s, -s, s, -s, -s, -s, s, s, -s, s, s, s, s, -s, s, s)
        val vb = ByteBuffer.allocateDirect(corners.size * 4).order(ByteOrder.nativeOrder())
        for (c in corners) vb.putFloat(c)
        vb.flip()
        val faces = shortArrayOf(0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1, 3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2)
        val ib = ByteBuffer.allocateDirect(faces.size * 2).order(ByteOrder.nativeOrder())
        for (f in faces) ib.putShort(f)
        ib.flip()
        val vertices = VertexBuffer.Builder().bufferCount(1).vertexCount(8)
            .attribute(VertexBuffer.VertexAttribute.POSITION, 0, VertexBuffer.AttributeType.FLOAT3, 0, 12).build(e)
        vertices.setBufferAt(e, 0, vb)
        val indices = IndexBuffer.Builder().indexCount(faces.size).bufferType(IndexBuffer.Builder.IndexType.USHORT).build(e)
        indices.setBuffer(e, ib)
        RenderableManager.Builder(1).geometry(0, RenderableManager.PrimitiveType.TRIANGLES, vertices, indices)
            .material(0, material).boundingBox(Box(0f, 0f, 0f, s, s, s)).culling(false).castShadows(false).receiveShadows(false)
            .priority(0).build(e, entity)
        stage.scene.addEntity(entity)
    }

    fun destroy() {
        stage.scene.remove(entity)
        stage.engine.destroyEntity(entity)
        EntityManager.get().destroy(entity)
    }
}
