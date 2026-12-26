// The hook points of the input layer (win32_input.c): with no mod events go straight to the game; with one they
// wait for the game thread, the hooks see the Mac's call, and a pre hook can keep an event from the game.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rc_button.h"
#include "rc_hook.h"
#include "win32_shims.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static uint32_t posted[32], key_of[32], nposted, focus = 99, nfocus;
void w32_post_input(uint32_t msg, uint32_t wp, uint32_t lp) { key_of[nposted % 32] = wp; posted[nposted++ % 32] = msg; }
void w32_user_focus(int active) { focus = (uint32_t)active; nfocus++; }

// si_io is the audio layer's point (audio/wa_engine.c): the seam hands its hooks on
static rc_hook_pre_fn si_io_pre;
int wa_si_io_hook(rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) { si_io_pre = pre; return 0; }

static uint32_t code, a, b, nseen, npost, drop_a = ~0u, fseen, drop_focus, stay_focused, key_up;
static int pre(rc_ctx *c, void *user) {
  code = (uint32_t)c->r[7];
  a = (uint32_t)c->r[6];
  b = (uint32_t)c->r[2];
  nseen++;
  if (code == 2 && a == 0x24) key_up++;
  return a == drop_a;
}
static int first(rc_ctx *c, void *user) { return (uint32_t)c->r[6] == 0x7a; }
static void post(rc_ctx *c, void *user) { npost++; }
static int pre_focus(rc_ctx *c, void *user) {
  fseen = (uint32_t)c->r[7] + 1;
  if (stay_focused) c->r[7] = 1;
  return drop_focus;
}

static int keep(rc_ctx *c, void *user) { (void)user; if (c->r[7] != 1) return 0; c->r[0] = 1; return 1; }

int main(void) {
  // no mod: at once
  w32_input_key(0x24, 1, 13);
  CHECK(nposted == 2 && posted[0] == 0x100 && posted[1] == 0x102);
  w32_input_key(0x24, 0, 0);
  CHECK(nposted == 3 && posted[2] == 0x101);
  w32_input_focus(1);
  CHECK(nfocus == 1 && focus == 1);
  w32_input_frame();

  CHECK(!rc_hook_add_seam("input_sink", pre, post, NULL, 0));
  CHECK(!rc_hook_add_seam("set_app_focus", pre_focus, NULL, NULL, 0));
  CHECK(rc_hook_add_seam("no_such_point", pre, NULL, NULL, 0));
  CHECK(!rc_hook_add_seam("si_io", pre_focus, NULL, NULL, 0) && si_io_pre == pre_focus);

  // a key waits for the frame, and goes on with the Mac's code, key code and character
  nposted = 0;
  w32_input_key(0x24, 1, 13);
  CHECK(nposted == 0 && nseen == 0);
  w32_input_frame();
  CHECK(nseen == 1 && code == 1 && a == 0x24 && b == 13 && npost == 1);
  CHECK(nposted == 2 && posted[0] == 0x100);

  // a pre hook keeps one from the game: no message, no key state, no post hook
  drop_a = 0x35;
  nposted = 0;
  w32_input_key(0x35, 1, 27);
  w32_input_frame();
  CHECK(nseen == 2 && code == 1 && a == 0x35 && nposted == 0 && npost == 1);
  CHECK(!(w32_input_vk(0x1b, 0) & 0x8000));
  drop_a = ~0u;

  // the pointer: y from the bottom, as the Mac's view has it; buttons and the wheel
  w32_input_view_height(100);
  w32_input_mouse_move(10, 30, 0, 0);
  w32_input_frame();
  CHECK(code == 3 && a == 10 && b == 70);
  w32_input_mouse_button(1, 1);
  w32_input_frame();
  CHECK(code == 5 && a == 1);
  w32_input_mouse_wheel(-120);
  w32_input_frame();
  CHECK(code == 6 && a == 0 && b == 1);

  // losing the window: what is held goes up through the hooks, in order, then the focus
  nposted = 0;
  w32_input_release_all();
  w32_input_focus(0);
  CHECK(nposted == 0 && fseen == 0);
  w32_input_frame();
  CHECK(key_up == 1 && code == 4 && a == 1);  // the key, then the button
  CHECK(fseen == 1 && focus == 0 && nfocus == 2);

  // a pre hook keeps the focus change from the game too
  drop_focus = 1;
  w32_input_focus(1);
  w32_input_frame();
  CHECK(fseen == 2 && focus == 0 && nfocus == 2);
  drop_focus = 0;

  // or changes it: the game hears the Mac's argument as the hook left it
  stay_focused = 1;
  w32_input_focus(0);
  w32_input_frame();
  CHECK(fseen == 1 && focus == 1 && nfocus == 3);
  stay_focused = 0;

  // a hook of a lower order goes first, though it was added later: what it keeps no other sees
  CHECK(!rc_hook_add_seam("input_sink", first, NULL, NULL, -100));
  nposted = nseen = 0;
  w32_input_key(0x7a, 1, 0);
  w32_input_key(0x7b, 1, 0);
  w32_input_frame();
  CHECK(nseen == 1 && a == 0x7b && nposted == 1);

  // as many hooks as the game's own points take, and then a full point says that it is one
  for (int i = 0; i < 31; i++) CHECK(!rc_hook_add_seam("set_app_focus", pre_focus, NULL, NULL, 0));
  CHECK(rc_hook_add_seam("set_app_focus", pre_focus, NULL, NULL, 0) == RC_SEAM_FULL);
  CHECK(rc_hook_add_seam("no_such_point", pre, NULL, NULL, 0) == -1);

  // the game's question of a player's cable: the hooks' answer, and with none by the mode. No event waits for it
  CHECK(w32_mode_is_cable(1, 0, 0) == 1 && w32_mode_is_cable(1, 0, 2) == 0 && w32_mode_is_cable(1, 1, 2) == 1);
  CHECK(!rc_hook_add_seam("input_mode_is_cable", keep, NULL, NULL, 0));
  CHECK(w32_mode_is_cable(1, 0, 2) == 1 && w32_mode_is_cable(0, 0, 2) == 0);

  // a mod's call to input_sink goes the way of a key from the host: through the hooks, then to the game
  uint64_t args[3] = {1, 0x24, 13};
  nposted = nseen = 0;
  CHECK(!rc_call_seam("input_sink", args, 3));
  CHECK(nseen == 0);
  w32_input_frame();
  CHECK(nseen == 1 && code == 1 && a == 0x24 && b == 13 && nposted == 2 && posted[0] == 0x100);
  args[0] = 2;
  CHECK(!rc_call_seam("input_sink", args, 3));
  w32_input_frame();
  CHECK(code == 2 && posted[2] == 0x101);
  args[0] = 3;
  CHECK(rc_call_seam("input_sink", args, 3));
  CHECK(rc_call_seam("set_app_focus", args, 3));
  CHECK(rc_call_seam(NULL, args, 3));

  // a controller's button (rc_button.h) is a key with a code from 0x80 up: the hooks see the code, and the game the
  // key its ui_inputmap gives the button. Held as the window goes, it goes up too
  static const uint8_t vk[RC_BUTTON_COUNT] = {38, 40, 37, 39, 13, 27, 119, 118, 112, 114, 113, 115, 120, 121, 116, 117,
                                              33, 34, 36, 35, '1', '2', '3', '4'};
  w32_input_release_all();  // (the keys of the checks above)
  w32_input_frame();
  for (uint32_t k = 0; k < RC_BUTTON_COUNT; k++) {
    uint64_t press[3] = {1, RC_BUTTON_KEY(k), 0}, let_go[3] = {2, RC_BUTTON_KEY(k), 0};
    nposted = 0;
    CHECK(!rc_call_seam("input_sink", press, 3));
    w32_input_frame();
    CHECK(code == 1 && a == RC_BUTTON_KEY(k) && nposted == 1 && posted[0] == 0x100 && key_of[0] == vk[k]);
    CHECK(w32_input_vk(vk[k], 1) == 0x8000);
    if (k % 2) CHECK(!rc_call_seam("input_sink", let_go, 3));
    else w32_input_release_all();
    w32_input_frame();
    CHECK(code == 2 && nposted == 2 && posted[1] == 0x101 && key_of[1] == vk[k] && !w32_input_vk(vk[k], 1));
  }
  uint64_t past[3] = {1, RC_BUTTON_KEY(RC_BUTTON_COUNT), 0};
  nposted = 0;
  CHECK(!rc_call_seam("input_sink", past, 3));
  w32_input_frame();
  CHECK(!nposted);
  // the keyboard's own keys with such codes (Spotlight 0x81, brightness 0x90) reach neither the game nor the hooks
  code = 0;
  for (int k = 0x80; k < 0x100; k++) w32_input_key(k, 1, 0), w32_input_key(k, 0, 0);
  w32_input_frame();
  CHECK(!nposted && !code);

  // more than the queue holds: the rest goes past the hooks, nothing is lost
  nposted = 0;
  for (int i = 0; i < 1100; i++) w32_input_mouse_move(i, 0, 0, 0);
  CHECK(nposted > 0);
  w32_input_frame();

  // the log a script reads (LP_INPUT_SCRIPT with a wait in it) is whole when the process ends, the last line with it
  for (int run = 0; run < 50; run++) {
    char name[] = "/tmp/test_input.XXXXXX", line[64];
    int fd = mkstemp(name), n = 0, status = 0;
    CHECK(fd >= 0);
    pid_t pid = fork();
    if (!pid) {
      dup2(fd, 2);
      setenv("LP_INPUT_SCRIPT", "@no such line", 1);
      w32_input_script();
      for (int i = 0; i < 200; i++) fprintf(stderr, "line %d\n", i);
      w32_input_script_end();
      fprintf(stderr, "line 200\n");
      w32_input_script_end();  // (a second thread's end)
      _exit(0);
    }
    CHECK(pid > 0 && waitpid(pid, &status, 0) == pid && !status);
    FILE *f = fdopen(fd, "r");
    rewind(f);
    while (fgets(line, sizeof line, f)) {
      char want[64];
      snprintf(want, sizeof want, "line %d\n", n);
      if (!strncmp(line, "line", 4)) {
        CHECK(!strcmp(line, want));
        n++;
      }
    }
    fclose(f);
    unlink(name);
    CHECK(n == 201);
  }
  puts("test_input: ok");
  return 0;
}
