/* One RunAsync per process. Only the owner calls MoonBit. */
#include "../../mooncallback.h"
#include "../../.tools/ort/include/onnxruntime_c_api.h"
#include <moonbit.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
  const OrtApi *api;
  OrtEnv *env;
  OrtSession *session;
  OrtSessionOptions *options;
  OrtMemoryInfo *memory;
  OrtValue *input, *output;
  float *pixels;
  mooncallback_context *context;
  uint32_t id, generation;
  pthread_t owner, callback;
  atomic_int done;
  int post_result, inference_ok, foreign;
  char payload[2048];
} job;

static pthread_t owner_thread;

static int failed(const OrtApi *api, OrtStatus *status) {
  if (!status) return 0;
  fprintf(stderr, "ORT: %s\n", api->GetErrorMessage(status));
  api->ReleaseStatus(status);
  return 1;
}

static void destroy(job *j) {
  const OrtApi *a = j->api;
  if (j->session) a->ReleaseSession(j->session);
  if (j->output) a->ReleaseValue(j->output);
  if (j->input) a->ReleaseValue(j->input);
  if (j->memory) a->ReleaseMemoryInfo(j->memory);
  if (j->options) a->ReleaseSessionOptions(j->options);
  if (j->env) a->ReleaseEnv(j->env);
  free(j->pixels);
  free(j);
}

static int encode(job *j, OrtValue *output) {
  const OrtApi *a = j->api;
  OrtTensorTypeAndShapeInfo *shape = NULL;
  ONNXTensorElementDataType type;
  size_t elements;
  void *data = NULL;
  if (failed(a, a->GetTensorTypeAndShape(output, &shape))) return 0;
  int valid = !failed(a, a->GetTensorElementType(shape, &type)) &&
              !failed(a, a->GetTensorShapeElementCount(shape, &elements)) &&
              elements == 1000 && type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
  a->ReleaseTensorTypeAndShapeInfo(shape);
  if (!valid || failed(a, a->GetTensorMutableData(output, &data)) || !data) return 0;
  const float *scores = data;
  int top[5] = {-1, -1, -1, -1, -1};
  for (int i = 0; i < 1000; i++) {
    if (!isfinite(scores[i])) return 0;
    for (int k = 0; k < 5; k++) {
      if (top[k] < 0 || scores[i] > scores[top[k]]) {
        for (int z = 4; z > k; z--) top[z] = top[z - 1];
        top[k] = i;
        break;
      }
    }
  }
  double max = scores[top[0]], denom = 0;
  for (int i = 0; i < 1000; i++) denom += exp(scores[i] - max);
  size_t cap = sizeof(j->payload);
  int n = snprintf(j->payload, cap,
      "{\"foreignThread\":%s,\"callbackThread\":%lu,\"ownerThread\":%lu,\"top\":[",
      j->foreign ? "true" : "false", (unsigned long)j->callback, (unsigned long)j->owner);
  if (n < 0 || (size_t)n >= cap) return 0;
  for (int k = 0; k < 5; k++) {
    int count = snprintf(j->payload + n, cap - n, "%s{\"index\":%d,\"score\":%.8f}",
                         k ? "," : "", top[k], exp(scores[top[k]] - max) / denom);
    if (count < 0 || (size_t)count >= cap - n) return 0;
    n += count;
  }
  if (cap - n < 3) return 0;
  memcpy(j->payload + n, "]}", 3);
  return 1;
}

static void ORT_API_CALL completed(void *opaque, OrtValue **outputs, size_t count,
                                  OrtStatus *status) {
  job *j = opaque;
  j->callback = pthread_self();
  j->foreign = !pthread_equal(j->owner, j->callback);
  j->inference_ok = !failed(j->api, status) && count == 1 && outputs &&
                    outputs[0] && encode(j, outputs[0]);
  if (!j->inference_ok) {
    fprintf(stderr, "RunAsync failed or output was not 1000 finite float scores\n");
    strcpy(j->payload, "{\"error\":\"ONNX Runtime 推理失败或输出无效\"}");
  }
  j->post_result = mooncallback_post(j->context, j->id, j->generation, j->payload, strlen(j->payload));
  memset(j->payload, 0, sizeof(j->payload));
  mooncallback_release(j->context);
  /* The owner drains only after this publication. No access to j afterwards. */
  atomic_store_explicit(&j->done, 1, memory_order_release);
}

void *mooncallback_ort_start(mooncallback_context *ctx, int32_t id, int32_t generation) {
  const char *model = getenv("NN_MODEL"), *input = getenv("NN_INPUT");
  const OrtApi *a = OrtGetApiBase()->GetApi(ORT_API_VERSION);
  if (!ctx || !model || !input || !a) {
    fprintf(stderr, "Missing context, NN_MODEL, NN_INPUT or compatible ORT API\n");
    return NULL;
  }
  job *j = calloc(1, sizeof(*j));
  if (!j) { perror("allocate job"); return NULL; }
  j->api = a;
  j->owner = owner_thread = pthread_self();
  j->context = ctx;
  j->id = id;
  j->generation = generation;
  atomic_init(&j->done, 0);
  size_t size = 3 * 224 * 224 * sizeof(float);
  j->pixels = malloc(size);
  if (!j->pixels) { perror("allocate input"); goto error; }
  FILE *f = fopen(input, "rb");
  if (!f) { perror("open NN_INPUT"); goto error; }
  int valid = fread(j->pixels, 1, size, f) == size && fgetc(f) == EOF && !ferror(f);
  if (fclose(f) || !valid) {
    fprintf(stderr, "Expected exactly %zu bytes in NN_INPUT\n", size);
    goto error;
  }
  fprintf(stderr, "ONNX Runtime %s CPU RunAsync\n", OrtGetApiBase()->GetVersionString());
  int64_t dims[] = {1, 3, 224, 224};
  if (failed(a, a->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "mooncallback", &j->env)) ||
      failed(a, a->CreateSessionOptions(&j->options)) ||
      failed(a, a->SetIntraOpNumThreads(j->options, 2)) ||
      failed(a, a->CreateSession(j->env, model, j->options, &j->session)) ||
      failed(a, a->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &j->memory)) ||
      failed(a, a->CreateTensorWithDataAsOrtValue(j->memory, j->pixels, size, dims, 4,
             ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &j->input))) goto error;
  /* ORT borrows both name arrays and value slots until completion. */
  static const char *in[] = {"data"}, *out[] = {"squeezenet0_flatten0_reshape0"};
  mooncallback_retain(ctx);
  if (failed(a, a->RunAsync(j->session, NULL, in, (const OrtValue *const *)&j->input,
                            1, out, 1, &j->output, completed, j))) {
    mooncallback_release(ctx);
    goto error;
  }
  return j;
error:
  destroy(j);
  return NULL;
}

void mooncallback_ort_fail(void) { exit(EXIT_FAILURE); }

int32_t mooncallback_ort_done(job *j) {
  return !j || atomic_load_explicit(&j->done, memory_order_acquire);
}

int32_t mooncallback_ort_stopped(void) {
  const char *path = getenv("NN_STOP");
  return path && access(path, F_OK) == 0;
}

void mooncallback_ort_emit(moonbit_bytes_t bytes, int32_t length) {
  if (!pthread_equal(owner_thread, pthread_self())) {
    fprintf(stderr, "owner thread violation\n");
    exit(4);
  }
  fwrite(bytes, 1, length, stdout);
  fputc('\n', stdout);
  fflush(stdout);
}

int32_t mooncallback_ort_finish(job *j) {
  if (!j || !mooncallback_ort_done(j) || !pthread_equal(j->owner, pthread_self())) return -1;
  static const char zeros[2048] = {0};
  printf("{\"foreignThread\":%s,\"callbackThread\":%lu,\"ownerThread\":%lu,"
         "\"sourceCleared\":%s,\"inferenceOk\":%s}\n",
         j->foreign ? "true" : "false", (unsigned long)j->callback, (unsigned long)j->owner,
         memcmp(j->payload, zeros, sizeof(zeros)) == 0 ? "true" : "false",
         j->inference_ok ? "true" : "false");
  fflush(stdout);
  int result = j->post_result;
  if (result != MOONCALLBACK_ACCEPTED) fprintf(stderr, "mooncallback_post rejected result: %d\n", result);
  destroy(j);
  return result;
}
