// One thread on a page: an atomic is a plain value.
package java.util.concurrent.atomic

class AtomicBoolean(private var value: Boolean = false) {
    fun get() = value
    fun set(v: Boolean) { value = v }
    fun compareAndSet(expect: Boolean, update: Boolean): Boolean {
        if (value != expect) return false
        value = update
        return true
    }
}
