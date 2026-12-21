#include "mooncallback_Queue.h"
#include "mooncallback.h"

#if MOONCALLBACK_ABI_VERSION != 2
#error Expected MoonCallback ABI v2
#endif

static mooncallback_context *context(jlong handle) {
  return (mooncallback_context *)(intptr_t)handle;
}

JNIEXPORT jlong JNICALL Java_mooncallback_Queue_create(JNIEnv *env, jclass cls,
    jint items, jint bytes, jint max_message) {
  (void)env;
  (void)cls;
  return (jlong)(intptr_t)mooncallback_create(items, bytes, max_message);
}

JNIEXPORT jint JNICALL Java_mooncallback_Queue_send(JNIEnv *env, jclass cls,
    jlong handle, jint id, jint generation, jbyteArray data) {
  (void)cls;
  jsize len = (*env)->GetArrayLength(env, data);
  jbyte *bytes = len ? (*env)->GetByteArrayElements(env, data, NULL) : NULL;
  if (len && !bytes) return MOONCALLBACK_NOMEM;
  mooncallback_result result = mooncallback_post(context(handle), (uint32_t)id,
      (uint32_t)generation, bytes, (size_t)len);
  if (bytes) (*env)->ReleaseByteArrayElements(env, data, bytes, JNI_ABORT);
  return result;
}

JNIEXPORT jint JNICALL Java_mooncallback_Queue_await(JNIEnv *env, jclass cls,
    jlong handle, jint timeout) {
  (void)env;
  (void)cls;
  return mooncallback_wait_status(context(handle), timeout);
}

JNIEXPORT jobject JNICALL Java_mooncallback_Queue_take(JNIEnv *env, jclass cls, jlong handle) {
  (void)cls;
  mooncallback_event *event = mooncallback_pop(context(handle));
  if (!event) return NULL;
  jint id = (jint)mooncallback_event_id(event);
  jint generation = (jint)mooncallback_event_generation(event);
  jsize len = (jsize)mooncallback_event_length(event);
  jbyteArray data = (*env)->NewByteArray(env, len);
  if (data && len)
    (*env)->SetByteArrayRegion(env, data, 0, len, (const jbyte *)mooncallback_event_data(event));
  mooncallback_event_free(event);
  if (!data || (*env)->ExceptionCheck(env)) return NULL;
  jclass type = (*env)->FindClass(env, "mooncallback/Queue$Event");
  if (!type) return NULL;
  jmethodID ctor = (*env)->GetMethodID(env, type, "<init>", "(II[B)V");
  if (!ctor) return NULL;
  return (*env)->NewObject(env, type, ctor, id, generation, data);
}

JNIEXPORT void JNICALL Java_mooncallback_Queue_stop(JNIEnv *env, jclass cls, jlong handle) {
  (void)env;
  (void)cls;
  mooncallback_close(context(handle));
}

JNIEXPORT void JNICALL Java_mooncallback_Queue_release(JNIEnv *env, jclass cls, jlong handle) {
  (void)env;
  (void)cls;
  mooncallback_release(context(handle));
}
