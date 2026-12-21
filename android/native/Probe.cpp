#include <jni.h>
#include "Rgba.h"

// ImageReader owns the input only until Image.close(). Never retain its address.
extern "C" JNIEXPORT jint JNICALL
Java_info_dustinreed_ambilight_Capture_pack(JNIEnv* env, jclass, jobject input, jint w, jint h,
                                           jint row, jint pixel, jobject output, jboolean previous) {
  if (!input || !output) return -1;
  const jlong inSize = env->GetDirectBufferCapacity(input), outSize = env->GetDirectBufferCapacity(output);
  if (inSize < 0 || outSize < 0) return -1;
  return capture::pack(static_cast<const uint8_t*>(env->GetDirectBufferAddress(input)), inSize, w, h,
                       row, pixel, static_cast<uint8_t*>(env->GetDirectBufferAddress(output)), outSize, previous);
}
