// What the Mac game queues of a guitar input's buffers (tools/ws7/recomp/overrides/src/audio_chan.c): its I/O function
// is called with one place of its queue at a time, 128 frames or a smaller block's (RS_WWISE_BLOCK=64, 32), whatever
// the device's buffer up to that, and no frame is lost or comes twice. No device is opened.
#include "audio_chan.c"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(x)                                              \
  do {                                                        \
    if (!(x)) {                                               \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
      exit(1);                                                \
    }                                                         \
  } while (0)

static uint32_t g_block;
uint32_t rs_audio_block_frames(void) { return g_block; }
uint64_t rc_slide;
int rc_hook_add(uint64_t at, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  (void)at, (void)pre, (void)post, (void)user;
  return 0;
}
uint32_t rs_audio_real_dev(uint32_t id) { return id; }
int rs_audio_entry_channel(uint32_t id) { return (void)id, -1; }
float rs_audio_soft_gain(uint32_t id) { return (void)id, 1.0f; }

int main(void) {
  static uint8_t self[0x400], state[0x100];
  static float in[128 * 2];
  const uint32_t dev = 77;
  *(uint32_t *)(self + RC_OFF(si_dev) + 4) = dev;
  *(uint32_t *)(self + RC_OFF(si_state)) = SI_LISTENING;
  *(uint8_t **)(self + RC_OFF(si_io_state)) = state;
  for (g_block = 256; g_block >= 32; g_block /= 2) {
    const uint32_t slot = g_block < 128 ? g_block : 128;
    for (uint32_t frames = slot; frames >= 16; frames /= 2) {
      input *of = slot_of(self, 1);
      CHECK(of);
      of->channel = 1, of->gain = 1.0f, of->have = 0;
      of->list.mNumberBuffers = 1, of->list.mBuffers[0].mNumberChannels = 1;
      atomic_store(&of->dev, dev);
      uint32_t given = 0, got = 0;
      while (given < 64 * slot) {
        for (uint32_t i = 0; i < frames; i++) in[2 * i] = 9.0f, in[2 * i + 1] = (float)(given + i) / 65536.0f;
        given += frames;
        AudioBufferList list = {.mNumberBuffers = 1};
        list.mBuffers[0] = (AudioBuffer){2, frames * 2 * (uint32_t)sizeof(float), in};
        rc_ctx c = {0};
        uint64_t stack[4] = {0};
        c.r[4] = (uint64_t)(uintptr_t)stack;
        c.r[7] = (uint64_t)(uintptr_t)self, c.r[6] = dev, c.r[2] = (uint64_t)(uintptr_t)&list;
        if (before_io(&c, NULL)) continue;  // (kept until there is a whole one)
        const AudioBufferList *to = (const AudioBufferList *)(uintptr_t)c.r[2];
        CHECK(to != &list && to->mBuffers[0].mNumberChannels == 1);
        CHECK(to->mBuffers[0].mDataByteSize == slot * sizeof(float));
        const float *x = to->mBuffers[0].mData;
        for (uint32_t i = 0; i < slot; i++) CHECK(x[i] == (float)(got + i) / 65536.0f);
        got += slot;
      }
      CHECK(got == given);
    }
  }
  printf("slots of 128, 64 and 32 frames: whole, from buffers of their size and less: ok\n");
  return 0;
}
