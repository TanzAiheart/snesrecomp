/* JNI entry points of the shared app menu (android/java, GameMenu.java). */
#include <jni.h>
#include "android_host.h"
#include "common_rtl.h"

#define JFN(name) Java_io_snesrecomp_menu_GameMenu_##name

JNIEXPORT jint JNICALL JFN(nativePost)(JNIEnv *env, jclass cls, jint command, jint value, jstring text) {
  (void)cls;
  const char *utf = text ? (*env)->GetStringUTFChars(env, text, NULL) : NULL;
  if (text && !utf) return 0;
  const int sequence = snesrecomp_android_post(command, value, utf);
  if (utf) (*env)->ReleaseStringUTFChars(env, text, utf);
  return sequence;
}
JNIEXPORT jint JNICALL JFN(nativeResult)(JNIEnv *env, jclass cls, jint sequence) {
  (void)env; (void)cls;
  return snesrecomp_android_result(sequence);
}
JNIEXPORT jlong JNICALL JFN(nativeClock)(JNIEnv *env, jclass cls) {
  (void)env; (void)cls;
  return snesrecomp_android_clock();
}
/* A save state's file, relative to the data directory. */
JNIEXPORT jstring JNICALL JFN(nativeStatePath)(JNIEnv *env, jclass cls, jint slot) {
  (void)cls;
  char path[1024];
  RtlSaveSlotPath(slot, path, sizeof(path));
  return (*env)->NewStringUTF(env, path);
}
