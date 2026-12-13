// Small locals that must not depend on stock lwjgl2_gl.dll.
#include <jni.h>
#include <string.h>

extern "C" {

JNIEXPORT jlong JNICALL Java_org_lwjgl_BufferUtils_getBufferAddress(JNIEnv* env, jclass, jobject buffer) {
    if (!buffer) return 0;
    return reinterpret_cast<jlong>(env->GetDirectBufferAddress(buffer));
}

JNIEXPORT void JNICALL Java_org_lwjgl_BufferUtils_zeroBuffer0(
    JNIEnv* env, jclass, jobject buffer, jlong offset, jlong length) {
    if (!buffer || length <= 0) return;
    void* p = env->GetDirectBufferAddress(buffer);
    if (p) {
        memset(static_cast<char*>(p) + static_cast<size_t>(offset), 0, static_cast<size_t>(length));
    }
}

}  // extern "C"
