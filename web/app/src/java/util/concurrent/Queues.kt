// The terrain workers' queues. One thread on a page: nothing blocks. A poll that would wait ends
// the worker's turn instead (org.truehorizon.web.jvm.JThread), so the frame goes on.
package java.util.concurrent

import org.truehorizon.web.jvm.InterruptedException
import org.truehorizon.web.jvm.Threads

enum class TimeUnit { MILLISECONDS }

class ConcurrentLinkedQueue<T> : AbstractMutableCollection<T>() {
    private val items = ArrayDeque<T>()
    override val size get() = items.size
    override fun iterator(): MutableIterator<T> = items.iterator()
    override fun add(element: T): Boolean { items.addLast(element); return true }
    fun poll(): T? = items.removeFirstOrNull()
    fun peek(): T? = items.firstOrNull()
    fun offer(element: T) = add(element)
}

class PriorityBlockingQueue<T>(@Suppress("UNUSED_PARAMETER") capacity: Int = 11, private val order: Comparator<in T>? = null) : AbstractMutableCollection<T>() {
    private val items = ArrayList<T>()
    override val size get() = items.size
    override fun iterator(): MutableIterator<T> = items.iterator()
    override fun add(element: T): Boolean { items.add(element); return true }
    fun offer(element: T) = add(element)
    fun put(element: T) { add(element) }
    @Suppress("UNCHECKED_CAST")
    fun poll(): T? {
        if (items.isEmpty()) return null
        var best = 0
        for (i in 1 until items.size) {
            val c = if (order != null) order.compare(items[i], items[best]) else (items[i] as Comparable<T>).compareTo(items[best])
            if (c < 0) best = i
        }
        return items.removeAt(best)
    }
    /** Waiting is a worker's turn ending: when there is nothing, or the frame's share is spent. */
    fun poll(@Suppress("UNUSED_PARAMETER") time: Long, @Suppress("UNUSED_PARAMETER") unit: TimeUnit): T? {
        if (items.isEmpty() || Threads.spent()) throw InterruptedException()
        return poll()
    }
}
