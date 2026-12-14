// Filament's Android helpers, for a canvas: the surface is the page's canvas, there from the start.
@file:Suppress("unused", "UNUSED_PARAMETER")
package com.google.android.filament.android

import android.view.Display
import android.view.Surface
import android.view.SurfaceView
import com.google.android.filament.Renderer

class UiHelper(policy: ContextErrorPolicy) {
    enum class ContextErrorPolicy { CHECK, DONT_CHECK }
    interface RendererCallback {
        fun onNativeWindowChanged(surface: Surface)
        fun onDetachedFromSurface()
        fun onResized(width: Int, height: Int)
    }
    var renderCallback: RendererCallback? = null
    var isReadyToRender = false; private set
    private var view: SurfaceView? = null
    fun attachTo(v: SurfaceView) {
        view = v
        renderCallback?.onNativeWindowChanged(Surface())
        isReadyToRender = true
        v.onResize = { w, h -> renderCallback?.onResized(w, h) }
        renderCallback?.onResized(v.width, v.height)
    }
    fun detach() { isReadyToRender = false; renderCallback?.onDetachedFromSurface() }
}

class DisplayHelper(context: Any?) {
    fun attach(renderer: Renderer, display: Display?) {}
    fun detach() {}
}
