#include "aaudio_fake.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

struct AAudioStreamBuilderStruct { struct AAudioStreamStruct s; };
enum { CAPACITY = 4096 };

int fake_choice = 2, fake_refuse, fake_burst = 96;
_Atomic int fake_opened, fake_hold;
static AAudioStream *g_open[2];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static AAudioStream *the(int input) {
  pthread_mutex_lock(&g_lock);
  AAudioStream *s = g_open[input];
  pthread_mutex_unlock(&g_lock);
  return s;
}
AAudioStream *fake_output(void) { return the(0); }
AAudioStream *fake_input(void) { return the(1); }
int fake_play(AAudioStream *s, float *frames, int n) {
  if (!s || !s->started) return 0;
  s->data(s, s->u, frames, n);
  return 1;
}
static void *gone(void *p) {
  AAudioStream *s = p;
  s->error(s, s->u, AAUDIO_ERROR_DISCONNECTED);
  return NULL;
}
void fake_disconnect(AAudioStream *s) {
  pthread_t t;
  pthread_create(&t, NULL, gone, s);
  pthread_join(t, NULL);
}

aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder **b) { return *b = calloc(1, sizeof **b), AAUDIO_OK; }
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder *b) { return free(b), AAUDIO_OK; }
void AAudioStreamBuilder_setDirection(AAudioStreamBuilder *b, aaudio_direction_t d) {
  b->s.input = d == AAUDIO_DIRECTION_INPUT;
}
void AAudioStreamBuilder_setDeviceId(AAudioStreamBuilder *b, int32_t id) { b->s.asked = id; }
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder *b, aaudio_performance_mode_t m) {
  b->s.low_latency = m == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY;
}
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder *b, aaudio_sharing_mode_t m) {
  b->s.exclusive = m == AAUDIO_SHARING_MODE_EXCLUSIVE;
}
void AAudioStreamBuilder_setSampleRate(AAudioStreamBuilder *b, int32_t r) { b->s.rate = r; }
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder *b, int32_t n) { b->s.channels = n; }
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder *b, aaudio_format_t f) {
  b->s.float_format = f == AAUDIO_FORMAT_PCM_FLOAT;
}
void AAudioStreamBuilder_setInputPreset(AAudioStreamBuilder *b, aaudio_input_preset_t p) { b->s.preset = p; }
void AAudioStreamBuilder_setUsage(AAudioStreamBuilder *b, aaudio_usage_t v) { b->s.usage = v; }
void AAudioStreamBuilder_setContentType(AAudioStreamBuilder *b, aaudio_content_type_t v) { (void)b, (void)v; }
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder *b, AAudioStream_dataCallback f, void *u) {
  b->s.data = f, b->s.u = u;
}
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder *b, AAudioStream_errorCallback f, void *u) {
  b->s.error = f, b->s.u = u;
}
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder *b, AAudioStream **out) {
  if (fake_refuse && b->s.asked == fake_refuse) return AAUDIO_ERROR_UNAVAILABLE;
  AAudioStream *s = malloc(sizeof *s);
  *s = b->s;
  s->device = s->asked ? s->asked : fake_choice;
  s->buffer = CAPACITY;
  pthread_mutex_lock(&g_lock);
  g_open[s->input] = s;
  fake_opened++;
  pthread_mutex_unlock(&g_lock);
  return *out = s, AAUDIO_OK;
}
static aaudio_result_t started(AAudioStream *s, int on) {
  s->started = on;
  return AAUDIO_OK;
}
aaudio_result_t AAudioStream_requestStart(AAudioStream *s) { return started(s, 1); }
aaudio_result_t AAudioStream_requestStop(AAudioStream *s) {
  const struct timespec nap = {0, 1000000};
  int one = 1;
  atomic_compare_exchange_strong(&fake_hold, &one, 2);
  while (fake_hold) nanosleep(&nap, NULL);
  return started(s, 0);
}
aaudio_result_t AAudioStream_close(AAudioStream *s) {
  pthread_mutex_lock(&g_lock);
  if (g_open[s->input] == s) g_open[s->input] = NULL;
  pthread_mutex_unlock(&g_lock);
  return AAUDIO_OK;  // (kept: the test may be looking at it)
}
aaudio_stream_state_t AAudioStream_getState(AAudioStream *s) {
  return s->started ? AAUDIO_STREAM_STATE_STARTED : AAUDIO_STREAM_STATE_OPEN;
}
int32_t AAudioStream_getDeviceId(AAudioStream *s) { return s->device; }
int32_t AAudioStream_getSampleRate(AAudioStream *s) { return s->rate; }
int32_t AAudioStream_getChannelCount(AAudioStream *s) { return s->channels; }
aaudio_sharing_mode_t AAudioStream_getSharingMode(AAudioStream *s) {
  return s->exclusive ? AAUDIO_SHARING_MODE_EXCLUSIVE : AAUDIO_SHARING_MODE_SHARED;
}
aaudio_performance_mode_t AAudioStream_getPerformanceMode(AAudioStream *s) {
  return s->low_latency ? AAUDIO_PERFORMANCE_MODE_LOW_LATENCY : AAUDIO_PERFORMANCE_MODE_NONE;
}
int32_t AAudioStream_getFramesPerBurst(AAudioStream *s) { return (void)s, fake_burst; }
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream *s) { return s->buffer; }
int32_t AAudioStream_getBufferCapacityInFrames(AAudioStream *s) { return (void)s, CAPACITY; }
aaudio_result_t AAudioStream_setBufferSizeInFrames(AAudioStream *s, int32_t n) { return s->buffer = n; }
int32_t AAudioStream_getXRunCount(AAudioStream *s) { return s->xruns; }
int64_t AAudioStream_getFramesWritten(AAudioStream *s) { return (void)s, 0; }
aaudio_result_t AAudioStream_getTimestamp(AAudioStream *s, clockid_t c, int64_t *f, int64_t *t) {
  return (void)s, (void)c, (void)f, (void)t, AAUDIO_ERROR_INVALID_STATE;
}
const char *AAudio_convertResultToText(aaudio_result_t r) {
  return r == AAUDIO_ERROR_DISCONNECTED ? "AAUDIO_ERROR_DISCONNECTED" : r ? "AAUDIO_ERROR_UNAVAILABLE" : "AAUDIO_OK";
}
