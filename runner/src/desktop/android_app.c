/* JNI entry points of the shared game screen (android/java, SnesGameActivity.java). */
#include <jni.h>
#include <stdbool.h>
#include "android_host.h"
#include "area_map.h"
#include "sdl_compat.h"
#include "snes_rumble.h"

#define JFN(name) Java_io_snesrecomp_app_SnesGameActivity_##name

JNIEXPORT void JNICALL JFN(nativeInput)(JNIEnv *env, jclass cls, jint buttons) {
  (void)env; (void)cls;
  snesrecomp_android_input((uint32_t)buttons);
}
JNIEXPORT void JNICALL JFN(nativePauseGame)(JNIEnv *env, jclass cls, jboolean paused) {
  (void)env; (void)cls;
  snesrecomp_android_pause(paused ? 1 : 0);
}
JNIEXPORT void JNICALL JFN(nativeQuitGame)(JNIEnv *env, jclass cls) {
  (void)env; (void)cls;
  snesrecomp_android_quit();
}

/* ── Rumble: the emulation thread calls SnesGameActivity.onNativeRumble ───
 * The class is kept by nativeRumble (UI thread): FindClass on a native thread
 * does not see the app's classes. */
static jclass s_activity;
static jmethodID s_on_rumble;
static volatile bool s_rumble_ready;

/* The menu's choices: strength (kSnesRumble_...), and the events that are on. */
JNIEXPORT void JNICALL JFN(nativeRumble)(JNIEnv *env, jclass cls, jint level, jint events) {
  if (!s_rumble_ready) {
    s_activity = (*env)->NewGlobalRef(env, cls);
    s_on_rumble = (*env)->GetStaticMethodID(env, cls, "onNativeRumble", "(III)V");
    s_rumble_ready = s_activity && s_on_rumble;
  }
  SnesRumbleSetLevel(level);
  SnesRumbleSetEvents((unsigned)events);
}
JNIEXPORT void JNICALL JFN(nativeRumblePreview)(JNIEnv *env, jclass cls) {
  (void)env; (void)cls;
  SnesRumblePreview();
}
JNIEXPORT jstring JNICALL JFN(nativeRumbleRecent)(JNIEnv *env, jclass cls) {
  (void)cls;
  char text[4096];
  SnesRumbleRecent(text, sizeof text);
  return (*env)->NewStringUTF(env, text);
}
void snesrecomp_android_rumble(uint16_t low, uint16_t high, int duration_ms) {
  if (!s_rumble_ready) return;
  JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
  if (!env) return;
  (*env)->CallStaticVoidMethod(env, s_activity, s_on_rumble, (jint)low, (jint)high, (jint)duration_ms);
  if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
}

/* ── The corner map (AreaMap.java) ───────────────────────────────────────
 * The picture is copied only when it changed; the markers every time, so a
 * thing the player took is gone at once. */
JNIEXPORT jint JNICALL JFN(nativeAreaMap)(JNIEnv *env, jclass cls, jintArray info, jintArray pixels,
                                          jintArray markers, jint known) {
  (void)cls;
  static uint32_t px[kSnesAreaMapMax * kSnesAreaMapMax];
  static int32_t mk[kSnesAreaMapMarkers * 3];
  int32_t in[kSnesAreaMap_InfoCount] = { 0 };
  const SnesAreaMapSource source = SnesAreaMapGetSource();
  const int version = source ? source(in, px, kSnesAreaMapMax * kSnesAreaMapMax, mk, kSnesAreaMapMarkers * 3, known) : known;
  (*env)->SetIntArrayRegion(env, info, 0, kSnesAreaMap_InfoCount, (const jint *)in);
  const int n = in[kSnesAreaMap_W] * in[kSnesAreaMap_H], m = in[kSnesAreaMap_Markers] * 3;
  if (version != known && n > 0 && n <= (*env)->GetArrayLength(env, pixels))
    (*env)->SetIntArrayRegion(env, pixels, 0, n, (const jint *)px);
  if (m > 0 && m <= (*env)->GetArrayLength(env, markers))
    (*env)->SetIntArrayRegion(env, markers, 0, m, (const jint *)mk);
  return version;
}
