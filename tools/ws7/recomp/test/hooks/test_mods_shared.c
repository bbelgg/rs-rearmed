// The built-in fixes' part that is one source for both editions (overrides/mods/mods_shared.c), on the two
// runtimes (Makefile): the same object, built as a mod is, beside a 64-bit runtime with the Mac's kind of tables
// and a 32-bit one with Learn & Play's. The tables below are what targets.py generates in a real build, with
// values of the test's own.
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifdef RC_GUEST32
#include "rc32.h"
#include "rc32_hook.h"
#endif
#include "rc_asset.h"
#include "rc_cc.h"
#include "rc_feature.h"
#include "rc_hook.h"
#include "rc_mid.h"

#include "archives.h"
#include "mods_shared.h"
#include "players.h"
#include "players_song.h"

static void log_end(void);  // a failure while the log is captured is said on the real stderr
#define CHECK(x) do { if (!(x)) { log_end(); \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define CHECK_EQ(a, b) do { uint64_t a_ = (a), b_ = (b); if (a_ != b_) { log_end(); \
    fprintf(stderr, "FAIL %s:%d: %s = 0x%llx, not 0x%llx\n", __FILE__, __LINE__, #a, (unsigned long long)a_, \
            (unsigned long long)b_); exit(1); } } while (0)

const char rc_target_id[] = "test";
int rc_mod_dir_for(const void *caller, char *out, size_t n) { (void)caller, (void)out, (void)n; return -1; }  // rc_mods.c's

// --- the target's tables: the hook points of the fixes, each game's own convention and field offsets, and what
// the fixes call and read in the game by name: its functions at ADDR, its data at DATA
enum { INTRO, OWNED, BIND, FRAME, DETECT, POST, LOOKUP, NPOINTS, MODE = 8, PROFILE, MANAGER, BYNAME, DESTROY,
       FSEXISTS = 14, DETINIT, MIDS = 16,
       REQUEST = 24, G_FIND = 32, G_REMOVE, G_MERGE, G_SET, G_KEY, G_BUILD, G_FUP, G_FDOWN, G_DTOR, G_ADDREF, G_RELEASE,
       G_CBUILD, G_ALLOC, G_PCTOR, G_AADD, G_STORAGE, G_FARRAY, G_ACOUNT, G_AAT, G_GTEXT,
       G_ROWS, G_STEXT, G_KFREE, G_UIFIND, G_SSET, G_SREFRESH, G_PGET, G_PSET, G_STXT, G_TOLD,
       G_PSETU8, G_PSETSTR, G_MCHANGED, G_HOLDER, G_MAPPLY, G_SIGNIN, G_METER, G_LISTEN, G_DEAF, SWAP_AT, SELECT_AT, BACK_AT, PRESS_AT,
       G_PTEXT = PRESS_AT + 4, G_SAVEW, G_DONE, MANY_AT, MANY_DIALOG, MANY_NOTICE, LIST_AT, CABLE_AT,
       ACCESS_AT, CHOSEN_AT, G_SBOOL, CACHE_AT, TONES_AT = CACHE_AT + 4, BANK_AT };  // (PRESS_AT + 1, + 2: mid points'; CACHE_AT to + 3:
                                                                                    // the sound parameters')
enum { SWAP = NPOINTS, SELECT, BACK, PRESS, MANY, LIST, CABLE, ACCESS, CHOSEN, CACHE_ADD, CACHE_DROP, CACHE_UPDATE, SERVICE_END,
       TONES, BANK, NALL };  // (the hook points of the menus, after the others, those of the sound parameters and of a tone's banks)
#define ADDR(k) (0x401000u + 0x100u * (k))
#define DATA 0x402000u
enum { D_BINDING = 0x10, D_KEY_DIRECT = 0x40, D_KEY_MIC = 0x50, D_KEY_MODE = 0x60, D_TEXT_MODE = 0x68, D_TEXT_DIRECT = 0x80, D_TEXT_MIC = 0xa0,
       D_LAS_VTABLE = 0xc0, D_OTHER_VTABLE = 0xd0, D_NODE_VTABLE = 0xe0, D_COOP_VTABLE = 0xf0, D_TONE = 0x100,
       D_SIZE = 0x110 };
#ifdef RC_GUEST32
const rc_target_value rc_target_offsets[] = {{"asset_load_name", 0x10}, {"boot_intro_playing", 0x2d},
                                             {"boot_intro_state", 0x60}, {"boot_phase", 0x48},
                                             {"boot_phase3_steps", 10}, {"boot_step", 0x28}, {"efd_str_inline", 0x14},
                                             {"efd_str_size", 0x10}, {"file_index_name", -0x38}, {"fs_exists_slot", 6},
                                             {"input_slot", 0xc}, {"menu_movie_uri", 0x8c}, {"json_node_add_ref_slot", 0},
                                             {"json_node_release_slot", 1}, {"menu_page_root", 0x1a0},
                                             {"menu_page_node", 0x1c4}, {"menu_page_focus", 0x1fc},
                                             {"menu_page_focus_lists", 0x214}, {"las_page_records", 0x388},
                                             {"las_page_records2", 0x394}, {"las_page_selected", 0x3a0},
                                             {"las_page_slot_counter", 0x3a4}, {"arr_record_size", 0xfc},
                                             {"arr_coop_records", 0x370}, {"arr_coop_selected", 0x37c},
                                             {"input_list_entry", 0x20}, {"input_list_index", 0x18},
                                             {"input_list_cable", 0x1c}, {0, 0}};
// stdcall bool(void *boot), thiscall bool(void *steam, int app), and custom void(int input@eax, int force=0)
const rc_hook_name rc_target_hooks[] = {
    {"boot_intro_update", ADDR(INTRO), 1, 0, RC_CC_STDCALL, 'b', 4, 1, {{'p', 0}}},
    {"steam_dlc_owned", ADDR(OWNED), 2, 0, RC_CC_THISCALL, 'b', 4, 2, {{'p', ~1}, {'i', 0}}},
    {"input_bind", ADDR(BIND), 3, 0, RC_CC_CUSTOM, 'v', -1, 2, {{'i', ~0}, {'c', 0, 0}}},
    {"game_frame", ADDR(FRAME), 4, 0, RC_CC_CDECL, 'b', 0, 0, {{0}}},  // (the real one hides its manager argument)
    // custom void(void *service, void *name@eax), cdecl void(bool last), thiscall int(void *service)
    {"rtpc_cache_add", ADDR(CACHE_AT), 5, 0, RC_CC_CUSTOM, 'v', -1, 2, {{'p', 0}, {'p', ~0}}},
    {"rtpc_cache_drop", ADDR(CACHE_AT + 1), 6, 0, RC_CC_CUSTOM, 'v', -1, 2, {{'p', 0}, {'p', ~0}}},
    {"rtpc_cache_update", ADDR(CACHE_AT + 2), 7, 0, RC_CC_CDECL, 'v', 0, 1, {{'b', 0}}},
    {"audio_service_end", ADDR(CACHE_AT + 3), 8, 0, RC_CC_THISCALL, 'i', 0, 1, {{'p', ~1}}},
    {"input_list", ADDR(LIST_AT), 9, 0, RC_CC_THISCALL, 'p', 0, 1, {{'p', ~1}}},  // void *(void *out)
    {"tone_update", ADDR(TONES_AT), 10, 0, RC_CC_CUSTOM, 'i', -1, 1, {{'p', ~0}}},  // int(void *manager@eax)
    {"tone_bank_loaded", ADDR(BANK_AT), 11, 0, RC_CC_CDECL, 'v', 0, 1, {{'p', 0}}},
    {0, 0, 0},
};
int rc_hook_code_pops(int index) {
  // (from DETECT to CHOSEN they are the 64-bit game's, but for LIST)
  static const short pops[NALL] = {4, 4, 0, 0, [CACHE_ADD] = 4, [CACHE_DROP] = 4};
  return pops[index];
}
#define CC(cc) RC_CC_##cc
#else
const rc_target_value rc_target_offsets[] = {{"asset_load_name", 0x18}, {"boot_intro_playing", 0x39},
                                             {"boot_intro_state", 0x78}, {"boot_phase", 0x58},
                                             {"boot_phase3_steps", 12}, {"boot_step", 0x34}, {"efd_str_inline", 0x18},
                                             {"efd_str_size", 0x10}, {"file_index_name", -0x498}, {"fs_exists_slot", 7},
                                             {"input_slot", 0x14}, {"menu_movie_uri", 0xe0}, {"json_node_add_ref_slot", 0},
                                             {"json_node_release_slot", 1}, {"menu_page_root", 0x250},
                                             {"menu_page_node", 0x290}, {"menu_page_focus", 0x2e8},
                                             {"menu_page_focus_lists", 0x308}, {"las_page_records", 0x500},
                                             {"las_page_records2", 0x518}, {"las_page_selected", 0x530},
                                             {"las_page_slot_counter", 0x534}, {"arr_record_size", 0x180},
                                             {"arr_coop_records", 0x4e0}, {"arr_coop_selected", 0x4f8},
                                             {"detector_size", 0x40}, {"detector_part_fed", 4}, {"input_start_slot", 20},
                                             {"input_stop_slot", 21},
                                             {"rs_object_size_property_object", 0x78},
                                             {"property_object_ref_slot", 22},
                                             {"profile_storage_json_slot", 23},
                                             {"json_node_object_slot", 24},
                                             {"mp_options_buttons", 0x290}, {"menu_page_definition", 0x140}, {"ui_control_definition", 0x10}, {"ui_slider_changed", 0xe8},
                                             {"input_first", 0x20}, {"input_size", 0x20}, {"input_cable_slot", 31}, {"input_name_slot", 22},
                                             {"signin_player_slot", 25}, {"signin_name_slot", 26},
                                             {"signin_as_slot", 27}, {"signin_out_slot", 28}, {"signin_start_slot", 29},
                                             {"signin_is_slot", 30}, {"signin_profiles", 0x18}, {"profiles_list", 0x30},
                                             {"signin_save_name_slot", 32}, {"signin_cloud_slot", 33},
                                             {"profiles_entry_size", 0x40}, {"profiles_entry_name", 0x10},
                                             {"ui_slider_value", 0xb8}, {"two_cables_notice_due", 0x1f3},
                                             {"ui_stage_data", 0x250}, {"main_menu_multiplayer_closed", 0x4ca},
                                             {"json_node_copy_slot", 34},
                                             {"input_list_entry", 0x28}, {"input_list_index", 0x20}, {"input_list_cable", 0x24}, {0, 0}};  // (slots of the test's own, apart from fs_exists_slot)
const rc_hook_name rc_target_hooks[] = {{"boot_intro_update", ADDR(INTRO), ADDR(INTRO)},
                                        {"steam_dlc_owned", ADDR(OWNED), ADDR(OWNED)},
                                        {"input_bind", ADDR(BIND), ADDR(BIND)},
                                        {"game_frame", ADDR(FRAME), ADDR(FRAME)},
                                        {"detect_for_input", ADDR(DETECT), ADDR(DETECT)},
                                        {"ak_post_event_name", ADDR(POST), ADDR(POST)},
                                        {"play_detect_input", ADDR(LOOKUP), ADDR(LOOKUP)},
                                        {"cables_can_swap", ADDR(SWAP_AT), ADDR(SWAP_AT)},
                                        {"mp_main_select", ADDR(SELECT_AT), ADDR(SELECT_AT)},
                                        {"mp_main_back", ADDR(BACK_AT), ADDR(BACK_AT)},
                                        {"mp_options_select", ADDR(PRESS_AT), ADDR(PRESS_AT)},
                                        {"too_many_inputs", ADDR(MANY_AT), ADDR(MANY_AT)},
                                        {"input_list", ADDR(LIST_AT), ADDR(LIST_AT)},
                                        {"input_mode_is_cable", ADDR(CABLE_AT), ADDR(CABLE_AT)},
                                        {"main_menu_access", ADDR(ACCESS_AT), ADDR(ACCESS_AT)},
                                        {"main_menu_select", ADDR(CHOSEN_AT), ADDR(CHOSEN_AT)},
                                        {"rtpc_cache_add", ADDR(CACHE_AT), ADDR(CACHE_AT)},
                                        {"rtpc_cache_drop", ADDR(CACHE_AT + 1), ADDR(CACHE_AT + 1)},
                                        {"rtpc_cache_update", ADDR(CACHE_AT + 2), ADDR(CACHE_AT + 2)},
                                        {"audio_service_end", ADDR(CACHE_AT + 3), ADDR(CACHE_AT + 3)},
                                        {"tone_update", ADDR(TONES_AT), ADDR(TONES_AT)},
                                        {"tone_bank_loaded", ADDR(BANK_AT), ADDR(BANK_AT)}, {0, 0, 0}};
#define CC(cc) RC_CC_SYSV
#endif
const rc_target_value rc_target_symbols[] = {{"cables_can_swap", ADDR(SWAP_AT)},
                                            
    {"efd_str_destroy", ADDR(DESTROY), CC(THISCALL)}, {"tone_bank_loaded", ADDR(BANK_AT), CC(CDECL)},
    {"input_binding", DATA + D_BINDING, -1},     {"input_by_name", ADDR(BYNAME), CC(STDCALL)},
    {"input_key_direct", DATA + D_KEY_DIRECT, -1}, {"input_key_mic", DATA + D_KEY_MIC, -1},
    {"input_manager", ADDR(MANAGER), CC(CDECL)}, {"input_mode", ADDR(MODE), CC(CDECL)},
    {"input_profile_string", ADDR(PROFILE), CC(CDECL)},
#ifdef RC_GUEST32
    {"menu_movie_request_reg", ADDR(REQUEST), RC_CC_CUSTOM},  // the movie in eax, the id on the stack, `ret 8`
    {"json_find_ecx", ADDR(G_FIND), RC_CC_THISCALL},          // (node), the name in eax
    {"json_key_intern", ADDR(G_KEY), RC_CC_THISCALL},         // (text, &out)
#else
    {"detector_init", ADDR(DETINIT), RC_CC_SYSV},       // a third and a fourth player are this game's alone
    {"efd_alloc", ADDR(G_ALLOC), RC_CC_SYSV},
    {"property_object_ctor", ADDR(G_PCTOR), RC_CC_SYSV},
    {"json_array_add", ADDR(G_AADD), RC_CC_SYSV},
    {"profile_storage", ADDR(G_STORAGE), RC_CC_SYSV},
    {"json_find_array", ADDR(G_FARRAY), RC_CC_SYSV},
    {"json_array_count", ADDR(G_ACOUNT), RC_CC_SYSV},
    {"json_array_at", ADDR(G_AAT), RC_CC_SYSV},
    {"json_get_text", ADDR(G_GTEXT), RC_CC_SYSV},
    {"mp_options_player_rows", ADDR(G_ROWS), RC_CC_SYSV},
    {"json_set_text", ADDR(G_STEXT), RC_CC_SYSV},
    {"json_set_bool", ADDR(G_SBOOL), RC_CC_SYSV},
    {"json_key_free", ADDR(G_KFREE), RC_CC_SYSV},
    {"ui_find", ADDR(G_UIFIND), RC_CC_SYSV},
    {"ui_slider_set", ADDR(G_SSET), RC_CC_SYSV},
    {"ui_slider_refresh", ADDR(G_SREFRESH), RC_CC_SYSV},
    {"profile_get_bool", ADDR(G_PGET), RC_CC_SYSV},
    {"profile_set_bool", ADDR(G_PSET), RC_CC_SYSV},
    {"profile_set_u8", ADDR(G_PSETU8), RC_CC_SYSV},
    {"profile_set_string", ADDR(G_PSETSTR), RC_CC_SYSV},
    {"input_mode_changed", ADDR(G_MCHANGED), RC_CC_SYSV},
    {"input_apply_holder", ADDR(G_HOLDER), RC_CC_SYSV},
    {"input_mode_apply", ADDR(G_MAPPLY), RC_CC_SYSV},
    {"input_key_mode", DATA + D_KEY_MODE, -1},
    {"ui_slider_text", ADDR(G_STXT), RC_CC_SYSV},
    {"autosave_signin_query", ADDR(G_SIGNIN), RC_CC_SYSV},
    {"profile_text", ADDR(G_PTEXT), RC_CC_SYSV},
    {"save_file_write", ADDR(G_SAVEW), RC_CC_SYSV},
    {"profile_save_done", ADDR(G_DONE), RC_CC_SYSV},
    {"two_cables_dialog_ret", ADDR(MANY_DIALOG), -1},  {"two_cables_notice_ret", ADDR(MANY_NOTICE), -1},
    {"tone_context", DATA + D_TONE, -1},
    {"intensity_meter_on", ADDR(G_METER), RC_CC_SYSV},
    {"play_detect_input", ADDR(LOOKUP), RC_CC_SYSV},
    {"detect_start", ADDR(G_LISTEN), RC_CC_SYSV},
    {"detect_stop", ADDR(G_DEAF), RC_CC_SYSV},
    {"mp_options_row_changed", ADDR(G_TOLD), RC_CC_SYSV},
    {"menu_movie_request", ADDR(REQUEST), RC_CC_SYSV},  // (movie, a pointer to the id's words)
    {"json_find", ADDR(G_FIND), RC_CC_SYSV},
    {"json_key_make", ADDR(G_KEY), RC_CC_SYSV},         // (&out, text)
#endif
    {"json_object_remove", ADDR(G_REMOVE), CC(STDCALL)}, {"json_object_merge", ADDR(G_MERGE), CC(THISCALL)},
    {"json_object_set", ADDR(G_SET), CC(STDCALL)},       {"las_build", ADDR(G_BUILD), CC(THISCALL)},
    {"las_page_vtable", DATA + D_LAS_VTABLE, -1},        {"menu_focus_up", ADDR(G_FUP), CC(THISCALL)},
    {"menu_focus_down", ADDR(G_FDOWN), CC(THISCALL)},    {"arr_record_dtor", ADDR(G_DTOR), CC(THISCALL)},
    {"arr_coop_vtable", DATA + D_COOP_VTABLE, -1},       {"arr_coop_build", ADDR(G_CBUILD), CC(THISCALL)},
    {0, 0, 0}};
const uint64_t rc_hook_points[] = {ADDR(INTRO), ADDR(OWNED), ADDR(BIND), ADDR(FRAME), ADDR(DETECT), ADDR(POST), ADDR(LOOKUP),
                                   ADDR(SWAP_AT), ADDR(SELECT_AT), ADDR(BACK_AT), ADDR(PRESS_AT), ADDR(MANY_AT),
                                   ADDR(LIST_AT), ADDR(CABLE_AT), ADDR(ACCESS_AT), ADDR(CHOSEN_AT), ADDR(CACHE_AT),
                                   ADDR(CACHE_AT + 1), ADDR(CACHE_AT + 2), ADDR(CACHE_AT + 3), ADDR(TONES_AT),
                                   ADDR(BANK_AT), 0};
const int rc_hook_npoints = NALL;
// The mid points the fixes here hook, with their values where each game has them. Skip Tuner's answer: the low
// byte of a register, a local below the frame pointer. The batched mounting's four: registers on the Mac; in
// Learn & Play an argument above the frame pointer too, and at the file question the path and the answer in one
// register, the game's call not yet made.
#define SKIP_LOCAL (-0x1d)
enum { M_SKIP, M_REQUEST, M_RESPONSE, M_MOUNT, M_EXISTS, M_ASKED, M_LOCATE, M_LOCATED, M_INDEXED, M_ALT, M_LABEL, M_ROOT,
       M_OPEN, M_FUP, M_FDOWN, M_CSORT, M_CSEL, M_PROFILES, M_OPTIONS, M_OPTROW, M_METER1,
       M_METER2, M_MAIN, M_MAINUP, M_MAINDOWN, M_SIGNED, M_MARKED };
#ifdef RC_GUEST32
const rc_mid_name rc_target_mids[] = {
    {"tuner_skip_offer", ADDR(DESTROY + 1), 0, 1, {{"offer", 'b', RC_MID_MEM | 5, SKIP_LOCAL}}, 0, {0}, 0},
    {"manifest_request", ADDR(MIDS), 0, 1, {{"request", 'p', 3, 0}}, 0, {0}, 0},
    {"manifest_response", ADDR(MIDS + 1), 0, 2, {{"manager", 'p', 1, 0}, {"response", 'p', RC_MID_MEM | 5, 8}}, 0,
     {0}, 0},
    {"fs_mount", ADDR(MIDS + 2), 0, 2, {{"path", 'p', RC_MID_MEM | 5, 8}, {"fs", 'p', 0, 0}}, 0, {0}, 0},
    {"fs_exists", ADDR(MIDS + 3), 0, 3, {{"fs", 'p', 1, 0}, {"path", 'p', 0, 0}, {"found", 'b', 0, 0}}, 1,
     {"answered"}, 0},
    {"menu_request", ADDR(MIDS + 4), 0, 3,
     {{"movie", 'p', 6, 0}, {"id_lo", 'i', RC_MID_MEM | 5, 8}, {"id_hi", 'i', RC_MID_MEM | 5, 12}}, 0, {0}, 0},
    {"menu_locate", ADDR(MIDS + 5), 0, 0, {{0}}, 0, {0}, 0},
    {"menu_located", ADDR(MIDS + 6), 0, 1, {{"accepted", 'b', 0, 0}}, 0, {0}, 0},
    {"file_indexed", ADDR(MIDS + 7), 0, 1, {{"frame", 'p', 5, 0}}, 0, {0}, 0},
    {"las_alt_slot", ADDR(MIDS + 8), 0, 3,
     {{"filled", 'i', RC_MID_MEM | 4, 0x6c}, {"page", 'p', 3, 0}, {"record", 'i', RC_MID_MEM | 4, 0x44}}, 1, {"latch"}, 0},
    {"las_alt_label", ADDR(MIDS + 9), 0, 1, {{"text", 'p', 7, 0}}, 0, {0}, 0},
    {"las_alt_root", ADDR(MIDS + 10), 0, 1, {{"page", 'p', 3, 0}}, 0, {0}, 0},
    {"las_alt_page", ADDR(MIDS + 11), 0, 1, {{"page", 'p', 7, 0}}, 0, {0}, 0},
    {"menu_focus_step_up", ADDR(MIDS + 12), 0, 2, {{"page", 'p', 7, 0}, {"steps", 'i', RC_MID_MEM | 5, 8}}, 0, {0}, 0},
    {"menu_focus_step_down", ADDR(MIDS + 13), 0, 2, {{"page", 'p', 7, 0}, {"steps", 'i', RC_MID_MEM | 5, 8}}, 0, {0}, 0},
    {"coop_sort_order", ADDR(MIDS + 14), 0, 3,
     {{"row", 'd', 32, 0}, {"record", 'i', RC_MID_MEM | 4, 0x38}, {"page", 'p', RC_MID_MEM | 4, 0x18}}, 0, {0}, 0},
    {"coop_select", ADDR(MIDS + 15), 0, 2, {{"record", 'i', 1, 0}, {"page", 'p', 3, 0}}, 0, {0}, 0},
    {0}};
#else
const rc_mid_name rc_target_mids[] = {
    {"tuner_skip_offer", ADDR(DESTROY + 1), 0, 1, {{"offer", 'b', 14, 0}}, 0, {0}, 0},
    {"manifest_request", ADDR(MIDS), 0, 1, {{"request", 'p', 13, 0}}, 0, {0}, 0},
    {"manifest_response", ADDR(MIDS + 1), 0, 2, {{"manager", 'p', 7, 0}, {"response", 'p', 6, 0}}, 0, {0}, 0},
    {"fs_mount", ADDR(MIDS + 2), 0, 2, {{"path", 'p', 7, 0}, {"fs", 'p', 6, 0}}, 0, {0}, 0},
    {"fs_exists", ADDR(MIDS + 3), 0, 3, {{"fs", 'p', 7, 0}, {"path", 'p', 6, 0}, {"found", 'b', 0, 0}}, 1,
     {"answered"}, 0},
    {"menu_request", ADDR(MIDS + 4), 0, 3,
     {{"movie", 'p', 7, 0}, {"id_lo", 'i', RC_MID_MEM | 6, 0}, {"id_hi", 'i', RC_MID_MEM | 6, 4}}, 0, {0}, 0},
    {"menu_locate", ADDR(MIDS + 5), 0, 0, {{0}}, 0, {0}, 0},
    {"menu_located", ADDR(MIDS + 6), 0, 1, {{"accepted", 'b', 0, 0}}, 0, {0}, 0},
    {"file_indexed", ADDR(MIDS + 7), 0, 1, {{"frame", 'p', 5, 0}}, 0, {0}, 0},
    {"las_alt_slot", ADDR(MIDS + 8), 0, 3,
     {{"filled", 'i', RC_MID_MEM | 5, -0x348}, {"page", 'p', 12, 0}, {"record", 'q', 13, 0}}, 1, {"latch"}, 0},
    {"las_alt_label", ADDR(MIDS + 9), 0, 1, {{"text", 'p', 1, 0}}, 0, {0}, 0},
    {"las_alt_root", ADDR(MIDS + 10), 0, 1, {{"page", 'p', 15, 0}}, 0, {0}, 0},
    {"las_alt_page", ADDR(MIDS + 11), 0, 1, {{"page", 'p', 13, 0}}, 0, {0}, 0},
    {"menu_focus_step_up", ADDR(MIDS + 12), 0, 2, {{"page", 'p', 3, 0}, {"steps", 'i', 12, 0}}, 0, {0}, 0},
    {"menu_focus_step_down", ADDR(MIDS + 13), 0, 2, {{"page", 'p', 13, 0}, {"steps", 'i', 12, 0}}, 0, {0}, 0},
    {"coop_sort_order", ADDR(MIDS + 14), 0, 3,
     {{"row", 'd', 16, 0}, {"record", 'i', 13, 0}, {"page", 'p', RC_MID_MEM | 5, -0x2e8}}, 0, {0}, 0},
    {"coop_select", ADDR(MIDS + 15), 0, 2, {{"record", 'i', 0, 0}, {"page", 'p', 14, 0}}, 0, {0}, 0},
    {"players_profiles", ADDR(MIDS + 16), 0, 1, {{"profiles", 'p', RC_MID_MEM | 5, -0x678}}, 0, {0}, 0},
    {"players_options", ADDR(MIDS + 17), 0, 1, {{"page", 'p', 13, 0}}, 0, {0}, 0},
    {"players_options_row", ADDR(MIDS + 18), 0, 2, {{"page", 'p', 12, 0}, {"slider", 'p', 6, 0}}, 0, {0}, 0},
    {"mp_options_meter1", ADDR(MIDS + 19), 0, 3, {{"page", 'p', 15, 0}, {"meter", 'p', 3, 0}, {"input", 'i', 7, 0}}, 0, {0}, 0},
    {"mp_options_meter2", ADDR(MIDS + 20), 0, 3, {{"page", 'p', 15, 0}, {"meter", 'p', 3, 0}, {"input", 'i', 7, 0}}, 0, {0}, 0},
    {"mp_main_build", ADDR(MIDS + 21), 0, 2, {{"session_locked", 'i', 13, 0}, {"others_open", 'i', 12, 0}}, 0, {0}, 0},
    {"mp_main_up", ADDR(MIDS + 22), 0, 2,
     {{"session_locked", 'i', RC_MID_MEM | 5, -0x6c}, {"others_open", 'i', 0, 0}}, 0, {0}, 0},
    {"mp_main_down", ADDR(MIDS + 23), 0, 2,
     {{"session_locked", 'i', RC_MID_MEM | 5, -0x6c}, {"others_open", 'i', 0, 0}}, 0, {0}, 0},
    {"mp_options_signed", ADDR(PRESS_AT + 1), 0, 0, {{0}}, 0, {0}, 0},
    {"players_row_marked", ADDR(PRESS_AT + 2), 0, 1, {{"player", 'i', 0, 0}}, 1, {"skip"}, 0},
    {0}};
#endif
// (the edit groups the built-in fixes switch on)
const rc_edit_name rc_target_edits[] = {
#ifndef RC_GUEST32
    {"four_players", 12, 0},
#endif
    {"archive_numbers", 1, 0}, {0, 0, 0}};
#define OFF(name) ((uint32_t)rc_off(name))

// What is logged for a while: between log_start and log_stop into `logged`; logged_lines counts the lines that are
// exactly `line`
static FILE *log_file;
static int log_stderr;
static char logged[16384];
static void log_start(void) {
  fflush(stderr);
  log_file = tmpfile();
  CHECK(log_file);
  log_stderr = dup(2);
  dup2(fileno(log_file), 2);
}
static void log_end(void) {
  if (!log_file) return;
  fflush(stderr);
  dup2(log_stderr, 2);
  close(log_stderr);
}
static void log_stop(void) {
  log_end();
  rewind(log_file);
  logged[fread(logged, 1, sizeof logged - 1, log_file)] = 0;
  fclose(log_file);
  log_file = 0;
}
static int logged_lines(const char *line) {
  size_t len = strlen(line);
  int n = 0;
  for (const char *p = logged; *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : p + strlen(p))
    n += !strncmp(p, line, len) && p[len] == '\n';
  return n;
}

_Noreturn void rc_fail(const char *what, uint64_t a) {
  fprintf(stderr, "rc_fail %s 0x%llx\n", what, (unsigned long long)a);
  exit(1);
}

// --- the game's side of Player 2's saved input: what the fix calls and reads, as each game has it. A pointer
// the game holds is its own width, and what it is handed has to be its own memory.
static uint8_t *data;  // DATA as the host sees it
#ifdef RC_GUEST32
static uint64_t as_game(const void *h) { return h ? RC32_G(h) : 0; }
static void *as_host(uint64_t g) { return g ? RC32_H((uint32_t)g) : 0; }
static void *game_alloc(uint32_t size) { return RC32_H(rc32_alloc(size)); }
#else
uint64_t rc_slide;
static uint64_t as_game(const void *h) { return (uint64_t)(uintptr_t)h; }
static void *as_host(uint64_t g) { return (void *)(uintptr_t)g; }
static void *game_alloc(uint32_t size) { return calloc(1, size); }
#endif
static void put_ptr(uint8_t *at, const void *h) {
  uint64_t g = as_game(h);
  memcpy(at, &g, (size_t)rc_guest_ptr_size);
}
static void *get_ptr(const uint8_t *at) {
  uint64_t g = 0;
  memcpy(&g, at, (size_t)rc_guest_ptr_size);
  return as_host(g);
}

static int game_mode_is, mode_calls, profile_calls, manager_calls, by_name_calls;
static uint32_t mode_player, profile_player;
static const char *profile_key;   // the key the profile was asked for
static const char *profile_text;  // what the profile has under it; null: a string with no text at all
static char by_name_seen[600];
#define TEXT_HEAP 512
static const char *input_name;    // the one input the manager has, and the object it is
static uint8_t *input_obj, *manager_obj, *text_heap;
static int input_obj_cable;  // input_obj is a Real Tone Cable
static uint8_t *profile_out;      // the string the profile's text was last written into
static int text_live, text_frees, destroy_calls;  // text_heap holds a text the game has not freed; frees of it

// input_mode(player) -> al, the rest of eax whatever it was
static int more_mode[2], more_modes;  // players 3 and 4's, and how often one was set
static char more_mic[2][64];  // and the microphone their profiles name
static uint32_t game_mode(uint32_t player) {
  if (player == 2 || player == 3) return 0xffffff00u | (uint32_t)more_mode[player - 2];
  mode_calls++;
  mode_player = player;
  return 0xffffff00u | (uint32_t)game_mode_is;
}
// input_profile_string(player, key, string *out): the game's small string, given empty; a text that fits before
// its size word goes in place, a longer one behind a pointer at its start
static void game_profile_string(uint32_t player, const char *key, uint8_t *out) {
  uint8_t *end = out + rc_off("efd_str_size"), *in_place = out + rc_off("efd_str_inline");
  size_t n = profile_text ? strlen(profile_text) : 0;
  profile_calls++;
  profile_player = player;
  profile_key = key;
  profile_out = out;
  CHECK(key && out);  // null: the runtime could not hand the game what it was given
  CHECK(get_ptr(end) == out && get_ptr(in_place) == end);
  CHECK(n < TEXT_HEAP);
  CHECK(!text_live);  // the text of the call before was never freed
  if (!profile_text) {
    put_ptr(out, 0);
    put_ptr(end, 0);
    put_ptr(in_place, 0);
  } else if (n < (size_t)rc_off("efd_str_size")) {
    memcpy(out, profile_text, n);
    put_ptr(end, out + n);
  } else {
    memcpy(text_heap, profile_text, n);
    put_ptr(out, text_heap);
    put_ptr(end, text_heap + n);
    put_ptr(in_place, text_heap + n);  // the end of what was allocated
    text_live = 1;
  }
}
// efd_str_destroy(string *): frees the text unless it is in place, as the game's own callers do once they have
// read the string; what was there is gone
static uint8_t *list_heap[8];  // the input list's test: the texts its entries hold, each freed once (null then)
static int list_destroys;
static void game_str_destroy(uint8_t *s) {
  uint8_t *end = s + rc_off("efd_str_size"), *in_place = s + rc_off("efd_str_inline");
  if (list_heap[7] == (uint8_t *)1) {  // (the list's test is on)
    list_destroys++;
    if (get_ptr(in_place) == end) return;
    int k = 0;
    while (k < 7 && list_heap[k] != get_ptr(s)) k++;
    CHECK(k < 7);
    list_heap[k] = 0;
    return;
  }
  destroy_calls++;
  CHECK(s && s == profile_out);
  if (get_ptr(in_place) == end || !get_ptr(s)) return;
  CHECK(get_ptr(s) == text_heap && text_live);
  memset(text_heap, 0xdd, TEXT_HEAP);
  text_live = 0;
  text_frees++;
}
// The manager's ten inputs where `in_names` has any (a third and a fourth player's choice of input): each one's
// first word its device's object, whose name the device's vtable gives, and its slot its place
static const char *in_names[10];
static uint8_t in_dev[10][0x20];  // each input's device, which input_by_name gives (its slot at input_slot)
static void in_list(const char *a, const char *b, const char *c) {
  const char *const names[3] = {a, b, c};
  for (int k = 0; k < 10; k++) {
    uint8_t *in = manager_obj + 0x20 + k * 0x20;
    uint32_t slot = (uint32_t)k;
    in_names[k] = k < 3 ? names[k] : NULL;
    put_ptr(in, a ? in_dev[k] : NULL);
    memcpy(in_dev[k] + rc_off("input_slot"), &slot, 4);
  }
}
// input_by_name(manager, name) -> the input, or null
static void *game_by_name(void *manager, const char *name) {
  by_name_calls++;
  CHECK(manager == manager_obj && name);
  snprintf(by_name_seen, sizeof by_name_seen, "%s", name);
  for (int k = 0; k < 10; k++)
    if (in_names[k] && !strcmp(name, in_names[k])) return in_dev[k];
  return input_name && !strcmp(name, input_name) ? input_obj : 0;
}

// A third and a fourth player (players.c): the detector's constructor, and the manager's start and stop of a slot's
// sound
static int det_inits, start_calls, stop_calls, start_answer;
static uint8_t *det_made[4];
static uint32_t det_input[4], start_slot, stop_slot;
static char start_play[40], start_stop[40];
static void game_detector_init(uint8_t *det, uint32_t input) {
  CHECK(det && det_inits < 4);
  memset(det, 0xee, (size_t)rc_off("detector_size"));
  memset(det, 0, 8);  // (no parts yet, as the game's constructor leaves it)
  det_made[det_inits] = det;
  det_input[det_inits++] = input;
}
static uint32_t game_input_start(void *manager, uint32_t slot, const char *play, const char *stop) {
  CHECK(manager == manager_obj && play && stop);
  start_calls++;
  start_slot = slot;
  snprintf(start_play, sizeof start_play, "%s", play);
  snprintf(start_stop, sizeof start_stop, "%s", stop);
  return 0xffffff00u | (uint32_t)start_answer;
}
static void game_input_stop(void *manager, uint32_t slot, uint32_t keep) {
  CHECK(manager == manager_obj && !keep);
  stop_calls++;
  stop_slot = slot;
}

// The game's request for a menu movie (the white loading screen's resend): what it was given, and its answer
static void game_request(const void *movie, uint32_t lo, uint32_t hi);

// A file system object's question, has it this file: the whole file system's, and three archives', which answer
// for a path from where they are mounted. Each counts what it was asked.
#define ARCHIVES 3
static uint8_t *fs_whole, *fs_arch[ARCHIVES];
static int whole_asks, arch_asks[ARCHIVES];
static const char *whole_has, *arch_has[ARCHIVES];  // the one file each has beside an archive's appid.appid; null: none
static int arch_appid[ARCHIVES];                    // the archive answers for its appid.appid
static char whole_asked[200], arch_asked[200];      // the last path each kind was asked
static uint32_t game_fs_exists(uint8_t *fs, const char *path) {
  CHECK(fs && path);  // null: the runtime could not hand the game what it was given
  if (fs == fs_whole) {
    whole_asks++;
    snprintf(whole_asked, sizeof whole_asked, "%s", path);
    return 0xffffff00u | (uint32_t)(whole_has && !strcmp(path, whole_has));  // al, the rest whatever it was
  }
  for (int k = 0; k < ARCHIVES; k++) {
    if (fs != fs_arch[k]) continue;
    arch_asks[k]++;
    if (!strcmp(path, "appid.appid")) return (uint32_t)arch_appid[k];
    snprintf(arch_asked, sizeof arch_asked, "%s", path);
    return arch_has[k] && !strcmp(path, arch_has[k]);
  }
  CHECK(!"a file system object the game has not");
  return 0;
}

// The scrolling Learn a Song page's game (alt_scroll below): what its functions do, whatever the convention
static void *g_find(uint8_t *node, const char *name);
static int g_remove(uint8_t *node, uint8_t *key);
static void g_merge(uint8_t *target, uint8_t *source, uint32_t replace);
static void g_set(uint8_t *node, uint8_t *key, uint8_t *value);
static void g_key(const char *text, uint8_t *out);
static void g_build(uint8_t *page);
static void g_cbuild(uint8_t *page);
static void g_focus(uint8_t *page, int steps, int down);
static void g_dtor(uint8_t *record);
static void g_ref(uint8_t *node, int add);

// --- what the runtimes need of an image: the game's functions above, by each one's convention
#ifdef RC_GUEST32
static uint32_t rd(uint32_t g) { uint32_t v; memcpy(&v, RC32_H(g), 4); return v; }
static void wr(uint32_t g, uint32_t v) { memcpy(RC32_H(g), &v, 4); }
// a guest `ret N` with eax; ecx and edx are the callee's to spoil
static void ret32(rc_ctx *c, uint32_t eax, uint32_t pops) {
  uint32_t sp = (uint32_t)c->r[4];
  c->r[0] = eax;
  c->r[1] = c->r[2] = 0xdeadbeefu;
  c->ret_to = rd(sp);
  c->r[4] = sp + 4 + pops;
}
static uint32_t arg32(rc_ctx *c, int k) { return rd((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
static void f_mode(rc_ctx *c) { ret32(c, game_mode(arg32(c, 0)), 0); }
static void f_profile(rc_ctx *c) {
  game_profile_string(arg32(c, 0), as_host(arg32(c, 1)), as_host(arg32(c, 2)));
  ret32(c, 1, 0);
}
static void f_manager(rc_ctx *c) {
  manager_calls++;
  ret32(c, (uint32_t)as_game(manager_obj), 0);
}
static void f_by_name(rc_ctx *c) {  // stdcall
  ret32(c, (uint32_t)as_game(game_by_name(as_host(arg32(c, 0)), as_host(arg32(c, 1)))), 8);
}
static void f_destroy(rc_ctx *c) {  // thiscall: the string in ecx
  game_str_destroy(as_host((uint32_t)c->r[1]));
  ret32(c, 0, 0);
}
static void f_fs_exists(rc_ctx *c) {  // thiscall: the object in ecx, the path on the stack, `ret 4`
  ret32(c, game_fs_exists(as_host((uint32_t)c->r[1]), as_host(arg32(c, 0))), 4);
}
static void f_request(rc_ctx *c) {  // custom: the movie in eax, the id's words on the stack, `ret 8`
  uint32_t movie = (uint32_t)c->r[0];
  game_request(as_host(movie), arg32(c, 0), arg32(c, 1));
  ret32(c, 0, 8);
}
// the scroll game's functions (g_* below): thiscall ones have their object in ecx, stdcall ones everything on the stack
static void f_find(rc_ctx *c) {  // thiscall (node), the name in eax
  ret32(c, (uint32_t)as_game(g_find(as_host((uint32_t)c->r[1]), as_host((uint32_t)c->r[0]))), 0);
}
static void f_remove(rc_ctx *c) { ret32(c, g_remove(as_host(arg32(c, 0)), as_host(arg32(c, 1))), 8); }
static void f_merge(rc_ctx *c) {  // thiscall (target), source, replace
  g_merge(as_host((uint32_t)c->r[1]), as_host(arg32(c, 0)), arg32(c, 1));
  ret32(c, 0, 8);
}
static void f_set(rc_ctx *c) {
  g_set(as_host(arg32(c, 0)), as_host(arg32(c, 1)), as_host(arg32(c, 2)));
  ret32(c, 0, 12);
}
static void f_key(rc_ctx *c) {  // thiscall (text), &out
  g_key(as_host((uint32_t)c->r[1]), as_host(arg32(c, 0)));
  ret32(c, 0, 4);
}
static void f_build(rc_ctx *c) { g_build(as_host((uint32_t)c->r[1])); ret32(c, 0, 0); }
static void f_fup(rc_ctx *c) { g_focus(as_host((uint32_t)c->r[1]), (int)arg32(c, 0), 0); ret32(c, 0, 4); }
static void f_fdown(rc_ctx *c) { g_focus(as_host((uint32_t)c->r[1]), (int)arg32(c, 0), 1); ret32(c, 0, 4); }
static void f_cbuild(rc_ctx *c) { g_cbuild(as_host((uint32_t)c->r[1])); ret32(c, 0, 0); }
static void f_dtor(rc_ctx *c) { g_dtor(as_host((uint32_t)c->r[1])); ret32(c, 0, 0); }
static void f_addref(rc_ctx *c) { g_ref(as_host((uint32_t)c->r[1]), 1); ret32(c, 0, 0); }
static void f_release(rc_ctx *c) { g_ref(as_host((uint32_t)c->r[1]), 0); ret32(c, 0, 0); }
static void bank_again(uint64_t name);
static void f_bank(rc_ctx *c) { bank_again(arg32(c, 0)); ret32(c, 0, 0); }
rc_fn rc32_lookup(uint32_t g) {
  if (g == ADDR(G_FIND)) return f_find;
  if (g == ADDR(G_REMOVE)) return f_remove;
  if (g == ADDR(G_MERGE)) return f_merge;
  if (g == ADDR(G_SET)) return f_set;
  if (g == ADDR(G_KEY)) return f_key;
  if (g == ADDR(G_BUILD)) return f_build;
  if (g == ADDR(G_CBUILD)) return f_cbuild;
  if (g == ADDR(G_FUP)) return f_fup;
  if (g == ADDR(G_FDOWN)) return f_fdown;
  if (g == ADDR(G_DTOR)) return f_dtor;
  if (g == ADDR(G_ADDREF)) return f_addref;
  if (g == ADDR(G_RELEASE)) return f_release;
  if (g == ADDR(BANK_AT)) return f_bank;
  return g == ADDR(MODE) ? f_mode : g == ADDR(PROFILE) ? f_profile : g == ADDR(MANAGER) ? f_manager
       : g == ADDR(BYNAME) ? f_by_name : g == ADDR(DESTROY) ? f_destroy : g == ADDR(FSEXISTS) ? f_fs_exists
       : g == ADDR(REQUEST) ? f_request : 0;
}
int rc32_tls_images(const rc32_tls_image **out) {
  *out = 0;
  return 0;
}
#else
// The profile entries players.c makes: each allocated at the property object's size, constructed, referenced,
// added to the list and released, in that order (`prof_step` of an entry goes 1 to 5)
enum { PROF_MAX = 4 };
static void *prof_obj[PROF_MAX], *prof_list;
static int prof_n, prof_step[PROF_MAX], prof_bad;
static int prof_of(const void *o) {
  for (int i = 0; i < prof_n; i++)
    if (prof_obj[i] == o) return i;
  return -1;
}
static void prof_next(const void *o, int step) {
  int i = prof_of(o);
  if (i < 0 || prof_step[i] != step - 1) prof_bad++;
  else prof_step[i] = step;
}
// The saved profiles players.c reads. The storage gives a document for a file's name: LocalProfiles.json's object
// has the array "Profiles" of four values, each an object with a name and an id; the files of the first two's ids
// have an object, the third one's does not exist, and the last's id is no file's name. `sv_refs` counts the
// references the reader holds: each back to 0 when it is done.
enum { SV_SAVED = 4, SV_FILES = 2 };
enum { SV_STORAGE, SV_LIST_DOC, SV_LIST_OBJ, SV_ARRAY, SV_VALUE, SV_ENTRY = SV_VALUE + SV_SAVED,
       SV_FILE_DOC = SV_ENTRY + SV_SAVED, SV_FILE_OBJ = SV_FILE_DOC + SV_FILES, SV_N = SV_FILE_OBJ + SV_FILES };
static char sv[SV_N][8];
static const char *SV_NAME[SV_SAVED] = {"Ann", "Di", "Bo", "Cy"};
static const char *const SV_ID[SV_SAVED] = {"AAAA1111", "DDDD4444", "BBBB2222", "../AAAA1111"};
static int sv_refs[SV_N], sv_reads, sv_there, sv_merges, sv_bad;
static void *sv_merged[2];
static int sv_lost;         // the first one's file is gone too
static int sv_merged_file;  // which file the last one was, of SV_FILES
static int sv_of(const void *o) {
  for (int i = 0; i < SV_N; i++)
    if (o == sv[i]) return i;
  return -1;
}
static uint64_t sv_vcall(int v, int slot, const uint64_t *args, int nargs) {
  if (slot == (int)rc_off("profile_storage_json_slot")) {
    const char *file = as_host(args[2]);
    void *doc = NULL;
    CHECK_EQ(nargs, 3);
    CHECK_EQ(v, SV_STORAGE);
    CHECK_EQ(args[1], as_game(sv[SV_STORAGE]));
    sv_reads++;
    if (!strcmp(file, "LocalProfiles.json")) doc = sv_there ? sv[SV_LIST_DOC] : NULL;
    else if (!strcmp(file, "AAAA1111_PRFLDB")) doc = sv_lost ? NULL : sv[SV_FILE_DOC];
    else if (!strcmp(file, "DDDD4444_PRFLDB")) doc = sv[SV_FILE_DOC + 1];
    else if (strcmp(file, "BBBB2222_PRFLDB")) sv_bad++;  // nothing else is ever asked for
    if (doc) sv_refs[sv_of(doc)]++;
    put_ptr(as_host(args[0]), doc);
    return args[0];
  }
  CHECK_EQ(nargs, 1);
  if (slot == (int)rc_off("json_node_release_slot")) sv_refs[v]--;
  else if (slot != (int)rc_off("json_node_object_slot")) sv_bad++;
  else if (v == SV_LIST_DOC) return as_game(sv[SV_LIST_OBJ]);
  else if (v >= SV_FILE_DOC && v < SV_FILE_DOC + SV_FILES) return as_game(sv[v - SV_FILE_DOC + SV_FILE_OBJ]);
  else if (v >= SV_VALUE && v < SV_VALUE + SV_SAVED) return as_game(sv[v - SV_VALUE + SV_ENTRY]);
  else sv_bad++;
  return 0;
}
// json_get_text(string *out, object, name): the game's small string, given empty, with the text in place
static uint64_t sv_text(uint8_t *out, const void *object, const char *name) {
  uint8_t *end = out + rc_off("efd_str_size"), *in_place = out + rc_off("efd_str_inline");
  int v = sv_of(object) - SV_ENTRY;
  const char *t = v < 0 || v >= SV_SAVED ? NULL : !strcmp(name, "PlayerName") ? SV_NAME[v] : !strcmp(name, "UniqueID") ? SV_ID[v] : NULL;
  CHECK(get_ptr(end) == out && get_ptr(in_place) == end);
  profile_out = out;  // the string efd_str_destroy is to see next
  if (!t) return sv_bad++, 0;
  CHECK(strlen(t) < (size_t)rc_off("efd_str_size"));
  memcpy(out, t, strlen(t));
  put_ptr(end, out + strlen(t));
  return 1;
}
// The Multiplayer options' page players_menu.c works on: its rows' object at the page's mp_options_buttons, with
// the name rows of players 3 and 4 when it is their page (`op_has`), and CONTINUE ("ready") with its action, marked
// by the overlay or not. While `op_on`, a key is the address of its text.
enum { OP_ROWS, OP_READY, OP_ACTION, OP_MARK, OP_NAME, OP_SET = OP_NAME + 2, OP_MAIN, OP_WAY,
       OP_MENU, OP_MULTI, OP_KEPT, OP_COPY, OP_N };
static char op_obj[OP_N][8];
static uint8_t op_page[0x400];
static int op_on, op_has[2], op_marked, op_filled[4], op_fills, op_keys, op_bad;
static char op_stage[32], op_shown[2][32], op_back[32];
// The main menu's buttons (OP_MENU) with MULTIPLAYER (OP_MULTI), which has the way by the profile screen as the
// overlay kept it, where `mm_kept`, and under the game's own name while `mm_asks`: a copy, `mm_refs` held of it
static int mm_kept, mm_asks, mm_refs, mm_sets;
static int op_of(const void *o) {
  for (int i = 0; i < OP_N; i++)
    if (o == op_obj[i]) return i;
  return -1;
}
static void *op_find(int v, const char *name) {
  if (v == OP_ROWS && !strcmp(name, "ready")) return op_obj[OP_READY];
  if (v == OP_ROWS && !strcmp(name, "NameP3")) return op_has[0] ? op_obj[OP_NAME] : NULL;
  if (v == OP_ROWS && !strcmp(name, "NameP4")) return op_has[1] ? op_obj[OP_NAME + 1] : NULL;
  if (v == OP_READY && !strcmp(name, "OnSelect")) return op_obj[OP_ACTION];
  if (v == OP_ACTION && !strcmp(name, "Players")) return op_marked ? op_obj[OP_MARK] : NULL;
  if (v == OP_MAIN && !strcmp(name, "Controller")) return op_obj[OP_WAY];
  if (v == OP_MENU && !strcmp(name, "multiplayer")) return op_obj[OP_MULTI];
  if (v == OP_MULTI && !strcmp(name, "OnSelectMPKept")) return mm_kept ? op_obj[OP_KEPT] : NULL;
  if (v == OP_MULTI && !strcmp(name, "OnSelectMP")) return mm_asks ? op_obj[OP_COPY] : NULL;
  op_bad++;
  return NULL;
}
// Our row of a player, OVERRIDE TO MAX: its slider on the page where `op_max_row` says the page has the row, the
// slider's definition with the row's ID, and the switch of the player's profile, `op_max`
static uint8_t op_slider[4][0x100];
static char op_def[4][8], op_id[4][16];
static int op_max_row[4], op_max[4], op_slider_sets, op_refreshes, op_max_sets;
// And the row PROFILE of a player of ours, where `op_profile_row` says the page has it, with the text the page
// was given beside it; and the game's own four rows of each player, whose sliders tell the page of a change by
// the function at their ui_slider_changed
static const char *const OP_GAME_ROW[4] = {"Instrument", "Hand", "HeadStock", "Strings"};
static uint8_t op_pslider[8][0x100], op_gslider[4][4][0x100];  // (the last four: the row INPUT's)
static char op_pdef[8][8], op_ptext[8][32];
static int op_profile_row[8], op_quiet_fills, op_told, op_told_loud;
static int gi_player, gi_modes, gi_names, gi_changed, gi_applied;
static const void *gi_name_key;  // the key the last name was written under
static char gi_direct[32];
static uint8_t gi_holder[8];
// The name of the profile each player of the game's has signed in with (null: none), as the game's service has it;
// the meters turned on; and the detectors told to listen and to stop, by their inputs
static const char *signed_in[2];
static uint8_t signin_service[0x40], op_meter[8];
// The sign-in of Player 2: the profile service with its list, an entry for each saved profile but Cy's, whose id is
// a byte over and over; the player signed in as one (`si_as`, -1: none); and what was asked: signed out, and the
// start, which is refused while `si_busy`
static uint8_t si_profiles[0x40], si_list[16], si_entries[SV_SAVED - 1][0x40];
static int si_as = -1, si_outs, si_ases, si_starts, si_busy;
static uint64_t si_vcall(int slot, const uint64_t *args, int nargs) {
  CHECK(args[1] == 1);
  if (slot == (int)rc_off("signin_is_slot")) return 0xffffff00u | (si_as >= 0);
  if (slot == (int)rc_off("signin_out_slot")) {
    CHECK(nargs == 3 && !args[2]);
    signed_in[1] = NULL;
    si_as = -1;
    si_outs++;
  } else if (slot == (int)rc_off("signin_as_slot")) {
    const uint8_t *id = as_host(args[2]);
    CHECK(nargs == 3 && id[0] >= 0x10 && id[0] < 0x10 + SV_SAVED - 1 && id[15] == id[0]);  // (one not there: a crash)
    si_as = id[0] - 0x10;
    si_ases++;
  } else {
    CHECK_EQ(slot, (int)rc_off("signin_start_slot"));
    CHECK(nargs == 3 && args[2] == 1 && si_as >= 0);  // (signed in before it is started, so it asks nobody)
    si_starts++;
    if (si_busy) return 0xffffff00u;
    signed_in[1] = SV_NAME[si_as];
    return 0xffffff01u;
  }
  return 0;
}
static void si_fill(void) {
  put_ptr(signin_service + 0x18, si_profiles);
  put_ptr(si_profiles + 0x30, si_list);
  put_ptr(si_list, si_entries);
  put_ptr(si_list + 8, si_entries + SV_SAVED - 1);
  for (int i = 0; i < SV_SAVED - 1; i++) {  // a short name in its own place, but the last one's
    uint8_t *s = si_entries[i] + 0x10;
    memset(si_entries[i], 0x10 + i, 16);
    const int own = i < SV_SAVED - 2;
    if (own) memcpy(s, SV_NAME[i], strlen(SV_NAME[i]) + 1);
    else put_ptr(s, SV_NAME[i]);
    put_ptr(s + 16, (own ? (const char *)s : SV_NAME[i]) + strlen(SV_NAME[i]));
    put_ptr(s + 24, own ? s + 16 : s);
  }
}
// The profiles players.c writes: the text the game makes of a player's entry (`pt_text`, by the player, short ones
// in the string's own place), the game's write of a save file, which puts the header and the text into the Steam
// layer's storage, and the storage, as the layer's own functions in this image: a few files with their bytes and
// times. `pt_cloud`: the service writes to the storage; `pt_theirs`: Player 1's save file, by its name.
static const char *pt_text[4];
static uint8_t pt_database[8];
static int pt_cloud = 1, pt_writes, pt_bad;
static const char *pt_theirs = "PRFLDB";
#define ST_FILES 6
static struct { char name[64]; uint8_t bytes[64]; int32_t size; int64_t time; } st_file[ST_FILES];
static int st_find(const char *name, int make) {
  for (int k = 0; k < ST_FILES; k++)
    if (!strcmp(st_file[k].name, name)) return k;
  for (int k = 0; k < ST_FILES && make; k++)
    if (!*st_file[k].name) return snprintf(st_file[k].name, 64, "%s", name), k;
  return -1;
}
static _Bool st_write(void *o, const char *name, const void *d, int32_t size) {
  (void)o;
  const int k = st_find(name, 1);
  if (k < 0 || size < 0 || size > 64) return 0;
  memcpy(st_file[k].bytes, d, (size_t)size);
  st_file[k].size = size;
  st_file[k].time = (int64_t)time(NULL);
  return 1;
}
static int32_t st_read(void *o, const char *name, void *d, int32_t size) {
  (void)o;
  const int k = st_find(name, 0);
  if (k < 0) return 0;
  const int32_t n = size < st_file[k].size ? size : st_file[k].size;
  memcpy(d, st_file[k].bytes, (size_t)n);
  return n;
}
static _Bool st_exists(void *o, const char *name) { (void)o; return st_find(name, 0) >= 0; }
static int32_t st_size(void *o, const char *name) { (void)o; const int k = st_find(name, 0); return k < 0 ? 0 : st_file[k].size; }
static int64_t st_time(void *o, const char *name) { (void)o; const int k = st_find(name, 0); return k < 0 ? 0 : st_file[k].time; }
static void *st_vtable[17] = {[0] = (void *)st_write, [1] = (void *)st_read, [13] = (void *)st_exists,
                              [15] = (void *)st_size, [16] = (void *)st_time};
static struct { void **vt; } st_obj = {st_vtable};
void *SteamInternal_CreateInterface(const char *version);
void *SteamInternal_CreateInterface(const char *version) {
  return strcmp(version, "STEAMREMOTESTORAGE_INTERFACE_VERSION014") ? NULL : &st_obj;
}
static const char *st_text(const char *name) {  // a file's bytes as text: the header's four letters and the rest
  static char s[80];
  const int k = st_find(name, 0);
  snprintf(s, sizeof s, "%.*s", k < 0 ? 0 : st_file[k].size, k < 0 ? "" : (const char *)st_file[k].bytes);
  return s;
}
static uint64_t pt_make(uint8_t *out, uint64_t database, uint64_t player) {
  uint8_t *end = out + rc_off("efd_str_size"), *in_place = out + rc_off("efd_str_inline");
  CHECK(get_ptr(end) == out && get_ptr(in_place) == end && database == as_game(pt_database) && player < 4);
  profile_out = out;
  const char *t = player < 4 ? pt_text[player] : NULL;
  if (!t) return 0;
  CHECK(strlen(t) < (size_t)rc_off("efd_str_size"));
  memset(out, 0, (size_t)rc_off("efd_str_size"));
  memcpy(out, t, strlen(t));
  put_ptr(end, out + strlen(t));
  return 0;
}
static uint64_t pt_save(const uint64_t *ints, int nint) {
  CHECK_EQ(nint, 9);
  const char *name = as_host(ints[1]), *text = as_host(ints[4]);
  if (ints[2] || ints[3] || ints[6] != rc_slide + ADDR(G_DONE) || ints[7] || !ints[8] || !ints[5] || text[ints[5] - 1])
    return pt_bad++, 0;
  char bytes[64];
  snprintf(bytes, sizeof bytes, "EVAS%s", text);
  pt_writes++;
  st_write(NULL, name, bytes, (int32_t)strlen(bytes));
  return 0;
}
static int op_meters, det_listens, det_deafs;
static uint32_t det_listened, det_deafened;
static uint64_t call_lookup(uint32_t input);
static uint64_t detector_now(uint32_t input) {  // play_detect_input, called by a hook: with what the hooks answer
  const rc_ctx was = *rc_thread_ctx();
  uint64_t d = call_lookup(input);
  *rc_thread_ctx() = was;
  return d;
}
static const char *op_string(const uint8_t *s) {  // the game's string, a long one: the text, its end, and a room
  const char *text = get_ptr(s), *end = get_ptr(s + 16);  // that is not the end's own place
  if (get_ptr(s + 24) == s + 16 || strlen(text) != (size_t)(end - text)) return op_bad++, "";
  return text;
}
static void *op_ui_find(const uint8_t *page, const uint8_t *path) {
  char row[16] = "";
  const char *text = op_string(path), *end = strstr(text, ".States");
  // "Buttons.<row>P<n>.States"
  if (page != op_page || strncmp(text, "Buttons.", 8) || !end || end - text < 11 || end - text > 8 + 15 || end[7] ||
      end[-2] != 'P' || end[-1] < '1' || end[-1] > '4')
    return op_bad++, NULL;
  memcpy(row, text + 8, (size_t)(end - 2 - (text + 8)));
  const int n = end[-1] - '0';
  if (!strcmp(row, "Max")) return op_max_row[n - 1] ? op_slider[n - 1] : NULL;
  if (!strcmp(row, "Profile")) return op_profile_row[n - 1] ? op_pslider[n - 1] : NULL;
  if (!strcmp(row, "Input")) return op_profile_row[4 + n - 1] ? op_pslider[4 + n - 1] : NULL;
  for (int k = 0; k < 4; k++)
    if (!strcmp(row, OP_GAME_ROW[k])) return op_gslider[n - 1][k];
  return op_bad++, NULL;
}
static uint8_t *op_slider_of(void *s) {  // a slider of the page, or one nothing reads
  static uint8_t none[0x100];
  uint8_t *at = s;
  if ((at >= op_slider[0] && at < op_slider[0] + sizeof op_slider) || (at >= op_pslider[0] && at < op_pslider[0] + sizeof op_pslider)) return at;
  return op_bad++, none;
}
static int op_quiet(int player) {  // none of the player's own four rows would tell the page of a change
  for (int k = 0; k < 4; k++)
    if (get_ptr(op_gslider[player][k] + 0xe8)) return 0;
  return 1;
}
// json_get_text of a slider's definition; of anything else it is the saved profiles' (sv_text)
static uint64_t op_text(uint8_t *out, const void *object, const char *name) {
  uint8_t *end = out + rc_off("efd_str_size");
  for (int i = 0; i < 12; i++) {
    char profile[16];
    snprintf(profile, sizeof profile, i < 8 ? "ProfileP%d" : "InputP%d", i < 8 ? i - 3 : i - 7);
    const char *id = i < 4 ? op_id[i] : profile;
    if (object == (void *)(i < 4 ? op_def[i] : op_pdef[i - 4]) && !strcmp(name, "ID")) {
      profile_out = out;
      memcpy(out, id, strlen(id));
      put_ptr(end, out + strlen(id));
      return 1;
    }
  }
  return sv_text(out, object, name);
}
static void op_set(uint8_t *out, const void *object, const char *key, const char *text) {
  int v = op_of(object);
  if (v == OP_ACTION && !strcmp(key, "StageId")) snprintf(op_stage, sizeof op_stage, "%s", text);
  else if (v >= OP_NAME && v < OP_NAME + 2 && !strcmp(key, "Label")) snprintf(op_shown[v - OP_NAME], sizeof op_shown[0], "%s", text);
  else if (v == OP_WAY && !strcmp(key, "BackStage")) snprintf(op_back, sizeof op_back, "%s", text);
  else op_bad++;
  put_ptr(out, op_obj[OP_SET]);  // what was set, with a reference for the caller
  op_keys += 16;
}
#ifndef RC_GUEST32
static void bank_again(uint64_t name);
#endif
uint64_t rc_call_guest(uint64_t fn, const uint64_t *ints, int nint, const uint64_t *dbls, int ndbl, uint64_t *xmm0) {
  (void)xmm0;
  if (op_on) switch (fn - rc_slide) {
    case ADDR(G_UIFIND): CHECK_EQ(nint, 2); return as_game(op_ui_find(as_host(ints[0]), as_host(ints[1])));
    case ADDR(G_GTEXT): CHECK_EQ(nint, 3); return op_text(as_host(ints[0]), as_host(ints[1]), as_host(ints[2]));
    case ADDR(G_PGET):
      CHECK_EQ(nint, 3);
      if (ints[0] >= 4 || strcmp(as_host(ints[1]), "DDOverrideMax")) return op_bad++, 0;
      *(uint8_t *)as_host(ints[2]) = (uint8_t)op_max[ints[0]];
      return 1;
    // INPUT of a player of the game's: the profile's mode and Direct Connect input written (and then what the
    // game's lookups answer), and the mode put to work for that player's input
    case ADDR(G_PSETU8):
      CHECK_EQ(nint, 3);
      if (ints[0] > 3 || as_host(ints[1]) != (void *)(data + D_TEXT_MODE) || ints[2] > 3) return op_bad++, 0;
      if (ints[0] > 1) {  // (in memory alone: nothing is put to work)
        more_mode[ints[0] - 2] = (int)ints[2];
        more_modes++;
        return 0;
      }
      gi_player = (int)ints[0];
      game_mode_is = (int)ints[2];
      gi_modes++;
      return 0;
    case ADDR(G_PSETSTR):
      CHECK_EQ(nint, 3);
      if (ints[0] > 1) {  // players 3 and 4's: the microphone alone, beside its mode
        if (ints[0] > 3 || as_host(ints[1]) != (void *)(data + D_TEXT_MIC)) return op_bad++, 0;
        snprintf(more_mic[ints[0] - 2], sizeof more_mic[0], "%s", op_string(as_host(ints[2])));
        return 0;
      }
      gi_name_key = as_host(ints[1]);
      if (gi_name_key != (void *)(data + D_TEXT_DIRECT) && gi_name_key != (void *)(data + D_TEXT_MIC)) return op_bad++, 0;
      snprintf(gi_direct, sizeof gi_direct, "%s", op_string(as_host(ints[2])));
      profile_text = gi_direct;
      gi_names++;
      return 0;
    case ADDR(G_MCHANGED): CHECK_EQ(nint, 1); if ((int)ints[0] != gi_player) op_bad++; gi_changed++; return 0;
    case ADDR(G_HOLDER): return as_game(gi_holder);
    case ADDR(G_MAPPLY):
      CHECK_EQ(nint, 2);
      if (as_host(ints[0]) != (void *)gi_holder || (int)ints[1] != 2 * gi_player || gi_changed != gi_applied + 1) op_bad++;
      gi_applied++;
      return 0;
    case ADDR(G_PSET):
      CHECK_EQ(nint, 3);
      if (ints[0] >= 4 || strcmp(as_host(ints[1]), "DDOverrideMax") || ints[2] > 1) return op_bad++, 0;
      op_max[ints[0]] = (int)ints[2];
      op_max_sets++;
      return 0;
    case ADDR(G_SSET): {  // (float value, slider, always): the value in the first float register, as the game sets a row
      CHECK_EQ(nint, 2);
      CHECK_EQ(ndbl, 1);
      CHECK_EQ((uint32_t)ints[1], 0);
      uint32_t bits = (uint32_t)dbls[0];
      memcpy(op_slider_of(as_host(ints[0])) + 0xb8, &bits, 4);
      op_slider_sets++;
      return 0;
    }
    case ADDR(G_SREFRESH): op_slider_of(as_host(ints[0])); op_refreshes++; return 0;
    case ADDR(G_STXT): {
      CHECK_EQ(nint, 2);
      uint8_t *s = as_host(ints[0]);
      if (s < op_pslider[0] || s >= op_pslider[0] + sizeof op_pslider) return op_bad++, 0;
      snprintf(op_ptext[(s - op_pslider[0]) / sizeof op_pslider[0]], sizeof op_ptext[0], "%s", op_string(as_host(ints[1])));
      return 0;
    }
    case ADDR(G_TOLD): {  // a row of the game's own, in the page's order, while it tells the page nothing itself
      CHECK_EQ(nint, 2);
      uint8_t *s = as_host(ints[1]);
      if (as_host(ints[0]) != (void *)op_page || s < op_gslider[0][0] || s >= op_gslider[0][0] + sizeof op_gslider) return op_bad++, 0;
      size_t at = (size_t)(s - op_gslider[0][0]) / sizeof op_gslider[0][0];
      if ((int)(at % 4) != op_told % 4) op_bad++;
      if (get_ptr(s + 0xe8)) op_told_loud++;
      op_told++;
      return 0;
    }
    case ADDR(G_FIND): return op_of(as_host(ints[0])) < 0 ? (op_bad++, 0) : as_game(op_find(op_of(as_host(ints[0])), as_host(ints[1])));
    case ADDR(G_KEY): put_ptr(as_host(ints[0]), as_host(ints[1])); op_keys++; return 0;
    case ADDR(G_KFREE): op_keys--; return 0;
    case ADDR(G_SET):
    case ADDR(G_REMOVE): {
      const int set = fn - rc_slide == ADDR(G_SET);
      CHECK_EQ(nint, set ? 3 : 2);
      if (as_host(ints[0]) != (void *)op_obj[OP_MULTI] || strcmp(get_ptr(as_host(ints[1])), "OnSelectMP") || mm_asks == set ||
          (set && (get_ptr(as_host(ints[2])) != (void *)op_obj[OP_COPY] || mm_refs != 1)))
        return op_bad++, 0;
      mm_asks = set, mm_refs += set ? 1 : -1, mm_sets++;
      return 1;
    }
    case ADDR(G_STEXT):
      CHECK_EQ(nint, 4);
      op_set(as_host(ints[0]), as_host(ints[1]), get_ptr(as_host(ints[2])), as_host(ints[3]));
      return 0;
    case ADDR(G_ROWS):
      CHECK_EQ(nint, 2);
      if (as_host(ints[0]) != (void *)op_page || ints[1] >= 4) return op_bad++, 0;
      op_filled[ints[1]]++;
      op_fills++;
      op_quiet_fills += op_quiet((int)ints[1]);
      return 0;
  }
  switch (fn - rc_slide) {
    case ADDR(G_SIGNIN): return as_game(signin_service);
    case ADDR(G_PTEXT): CHECK_EQ(nint, 3); return pt_make(as_host(ints[2]), ints[0], ints[1]);
    case ADDR(G_SAVEW): return pt_save(ints, nint);
    case ADDR(G_METER): CHECK(as_host(ints[0]) == (void *)op_meter); op_meters++; return 0;
    case ADDR(LOOKUP): CHECK_EQ(nint, 1); return detector_now((uint32_t)ints[0]);
    // either one finds the detector by the input, so it has to have its slot still
    case ADDR(G_LISTEN): CHECK(detector_now((uint32_t)ints[0])); det_listens++; det_listened = (uint32_t)ints[0]; return 0;
    case ADDR(G_DEAF): CHECK(detector_now((uint32_t)ints[0])); det_deafs++; det_deafened = (uint32_t)ints[0]; return 0;
    case ADDR(G_STORAGE): return as_game(sv[SV_STORAGE]);
    case ADDR(G_FARRAY):
      CHECK_EQ(nint, 2);
      if (as_host(ints[0]) != (void *)sv[SV_LIST_OBJ] || strcmp(as_host(ints[1]), "Profiles")) return sv_bad++, 0;
      return as_game(sv[SV_ARRAY]);
    case ADDR(G_ACOUNT): return as_host(ints[0]) == (void *)sv[SV_ARRAY] ? SV_SAVED : (sv_bad++, 0);
    case ADDR(G_AAT):
      CHECK_EQ(nint, 3);
      if (as_host(ints[1]) != (void *)sv[SV_ARRAY] || ints[2] >= SV_SAVED) return sv_bad++, 0;
      sv_refs[SV_VALUE + ints[2]]++;
      put_ptr(as_host(ints[0]), sv[SV_VALUE + ints[2]]);
      return ints[0];
    case ADDR(G_GTEXT):
      CHECK_EQ(nint, 3);
      return sv_text(as_host(ints[0]), as_host(ints[1]), as_host(ints[2]));
    case ADDR(G_ALLOC):
      CHECK_EQ(nint, 2);
      CHECK_EQ(ints[0], 0x78);
      if (prof_n == PROF_MAX) return 0;
      prof_step[prof_n] = 1;
      return as_game(prof_obj[prof_n++] = calloc(1, 0x78));
    case ADDR(G_PCTOR): prof_next(as_host(ints[0]), 2); return 0;
    case ADDR(G_AADD):
      CHECK_EQ(nint, 2);
      if (as_host(ints[0]) != prof_list) prof_bad++;
      prof_next(as_host(ints[1]), 4);
      return 1;
    case ADDR(MODE):
      CHECK_EQ(nint, 1);
      return game_mode((uint32_t)ints[0]);
    case ADDR(PROFILE):
      CHECK_EQ(nint, 3);
      game_profile_string((uint32_t)ints[0], as_host(ints[1]), as_host(ints[2]));
      return 1;
    case ADDR(MANAGER):
      manager_calls++;
      return as_game(manager_obj);
    case ADDR(DETINIT):
      CHECK_EQ(nint, 2);
      game_detector_init(as_host(ints[0]), (uint32_t)ints[1]);
      return 0;
    case ADDR(BYNAME):
      CHECK_EQ(nint, 2);
      return as_game(game_by_name(as_host(ints[0]), as_host(ints[1])));
    case ADDR(BANK_AT):
      CHECK_EQ(nint, 1);
      bank_again(ints[0]);
      return 0;
    case ADDR(DESTROY):
      CHECK_EQ(nint, 1);
      game_str_destroy(as_host(ints[0]));
      return 0;
    case ADDR(REQUEST): {
      CHECK_EQ(nint, 2);
      const uint32_t *id = as_host(ints[1]);
      game_request(as_host(ints[0]), id[0], id[1]);
      return 0;
    }
    case ADDR(G_FIND): return as_game(g_find(as_host(ints[0]), as_host(ints[1])));
    case ADDR(G_REMOVE): return (uint64_t)g_remove(as_host(ints[0]), as_host(ints[1]));
    case ADDR(G_MERGE):
      if (sv_of(as_host(ints[1])) >= SV_FILE_OBJ) {  // a saved profile into a player's entry, replacing
        CHECK_EQ(nint, 3);
        CHECK_EQ(ints[2], 1);
        if (sv_merges < 2) sv_merged[sv_merges] = as_host(ints[0]);
        sv_merges++;
        sv_merged_file = sv_of(as_host(ints[1])) - SV_FILE_OBJ;
        return 0;
      }
      g_merge(as_host(ints[0]), as_host(ints[1]), (uint32_t)ints[2]);
      return 0;
    case ADDR(G_SET): g_set(as_host(ints[0]), as_host(ints[1]), as_host(ints[2])); return 0;
    case ADDR(G_KEY): g_key(as_host(ints[1]), as_host(ints[0])); return 0;
    case ADDR(G_BUILD): g_build(as_host(ints[0])); return 0;
    case ADDR(G_CBUILD): g_cbuild(as_host(ints[0])); return 0;
    case ADDR(G_FUP): g_focus(as_host(ints[0]), (int)ints[1], 0); return 0;
    case ADDR(G_FDOWN): g_focus(as_host(ints[0]), (int)ints[1], 1); return 0;
    case ADDR(G_DTOR): g_dtor(as_host(ints[0])); return 0;
  }
  return 0;
}
// OV_VCALL, the Mac app's (overrides/src/rc_ov.c): the one virtual call the fixes here make
uint64_t ov_vcall_n(uint64_t obj, int slot, const uint64_t *args, int nargs) {
  if (as_host(obj) == (void *)op_obj[OP_SET]) {  // the reference json_set_text gave, given back
    if (slot == (int)rc_off("json_node_release_slot")) op_keys -= 16;
    else op_bad++;
    return 0;
  }
  if (as_host(obj) == (void *)op_obj[OP_KEPT] && slot == (int)rc_off("json_node_copy_slot")) {
    CHECK(nargs == 2 && args[1] == obj);
    put_ptr(as_host(args[0]), op_obj[OP_COPY]);
    mm_refs++;
    return args[0];
  }
  if (as_host(obj) == (void *)op_obj[OP_COPY]) {
    if (slot == (int)rc_off("json_node_release_slot")) mm_refs--;
    else op_bad++;
    return 0;
  }
  if (as_host(obj) == (void *)signin_service) {
    if (slot == (int)rc_off("signin_player_slot")) {
      CHECK_EQ(nargs, 2);
      CHECK(args[1] < 2);
      return signed_in[args[1]] ? args[1] : 0xffffffffu;
    }
    if (slot == (int)rc_off("signin_cloud_slot")) {
      CHECK_EQ(nargs, 1);
      return 0xffffff00u | (uint64_t)pt_cloud;
    }
    if (slot == (int)rc_off("signin_save_name_slot")) {  // (string *out, service, player, kind): theirs, Player 1's
      CHECK(nargs == 4 && args[1] == obj && args[2] < 2 && !strcmp(as_host(args[3]), "PRFLDB"));
      uint8_t *out = as_host(args[0]);
      const char *name = args[2] ? "PRFLDB" : pt_theirs;
      profile_out = out;
      memset(out, 0, 16);
      memcpy(out, name, strlen(name));
      put_ptr(out + rc_off("efd_str_size"), out + strlen(name));
      return args[0];
    }
    if (slot != (int)rc_off("signin_name_slot")) return si_vcall(slot, args, nargs);
    CHECK_EQ((uint64_t)slot, (uint64_t)rc_off("signin_name_slot"));  // (string *out, service, player)
    CHECK_EQ(nargs, 3);
    CHECK(args[1] == obj && args[2] < 2 && signed_in[args[2]]);
    uint8_t *out = as_host(args[0]);
    profile_out = out;
    memcpy(out, signed_in[args[2]], strlen(signed_in[args[2]]));
    put_ptr(out + rc_off("efd_str_size"), out + strlen(signed_in[args[2]]));
    return args[0];
  }
  if (as_host(obj) == (void *)input_obj && slot == (int)rc_off("input_cable_slot")) return 0xffffff00u | input_obj_cable;
  if (as_host(obj) == (void *)input_obj && slot == (int)rc_off("input_name_slot")) return as_game(input_name);
  if ((uint8_t *)as_host(obj) >= in_dev[0] && (uint8_t *)as_host(obj) < in_dev[0] + sizeof in_dev) {
    const int k = (int)(((uint8_t *)as_host(obj) - in_dev[0]) / sizeof in_dev[0]);
    CHECK(as_host(obj) == (void *)in_dev[k] && nargs == 1);
    if (slot == (int)rc_off("input_cable_slot")) {
      CHECK(in_names[k]);
      return 0xffffff00u | !strncmp(in_names[k], "Cable", 5);
    }
    CHECK_EQ((uint64_t)slot, (uint64_t)rc_off("input_name_slot"));
    return as_game(in_names[k]);
  }
  if (sv_of(as_host(obj)) >= 0) return sv_vcall(sv_of(as_host(obj)), slot, args, nargs);
  if (prof_of(as_host(obj)) >= 0) {
    CHECK_EQ(nargs, 1);
    if (slot == (int)rc_off("property_object_ref_slot")) prof_next(as_host(obj), 3);
    else if (slot == (int)rc_off("json_node_release_slot")) prof_next(as_host(obj), 5);
    else prof_bad++;
    return 0;
  }
  if (slot == (int)rc_off("json_node_add_ref_slot") || slot == (int)rc_off("json_node_release_slot")) {
    g_ref(as_host(obj), slot == (int)rc_off("json_node_add_ref_slot"));
    return 0;
  }
  if (slot == (int)rc_off("input_start_slot")) {
    CHECK_EQ(nargs, 4);
    return game_input_start(as_host(obj), (uint32_t)args[1], as_host(args[2]), as_host(args[3]));
  }
  if (slot == (int)rc_off("input_stop_slot")) {
    CHECK_EQ(nargs, 3);
    game_input_stop(as_host(obj), (uint32_t)args[1], (uint32_t)args[2]);
    return 0;
  }
  CHECK_EQ((uint64_t)slot, (uint64_t)rc_off("fs_exists_slot"));
  CHECK_EQ(nargs, 2);
  CHECK_EQ(args[0], obj);
  return game_fs_exists(as_host(obj), as_host(args[1]));
}
#endif

static const char *const SWITCHES[] = {"RS_MODS_LOG", "RS_MODS_BYPASS", "RS_MODS_FIXES", "RS_MODS_INTRO",
                                       "RS_MODS_OVERLAY", "RS_MODS_AUTOSAVE", "RS_MODS_MULTIPLAYER",
                                       "RS_MODS_BUDGET_MS", "RS_MODS_FRAME_RATE", "RS_MODS_GUITARCADE_SKIP",
                                       "RS_MODS_MENU_RETRY", "RS_MODS_ARRANGEMENTS", "RS_MODS_SOUND_LOCK",
                                       "RS_MODS_TONE_BANKS", "RS_MODS_LONG_PLAY", "RS_MODS_PLAYERS"};
static void no_switches(void) {
  for (size_t k = 0; k < sizeof SWITCHES / sizeof *SWITCHES; k++) unsetenv(SWITCHES[k]);
  setenv("RS_MODS_PLAYERS", "2", 1);  // (on by default: a test of players 3 and 4 asks for them, players())
  unsetenv("RS_NATIVE_HOME");  // (nor a home to keep players 3 and 4 in: test_players_saved.c)
}

// The switches: the defaults, what turns one off, and the budget's range
static void switches(void) {
  no_switches();
  rs_mods_reload_config();
  const rs_mods_config *c = rs_mods_config_get();
  CHECK(c == &rs_mods_cfg);
  CHECK(c->bypass && c->fixes && c->intro && c->overlay && c->autosave && c->multiplayer && !c->log);
  CHECK(c->guitarcade_skip && c->menu_retry && c->arrangements && c->sound_lock && c->tone_banks && c->long_play);
  CHECK(c->budget_s == RS_MODS_BUDGET_DEFAULT_S);
#ifndef __linux__
  CHECK(c->budget_s == 0.050);  // the Mac's and Learn & Play's, as released
#endif
  static const char *const off[] = {"0", "no", "No", "false", "False"}, *const on[] = {"1", "yes", "on", "2", ""};
  for (int k = 0; k < 5; k++) {
    setenv("RS_MODS_X", off[k], 1);
    CHECK(!rs_mods_env_on("RS_MODS_X", 1));
    setenv("RS_MODS_X", on[k], 1);
    CHECK(rs_mods_env_on("RS_MODS_X", 1));
  }
  CHECK(!rs_mods_env_on("RS_MODS_X", 0));  // empty, as unset: the default
  unsetenv("RS_MODS_X");
  CHECK(!rs_mods_env_on("RS_MODS_X", 0) && rs_mods_env_on("RS_MODS_X", 1));
  setenv("RS_MODS_INTRO", "0", 1);
  setenv("RS_MODS_BYPASS", "n", 1);
  setenv("RS_MODS_LOG", "1", 1);
  setenv("RS_MODS_BUDGET_MS", "8", 1);
  setenv("RS_MODS_GUITARCADE_SKIP", "0", 1);
  setenv("RS_MODS_MENU_RETRY", "0", 1);
  setenv("RS_MODS_ARRANGEMENTS", "no", 1);
  setenv("RS_MODS_SOUND_LOCK", "0", 1);
  setenv("RS_MODS_TONE_BANKS", "0", 1);
  setenv("RS_MODS_LONG_PLAY", "0", 1);
  rs_mods_reload_config();
  CHECK(!c->intro && !c->bypass && c->log && c->fixes && c->overlay && c->autosave && c->multiplayer);
  CHECK(!c->guitarcade_skip && !c->menu_retry && !c->arrangements && !c->sound_lock && !c->tone_banks && !c->long_play);
  CHECK(c->budget_s == 0.008);
  setenv("RS_MODS_BUDGET_MS", "0", 1);  // a step a frame, as the original
  rs_mods_reload_config();
  CHECK(c->budget_s == 0);
  static const char *const bad[] = {"-1", "1001", "fast", ""};
  for (int k = 0; k < 4; k++) {
    setenv("RS_MODS_BUDGET_MS", bad[k], 1);
    rs_mods_reload_config();
    CHECK(c->budget_s == RS_MODS_BUDGET_DEFAULT_S);
  }
}

// The log: one prefix in both editions, and nothing without RS_MODS_LOG
static void log_lines(void) {
  no_switches();
  rs_mods_reload_config();
  log_start();
  rs_mods_logf("DLC: %u archives mounted in %u frames, %.2f s", 147u, 6u, 0.31);
  log_stop();
  CHECK_EQ(logged[0], 0);
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  log_start();
  rs_mods_logf("DLC: %u archives mounted in %u frames, %.2f s", 147u, 6u, 0.31);
  log_stop();
  CHECK(!strcmp(logged, "[rs-mods] DLC: 147 archives mounted in 6 frames, 0.31 s\n"));
}

// The start: it reads the switches itself, adds the hooks of the fixes that are here and says what is on. The
// frame rate fixes find none of their points in this test's tables; Skip Tuner, the menu movie request and the
// arrangements find theirs.
static void start(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  setenv("RS_MODS_AUTOSAVE", "0", 1);
  setenv("RS_MODS_BUDGET_MS", "20", 1);
  setenv("RS_MODS_PLAYERS", "4", 1);
  setenv("RS_MODS_MULTIPLAYER", "0", 1);
  log_start();
  rs_mods_start();
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] fixes on, bypass on, overlay on, intro skip on, autosave off, budget 20 ms"), 1);
  CHECK_EQ(logged_lines("[rs-mods] frame rate: on, 0 of 8 points"), 1);
  CHECK_EQ(logged_lines("[rs-mods] Guitarcade Skip Tuner: on"), 1);
  CHECK_EQ(logged_lines("[rs-mods] menu movie request again: on"), 1);
  CHECK_EQ(logged_lines("[rs-mods] lock on the menus' sound parameters: on"), 1);
  CHECK_EQ(logged_lines("[rs-mods] tones' sound banks told on the game's thread: on"), 1);
  CHECK_EQ(logged_lines("[rs-mods] archives in one sitting: 900"), 1);
  CHECK(rc_edit_is_on("archive_numbers"));
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song alternate arrangements: on, scrolling"), 1);
  CHECK_EQ(logged_lines("[rs-mods] co-op arrangement list: on"), 1);
  CHECK_EQ(logged_lines("[rs-mods] no intro hook point") + logged_lines("[rs-mods] no DLC ownership hook point") +
           logged_lines("[rs-mods] no hook point for Player 2's saved input"), 0);
  CHECK(!strstr(logged, "no points for"));  // the batched mounting's four mid points
  CHECK(!rs_mods_cfg.autosave && rs_mods_cfg.log);
  // the variable is what the run has, for the mods that read it: with the original rule for two, two, whatever was asked
  CHECK(!strcmp(getenv("RS_MODS_PLAYERS"), "2"));
  CHECK_EQ(logged_lines("[rs-mods] players: 2 (RS_MODS_MULTIPLAYER is off)"), 1);
  // a mod in the place of a feature: the app's is off, and the switch still says what the player asked for
  rs_mods_reload_config();
  CHECK(rc_feature_on("intro") == 1 && rc_feature_on("players") == 0 && rc_feature_on("none") == -1);
  log_start();
  CHECK(!rc_feature_replace("intro") && rc_feature_replace("intro") == -1 && rc_feature_replace("none") == -1);
  log_stop();
  CHECK(!rs_mods_cfg.intro && rc_feature_on("intro") == 1);
  CHECK(strstr(logged, "feature intro: ") && strstr(logged, "another has it: ") && strstr(logged, "none of that name"));
  rs_mods_rest(), rs_mods_rest();
  log_start();
  CHECK(rc_feature_replace("menu_retry") == -1 && rs_mods_cfg.menu_retry);
  log_stop();
  CHECK(strstr(logged, "it has started"));
  unsetenv("RS_MODS_MULTIPLAYER");  // (the tests after this one have it on, and the log)
  rs_mods_reload_config();
}

// --- a call of a hook point as the game makes it, and the game's function behind it
static const uint32_t RET = 0x12345678;
static rc_ctx *ctx;
static uint8_t *obj;       // the game's object, as the host sees it
static uint8_t *vtable_of_movies;  // the first word of the menu movies of the tests below
static int orig_ran;
static uint32_t orig_arg;  // what the original was given, where its convention has it (the low word)
#ifdef RC_GUEST32
static uint32_t esp0, obj_guest;
// stdcall (boot): the argument on the stack, `ret 4`; al = busy
static void o_intro(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4];
  orig_ran++;
  orig_arg = rd(sp + 4);
  c->r[0] = 0xffffff01u;
  c->ret_to = rd(sp);
  c->r[4] = sp + 8;
}
static uint64_t call_intro(void) {
  uint32_t sp = esp0 - 256;
  ctx->r[4] = sp;
  ctx->ret_to = 0;
  wr(sp, RET);
  wr(sp + 4, obj_guest);
  orig_ran = 0;
  rc_hook_call(INTRO, ctx, o_intro);
  CHECK_EQ(ctx->ret_to, RET);
  CHECK_EQ((uint32_t)ctx->r[4], sp + 8);  // the return address and the argument gone, whoever answered
  return ctx->r[0] & 0xff;
}
// thiscall (steam, app): `this` in ecx, the AppID on the stack, `ret 4`; al = owned
static uint32_t orig_app;
static int owned_answer;
static void o_owned(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4];
  orig_ran++;
  orig_arg = (uint32_t)c->r[1];
  orig_app = rd(sp + 4);
  c->r[0] = 0xffffff00u | (uint32_t)owned_answer;
  c->ret_to = rd(sp);
  c->r[4] = sp + 8;
}
static uint64_t call_owned(uint32_t app) {
  uint32_t sp = esp0 - 256;
  ctx->r[4] = sp;
  ctx->ret_to = 0;
  ctx->r[1] = obj_guest;
  wr(sp, RET);
  wr(sp + 4, app);
  orig_ran = 0;
  rc_hook_call(OWNED, ctx, o_owned);
  CHECK_EQ(ctx->ret_to, RET);
  CHECK_EQ((uint32_t)ctx->r[4], sp + 8);
  return ctx->r[0] & 0xff;
}
// custom (input): the input in eax and nothing else, `ret`; al = it looked for a slot. esi is not the call's.
#define ESI 0x5a5a5a5au
static void o_bind(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4];
  orig_ran++;
  orig_arg = (uint32_t)c->r[0];
  c->r[0] = 0xffffff01u;
  c->ret_to = rd(sp);
  c->r[4] = sp + 4;
}
static void call_bind(uint32_t input) {
  uint32_t sp = esp0 - 256;
  ctx->r[4] = sp;
  ctx->ret_to = 0;
  ctx->r[0] = input;
  ctx->r[6] = ESI;
  wr(sp, RET);
  orig_ran = 0;
  rc_hook_call(BIND, ctx, o_bind);
  CHECK_EQ(ctx->ret_to, RET);
  CHECK_EQ((uint32_t)ctx->r[4], sp + 4);
  CHECK_EQ(ctx->r[6], ESI);
}
// cdecl, no argument: a frame; al = the game does not quit
static void o_frame(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4];
  orig_ran++;
  c->r[0] = 0xffffff00u;
  c->ret_to = rd(sp);
  c->r[4] = sp + 4;
}
static void call_frame(void) {
  uint32_t sp = esp0 - 256;
  ctx->r[4] = sp;
  ctx->ret_to = 0;
  wr(sp, RET);
  orig_ran = 0;
  rc_hook_call(FRAME, ctx, o_frame);
  CHECK_EQ(ctx->ret_to, RET);
  CHECK_EQ(orig_ran, 1);
}
#define OBJ_AS_GIVEN obj_guest
#else
static uint64_t stack_[16];
static void o_intro(rc_ctx *c) {
  orig_ran++;
  orig_arg = (uint32_t)c->r[7];
  c->r[0] = 1;
  c->r[4] += 8;
}
static uint64_t call_intro(void) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = (uint64_t)(uintptr_t)obj;
  orig_ran = 0;
  rc_hook_call(INTRO, ctx, o_intro);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  return ctx->r[0] & 0xff;
}
static uint32_t orig_app;
static int owned_answer;
static void o_owned(rc_ctx *c) {
  orig_ran++;
  orig_arg = (uint32_t)c->r[7];
  orig_app = (uint32_t)c->r[6];
  c->r[0] = (uint64_t)owned_answer;
  c->r[4] += 8;
}
static uint64_t call_owned(uint32_t app) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = (uint64_t)(uintptr_t)obj;
  ctx->r[6] = app;
  orig_ran = 0;
  rc_hook_call(OWNED, ctx, o_owned);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  return ctx->r[0] & 0xff;
}
// (input, force): force 0, as in every call of the game's
static void o_bind(rc_ctx *c) {
  orig_ran++;
  orig_arg = (uint32_t)c->r[7];
  c->r[0] = 1;
  c->r[4] += 8;
}
static void call_bind(uint32_t input) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = input;
  ctx->r[6] = 0;
  orig_ran = 0;
  rc_hook_call(BIND, ctx, o_bind);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
}
static void o_frame(rc_ctx *c) {
  orig_ran++;
  c->r[0] = 0;
  c->r[4] += 8;
}
static void call_frame(void) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  orig_ran = 0;
  rc_hook_call(FRAME, ctx, o_frame);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  CHECK_EQ(orig_ran, 1);
}
// (service, input) -> the game's detector; and PostEvent(name, ...) -> a playing id
// (the game's detector is read by the fix: its first word is the part the feed writes through)
static uint8_t game_part_[8] = {0, 0, 0, 0, 1};  // (fed: detector_part_fed)
static uint64_t game_detector_[2] = {(uint64_t)(uintptr_t)game_part_, 0};
#define GAME_DETECTOR ((uint64_t)(uintptr_t)game_detector_)
static void o_detect(rc_ctx *c) {
  orig_ran++;
  orig_arg = (uint32_t)c->r[6];
  c->r[0] = GAME_DETECTOR;
  c->r[4] += 8;
}
static uint64_t call_detect(uint32_t input) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = (uint64_t)(uintptr_t)obj;
  ctx->r[6] = input;
  orig_ran = 0;
  rc_hook_call(DETECT, ctx, o_detect);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  return ctx->r[0];
}
static void o_lookup(rc_ctx *c) {  // (input)
  orig_ran++;
  orig_arg = (uint32_t)c->r[7];
  c->r[0] = 0x7002u;
  c->r[4] += 8;
}
static uint64_t call_lookup(uint32_t input) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = input;
  orig_ran = 0;
  rc_hook_call(LOOKUP, ctx, o_lookup);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  return ctx->r[0];
}
static void o_post(rc_ctx *c) {
  orig_ran++;
  c->r[0] = 77;
  c->r[4] += 8;
}
static void call_post(const char *name) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = (uint64_t)(uintptr_t)name;
  orig_ran = 0;
  rc_hook_call(POST, ctx, o_post);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  CHECK_EQ(orig_ran, 1);
  CHECK_EQ(ctx->r[0], 77);
}
static void o_swap(rc_ctx *c) {  // "can the cables be swapped?": the game says yes
  orig_ran++;
  c->r[0] = 1;
  c->r[4] += 8;
}
// "is a second guitar input active?" asked from where: the game says yes
static uint64_t call_many(uint64_t from, uint8_t *screen) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = rc_slide + from;
  const uint64_t r13 = ctx->r[13];
  ctx->r[13] = (uint64_t)(uintptr_t)screen;
  orig_ran = 0;
  rc_hook_call(MANY, ctx, o_swap);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  ctx->r[13] = r13;
  return ctx->r[0] & 0xff;
}
static void o_cable(rc_ctx *c) {  // "is the player on a Real Tone Cable?": the game says no
  orig_ran++;
  c->r[0] = 0;
  c->r[4] += 8;
}
static uint64_t call_cable(uint32_t player) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = player;
  orig_ran = 0;
  rc_hook_call(CABLE, ctx, o_cable);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  return ctx->r[0] & 0xff;
}
static uint64_t call_swap(void) {
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  orig_ran = 0;
  rc_hook_call(SWAP, ctx, o_swap);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  return ctx->r[0] & 0xff;
}
static void o_select(rc_ctx *c) {
  orig_ran++;
  c->r[4] += 8;
}
static int select_runs(const char *id) {  // the Multiplayer menu's entry of that id chosen: does the game go there?
  static uint8_t page[0x400];
  static char focus[64];
  const rc_ctx was = *ctx;  // (the options' tests go on with theirs)
  uint8_t *str = page + rc_off("menu_page_focus"), *end = str + rc_off("efd_str_size");
  snprintf(focus, sizeof focus, "Buttons.%s.States", id);
  put_ptr(str, focus);
  put_ptr(end, focus + strlen(focus));
  put_ptr(str + rc_off("efd_str_inline"), focus + sizeof focus);
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = (uint64_t)(uintptr_t)page;
  orig_ran = 0;
  rc_hook_call(SELECT, ctx, o_select);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  *ctx = was;
  return orig_ran;
}
static int press_runs(const char *id) {  // the options' button of that id pressed: does the game hear of it?
  static char focus[64];
  const rc_ctx was = *ctx;
  uint8_t *str = op_page + rc_off("menu_page_focus"), *end = str + rc_off("efd_str_size");
  snprintf(focus, sizeof focus, "Buttons.%s.States", id);
  put_ptr(str, focus);
  put_ptr(end, focus + strlen(focus));
  put_ptr(str + rc_off("efd_str_inline"), focus + sizeof focus);
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = as_game(op_page);
  orig_ran = 0;
  rc_hook_call(PRESS, ctx, o_select);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  *ctx = was;
  return orig_ran;
}
// The main menu's button of that id pressed: does the game find the way by the profile screen as it looks?
static int menu_asks(const char *id) {
  static uint8_t page[0x600];
  static char focus[64];
  const rc_ctx was = *ctx;
  uint8_t *str = page + rc_off("menu_page_focus"), *end = str + rc_off("efd_str_size");
  snprintf(focus, sizeof focus, "Buttons.%s.States", id);
  put_ptr(str, focus);
  put_ptr(end, focus + strlen(focus));
  put_ptr(str + rc_off("efd_str_inline"), focus + sizeof focus);
  put_ptr(page + rc_off("mp_options_buttons"), op_obj[OP_MENU]);
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = as_game(page);
  orig_ran = 0;
  rc_hook_call(CHOSEN, ctx, o_select);
  CHECK(orig_ran == 1 && ctx->r[4] == (uint64_t)(uintptr_t)&stack_[9]);
  CHECK_EQ(mm_refs, mm_asks);
  *ctx = was;
  return mm_asks;
}
static const char *back_to(void) {  // Escape on the Multiplayer menu: where its definition then says it goes ("": as it was)
  static uint8_t page[0x400];
  const rc_ctx was = *ctx;
  put_ptr(page + rc_off("menu_page_definition"), op_obj[OP_MAIN]);
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
  ctx->r[7] = (uint64_t)(uintptr_t)page;
  orig_ran = *op_back = 0;
  rc_hook_call(BACK, ctx, o_select);
  CHECK(orig_ran);
  CHECK_EQ(ctx->r[4], (uint64_t)(uintptr_t)&stack_[9]);
  *ctx = was;
  return op_back;
}
// What the Multiplayer menu works with at one of its points, given the game's own "all open": 1 all open, 0 locked
static int main_open(int point) {
  static uint8_t frame[0x100];
  uint32_t fl = 0, locked = 0, open = 1;
  const int built = point == M_MAIN;
  const rc_ctx was = *ctx;
  ctx->r[5] = as_game(frame + 0x80);
  memcpy(frame + 0x80 - 0x6c, &locked, 4);
  ctx->r[13] = 0, ctx->r[12] = 1, ctx->r[0] = 1;
  CHECK_EQ((uint32_t)rc_mid_call(point, ctx, &fl), 0);
  if (built) locked = (uint32_t)ctx->r[13], open = (uint32_t)ctx->r[12];
  else memcpy(&locked, frame + 0x80 - 0x6c, 4), open = (uint32_t)ctx->r[0];
  CHECK(locked == !open);
  *ctx = was;
  return (int)open;
}
// A frame of the Multiplayer options' page: the inputs whose levels its two meters read
static uint32_t meters_frame(void) {
  uint32_t fl = 0, input[2];
  const rc_ctx was = *ctx;
  for (int k = 0; k < 2; k++) {
    ctx->r[15] = as_game(op_page), ctx->r[3] = as_game(op_meter), ctx->r[7] = (uint64_t)(2 * k);
    CHECK_EQ((uint32_t)rc_mid_call(k ? M_METER2 : M_METER1, ctx, &fl), 0);
    input[k] = (uint32_t)ctx->r[7];
  }
  *ctx = was;
  return input[0] * 16 + input[1];
}
// The rows Up and Down go through on that page, as the game has sorted them (by their ids, ended by NULL): the ids
// after a frame, and whether they came in the order of `want`
static int rows_come(const char *const *ids, const char *const *want) {
  static char text[24][40];
  static uint8_t list[24 * 32];
  const size_t word = (size_t)rc_guest_ptr_size, size = OFF("efd_str_inline") + word;
  uint8_t *vec = op_page + OFF("menu_page_focus_lists") + 3 * word;
  int n = 0, same = 1;
  for (; ids[n]; n++) {
    uint8_t *str = list + (size_t)n * size;
    snprintf(text[n], sizeof text[n], "Buttons.%s.States", ids[n]);
    memset(str, 0, size);
    put_ptr(str, text[n]);
    put_ptr(str + OFF("efd_str_size"), text[n] + strlen(text[n]));
    put_ptr(str + OFF("efd_str_inline"), text[n] + sizeof text[n]);
  }
  put_ptr(vec, list), put_ptr(vec + word, list + (size_t)n * size);
  meters_frame();
  for (int i = 0; i < n; i++) {
    uint64_t at = 0;
    memcpy(&at, list + (size_t)i * size, word);
    const char *got = as_host(at);
    const size_t len = strlen(want[i]);
    if (strncmp(got + 8, want[i], len) || strcmp(got + 8 + len, ".States")) same = 0;
  }
  memset(vec, 0, 2 * word);
  return same;
}
rc_ctx *rc_thread_ctx(void) { return ctx; }  // the runtime's (rc_thread.c): this test's one context
#define OBJ_AS_GIVEN ((uint32_t)(uintptr_t)obj)
#endif

// The input list: the game fills the vector at `vec` and returns it (o_list); the fix takes the cables out
static uint8_t *list_vec, *list_text[8];  // (the texts in the game's memory, kept from run to run)
#define LIST_TEXT 48
static void o_list(rc_ctx *c) {
  orig_ran++;
#ifdef RC_GUEST32
  CHECK_EQ(c->r[1], as_game(list_vec));  // the place in ecx, `ret`
  ret32(c, (uint32_t)as_game(list_vec), 0);
#else
  c->r[0] = as_game(list_vec);
  c->r[4] += 8;
#endif
}
static void call_list(void) {
#ifdef RC_GUEST32
  const uint32_t sp = esp0 - 256;
  ctx->r[4] = sp;
  ctx->ret_to = 0;
  ctx->r[1] = as_game(list_vec);
  wr(sp, RET);
#else
  ctx->r[4] = (uint64_t)(uintptr_t)&stack_[8];
  stack_[8] = RET;
#endif
  orig_ran = 0;
  rc_hook_call(LIST, ctx, o_list);
  CHECK(orig_ran && ctx->r[0] == as_game(list_vec));
#ifdef RC_GUEST32
  CHECK(ctx->ret_to == RET && (uint32_t)ctx->r[4] == sp + 4);
#endif
}
// entries: a name each ('*' first: a cable), inline up to 15 bytes, else on the heap
static uint8_t *list_fill(uint8_t *vec, uint8_t *entries, const char *const *names, int n) {
  const uint32_t size = OFF("input_list_entry"), end_at = OFF("efd_str_size"), cap_at = OFF("efd_str_inline");
  for (int k = 0; k < n; k++) {
    uint8_t *e = entries + size * k;
    const char *name = names[k] + (names[k][0] == '*');
    size_t len = strlen(name);
    memset(e, 0x55, size);
    if (len < 16) {
      memcpy(e, name, len + 1);
      put_ptr(e + end_at, e + len);
      put_ptr(e + cap_at, e + end_at);
    } else {
      int h = 0;
      while (list_heap[h]) h++;
      if (!list_text[h]) list_text[h] = game_alloc(LIST_TEXT);
      uint8_t *t = list_heap[h] = list_text[h];
      CHECK(len < LIST_TEXT);
      memcpy(t, name, len + 1);
      put_ptr(e, t);
      put_ptr(e + end_at, t + len);
      put_ptr(e + cap_at, t + len + 1);
    }
    *(int32_t *)(e + OFF("input_list_index")) = 10 + k;
    e[OFF("input_list_cable")] = names[k][0] == '*';
    e[OFF("input_list_cable") + 1] = 0;
  }
  put_ptr(vec, entries);
  put_ptr(vec + rc_guest_ptr_size, entries + size * n);
  put_ptr(vec + 2 * rc_guest_ptr_size, entries + size * 8);
  return vec;
}
// -> how many entries are left; each one's name and index checked against `want` ("name:index")
static int list_run(const char *const *names, int n, const char *const *want, int nwant) {
  static uint8_t *vec, *entries;
  const uint32_t size = OFF("input_list_entry"), end_at = OFF("efd_str_size"), cap_at = OFF("efd_str_inline");
  if (!vec) vec = game_alloc(24), entries = game_alloc(size * 8);
  list_heap[7] = (uint8_t *)1;
  list_destroys = 0;
  list_vec = list_fill(vec, entries, names, n);
  call_list();
  CHECK(get_ptr(vec) == entries);
  int left = (int)(((uint8_t *)get_ptr(vec + rc_guest_ptr_size) - entries) / size);
  CHECK_EQ((uint64_t)left, (uint64_t)nwant);
  for (int k = 0; k < left; k++) {
    uint8_t *e = entries + size * k;
    uint8_t *text = get_ptr(e + cap_at) == e + end_at ? e : get_ptr(e);  // inline: the size word's address after it
    char line[64];
    const long len = (long)((uint8_t *)get_ptr(e + end_at) - text);  // the end word: in the text, at its zero
    CHECK(len >= 0 && len < 48 && text[len] == 0 && strlen((const char *)text) == (size_t)len);
    snprintf(line, sizeof line, "%.*s:%d", (int)len, (const char *)text, *(int32_t *)(e + OFF("input_list_index")));
    if (strcmp(line, want[k])) { fprintf(stderr, "entry %d: %s, not %s\n", k, line, want[k]); exit(1); }
    CHECK(!e[OFF("input_list_cable")]);
  }
  CHECK_EQ((uint64_t)list_destroys, (uint64_t)(n - nwant));
  for (int k = 0; k < left; k++) {  // what is left is the caller's to destroy: its heap texts are still there
    uint8_t *e = entries + size * k;
    if (get_ptr(e + cap_at) != e + end_at) game_str_destroy(e);
  }
  for (int h = 0; h < 7; h++) CHECK(!list_heap[h]);  // every heap text freed once, the cables' by the fix
  list_heap[7] = 0;
  return left;
}

// Skip Tuner in a Guitarcade game's tuner: at the point the game has its answer, 0 for a tuner that goes on to a
// Guitarcade game. The hook makes it 1 and lets the game's own test run; switched off, the answer is the game's.
static void skip_tuner(void) {
  uint32_t fl = 0x40;
#ifdef RC_GUEST32
  ctx->r[5] = esp0 - 64;  // the frame pointer: the answer is a byte below it, with the game's other locals around
  uint8_t *local = (uint8_t *)RC32_H((uint32_t)ctx->r[5] + (uint32_t)SKIP_LOCAL);
  local[-1] = 0x5a;
  local[1] = 0xa5;
#define ANSWER (*local)
#define SET_ANSWER(v) (*local = (v))
#define AROUND_KEPT (local[-1] == 0x5a && local[1] == 0xa5)
#else
#define ANSWER ((uint8_t)ctx->r[14])
#define SET_ANSWER(v) (ctx->r[14] = 0x1122334455667700ull | (uint8_t)(v))
#define AROUND_KEPT ((ctx->r[14] >> 8) == 0x11223344556677ull)
#endif
  no_switches();
  rs_mods_reload_config();
  SET_ANSWER(0);
  CHECK_EQ((uint32_t)rc_mid_call(0, ctx, &fl), 0);  // no continuation: the game's test, on the new answer
  CHECK_EQ(ANSWER, 1);
  CHECK(AROUND_KEPT);
  CHECK_EQ(fl, 0x40);
  SET_ANSWER(1);  // a song's tuner: offered already
  rc_mid_call(0, ctx, &fl);
  CHECK_EQ(ANSWER, 1);
  setenv("RS_MODS_GUITARCADE_SKIP", "0", 1);
  rs_mods_reload_config();
  SET_ANSWER(0);
  rc_mid_call(0, ctx, &fl);
  CHECK_EQ(ANSWER, 0);  // the original
  CHECK(AROUND_KEPT);
  no_switches();
  rs_mods_reload_config();
#undef ANSWER
#undef SET_ANSWER
#undef AROUND_KEPT
}

static uint32_t fld(const char *name) { uint32_t v; memcpy(&v, obj + OFF(name), 4); return v; }
static void set(const char *name, uint32_t v) { memcpy(obj + OFF(name), &v, 4); }
static void boot_at(uint32_t phase, uint32_t state, uint32_t step) {
  memset(obj, 0, 256);
  set("boot_phase", phase);
  set("boot_intro_state", state);
  set("boot_step", step);
  obj[OFF("boot_intro_playing")] = 1;
}

// No intro screens (the hook start() added): the tick as the game has it while the movie's model loads and once
// the intro is over; "not busy" without the tick while the movie would start or play, until phase 3 has done its
// steps; then the game's own skip, and the tick ends the intro.
static void intro(void) {
  const uint32_t steps = OFF("boot_phase3_steps");
  CHECK(rs_mods_cfg.intro);
  static const uint32_t untouched[][2] = {{0, 2}, {1, 3}, {2, 0}, {2, 1}, {3, 1}, {2, 4}, {3, 4}, {3, 5}, {4, 3}};
  for (size_t k = 0; k < sizeof untouched / sizeof *untouched; k++) {
    boot_at(untouched[k][0], untouched[k][1], 0);
    CHECK_EQ(call_intro(), 1);  // the original's answer
    CHECK_EQ(orig_ran, 1);
    CHECK_EQ(orig_arg, OBJ_AS_GIVEN);
    CHECK_EQ(fld("boot_intro_state"), untouched[k][1]);
    CHECK_EQ(obj[OFF("boot_intro_playing")], 1);
  }
  for (uint32_t state = 2; state <= 3; state++) {
    boot_at(2, state, steps);  // phase 2: its steps are phase 3's, whatever the counter says
    CHECK_EQ(call_intro(), 0);
    CHECK_EQ(orig_ran, 0);
    CHECK_EQ(fld("boot_intro_state"), state);
    boot_at(3, state, steps - 1);
    CHECK_EQ(call_intro(), 0);
    CHECK_EQ(orig_ran, 0);
    CHECK_EQ(fld("boot_intro_state"), state);
    CHECK_EQ(obj[OFF("boot_intro_playing")], 1);
    boot_at(3, state, steps);  // done: the game's skip, and the original ends the intro
    log_start();
    CHECK_EQ(call_intro(), 1);
    log_stop();
    CHECK_EQ(logged_lines("[rs-mods] intro: skipped"), 1);
    CHECK_EQ(orig_ran, 1);
    CHECK_EQ(orig_arg, OBJ_AS_GIVEN);
    CHECK_EQ(fld("boot_intro_state"), 4);
    CHECK_EQ(obj[OFF("boot_intro_playing")], 0);
  }
  rs_mods_cfg.intro = 0;  // RS_MODS_INTRO=0: the intro plays
  boot_at(3, 2, steps);
  CHECK_EQ(call_intro(), 1);
  CHECK_EQ(orig_ran, 1);
  CHECK_EQ(fld("boot_intro_state"), 2);
  boot_at(2, 3, 0);
  CHECK_EQ(call_intro(), 1);
  CHECK_EQ(orig_ran, 1);
  rs_mods_cfg.intro = 1;
}

// Song ownership during a mount: the game's own answer outside the install steps, yes inside them whatever the
// AppID, and the game's again with RS_MODS_BYPASS=0.
static void ownership(void) {
  CHECK(rs_mods_cfg.bypass);
  for (owned_answer = 0; owned_answer <= 1; owned_answer++) {
    CHECK_EQ(call_owned(248750), (uint64_t)owned_answer);
    CHECK_EQ(orig_ran, 1);
    CHECK_EQ(orig_arg, OBJ_AS_GIVEN);
    CHECK_EQ(orig_app, 248750);
  }
  owned_answer = 0;
  rs_mods_mounting(1);
  CHECK_EQ(call_owned(248750), 1);
  CHECK_EQ(orig_ran, 0);
  rs_mods_cfg.bypass = 0;
  CHECK_EQ(call_owned(248750), 0);
  CHECK_EQ(orig_ran, 1);
  rs_mods_cfg.bypass = 1;
  rs_mods_mounting(0);
  CHECK_EQ(call_owned(248750), 0);
  CHECK_EQ(orig_ran, 1);
}

// Player 2's saved input (the hook start() added on input_bind). The call a hook sees there is the Mac's on both
// runtimes: the input, and a force of 0, which Learn & Play's function has folded away.
static uint32_t seen_input, seen_force;
static int seen;
static int see_bind(rc_ctx *c, void *user) {
  (void)user;
  seen++;
  seen_input = (uint32_t)c->r[7];
  seen_force = (uint32_t)c->r[6];
  return 0;
}

enum { P1_GUITAR, P1_MIC, P2_GUITAR, P2_MIC, NONE = 5, SLOTS = 10 };
static int32_t *binding;
// The game before a call: Player 2's mode, what their profile names, the input the manager has and its slot, and
// every slot free but slot 0, Player 1's guitar. The words on either side of the ten slots read as free ones too:
// a write past the table would show.
static void bind_at(int mode, const char *in_profile, const char *name, uint32_t slot) {
  game_mode_is = mode;
  profile_text = in_profile;
  input_name = name;
  memcpy(input_obj + rc_off("input_slot"), &slot, 4);
  for (int k = -1; k <= SLOTS; k++) binding[k] = k ? NONE : P1_GUITAR;
  mode_calls = profile_calls = manager_calls = by_name_calls = seen = text_frees = destroy_calls = 0;
  profile_key = 0;
  by_name_seen[0] = 0;
}
// A call for `input`: the game's own search runs after the fix whatever it did, with the input it was called with.
// A string the fix had the game fill is destroyed by then, and so a text the game allocated for it is freed.
static void bind(uint32_t input) {
  call_bind(input);
  CHECK_EQ(orig_ran, 1);
  CHECK_EQ(orig_arg, input);
  CHECK_EQ(seen, 1);
  CHECK_EQ(seen_input, input);
  CHECK_EQ(seen_force, 0);
  CHECK_EQ(destroy_calls, profile_calls);
  CHECK(!text_live);
}
static int slots_as_set(void) {
  for (int k = -1; k <= SLOTS; k++)
    if (binding[k] != (k ? NONE : P1_GUITAR)) return 0;
  return 1;
}

static void saved_input(void) {
  static const char SHORT[] = "USB Codec", LONG[] = "Interface with a long name: Input 2";  // in place, and not
  CHECK(rs_mods_cfg.multiplayer);
  CHECK(sizeof SHORT - 1 < (size_t)rc_off("efd_str_size") && sizeof LONG - 1 > (size_t)rc_off("efd_str_size"));
  CHECK(!rc_hook_add_name("input_bind", see_bind, NULL, NULL));
  // another input than Player 2's guitar: nothing asked of the game
  static const uint32_t others[] = {P1_GUITAR, P1_MIC, P2_MIC, NONE};
  for (size_t k = 0; k < sizeof others / sizeof *others; k++) {
    bind_at(3, SHORT, SHORT, 4);
    bind(others[k]);
    CHECK_EQ(mode_calls + profile_calls + by_name_calls, 0);
    CHECK(slots_as_set());
  }
  // Player 2 on a cable, disconnected or not set: the game's own rule
  static const int cable[] = {0, 2, 4};
  for (size_t k = 0; k < sizeof cable / sizeof *cable; k++) {
    bind_at(cable[k], SHORT, SHORT, 4);
    bind(P2_GUITAR);
    CHECK_EQ(mode_calls, 1);
    CHECK_EQ(mode_player, 1);
    CHECK_EQ(profile_calls + by_name_calls, 0);
    CHECK(slots_as_set());
  }
  // Direct Connect, the name in place: the profile's Direct Connect key, the input of that name, its slot
  bind_at(3, SHORT, SHORT, 4);
  log_start();
  bind(P2_GUITAR);
  log_stop();
  CHECK_EQ(profile_calls, 1);
  CHECK_EQ(profile_player, 1);
  CHECK(profile_key == (const char *)data + D_TEXT_DIRECT);
  CHECK_EQ(manager_calls, 1);
  CHECK_EQ(by_name_calls, 1);
  CHECK(!strcmp(by_name_seen, SHORT));
  CHECK_EQ(text_frees, 0);  // in place: nothing of the game's to free
  CHECK_EQ(binding[4], P2_GUITAR);
  binding[4] = NONE;
  CHECK(slots_as_set());
  CHECK_EQ(logged_lines("[rs-mods] player 2 on \"USB Codec\""), 1);
  // the microphone, the name behind a pointer: the other key, and a slot a microphone input holds is taken
  static const int32_t taken[] = {P1_MIC, P2_MIC};
  for (size_t k = 0; k < sizeof taken / sizeof *taken; k++) {
    bind_at(1, LONG, LONG, 9);
    binding[9] = taken[k];
    log_start();
    bind(P2_GUITAR);
    log_stop();
    CHECK_EQ(logged_lines("[rs-mods] player 2 on \"Interface with a long name: Input 2\""), 1);
    CHECK(profile_key == (const char *)data + D_TEXT_MIC);
    CHECK(!strcmp(by_name_seen, LONG));  // the name as it was before its text was freed
    CHECK_EQ(text_frees, 1);
    CHECK_EQ(binding[9], P2_GUITAR);
  }
#ifndef RC_GUEST32
  // a Real Tone Cable named for Direct Connect: not taken, and said once
  bind_at(3, SHORT, SHORT, 4);
  input_obj_cable = 1;
  log_start();
  bind(P2_GUITAR);
  CHECK(slots_as_set());
  bind_at(3, SHORT, SHORT, 4);
  bind(P2_GUITAR);
  log_stop();
  input_obj_cable = 0;
  CHECK(slots_as_set());
  CHECK_EQ(logged_lines("[rs-mods] player 2: the profile's input \"USB Codec\" is a Real Tone Cable, not one for mode 3: none taken"), 1);
#endif
  // a slot a guitar holds stays that guitar's, and nothing is said
  bind_at(3, SHORT, SHORT, 0);
  log_start();
  bind(P2_GUITAR);
  log_stop();
  CHECK_EQ(by_name_calls, 1);
  CHECK(slots_as_set());
  CHECK(!strstr(logged, "player 2 on"));
  // Player 2's guitar has a slot already, any of the ten: nothing read of the profile
  static const int has[] = {1, 7, SLOTS - 1};
  for (size_t k = 0; k < sizeof has / sizeof *has; k++) {
    bind_at(3, SHORT, SHORT, 4);
    binding[has[k]] = P2_GUITAR;
    bind(P2_GUITAR);
    CHECK_EQ(mode_calls, 1);
    CHECK_EQ(profile_calls + by_name_calls, 0);
    CHECK_EQ(binding[4], NONE);
  }
  // no saved input in the profile, as an empty text and as a string with no text; one the manager doesn't have
  static const char *const none[] = {"", 0};
  for (int k = 0; k < 2; k++) {
    bind_at(3, none[k], SHORT, 4);
    bind(P2_GUITAR);
    CHECK_EQ(profile_calls, 1);
    CHECK_EQ(by_name_calls, 0);
    CHECK(slots_as_set());
  }
  bind_at(3, LONG, SHORT, 4);  // the interface of a long name unplugged: its text is freed all the same
  bind(P2_GUITAR);
  CHECK_EQ(by_name_calls, 1);
  CHECK_EQ(text_frees, 1);
  CHECK(slots_as_set());
  // a slot out of the table, by one, by a byte's worth and by all of its word: no slot is written, in it or past it
  static const uint32_t out_of_table[] = {SLOTS, 0x104, 0xffffffffu};
  for (size_t k = 0; k < sizeof out_of_table / sizeof *out_of_table; k++) {
    bind_at(3, SHORT, SHORT, out_of_table[k]);
    bind(P2_GUITAR);
    CHECK_EQ(by_name_calls, 1);
    CHECK(slots_as_set());
  }
  // a name longer than the fix keeps: the input is asked for by its first 255 bytes, and nothing past them is written
  static char longest[300];
  memset(longest, 'n', sizeof longest - 1);
  bind_at(3, longest, SHORT, 4);
  bind(P2_GUITAR);
  CHECK_EQ(by_name_calls, 1);
  CHECK_EQ(strlen(by_name_seen), 255);
  CHECK(!memcmp(by_name_seen, longest, 255));
  CHECK(slots_as_set());
  // the image without the key's pointer: nothing asked of the profile
  uint8_t kept[8];
  memcpy(kept, data + D_KEY_DIRECT, sizeof kept);
  memset(data + D_KEY_DIRECT, 0, sizeof kept);
  bind_at(3, SHORT, SHORT, 4);
  bind(P2_GUITAR);
  CHECK_EQ(mode_calls, 1);
  CHECK_EQ(profile_calls + by_name_calls, 0);
  CHECK(slots_as_set());
  memcpy(data + D_KEY_DIRECT, kept, sizeof kept);
  // RS_MODS_MULTIPLAYER=0: the original
  rs_mods_cfg.multiplayer = 0;
  bind_at(3, SHORT, SHORT, 4);
  bind(P2_GUITAR);
  CHECK_EQ(mode_calls + profile_calls + by_name_calls, 0);
  CHECK(slots_as_set());
  rs_mods_cfg.multiplayer = 1;
}

// --- Batched DLC mounting: what both editions' loops share. The calls below are an edition's dlc_update's
// (mods_shared.h), and the game's side is its mid points, called as the translated code calls them.
#define STARTS(text, with) (!strncmp((text), with, sizeof with - 1))
// The end of a mounting whose lines are not looked at
static void ends_quietly(void) {
  log_start();
  rs_mods_mount_end();
  log_stop();
}
// One update of the coordinator with its flag set: the first starts a mounting
static int frame(void) { return rs_mods_mount_frame(1); }
#ifdef RC_GUEST32
#define STACK_FOR_CALLS() (ctx->r[4] = esp0 - 1024, ctx->r[5] = esp0 - 64)
#else
#define STACK_FOR_CALLS() ((void)0)
#endif

// A response the ManifestManager's handler is given: the asset's name in the game's string, in place or behind a
// pointer. A mount's manifest was asked for by path: its name is empty.
static uint8_t *response_named(const char *name, int in_place) {
  uint8_t *r = game_alloc(128), *str = r + rc_off("asset_load_name");
  uint8_t *end = str + rc_off("efd_str_size"), *mark = str + rc_off("efd_str_inline");
  size_t n = strlen(name);
  if (in_place) {
    CHECK(n < (size_t)rc_off("efd_str_size"));
    memcpy(str, name, n + 1);
    put_ptr(end, str + n);
    put_ptr(mark, end);
  } else {
    uint8_t *text = game_alloc((uint32_t)n + 1);
    memcpy(text, name, n + 1);
    put_ptr(str, text);
    put_ptr(end, text + n);
    put_ptr(mark, text + n + 1);
  }
  return r;
}
static void manifest_asked(void) {
  uint32_t fl = 0;
  STACK_FOR_CALLS();
  CHECK_EQ((uint32_t)rc_mid_call(M_REQUEST, ctx, &fl), 0);
}
static void manifest_answered(uint8_t *response) {
  uint32_t fl = 0;
  STACK_FOR_CALLS();
#ifdef RC_GUEST32
  ctx->r[1] = as_game(manager_obj);
  wr((uint32_t)ctx->r[5] + 8, (uint32_t)as_game(response));
#else
  ctx->r[7] = as_game(manager_obj);
  ctx->r[6] = as_game(response);
#endif
  CHECK_EQ((uint32_t)rc_mid_call(M_RESPONSE, ctx, &fl), 0);
}

// The song manifests: the flag is held from the step that found the list empty until every manifest this mounting
// asked for has been answered. Answers with a name are the game's other loads, and one asked for before the
// mounting is not this mounting's. The loader thread's pause is short for as long as archives are mounted.
static void manifests(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  uint8_t *unnamed = response_named("", 1), *unnamed_far = response_named("", 0);
  uint8_t *named = response_named("urn:x:guitar", 1);
  uint8_t *named_far = response_named("urn:database:json-db:a-long-name", 0);
  CHECK_EQ(rs_mods_loader_pause_us(), 10000);  // the game's own
  manifest_asked();  // before the mounting: not waited for
  CHECK_EQ(frame(), 1);
  CHECK_EQ(rs_mods_loader_pause_us(), 200);
  CHECK(!rs_mods_mount_holding());
  for (int k = 0; k < 3; k++) {
    rs_mods_mounting(1);
    manifest_asked();
    rs_mods_mounting(0);
    rs_mods_mount_took();
  }
  manifest_answered(unnamed);
  CHECK_EQ(frame(), 1);
  CHECK_EQ(rs_mods_mount_listed(), 1);  // two to come: the update sets the flag again
  CHECK(rs_mods_mount_holding());
  CHECK_EQ(frame(), 1);
  CHECK(rs_mods_mount_waiting());
  manifest_answered(named);
  manifest_answered(named_far);
  manifest_answered(0);  // the handler given nothing
  CHECK(rs_mods_mount_waiting());
  manifest_answered(unnamed_far);
  CHECK(rs_mods_mount_waiting());
  manifest_answered(unnamed);
  CHECK(!rs_mods_mount_waiting());
  log_start();
  rs_mods_mount_end();
  log_stop();
  CHECK(STARTS(logged, "[rs-mods] DLC: 3 archives mounted in 2 frames, "));
  CHECK(strstr(logged, " s, their songs in the lists ") && strstr(logged, " s later\n"));
  CHECK(!strstr(logged, "file questions"));  // none asked
  CHECK(!rs_mods_mount_holding());
  CHECK_EQ(rs_mods_mount_frame(0), 0);  // the flag clear: no mounting, and the game's pause
  CHECK_EQ(rs_mods_loader_pause_us(), 10000);
  // every manifest in when the list is empty: no hold, and the line without the manifests' part
  CHECK_EQ(frame(), 1);
  rs_mods_mounting(1);
  manifest_asked();
  rs_mods_mounting(0);
  rs_mods_mount_took();
  manifest_answered(unnamed);
  CHECK_EQ(rs_mods_mount_listed(), 0);
  CHECK(!rs_mods_mount_holding());
  log_start();
  rs_mods_mount_end();
  log_stop();
  CHECK(STARTS(logged, "[rs-mods] DLC: 1 archives mounted in 1 frames, ") && !strstr(logged, "their songs"));
  // what an edition's loop waits for between two steps: while its number for what is left is not 0
  CHECK_EQ(frame(), 1);
  CHECK_EQ(rs_mods_mount_loading(0), 0);
  CHECK_EQ(rs_mods_mount_loading(3), 1);
  CHECK_EQ(rs_mods_mount_loading(5), 1);
  CHECK_EQ(rs_mods_mount_loading(0), 0);
  // a manifest that never comes: after 5 s without an answer the mounting waits for nothing more
  manifest_asked();
  CHECK_EQ(rs_mods_mount_listed(), 1);
  CHECK(rs_mods_mount_waiting());
  usleep(5100000);
  log_start();
  CHECK(!rs_mods_mount_waiting());
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] DLC: a song manifest was not answered in 5 s, the mounting goes on without "
                        "waiting"), 1);
  CHECK_EQ(rs_mods_mount_loading(7), 0);
  ends_quietly();
  manifest_answered(unnamed);  // it came after all: the next mounting starts from the counts as they are
  CHECK_EQ(frame(), 1);
  CHECK_EQ(rs_mods_mount_loading(7), 1);  // and waits again
  CHECK_EQ(rs_mods_mount_listed(), 0);
  ends_quietly();
  // RS_MODS_FIXES=0 and a budget of 0: a step a frame, the game's pause
  rs_mods_cfg.fixes = 0;
  CHECK_EQ(frame(), 0);
  CHECK_EQ(rs_mods_loader_pause_us(), 10000);
  ends_quietly();
  rs_mods_cfg.fixes = 1;
  rs_mods_cfg.budget_s = 0;
  CHECK_EQ(frame(), 0);
  ends_quietly();
  no_switches();
  rs_mods_reload_config();
}

// The game mounts the archive `fs` at `at` (fs_mount): the mount point and where the object's pointer is
static void mounts(const char *at, uint8_t *fs) {
  static char *where;
  static uint8_t *slot;
  uint32_t fl = 0;
  if (!where) where = game_alloc(64), slot = game_alloc(8);
  strcpy(where, at);
  put_ptr(slot, fs);
  STACK_FOR_CALLS();
#ifdef RC_GUEST32
  wr((uint32_t)ctx->r[5] + 8, (uint32_t)as_game(where));
  ctx->r[0] = as_game(slot);
#else
  ctx->r[7] = as_game(where);
  ctx->r[6] = as_game(slot);
#endif
  CHECK_EQ((uint32_t)rc_mid_call(M_MOUNT, ctx, &fl), 0);
}
// The game asks its whole file system for `path` (fs_exists): the answer it goes on with. Where the fix has
// answered, the game's own call is skipped; where it has not, the game makes it.
static int asks_answered;
static int asks(const char *path) {
  static char *text;
  uint32_t fl = 0;
  if (!text) text = game_alloc(256);
  strcpy(text, path);
  STACK_FOR_CALLS();
#ifdef RC_GUEST32
  ctx->r[1] = as_game(fs_whole);
  ctx->r[0] = as_game(text);
#else
  ctx->r[7] = as_game(fs_whole);
  ctx->r[6] = as_game(text);
  ctx->r[0] = 0x1122334455667700ull;
#endif
  int go = rc_mid_call(M_EXISTS, ctx, &fl);
  asks_answered = go != 0;
  if (!go) return (uint8_t)game_fs_exists(fs_whole, text) != 0;
  CHECK_EQ(go, 1);
  return (uint8_t)ctx->r[0] != 0;
}
// One install step that mounts `fs` at `at` (null: it mounts nothing) and asks for `n` of the paths
static const char *const QUESTION[] = {"data/shaders/generated/a.sha1", "data/shaders/generated/b.sha1",
                                       "data/shaders/generated/c.sha1"};
static int step_found[3];
static void step(const char *at, uint8_t *fs, int n) {
  rs_mods_mounting(1);
  if (at) mounts(at, fs);
  for (int k = 0; k < n; k++) step_found[k] = asks(QUESTION[k]);
  rs_mods_mounting(0);
  rs_mods_mount_took();
}
static void fs_reset(void) {
  whole_asks = 0;
  whole_has = 0;
  for (int k = 0; k < ARCHIVES; k++) arch_asks[k] = 0, arch_has[k] = 0, arch_appid[k] = 1;
}

// The cache overlay's names (rs_mods_overlay_name): a cacheN.7z as it is, a menu movie of static.psarc in lower case
// with '/', nothing for any other file, a path in the overlay already, or a name that doesn't fit.
static void overlay_names(void) {
  char alt[64];
  CHECK(rs_mods_overlay_name("cache8.7z", alt, sizeof alt) && !strcmp(alt, "patchupdate/cache8.7z"));
  CHECK(rs_mods_overlay_name("Cache12.7z", alt, sizeof alt) && !strcmp(alt, "patchupdate/Cache12.7z"));
  CHECK(rs_mods_overlay_name("data\\gfxassets\\views\\TD_SongList.gfx", alt, sizeof alt) &&
        !strcmp(alt, "patchupdate/gfxassets/views/td_songlist.gfx"));
  CHECK(rs_mods_overlay_name("gfxassets/views/td_songlist.gfx", alt, sizeof alt) &&
        !strcmp(alt, "patchupdate/gfxassets/views/td_songlist.gfx"));
  CHECK(rs_mods_overlay_name("/game/data/gfxassets/views/x.gfx", alt, sizeof alt) &&
        !strcmp(alt, "patchupdate/gfxassets/views/x.gfx"));
  const char *not[] = {"cache.7z", "cache8.7z.bak", "data\\gfxassets\\libs\\commonlib.gfx",
                       "data\\gfxassets\\tuner.gfx", "data\\gfxassets\\views\\sub\\x.gfx",
                       "data\\gfxassets\\views\\x.dds", "data\\gfxassets\\views\\.gfx",
                       "data\\mygfxassets\\views\\x.gfx", "patchupdate/gfxassets/views/x.gfx", "PatchUpdate/cache8.7z",
                       "dlc/x_m.psarc", ""};
  for (size_t i = 0; i < sizeof not / sizeof *not; i++) CHECK(!rs_mods_overlay_name(not[i], alt, sizeof alt));
  CHECK(!rs_mods_overlay_name(NULL, alt, sizeof alt));
  CHECK(!rs_mods_overlay_name("data\\gfxassets\\views\\a_name_too_long_for_the_buffer.gfx", alt, 40));
  CHECK(!rs_mods_overlay_name("cache8.7z", alt, 21) && rs_mods_overlay_name("cache8.7z", alt, 22));
}

// The file opened for a path (rs_mods_open_file): the players' and then the overlay's, as the switches say, and before
// both the one made of the mods' edits of it (runtime/rc_asset.h; test_assets.c has the edits). `opens`, the names tried,
// a line each; open_nth, the one that is there.
static char opens[512];
static int open_nth;
static int open_try(void *ctx, const char *name) {
  CHECK(ctx == opens);
  snprintf(opens + strlen(opens), sizeof opens - strlen(opens), "%s\n", name);
  return !--open_nth;
}
static int opened(const char *path, int nth, const char *tried) {
  opens[0] = 0;
  open_nth = nth;
  const int r = rs_mods_open_file(path, open_try, opens);
  CHECK_EQ(r, nth > 0);
  if (strcmp(opens, tried)) fprintf(stderr, "%s: tried\n%s", path, opens);
  return !strcmp(opens, tried);
}
static int movie_edit(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  rc_asset_set(out, "edited", 6);
  return 1;
}
static void open_file(void) {
#ifdef RC_GUEST32
#define EDITED "c:\\rocksmith2014\\update\\mod-edits-gfxassets-views-x.gfx\n"
#else
#define EDITED "mod-edits/gfxassets-views-x.gfx\n"
#endif
  static const char movie[] = "data\\gfxassets\\views\\x.gfx", bank[] = "data/audio/mac/init.bnk";
  no_switches();
  setenv("RS_MODS_PLAYERS", "4", 1);
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  log_start();
  CHECK(opened("cache8.7z", 1, "patchupdate/players/cache8.7z\n"));
  CHECK(opened("cache8.7z", 2, "patchupdate/players/cache8.7z\npatchupdate/cache8.7z\n"));
  CHECK(opened("cache8.7z", 0, "patchupdate/players/cache8.7z\npatchupdate/cache8.7z\n"));
  CHECK(opened(bank, 0, "patchupdate/players/audio/mac/init.bnk\n"));
  CHECK(opened(movie, 1, "patchupdate/gfxassets/views/x.gfx\n"));
  CHECK(opened("dlc/x_m.psarc", 0, "") && opened("patchupdate/cache8.7z", 0, ""));
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] players: cache8.7z from Update/patcharchives.psarc"), 1);
  CHECK_EQ(logged_lines("[rs-mods] cache overlay: cache8.7z from Update/patcharchives.psarc"), 1);
  CHECK_EQ(logged_lines("[rs-mods] players: no players/audio/mac/init.bnk in Update/patcharchives.psarc (made without "
                        "RS_MODS_PLAYERS)"), 1);
  setenv("RS_MODS_PLAYERS", "2", 1);
  rs_mods_reload_config();
  CHECK(opened("cache8.7z", 0, "patchupdate/cache8.7z\n") && opened(bank, 0, ""));
  setenv("RS_MODS_OVERLAY", "0", 1);
  rs_mods_reload_config();
  CHECK(opened("cache8.7z", 0, "") && opened(movie, 0, ""));

  // an edit of the movie: the file made of it first, with the overlay on or off
  char was[1024], dir[] = "/tmp/rs-mods-shared-XXXXXX";
  CHECK(getcwd(was, sizeof was) && mkdtemp(dir) && !chdir(dir) && !mkdir("Update", 0755));
  buf s = make_psarc((member[]){{"gfxassets/views/x.gfx", "movie", 5}}, 1, NULL);
  CHECK(write_all("static.psarc", s.b, s.n));
  free(s.b);
  CHECK(!rc_asset_edit("gfxassets/views/x.gfx", movie_edit, NULL));
  log_start();
  CHECK(opened(movie, 1, EDITED) && opened("cache8.7z", 0, ""));
  unsetenv("RS_MODS_OVERLAY");
  rs_mods_reload_config();
  CHECK(opened(movie, 1, EDITED) && opened("cache8.7z", 1, "patchupdate/cache8.7z\n"));
  // and when the game can't open it: as without, and not tried again
  CHECK(opened(movie, 2, EDITED "patchupdate/gfxassets/views/x.gfx\n"));
  CHECK(opened(movie, 0, "patchupdate/gfxassets/views/x.gfx\n"));
  log_stop();
  CHECK(strstr(logged, "gfxassets/views/x.gfx in static.psarc, 5 -> 6 bytes\n"));
#ifdef RC_GUEST32
  CHECK(!unlink("Update/mod-edits-gfxassets-views-x.gfx"));
#else
  CHECK(!unlink("mod-edits/gfxassets-views-x.gfx") && !rmdir("mod-edits"));
#endif
  CHECK(!unlink("static.psarc") && !rmdir("Update") && !chdir(was) && !rmdir(dir));
  no_switches();
  rs_mods_reload_config();
}

// A third and a fourth player (RS_MODS_PLAYERS): 4 by default, 3 or 4, and any other value the game's two; on in either
// game, but not without the menu overlay or with the original rule for two players' inputs. Their
// files' names in the overlay (rs_mods_players_name): any cacheN.7z and the two banks of a platform's folder.
static void players(void) {
  no_switches();
  rs_mods_reload_config();
  CHECK(!rs_mods_players_asked() && !rs_mods_cfg.players);
  for (int k = 0; k < 2; k++) {
    if (k) setenv("RS_MODS_PLAYERS", "", 1);
    else unsetenv("RS_MODS_PLAYERS");
    rs_mods_reload_config();
    CHECK_EQ(rs_mods_players_asked(), 4);
    CHECK_EQ(rs_mods_cfg.players, 4);
    static const char *const without[] = {"RS_MODS_OVERLAY", "RS_MODS_MULTIPLAYER"};
    for (int w = 0; w < 2; w++) {
      setenv(without[w], "0", 1);
      rs_mods_reload_config();
      CHECK_EQ(rs_mods_players_asked(), 4);
      CHECK(!rs_mods_cfg.players);
      unsetenv(without[w]);
    }
  }
  const char *off[] = {"0", "1", "2", "5", "on", "33", "4 ", "3p"};
  for (size_t i = 0; i < sizeof off / sizeof *off; i++) {
    setenv("RS_MODS_PLAYERS", off[i], 1);
    rs_mods_reload_config();
    CHECK(!rs_mods_players_asked() && !rs_mods_cfg.players);
  }
  for (int k = 3; k <= 4; k++) {
    setenv("RS_MODS_PLAYERS", k == 3 ? "3" : "4", 1);
    rs_mods_reload_config();
    CHECK_EQ(rs_mods_players_asked(), k);
    CHECK_EQ(rs_mods_cfg.players, k);
  }
  no_switches();
  rs_mods_reload_config();

  char alt[64];
  CHECK(rs_mods_players_name("cache7.7z", alt, sizeof alt) && !strcmp(alt, "patchupdate/players/cache7.7z"));
  CHECK(rs_mods_players_name("data/audio/mac/init.bnk", alt, sizeof alt) &&
        !strcmp(alt, "patchupdate/players/audio/mac/init.bnk"));
  CHECK(rs_mods_players_name("Data\\Audio\\Windows\\Core.bnk", alt, sizeof alt) &&
        !strcmp(alt, "patchupdate/players/audio/windows/core.bnk"));
  const char *not[] = {"data/audio/mac/english(us)/init.bnk", "data/audio/mac/boot.bnk", "data/audio/init.bnk",
                       "data/audio//init.bnk", "data/audio/mac/init.bnk.x", "audio/mac/init.bnk",
                       "data/audiox/mac/init.bnk", "patchupdate/cache7.7z", "PatchUpdate/players/cache7.7z",
                       "patchupdate/players/audio/mac/init.bnk", "data\\gfxassets\\views\\x.gfx", "cache.7z", ""};
  for (size_t i = 0; i < sizeof not / sizeof *not; i++) CHECK(!rs_mods_players_name(not[i], alt, sizeof alt));
  CHECK(!rs_mods_players_name(NULL, alt, sizeof alt));
  CHECK(!rs_mods_players_name("cache7.7z", alt, 29) && rs_mods_players_name("cache7.7z", alt, 30));
  CHECK(!rs_mods_players_name("data/audio/mac/init.bnk", alt, 38) &&
        rs_mods_players_name("data/audio/mac/init.bnk", alt, 39));
}

// The scene's archive that is opened in place of the game's, and no other file's
static void players_scene(void) {
  char copy[64];
  CHECK(rs_players_scene_path("/a/game/base/game_split.psarc", copy, sizeof copy) &&
        !strcmp(copy, "/a/game/Update/game_split.psarc"));
  CHECK(rs_players_scene_path("/a/game/Base/Game_Split.psarc", copy, sizeof copy));
  const char *not[] = {"", "/base/game_split.psarc", "/a/base/game_flow.psarc", "/a/game/Update/game_split.psarc",
                       "/a/base/game_split.psarc.x", "/a/xbase/game_split.psarc", "base/game_split.psarc"};
  for (size_t i = 0; i < sizeof not / sizeof *not; i++) CHECK(!rs_players_scene_path(not[i], copy, sizeof copy));
  CHECK(!rs_players_scene_path("/a/game/base/game_split.psarc", copy, sizeof "/a/game/Update/game_split.psarc" - 1));
}

// A statistic of players 3 and 4, kept beside the game's (players_results.c), what a song's begin a run with, and an
// arrangement's identity as text
static void players_results(void) {
  static const double WANT[] = {0.5, 0.75, 0.5, 1.25, 0.25};  // 0.75 and 0.5: set, the greater, the less, added, off
  for (int how = 0; how < 5; how++) CHECK(rs_players_stat(0.75, 0.5, how) == WANT[how]);
  CHECK(rs_players_stat(0, 0.5, 1) == 0.5 && rs_players_stat(0.75, 0.9, 2) == 0.75);
  // what a run begins with: nothing, the saved profile's best and count, or what was kept, and of those the greater
  static const double KEPT[RS_PLAYERS_STATS] = {0.5, 0.25, 0.5, 0.125, 1, 3};
  double v[RS_PLAYERS_STATS] = {9, 9, 9, 9, 9, 9};
  rs_players_stats_begin(v, NULL, 0.75, 2);
  CHECK(v[0] == 0.75 && v[5] == 2 && !v[1] && !v[2] && !v[3] && !v[4]);
  rs_players_stats_begin(v, KEPT, 0, 0);
  CHECK(!memcmp(v, KEPT, sizeof v));
  rs_players_stats_begin(v, KEPT, 0.75, 7);
  CHECK(v[0] == 0.75 && v[5] == 7 && v[1] == 0.25 && v[2] == 0.5 && v[3] == 0.125 && v[4] == 1);
  rs_players_stats_begin(v, KEPT, 0.25, 2);
  CHECK(!memcmp(v, KEPT, sizeof v));
  static const uint8_t ID[] = {0x44, 0x33, 0x22, 0x11, 0x66, 0x55, 0x88, 0x77, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0};
  uint64_t id[2];
  char text[33];
  memcpy(id, ID, sizeof id);
  rs_players_id_text(id, text);
  CHECK(!strcmp(text, "112233445566778899AABBCCDDEEFF00"));
  // between the songs of Nonstop Play (players_nonstop.c): a statistic as that page writes it, cut off as the game
  // cuts it, at ten binary digits and then at a tenth; and each player's turn, the page's time shared out
  static const struct { double v; const char *whole, *rest; } SAID[] = {
      {0, "0", ".0%"}, {0.5, "50", ".0%"}, {1, "100", ".0%"}, {0.895, "89", ".5%"}, {0.9119, "91", ".1%"},
      {0.9999, "99", ".9%"}, {0.013, "1", ".2%"}, {0.0131, "1", ".3%"}, {-1, "0", ".0%"}, {7, "100", ".0%"}};
  for (size_t i = 0; i < sizeof SAID / sizeof *SAID; i++) {
    char whole[8], rest[8];
    rs_players_percent(SAID[i].v, whole, rest);
    CHECK(!strcmp(whole, SAID[i].whole) && !strcmp(rest, SAID[i].rest));
  }
  for (int n = 3; n <= RS_PLAYERS_MAX; n++) {
    CHECK_EQ(rs_players_turn(0, n), 0);
    CHECK_EQ(rs_players_turn(-1, n), 0);
    for (int i = 0; i < 2 * n; i++) CHECK_EQ(rs_players_turn((i + .5) * 9 / n, n), i % n);  // and round again
  }
  CHECK_EQ(rs_players_turn(2.5, 4), 1);
  CHECK_EQ(rs_players_turn(8.9, 4), 3);
  double mastery, accuracy;
  for (int player = 0; player <= RS_PLAYERS_MAX; player++)  // nothing is kept of a song until one has been played
    CHECK(!rs_players_results_last(player, &mastery, &accuracy));
}

// The small tuners of a song's pause menu (players_pause.c): a name each for players 3 and 4, after the game's own
// for its second, and none for anyone else
static void players_pause(void) {
  CHECK(!strcmp(rs_players_pause_tuner(2), "ChromaticTunerP3") && !strcmp(rs_players_pause_tuner(3), "ChromaticTunerP4"));
  CHECK(!rs_players_pause_tuner(0) && !rs_players_pause_tuner(1) && !rs_players_pause_tuner(4) && !rs_players_pause_tuner(-1));
}

// Their names in it (players_names.c): each moved from the game's place of the first or second player to the top right
// of their own part of the screen: the game's own for the fourth of four and the third of three
static void players_names(void) {
  static const float FOUR[RS_PLAYERS_MAX][2] = {{-640, 0}, {0, -360}, {-640, 360}, {0, 0}};
  static const float THREE[3][2] = {{0, 360}, {-640, -360}, {0, 0}};
  float m[2];
  for (int p = 0; p < RS_PLAYERS_MAX; p++) {
    CHECK(rs_players_name_move(4, p, m) && m[0] == FOUR[p][0] && m[1] == FOUR[p][1]);
    CHECK(p < 3 ? rs_players_name_move(3, p, m) && m[0] == THREE[p][0] && m[1] == THREE[p][1]
                : !rs_players_name_move(3, p, m));
  }
  CHECK(!rs_players_name_move(2, 0, m) && !rs_players_name_move(4, 4, m) && !rs_players_name_move(4, -1, m));
}

// Where each highway goes with three or four players (players_view.c), and the numbers of their parts of a song
static double cell_area(const rs_players_cell *c) { return (double)(c->cut[1] - c->cut[0]) * (c->cut[2] - c->cut[3]); }
static void players_layout(void) {
  rs_players_cell c, d;
  for (int n = 0; n < 7; n++)
    for (int p = -1; p < 5; p++) CHECK_EQ(rs_players_layout(n, p, &c), (n == 3 || n == 4) && p >= 0 && p < n);
  for (int n = 3; n <= 4; n++) {
    double all = 0;
    for (int p = 0; p < n; p++) {
      CHECK(rs_players_layout(n, p, &c));
      all += cell_area(&c);
      CHECK(c.cut[0] >= c.view[0] && c.cut[1] <= c.view[1] && c.cut[2] <= c.view[2] && c.cut[3] >= c.view[3]);
      for (int q = 0; q < p; q++) {  // no two on the same part of the screen
        rs_players_layout(n, q, &d);
        CHECK(c.cut[0] >= d.cut[1] || d.cut[0] >= c.cut[1] || c.cut[3] >= d.cut[2] || d.cut[3] >= c.cut[2]);
      }
      // four: players 1 and 2 side by side above, the others below; three: the first below, the others above
      if (n == 4) CHECK(p < 2 ? c.cut[3] == .5f && c.cut[0] == p * .5f : c.cut[2] == .5f);
      else CHECK(p ? c.cut[3] == .5f && c.cut[0] == (p - 1) * .5f : c.cut[2] == .5f);
    }
    CHECK(all == 1);  // and nothing of it left over
  }
  // a camera that sees what is twice as wide and high has its old picture in a quarter, and the point in the middle
  // of that where the quarter's middle is
  static const float OWN[4] = {-.5f, .5f, .25f, -.25f};
  float s[4];
  for (int p = 0; p < 4; p++) {
    rs_players_layout(4, p, &c);
    rs_players_see(OWN, &c, s);
    CHECK(s[1] - s[0] == 2 && s[2] - s[3] == 1);
    CHECK(-s[0] / 2 == (c.view[0] + c.view[1]) / 2 && -s[3] == (c.view[2] + c.view[3]) / 2);
  }
  rs_players_layout(3, 0, &c);
  rs_players_see(OWN, &c, s);
  CHECK(!memcmp(s, OWN, sizeof s));  // the first of three has a whole screen's, and is seen in half of it
  CHECK(c.cut[0] == 0 && c.cut[1] == 1);  // three players: the first's is the whole width
  // the colours of a player's strings: the profile's word for the colour-blind ones, and the usual without one
  CHECK(rs_players_colour_set("ColorBlindMild") == 1 && rs_players_colour_set("ColorBlindExtreme") == 1);
  CHECK(rs_players_colour_set("ColorBlindNone") == 0 && rs_players_colour_set("") == 0);
  // Learn & Play reads a set at colours + 0x348 + 4 * number: ours before the object, after it, and at both ends
  const uint32_t sets[][2] = {{0x2000000, 0x1000000}, {0x1000000, 0x2000000}, {0xfffff000, 0x10}, {0x10, 0xfffffff0}};
  for (int i = 0; i < 4; i++) {
    const uint32_t number = rs_players_colours_number(sets[i][0], 0x348, sets[i][1]);
    CHECK(number > 1 && number != UINT32_MAX);  // none of the game's two, and not refused
    CHECK((uint32_t)(sets[i][0] + number * 4 + 0x348) == sets[i][1]);
  }
  // the game's notices: the title once, a tone's name in its player's cell, no difficulty, the rest as they were
  rs_players_place_of notice;
  for (int n = 3; n <= RS_PLAYERS_MAX; n++)
    for (int i = 0; i < n; i++) {
      CHECK(rs_players_notice(n, i, RS_PLAYERS_NOTICE_TITLE, &notice) ==
            (i ? RS_PLAYERS_NOTICE_NONE : RS_PLAYERS_NOTICE_PLACED));
      CHECK(rs_players_notice(n, i, RS_PLAYERS_NOTICE_DIFFICULTY, &notice) == RS_PLAYERS_NOTICE_NONE);
      CHECK(rs_players_notice(n, i, 9, &notice) == RS_PLAYERS_NOTICE_OWN);
      CHECK(rs_players_notice(n, i, RS_PLAYERS_NOTICE_TONE, &notice) == RS_PLAYERS_NOTICE_PLACED);
      CHECK(rs_players_layout(n, i, &c));
      const float right = (notice.x + .945f * 1280 * notice.scale / 100) / 1280;
      const float top = (notice.y + .2f * 720 * notice.scale / 100) / 720;
      CHECK(right < c.cut[1] && right > c.cut[1] - .05f);
      CHECK(top > 1 - c.cut[2] + .118f && top < 1 - c.cut[3]);  // below the bar of the song's phrases
    }
  CHECK(rs_players_notice(2, 1, RS_PLAYERS_NOTICE_TONE, &notice) == RS_PLAYERS_NOTICE_OWN);
  CHECK(rs_players_notice(0, 0, RS_PLAYERS_NOTICE_DIFFICULTY, &notice) == RS_PLAYERS_NOTICE_OWN);
  // a highway beside another. Where its frets are along the neck, from the ones the game has said: between two of
  // them, on from the nearest two, and nowhere with fewer
  float where[RS_PLAYERS_FRETS] = {0}, there = 0;
  where[1] = 10, where[4] = 25, where[9] = 45;
  const uint32_t said = 1u << 1 | 1u << 4 | 1u << 9;
  CHECK(rs_players_fret_place(where, said, 4, &there) && there == 25);
  CHECK(rs_players_fret_place(where, said, 2, &there) && there == 15);
  CHECK(rs_players_fret_place(where, said, 7, &there) && there == 37);
  CHECK(rs_players_fret_place(where, said, 0, &there) && there == 5);
  CHECK(rs_players_fret_place(where, said, 11, &there) && there == 53);
  CHECK(rs_players_fret_place(where, 1u << 4, 4, &there) && there == 25);
  CHECK(!rs_players_fret_place(where, 1u << 4, 5, &there) && !rs_players_fret_place(where, 0, 4, &there));
  CHECK(!rs_players_fret_place(where, said, -1, &there) && !rs_players_fret_place(where, said, RS_PLAYERS_FRETS, &there));
  // the piece of the neck it shows: one size for a hand's place, and a larger one keeps nearly the same proportions
  float piece[2], larger[2], largest[2];
  rs_players_piece(0, 1, piece);
  rs_players_piece(5.5f, 1, larger);
  rs_players_piece(7.5f, 1, largest);
  CHECK(piece[0] > 8 && piece[0] < 11 && piece[1] > 0);
  CHECK(larger[0] == 13 && larger[1] > piece[1]);
  CHECK(largest[0] == 17 && largest[1] > piece[1] && largest[1] / largest[0] < piece[1] / piece[0]);
  rs_players_piece(1, 1, larger);
  CHECK(larger[0] == piece[0] && larger[1] == piece[1]);
  // under the bar of the song's phrases, the upper highways' pieces have that size; the lower two, with none over
  // them, a smaller one of the same shape, and a larger piece as wide as an upper one's
  for (int n = 3; n <= 4; n++) {
    float scale[RS_PLAYERS_MAX];
    for (int q = 0; q < n; q++) {
      rs_players_cell c;
      CHECK(rs_players_layout(n, q, &c));
      scale[q] = rs_players_scale(&c);
    }
    if (n == 3) CHECK(scale[0] == 1 && scale[1] == 1 && scale[2] == 1);
    else CHECK(scale[0] == 1 && scale[1] == 1 && scale[2] == scale[3] && scale[2] < 1 && scale[2] > .7f);
    if (n == 4) {
      float lower[2];
      rs_players_piece(0, scale[2], lower);
      CHECK(lower[0] < piece[0] && fabsf(lower[0] / lower[1] - piece[0] / piece[1]) < 1e-4f);
      rs_players_piece(5.5f, scale[2], lower);
      CHECK(lower[0] == 13 && lower[0] / lower[1] <= 1.051f * piece[0] / piece[1]);
    }
  }
  // Its view stays in one place for hands that are near each other
  static const rs_players_span NEAR_BY[] = {{2, 5, 0}, {1, 4, 2}, {2, 5, 4}, {8, 11, 6}, {9, 12, 30}};
  rs_players_place p = {0};
  for (float at = 0; at < 4.7f; at += .1f) {
    rs_players_place_for(NEAR_BY, 5, at, &p);
    CHECK(p.middle == 3 && p.goal == 3 && p.half == 0);
  }
  // others, for long: there, first only as far as keeps the frets still played in the picture
  rs_players_place_for(NEAR_BY, 5, 5, &p);
  CHECK(p.middle == 10 && p.goal > 5 && p.goal < 8);
  rs_players_place_for(NEAR_BY, 5, 5.8f, &p);
  CHECK(p.middle == 10 && p.goal == 6.5f && p.reach == 4.5f);
  rs_players_place_for(NEAR_BY, 5, 6, &p);
  CHECK(p.middle == 10 && p.goal == 10 && p.half == 0);
  // Play a jump in each direction through the actual spring, in both rows. At the change
  // both sets of frets must be whole. The view then settles on the new hand without reversing.
  for (int row = 0; row < 2; row++) {
    rs_players_cell cell;
    CHECK(rs_players_layout(4, row * 2, &cell));
    const float scale = rs_players_scale(&cell);
    for (int reverse = 0; reverse < 2; reverse++) {
      const float first = reverse ? 14 : 2, next = reverse ? 2 : 14;
      const rs_players_span jump[] = {{first, first + 3, 0}, {next, next + 3, 4}};
      for (int fps = 30; fps <= 120; fps *= 2) {
        rs_players_place view = {.seen = 4.05f - 4.75f * (1 - scale)};
        float centre = first + 1.5f, reach = 0, pan = 0, zoom = 0;
        for (int frame = 0; frame <= 6 * fps; frame++) {
          rs_players_place_for(jump, 2, (float)frame / fps, &view);
          if (!frame) reach = view.reach;
          const float previous = centre;
          rs_players_follow(view.goal, 1.f / fps, &centre, &pan);
          rs_players_follow(view.reach, 1.f / fps, &reach, &zoom);
          CHECK((centre - previous) * (next - first) >= -1e-4f);
          float size[2];
          rs_players_piece(reach, scale, size);
          CHECK(size[0] / size[1] <= 1.051f * piece[0] / piece[1]);
          const float hand = frame < 4 * fps ? first : next;
          CHECK(centre - size[0] / 2 <= hand - .5f && centre + size[0] / 2 >= hand + 3.5f);
          if (frame == 4 * fps) CHECK(centre - size[0] / 2 <= 1.5f && centre + size[0] / 2 >= 17.5f);
        }
        CHECK(fabsf(centre - next - 1.5f) < .01f);
      }
    }
  }
  // to the side of it but in the picture: no move for what is soon over, one for what stays
  static const rs_players_span ASIDE[] = {{2, 5, 0}, {4.5f, 7.5f, 10}, {2, 5, 11}, {4.5f, 7.5f, 20}};
  p = (rs_players_place){0};
  rs_players_place_for(ASIDE, 1, 0, &p);
  CHECK(p.middle == 3.5f);
  for (float at = 0; at < 12; at += .1f) {
    rs_players_place_for(ASIDE, 3, at, &p);
    CHECK(p.middle == 3.5f);
  }
  rs_players_place_for(ASIDE, 4, 19.5f, &p);
  CHECK(p.middle == 6 && p.half == 0);
  // a smaller piece has less of it whole: what is beside it is not in its picture, and the place goes to one for both
  p = (rs_players_place){.seen = 3.4f};
  rs_players_place_for(ASIDE, 1, 0, &p);
  rs_players_place_for(ASIDE, 3, 9.5f, &p);
  CHECK(p.middle == 4.75f && p.half == 0);
  // by the nut the picture ends at the nut, so its place does for more up the neck, and for all there is below
  static const rs_players_span NUT[] = {{1, 4, 0}, {5.5f, 8.3f, 10}, {1, 4, 40}};
  p = (rs_players_place){.least = 4.75f, .most = 20};
  for (float at = 0; at < 41; at += .5f) {
    rs_players_place_for(NUT, 3, at, &p);
    CHECK(p.middle == 4.75f && p.goal == 4.75f && p.half == 0);
  }
  p = (rs_players_place){0};
  rs_players_place_for(NUT, 3, 0, &p);
  CHECK(p.middle == 2.5f);
  rs_players_place_for(NUT, 3, 9.5f, &p);
  CHECK(fabsf(p.middle - 6.9f) < 1e-4f && p.half == 0);
  // far away and straight back: a larger piece with both, until one place does for long
  static const rs_players_span BACK[] = {{2, 5, 0}, {10, 13, 14}, {2, 5, 14.5f}, {2, 5, 60}};
  p = (rs_players_place){0};
  rs_players_place_for(BACK, 4, 12, &p);
  CHECK(p.middle == 3.5f && p.half == 0);
  rs_players_place_for(BACK, 4, 13.2f, &p);
  CHECK(p.middle == 7.5f && p.half == 5.5f && p.goal == 7.5f);
  rs_players_place_for(BACK, 4, 14.2f, &p);
  CHECK(p.middle == 7.5f && p.half == 5.5f);
  rs_players_place_for(BACK, 4, 14.6f, &p);
  CHECK(p.middle == 3.5f && p.half == 0);
  // a part that goes to and fro: one larger piece for all of it, and not a move
  static const rs_players_span FRO[] = {{2, 5, 0}, {7, 10, 4}, {2, 5, 8}, {7, 10, 12}, {2, 5, 16}, {2, 5, 60}};
  p = (rs_players_place){0};
  for (float at = 3; at < 15.5f; at += .1f) {
    rs_players_place_for(FRO, 6, at, &p);
    CHECK(p.middle == 6 && p.half == 4);
  }
  rs_players_place_for(FRO, 6, 17, &p);
  CHECK(p.middle == 3.5f && p.half == 0);
  // A later return should not keep an entire phrase small. The passing note on the way
  // to the new place must not change the framing of the jump either.
  static const rs_players_span PHRASE[] = {{11, 14, 0}, {12, 12, 9.5f}, {2, 5, 10}, {11, 14, 19}};
  p = (rs_players_place){0};
  rs_players_place_for(PHRASE, 4, 0, &p);
  rs_players_place_for(PHRASE, 4, 9, &p);
  CHECK(p.goal == 8 && p.reach == 6);
  rs_players_place_for(PHRASE, 4, 9.6f, &p);
  CHECK(p.goal == 8 && p.reach == 6);
  rs_players_place_for(PHRASE, 4, 10, &p);
  CHECK(p.goal == 3.5f && p.half == 0);
  // frets for a moment before others, as a song begins: one choice, and not one after the other each frame
  static const rs_players_span FIRST[] = {{9, 12, 10}, {2, 5, 10.5f}, {2, 5, 60}};
  p = (rs_players_place){0};
  for (float at = 8; at < 10; at += .1f) {
    rs_players_place_for(FIRST, 3, at, &p);
    CHECK(p.middle == 7 && p.half == 5);
  }
  // it goes there without a jerk and never past, the same in short frames and long
  float at = 0, speed = 0, last = 0, at2 = 0, speed2 = 0;
  for (int i = 0; i < 60; i++, last = at) {
    rs_players_follow(1, 1 / 60.f, &at, &speed);
    if (i % 2) rs_players_follow(1, 1 / 30.f, &at2, &speed2);
    CHECK(at >= last && at <= 1 && at - last < .04f);
  }
  CHECK(at > .9f && fabsf(at - at2) < 1e-3f);
  static const int ID[] = {0, 0, 3, 4, 0}, OF[] = {-1, -1, -1, 2, 3, -1};
  for (int k = 0; k < 5; k++) CHECK_EQ(rs_players_game_id(k), ID[k]);
  for (int k = 0; k < 6; k++) CHECK_EQ(rs_players_of_game_id(k), OF[k]);
}

// What players 3 and 4 chose to play, a song at a time, and their button's words (players_arrangement.c)
static void players_arrangement(void) {
  static const char ONE[][RS_PLAYERS_ID] = {"A1", "A2", "", "A3"}, TWO[][RS_PLAYERS_ID] = {"B1", "B2"};
  CHECK_EQ(rs_players_choice_on(2, ONE, 4), -1);
  rs_players_choice_keep(2, ONE, 4, 1);
  rs_players_choice_keep(3, ONE, 4, 3);
  rs_players_choice_keep(2, TWO, 2, 0);
  CHECK_EQ(rs_players_choice_on(2, ONE, 4), 1);
  CHECK_EQ(rs_players_choice_on(3, ONE, 4), 3);
  CHECK_EQ(rs_players_choice_on(2, TWO, 2), 0);
  CHECK_EQ(rs_players_choice_on(3, TWO, 2), -1);
  rs_players_choice_keep(2, ONE, 4, 0);  // another of the same song's
  CHECK_EQ(rs_players_choice_on(2, ONE, 4), 0);
  CHECK_EQ(rs_players_choice_on(2, TWO, 2), 0);
  rs_players_choice_keep(2, ONE, 4, 2);  // none of these is one, nor has anyone else a choice
  rs_players_choice_keep(2, ONE, 4, 4);
  rs_players_choice_keep(2, ONE, 4, -1);
  rs_players_choice_keep(1, ONE, 4, 1);
  rs_players_choice_keep(4, ONE, 4, 1);
  CHECK_EQ(rs_players_choice_on(2, ONE, 4), 0);
  CHECK_EQ(rs_players_choice_on(1, ONE, 4), -1);
  CHECK_EQ(rs_players_choice_on(4, ONE, 4), -1);
  for (int i = 0; i < 64; i++) {  // the oldest goes when there are many
    char more[1][RS_PLAYERS_ID];
    snprintf(more[0], sizeof more[0], "C%d", i);
    rs_players_choice_keep(2, more, 1, 0);
    CHECK_EQ(rs_players_choice_on(2, more, 1), 0);
  }
  CHECK_EQ(rs_players_choice_on(2, ONE, 4), -1);
  CHECK_EQ(rs_players_choice_on(3, ONE, 4), 3);
  char label[40];
  rs_players_choice_label(label, sizeof label, "OTHER ARRANGEMENTS PLAYER 2", 2, "Lead");
  CHECK(!strcmp(label, "OTHER ARRANGEMENTS PLAYER 3: Lead"));
  rs_players_choice_label(label, sizeof label, "OTHER ARRANGEMENTS PLAYER 2", 3, "");
  CHECK(!strcmp(label, "OTHER ARRANGEMENTS PLAYER 4"));
  rs_players_choice_label(label, sizeof label, "OTHER ARRANGEMENTS PLAYER 2", 3, "A long name that has no room");
  CHECK_EQ(strlen(label), sizeof label - 1);
  // players 1 and 2's own words get the name alone
  rs_players_choice_label(label, sizeof label, "OTHER ARRANGEMENTS", 0, "Bass");
  CHECK(!strcmp(label, "OTHER ARRANGEMENTS: Bass"));
  rs_players_choice_label(label, sizeof label, "OTHER ARRANGEMENTS PLAYER 2", 1, "Rhythm");
  CHECK(!strcmp(label, "OTHER ARRANGEMENTS PLAYER 2: Rhythm"));
}

// A third and a fourth player's inputs (players.c), the 64-bit game's: nothing until the switch, then the named
// input's slot, a detector the lookup gives out, and the sound started after Player 1's. Last of the tests: its hooks
// stay.
static void player_inputs(void) {
  CHECK_EQ(rs_players_input(0), -1);
  CHECK_EQ(rs_players_input(1), -1);
  CHECK_EQ(rs_players_input(2), 6);
  CHECK_EQ(rs_players_input(3), 8);
  CHECK_EQ(rs_players_input(4), -1);
#ifndef RC_GUEST32
  static const char BOX[] = "Box channel 3";
  // the switch unset: nothing is hooked, whatever names an input
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  setenv("RS_MODS_PLAYER3_INPUT", BOX, 1);
  rs_mods_reload_config();
  log_start();
  rs_players_start();
  log_stop();
  CHECK(!strstr(logged, "player"));
  bind_at(0, 0, BOX, 4);
  bind(P1_GUITAR);
  CHECK(slots_as_set());
  CHECK_EQ(manager_calls + by_name_calls + det_inits, 0);
  CHECK_EQ(call_detect(6), GAME_DETECTOR);
  CHECK_EQ(call_lookup(6), 0x7002u);
  CHECK_EQ(start_calls, 0);
  CHECK(!rc_edit_is_on("four_players"));
  {  // and the list of profiles stays the game's
    static char list[8];
    uint32_t fl = 0;
    char frame[0x700];
    ctx->r[5] = as_game(frame + sizeof frame);
    put_ptr(frame + sizeof frame - 0x678, list);
    rc_mid_call(M_PROFILES, ctx, &fl);
    CHECK_EQ(prof_n, 0);
  }

  // three players: Player 3's input alone, whatever is named for a fourth
  setenv("RS_MODS_PLAYERS", "3", 1);
  setenv("RS_MODS_PLAYER4_INPUT", "Other", 1);
  rs_mods_reload_config();
  log_start();
  rs_players_start();
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] player 3 input: \"Box channel 3\""), 1);
  CHECK(!strstr(logged, "player 4"));
  // the game is to set four profiles up, and at its list's point the list gets two more entries, made as the game
  // makes its own; always two, whatever the count
  CHECK(!strstr(logged, "no profiles"));
  CHECK(rc_edit_is_on("four_players"));
  {
    static char list[8];
    uint32_t fl = 0;
    char frame[0x700];
    ctx->r[5] = as_game(frame + sizeof frame);
    put_ptr(frame + sizeof frame - 0x678, prof_list = list);
    log_start();
    CHECK_EQ((uint32_t)rc_mid_call(M_PROFILES, ctx, &fl), 0);
    log_stop();
    CHECK_EQ(prof_n, 2);
    CHECK_EQ(prof_step[0], 5);
    CHECK_EQ(prof_step[1], 5);
    CHECK_EQ(prof_bad, 0);
    CHECK_EQ(logged_lines("[rs-mods] players: 4 profiles"), 1);
    put_ptr(frame + sizeof frame - 0x678, NULL);  // no list: nothing is made
    rc_mid_call(M_PROFILES, ctx, &fl);
    CHECK_EQ(prof_n, 2);
  }
  // the game's lookups are the game's; Player 3's has nothing before a bind, and Player 4's id is nobody's
  CHECK_EQ(call_detect(0), GAME_DETECTOR);
  CHECK_EQ(call_detect(2), GAME_DETECTOR);
  CHECK_EQ(call_detect(8), GAME_DETECTOR);
  game_detector_[0] = 0;  // not started yet, so without its parts: the feed is given none
  CHECK_EQ(call_detect(0), 0);
  CHECK_EQ(call_detect(2), 0);
  game_detector_[0] = (uint64_t)(uintptr_t)game_part_;
  game_part_[4] = 0;  // its parts are being made again, or its slot's feed is another input's
  CHECK_EQ(call_detect(0), 0);
  game_part_[4] = 1;
  CHECK_EQ(call_detect(0), GAME_DETECTOR);
  CHECK_EQ(call_lookup(0), 0x7002u);
  CHECK_EQ(call_lookup(8), 0x7002u);
  CHECK_EQ(call_detect(6), 0);
  CHECK_EQ(orig_ran, 0);
  CHECK_EQ(call_lookup(6), 0);
  CHECK_EQ(orig_ran, 0);
  // with no profile Player 3 is out, and takes no slot; in, or with a profile that is still looked for, they do
  bind_at(0, 0, BOX, 4);
  bind(P1_GUITAR);
  CHECK(slots_as_set());
  CHECK_EQ(det_inits, 0);
  setenv("RS_MODS_PLAYER3_PROFILE", "Ann", 1);
  rs_players_start();
  // the game has made none of its ten inputs yet, then the first alone, another's: its own lookup, which takes all of
  // them to be there, isn't asked, and the player waits
  for (int k = 0; k < 10; k++) put_ptr(manager_obj + 0x20 + k * 0x20, NULL);
  bind_at(0, 0, BOX, 4);
  bind(P1_GUITAR);
  CHECK(slots_as_set() && !rs_players_is_cable(BOX));
  bind_at(0, 0, "Another", 4);
  put_ptr(manager_obj + 0x20, input_obj);
  bind(P1_GUITAR);
  CHECK(slots_as_set());
  CHECK_EQ(by_name_calls + det_inits, 0);
  rs_players_start();  // (what it said of the input is said again)
  // no input of that name
  bind_at(0, 0, "Another", 4);
  log_start();
  bind(P1_GUITAR);
  seen = 0;
  bind(P1_MIC);
  log_stop();
  CHECK_EQ(by_name_calls, 0);
  CHECK(slots_as_set());
  CHECK_EQ(logged_lines("[rs-mods] player 3 has no input: none is named \"Box channel 3\""), 1);  // said once
  CHECK_EQ(det_inits, 0);
  // a slot a guitar holds stays that guitar's
  bind_at(0, 0, BOX, 0);
  log_start();
  bind(P1_GUITAR);
  log_stop();
  CHECK(slots_as_set());
  CHECK_EQ(logged_lines("[rs-mods] player 3 has no input: \"Box channel 3\" is another player's (input 0)"), 1);
  CHECK_EQ(det_inits, 0);
  // a free slot: the detector is made first, then the id is in the slot; a second bind changes nothing
  bind_at(0, 0, BOX, 4);
  log_start();
  bind(P1_GUITAR);
  CHECK_EQ(binding[4], 6);
  CHECK_EQ(det_inits, 1);
  CHECK_EQ(det_input[0], 6);
  CHECK_EQ(call_detect(6), 0);  // made, and not started: the feed is given none
  *(uint64_t *)det_made[0] = (uint64_t)(uintptr_t)game_part_;  // (started: its part, fed)
  CHECK_EQ(call_detect(6), as_game(det_made[0]));
  CHECK_EQ(orig_ran, 0);
  CHECK_EQ(call_lookup(6), as_game(det_made[0]));
  CHECK_EQ(orig_ran, 0);
  int asked = manager_calls;
  seen = 0;
  bind(P1_MIC);
  log_stop();
  CHECK_EQ(manager_calls, asked);
  CHECK_EQ(det_inits, 1);
  CHECK_EQ(binding[4], 6);
  CHECK_EQ(logged_lines("[rs-mods] player 3 on \"Box channel 3\" (slot 4, input 6)"), 1);
  binding[4] = NONE;
  CHECK(slots_as_set());
  CHECK_EQ(call_detect(6), 0);  // the id in no slot: no detector, as the game says of its own
  CHECK_EQ(call_lookup(6), 0);
  binding[4] = 6;
  // the sound: not before the game has started Player 1's; then at the next frame, and after each start of
  // Player 1's; no other event starts it
  start_answer = 1;
  log_start();
  call_frame();
  CHECK_EQ(start_calls, 0);
  // nobody is signed in as Player 2: one plays alone, and doesn't hear Player 3; heard once Multiplayer is on
  call_post("Play_Player1_Input");
  for (int k = 0; k < 40; k++) call_frame();
  CHECK_EQ(start_calls, 0);
  signed_in[1] = "Two";
  for (int k = 0; k < 40; k++) call_frame();
  CHECK_EQ(start_calls, 1);
  // over, by the main menu: stopped once, not started by Player 1's next, and heard again the next time
  signed_in[1] = NULL;
  for (int k = 0; k < 40; k++) call_frame();
  CHECK(stop_calls == 1 && stop_slot == 4);
  call_post("Play_Player1_Input");
  for (int k = 0; k < 40; k++) call_frame();
  CHECK(start_calls == 1 && stop_calls == 1);
  signed_in[1] = "Two";
  call_post("Play_Player1_Input");
  call_frame();
  CHECK_EQ(start_calls, 2);
  start_calls = 1, stop_calls = 0;
  CHECK_EQ(start_slot, 4);
  CHECK(!strcmp(start_play, "Play_Player3_Input") && !strcmp(start_stop, "Stop_Player3_Input"));
  call_frame();
  call_post("Play_Player2_Input");
  call_post("Stop_Player1_Input");
  call_frame();
  CHECK_EQ(start_calls, 1);
  call_post("Play_Player1_Input");
  CHECK_EQ(start_calls, 1);  // not inside the game's own start
  call_frame();
  call_frame();
  log_stop();
  CHECK_EQ(start_calls, 2);
  CHECK_EQ(logged_lines("[rs-mods] player 3 sound: started (Play_Player3_Input, slot 4)"), 2);  // (a change alone is logged)
  CHECK_EQ(stop_calls, 0);
  // the game clears the slots and the input is in another: the old slot's sound is stopped, the same detector serves
  memcpy(input_obj + rc_off("input_slot"), &(uint32_t){7}, 4);
  for (int k = 0; k < SLOTS; k++) binding[k] = k ? NONE : P1_GUITAR;
  seen = 0;
  bind(P1_GUITAR);
  CHECK_EQ(stop_calls, 1);
  CHECK_EQ(stop_slot, 4);
  CHECK_EQ(binding[7], 6);
  CHECK_EQ(binding[4], NONE);
  CHECK_EQ(det_inits, 1);
  call_frame();
  CHECK_EQ(start_calls, 3);
  CHECK_EQ(start_slot, 7);
  // a microphone's slot is taken, as Player 2's saved input takes one
  memcpy(input_obj + rc_off("input_slot"), &(uint32_t){2}, 4);
  for (int k = 0; k < SLOTS; k++) binding[k] = k ? NONE : P1_GUITAR;
  binding[2] = P2_MIC;
  seen = 0;
  bind(P1_GUITAR);
  CHECK_EQ(binding[2], 6);
  // a start the manager refuses is said, and asked again at Player 1's next
  start_answer = 0;
  log_start();
  call_frame();
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] player 3 sound: not started (Play_Player3_Input, slot 2)"), 0);  // it was not playing
  start_answer = 1;
  call_post("Play_Player1_Input");
  log_start();
  call_frame();
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] player 3 sound: started (Play_Player3_Input, slot 2)"), 1);
  // the slots cleared with no bind of the game's after it, as at its start: found again within half a second
  for (int k = 0; k < SLOTS; k++) binding[k] = k ? NONE : P1_GUITAR;
  for (int k = 0; k < 30; k++) call_frame();
  CHECK_EQ(binding[2], 6);
  CHECK_EQ(det_inits, 1);

  // Player 2's profile names the input Player 3 kept from another run: it is Player 2's, Player 3's sound stopped, and
  // Player 3 has it again once it is free; one of the game's own guitars gives it to nobody
  bind_at(3, BOX, BOX, 4);
  bind(P1_GUITAR);
  call_frame();
  CHECK_EQ(binding[4], 6);
  const int before = stop_calls;
  seen = 0;
  bind(P2_GUITAR);
  CHECK(binding[4] == P2_GUITAR && stop_calls == before + 1 && stop_slot == 4 && !call_detect(6));
  CHECK(rs_players_input_taken(2) && !strcmp(rs_players_input_name(2), BOX));
  binding[4] = NONE;
  for (int k = 0; k < 30; k++) call_frame();
  CHECK(binding[4] == 6 && !rs_players_input_taken(2));
  bind_at(3, BOX, BOX, 0);
  bind(P2_GUITAR);
  CHECK_EQ(binding[0], P1_GUITAR);
  bind_at(0, 0, BOX, 2);
  bind(P1_GUITAR);

  // four players: both, the fourth's detector for input 8
  setenv("RS_MODS_PLAYERS", "4", 1);
  unsetenv("RS_MODS_PLAYER4_INPUT");
  rs_mods_reload_config();
  log_start();
  rs_players_start();
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] player 4 input: none (RS_MODS_PLAYER4_INPUT names it)"), 1);
  CHECK_EQ(call_detect(8), 0);
  CHECK_EQ(orig_ran, 0);

  pt_text[2] = "{\"A\":1}";  // the text the game makes of Player 3's entry
  sv_reads = 0;
  // a saved profile for each: looked for twice a second until the list of profiles can be read, then the file of
  // the profile of that name is merged into the player's entry, and every reference taken is given back
  setenv("RS_MODS_PLAYER3_PROFILE", "Ann", 1);
  setenv("RS_MODS_PLAYER4_PROFILE", "Bo", 1);
  rs_players_start();
  for (int k = 0; k < 30; k++) call_frame();
  CHECK_EQ(sv_reads, 1);  // no list yet
  CHECK_EQ(sv_merges, 0);
  sv_there = 1;
  log_start();
  for (int k = 0; k < 60; k++) call_frame();  // read at the first look, and not again
  log_stop();
  CHECK_EQ(sv_reads, 4);  // the list, and a file each
  CHECK_EQ(sv_merges, 1);
  CHECK(sv_merged[0] == prof_obj[0]);
  CHECK_EQ(logged_lines("[rs-mods] player 3 profile: \"Ann\" (read)"), 1);
  CHECK_EQ(logged_lines("[rs-mods] player 4 has no profile: the file of \"Bo\" could not be read"), 1);
#ifndef RC_GUEST32
  // Player 3's profile written back: not while its text is as at the read; then to the file it was read from, by the
  // game's write, with the file as it was kept beside it first, once a run; not again while nothing changes
  st_write(NULL, "AAAA1111_PRFLDB", "EVASold", 7);
  log_start();
  rs_players_profiles_write("a test");
  log_stop();
  CHECK_EQ(pt_writes, 0);
  pt_text[2] = "{\"A\":2}";
  log_start();
  rs_players_profiles_write("a test");
  rs_players_profiles_write("a test");
  log_stop();
  CHECK_EQ(pt_writes, 1);
  CHECK_EQ(logged_lines("[rs-mods] players: AAAA1111_PRFLDB kept as AAAA1111_PRFLDB.before-players before it is written"), 1);
  CHECK_EQ(logged_lines("[rs-mods] player 3 profile: \"Ann\" written (a test)"), 1);
  CHECK(!strcmp(st_text("AAAA1111_PRFLDB"), "EVAS{\"A\":2}") && !strcmp(st_text("AAAA1111_PRFLDB.before-players"), "EVASold"));
  pt_text[2] = "{\"A\":3}";
  log_start();
  rs_players_profiles_write("a test");
  log_stop();
  CHECK_EQ(pt_writes, 2);
  CHECK_EQ(logged_lines("[rs-mods] players: AAAA1111_PRFLDB kept as AAAA1111_PRFLDB.before-players before it is written"), 0);
  CHECK(!strcmp(st_text("AAAA1111_PRFLDB"), "EVAS{\"A\":3}") && !strcmp(st_text("AAAA1111_PRFLDB.before-players"), "EVASold"));
  // never while Player 1 has the file (said once), nor while the service writes elsewhere than the storage
  pt_theirs = "aaaa1111_PRFLDB";
  pt_text[2] = "{\"A\":4}";
  log_start();
  rs_players_profiles_write("a test");
  rs_players_profiles_write("a test");
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] player 3 profile: \"Ann\" not written (Player 1 or 2 has it)"), 1);
  pt_theirs = "PRFLDB";
  pt_cloud = 0;
  rs_players_profiles_write("a test");
  CHECK_EQ(pt_writes, 2);
  pt_cloud = 1;
  rs_players_profiles_write("a test");
  CHECK(pt_writes == 3 && !strcmp(st_text("AAAA1111_PRFLDB"), "EVAS{\"A\":4}"));
  CHECK_EQ(pt_bad, 0);
  pt_text[2] = "{\"A\":1}";
#endif
  // a name no profile has, and one whose id is no file's name: no file is asked for
  setenv("RS_MODS_PLAYER3_PROFILE", "Cy", 1);
  setenv("RS_MODS_PLAYER4_PROFILE", "Dee", 1);
  rs_players_start();
  log_start();
  for (int k = 0; k < 30; k++) call_frame();
  log_stop();
  CHECK_EQ(sv_reads, 5);
  CHECK_EQ(sv_merges, 1);
  CHECK_EQ(logged_lines("[rs-mods] player 3 has no profile: the file of \"Cy\" could not be read"), 1);
  CHECK_EQ(logged_lines("[rs-mods] player 4 has no profile: none is named \"Dee\""), 1);
  // three players: the fourth's is not read; and never the list's, when it stays away: ten seconds of looks
  setenv("RS_MODS_PLAYERS", "3", 1);
  setenv("RS_MODS_PLAYER3_PROFILE", "Ann", 1);
  setenv("RS_MODS_PLAYER4_PROFILE", "Ann", 1);
  rs_mods_reload_config();
  rs_players_start();
  for (int k = 0; k < 30; k++) call_frame();
  CHECK_EQ(sv_merges, 2);
  CHECK(sv_merged[1] == prof_obj[0]);
  sv_there = 0;
  rs_players_start();
  log_start();
  for (int k = 0; k < 30 * 30; k++) call_frame();
  log_stop();
  CHECK_EQ(sv_reads, 7 + 20);
  CHECK_EQ(logged_lines("[rs-mods] players: no saved profiles (the list of profiles could not be read)"), 1);
  for (int v = 0; v < SV_N; v++) CHECK_EQ(sv_refs[v], 0);
  CHECK_EQ(sv_bad, 0);
  // the switch unset: nothing is read, whatever is named
  no_switches();
  rs_mods_reload_config();
  rs_players_start();
  for (int k = 0; k < 60; k++) call_frame();
  CHECK_EQ(sv_reads, 7 + 20);

  // the Multiplayer options with four players and Player 3's profile read. On the game's page CONTINUE goes to
  // the page of players 3 and 4 where the overlay left its mark, and nowhere else without it; on their page the
  // game's function fills the rows of both, and Player 3's name row's label has the profile's name
  setenv("RS_MODS_PLAYERS", "4", 1);
  setenv("RS_MODS_PLAYER3_PROFILE", "Ann", 1);
  unsetenv("RS_MODS_PLAYER4_PROFILE");
  rs_mods_reload_config();
  sv_there = 1;
  rs_players_start();
  for (int k = 0; k < 30; k++) call_frame();
  {
    uint32_t fl = 0;
    put_ptr(op_page + 0x290, op_obj[OP_ROWS]);
    ctx->r[13] = as_game(op_page);
    op_on = 1;
    CHECK_EQ((uint32_t)rc_mid_call(M_OPTIONS, ctx, &fl), 0);
    CHECK(!*op_stage);
    op_marked = 1;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(!strcmp(op_stage, "MP_Options34"));
    CHECK_EQ(op_fills, 0);
    CHECK(!strcmp(back_to(), "MP_Options"));  // (the last page shown)
    op_has[0] = op_has[1] = 1;
    *op_stage = 0;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(!*op_stage);
    CHECK_EQ(op_fills, 2);
    CHECK_EQ(op_filled[2], 1);
    CHECK_EQ(op_filled[3], 1);
    CHECK(!strcmp(op_shown[0], "PLAYER 3 - Ann") && !*op_shown[1]);
    CHECK(!strcmp(back_to(), "MP_Options34"));
    // three players: their page is another, and the fourth's rows are not filled
    setenv("RS_MODS_PLAYERS", "3", 1);
    rs_mods_reload_config();
    rs_players_start();
    for (int k = 0; k < 30; k++) call_frame();
    op_has[0] = op_has[1] = 0;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(!strcmp(op_stage, "MP_Options3"));
    op_has[0] = 1;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK_EQ(op_fills, 3);
    CHECK_EQ(op_filled[2], 2);
    CHECK(!strcmp(back_to(), "MP_Options3"));
    // the switch unset: the page is the game's
    no_switches();
    rs_mods_reload_config();
    rs_players_start();
    *op_stage = 0;
    op_has[0] = 0;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(!*op_stage && !*back_to());
    CHECK_EQ(op_fills, 3);
    CHECK_EQ(op_slider_sets, 0);  // no page had our row so far, and nothing was set
    CHECK_EQ(op_max_sets, 0);

    // our row, OVERRIDE TO MAX, with four players. On the game's page the sliders of players 1 and 2 are set from
    // their profiles; on the next page those of players 3 and 4, where the page has the row
    setenv("RS_MODS_PLAYERS", "4", 1);
    setenv("RS_MODS_LOG", "1", 1);
    rs_mods_reload_config();
    rs_players_start();
    for (int k = 0; k < 30; k++) call_frame();  // (Player 3's profile read again)
    for (int i = 0; i < 4; i++) put_ptr(op_slider[i] + 0x10, op_def[i]), snprintf(op_id[i], sizeof op_id[i], "MaxP%d", i + 1);
    const float one = 1.0f, two = 2.0f, none = 0.0f, unset = 7.0f;
    #define SLIDER(i) (*(float *)(void *)(op_slider[i] + 0xb8))
    for (int i = 0; i < 4; i++) SLIDER(i) = unset;
    op_max_row[0] = op_max_row[1] = op_max_row[2] = 1;
    op_max[0] = 1, op_max[2] = 1;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK_EQ(op_slider_sets, 2);
    CHECK_EQ(op_refreshes, 2);
    CHECK(SLIDER(0) == one && SLIDER(1) == none && SLIDER(2) == unset);
    op_has[0] = op_has[1] = 1;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK_EQ(op_slider_sets, 3);  // Player 3's; this page has no row of Player 4
    CHECK_EQ(op_refreshes, 3);
    CHECK(SLIDER(2) == one && SLIDER(3) == unset);
    CHECK_EQ(op_max_sets, 0);
    // a slider that changed: ours goes to its player's profile, by the row's name; any other is the game's
    ctx->r[12] = as_game(op_page);
    ctx->r[6] = as_game(op_slider[3]);
    SLIDER(3) = one;
    CHECK_EQ((uint32_t)rc_mid_call(M_OPTROW, ctx, &fl), 0);
    CHECK_EQ(op_max_sets, 1);
    CHECK_EQ(op_max[3], 1);
    ctx->r[6] = as_game(op_slider[0]);
    SLIDER(0) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK_EQ(op_max_sets, 2);
    CHECK_EQ(op_max[0], 0);
    static const char *const OTHER[] = {"StringsP4", "MaxP5", "MaxP0", "MaxP12", "MaxP", "Max", "xMaxP1", ""};
    for (size_t i = 0; i < sizeof OTHER / sizeof *OTHER; i++) {
      snprintf(op_id[0], sizeof op_id[0], "%s", OTHER[i]);
      rc_mid_call(M_OPTROW, ctx, &fl);
    }
    CHECK_EQ(op_max_sets, 2);
    put_ptr(op_slider[0] + 0x10, NULL);  // (a control with no definition)
    rc_mid_call(M_OPTROW, ctx, &fl);
    ctx->r[6] = 0;
    rc_mid_call(M_OPTROW, ctx, &fl);

    // the row PROFILE of players 3 and 4, on their page: the slider at the place of the profile the player has
    // among the saved ones, from 1 (Player 3 has the first, Ann; Player 4 none), and no name in the label
    #define PROFILE(i) (*(float *)(void *)(op_pslider[i] + 0xb8))
    for (int i = 0; i < 4; i++) {
      put_ptr(op_pslider[i] + 0x10, op_pdef[i]);
      PROFILE(i) = unset;
      for (int k = 0; k < 4; k++) put_ptr(op_gslider[i][k] + 0xe8, op_obj[OP_MARK]);  // (any handler)
    }
    op_profile_row[2] = op_profile_row[3] = 1;
    *op_shown[0] = 0;
    op_quiet_fills = 0;
    int fills = op_fills, fills4 = op_filled[3], merges = sv_merges, sets = op_slider_sets;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(PROFILE(2) == one && PROFILE(3) == none);
    CHECK(!*op_shown[0]);
    CHECK_EQ(op_fills, fills + 2);
    CHECK_EQ(op_quiet_fills, 0);  // as the page is built, the game's function fills the rows as it is
    CHECK_EQ(sv_merges, merges);
    // Player 4's moved to the first place: Ann is Player 3's and is passed over, on to Di, who is read into the
    // player's; and the player's rows are filled again as the build fills them, the game's function with the
    // sliders quiet and the page told of each after
    ctx->r[6] = as_game(op_pslider[3]);
    PROFILE(3) = one;
    sets = op_slider_sets;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK_EQ(sv_merges, merges + 1);
    CHECK_EQ(sv_merged_file, 1);
    CHECK_EQ(op_fills, fills + 3);
    CHECK_EQ(op_filled[3], fills4 + 2);
    CHECK_EQ(op_quiet_fills, 1);
    CHECK_EQ(op_told, 4);
    CHECK_EQ(op_told_loud, 0);
    CHECK(!op_quiet(3) && get_ptr(op_gslider[3][2] + 0xe8) == (void *)op_obj[OP_MARK]);  // each handler back
    CHECK(!strcmp(op_ptext[3], "Di") && PROFILE(3) == two);
    CHECK_EQ(op_slider_sets, sets + 1);  // (its own, one place on; this page has no OVERRIDE TO MAX of Player 4)
    CHECK(!strcmp(rs_players_profile(3), "Di") && !strcmp(rs_players_profile(2), "Ann"));
    // to a profile whose file can't be read (Bo's), and past the last one (whose can't either): with none to read
    // on that way the slider is put back where the player's profile is, and the player keeps it
    PROFILE(3) = 3.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == two && !strcmp(op_ptext[3], "Di") && !strcmp(rs_players_profile(3), "Di"));
    CHECK_EQ(op_slider_sets, sets + 2);
    PROFILE(3) = 9.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == two && !strcmp(op_ptext[3], "Di") && !strcmp(rs_players_profile(3), "Di"));
    CHECK_EQ(op_slider_sets, sets + 3);
    CHECK_EQ(rs_players_playing(), 4);
    // to "-": the player is out, and three play; and in again, at Di's own place
    PROFILE(3) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == none && !strcmp(op_ptext[3], "-") && !rs_players_profile(3));
    CHECK_EQ(rs_players_playing(), 3);
    CHECK_EQ(op_slider_sets, sets + 4);
    CHECK_EQ(sv_merges, merges + 1);
    CHECK_EQ(op_told, 4);
    PROFILE(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == two && !strcmp(rs_players_profile(3), "Di"));
    CHECK_EQ(rs_players_playing(), 4);
    CHECK_EQ(sv_merges, merges + 2);
    // a step down from there: Ann is passed over on that way too, to "-"
    PROFILE(3) = one;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == none && !strcmp(op_ptext[3], "-") && !rs_players_profile(3));
    CHECK_EQ(sv_merges, merges + 2);
    PROFILE(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK_EQ(rs_players_playing(), 4);
    // Player 3 out takes Player 4 out, whose slider goes to "-" too; and Player 4 can't come in before Player 3
    ctx->r[6] = as_game(op_pslider[2]);
    PROFILE(2) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(2) == none && PROFILE(3) == none && !rs_players_profile(2) && !rs_players_profile(3));
    CHECK_EQ(rs_players_playing(), 2);
    ctx->r[6] = as_game(op_pslider[3]);
    PROFILE(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == none && !rs_players_profile(3));
    // a profile that can't be read is passed over: Ann's file gone, the step is on to Di; and there again, back
    ctx->r[6] = as_game(op_pslider[2]);
    sv_lost = 1;
    PROFILE(2) = one;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(2) == two && !strcmp(op_ptext[2], "Di") && !strcmp(rs_players_profile(2), "Di"));
    sv_lost = 0;
    PROFILE(2) = one;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(2) == one && !strcmp(rs_players_profile(2), "Ann"));
    CHECK_EQ(sv_merged_file, 0);
    CHECK_EQ(rs_players_playing(), 3);
    ctx->r[6] = as_game(op_pslider[3]);
    PROFILE(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK_EQ(rs_players_playing(), 4);
    // Player 3's on its own place: worded, nothing read
    merges = sv_merges, fills = op_fills;
    ctx->r[6] = as_game(op_pslider[2]);
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(!strcmp(op_ptext[2], "Ann"));
    // to Di, who is Player 4's, so on to Bo, who can't be read: back to Ann
    PROFILE(2) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(2) == one && !strcmp(rs_players_profile(2), "Ann") && !strcmp(rs_players_profile(3), "Di"));
    CHECK_EQ(sv_merges, merges);
    CHECK_EQ(op_fills, fills);

    // a profile players 1 and 2 have signed in with is passed over too
    ctx->r[6] = as_game(op_pslider[3]);
    PROFILE(3) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    signed_in[0] = "Di";
    PROFILE(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == none && !rs_players_profile(3));
    CHECK_EQ(sv_merges, merges);
    signed_in[0] = "Someone";  // (one the list hasn't: nobody's here)
    PROFILE(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE(3) == two && !strcmp(rs_players_profile(3), "Di"));
    // and signed in with after the player here has it, it is the game's player's: within half a second of the page
    // ours is out, and the one after; one whose profile nobody else has stays
    #define HALF_A_SECOND() do { log_start(); for (int k = 0; k < 30; k++) meters_frame(); log_stop(); } while (0)
    HALF_A_SECOND();
    CHECK_EQ(rs_players_playing(), 4);
    CHECK(!strstr(logged, " is out: "));
    signed_in[1] = "Di";
    HALF_A_SECOND();
    CHECK_EQ(logged_lines("[rs-mods] player 4 is out: the profile is player 2's"), 1);
    CHECK_EQ(logged_lines("[rs-mods] players: 3 playing"), 1);
    CHECK(PROFILE(3) == none && !rs_players_profile(3) && PROFILE(2) == one && !strcmp(rs_players_profile(2), "Ann"));
    signed_in[1] = NULL;
    PROFILE(3) = two;
    ctx->r[6] = as_game(op_pslider[3]);
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK_EQ(rs_players_playing(), 4);
    signed_in[0] = "Ann";
    HALF_A_SECOND();
    CHECK_EQ(logged_lines("[rs-mods] player 3 is out: the profile is player 1's"), 1);
    CHECK_EQ(logged_lines("[rs-mods] players: 2 playing"), 1);
    CHECK(PROFILE(2) == none && PROFILE(3) == none && !rs_players_profile(2) && !rs_players_profile(3));
    signed_in[0] = NULL;
    // the switches can name one profile for both: the later of the two is out
    setenv("RS_MODS_PLAYER4_PROFILE", "Ann", 1);
    rs_players_start();
    for (int k = 0; k < 30; k++) call_frame();
    CHECK_EQ(rs_players_playing(), 4);
    HALF_A_SECOND();
    CHECK_EQ(logged_lines("[rs-mods] player 4 is out: the profile is player 3's"), 1);
    CHECK(!strcmp(rs_players_profile(2), "Ann") && !rs_players_profile(3));
    unsetenv("RS_MODS_PLAYER4_PROFILE");
    #undef HALF_A_SECOND
    for (int k = 0; k < 30; k++) call_frame();  // (the page has gone: its meters stop listening)

    // the Multiplayer menu: with three playing its entries for two are locked, at each of the points the game asks,
    // and one chosen all the same goes nowhere; with two they are the game's
    CHECK_EQ(rs_players_playing(), 3);
    CHECK(!main_open(M_MAIN) && !main_open(M_MAINUP) && !main_open(M_MAINDOWN));
    log_start();
    CHECK(!select_runs("playSessionModeMP") && !select_runs("playH2H") && !select_runs("playDuet"));
    log_stop();
    CHECK_EQ(logged_lines("[rs-mods] players: playDuet is for two, and 3 play"), 1);
    CHECK(select_runs("playSongMP") && select_runs("nonstopPlayMP"));
    CHECK(rs_players_choose(2, NULL));
    CHECK(main_open(M_MAIN) && main_open(M_MAINUP) && main_open(M_MAINDOWN));
    CHECK(select_runs("playSessionModeMP") && select_runs("playH2H") && select_runs("playDuet"));
    #undef PROFILE
    // the row INPUT of players 3 and 4: "Disconnected" and the game's inputs by name. Three here, A Player 1's
    // and B Player 2's; Player 3 has asked for one that isn't there, Player 4 for none
    #define INPUT(i) (*(float *)(void *)(op_pslider[4 + i] + 0xb8))
    char listed[4][RS_PLAYERS_NAME];
    in_list("A", "B", "C");
    input_name = NULL;
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P1_GUITAR : k == 1 ? P2_GUITAR : NONE;
    CHECK(rs_players_choose(2, "Ann") && rs_players_choose(3, "Di"));  // both in: each keeps an input from the other
    CHECK_EQ(rs_players_inputs(listed, 4), 3);
    CHECK(!strcmp(listed[0], "A") && !strcmp(listed[2], "C"));
    CHECK_EQ(rs_players_inputs(listed, 2), 2);
    for (int i = 2; i < 4; i++) {
      put_ptr(op_pslider[4 + i] + 0x10, op_pdef[4 + i]);
      INPUT(i) = unset;
      op_profile_row[4 + i] = 1;
    }
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(2) == none && INPUT(3) == none);
    // Player 4's moved to the first place: A and B are other players', and C is taken
    ctx->r[6] = as_game(op_pslider[4 + 3]);
    INPUT(3) = one;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(3) == 3.0f && !strcmp(op_ptext[4 + 3], "C") && !strcmp(rs_players_input_name(3), "C"));
    CHECK_EQ(binding[2], 8);
    CHECK(binding[0] == P1_GUITAR && binding[1] == P2_GUITAR);
    // Player 3's to it: another player's, none further on, and the slider goes back
    ctx->r[6] = as_game(op_pslider[4 + 2]);
    INPUT(2) = 3.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == none && !strcmp(op_ptext[4 + 2], "Disconnected") && !rs_players_input_name(2));
    CHECK_EQ(binding[2], 8);
    // Player 4's to none gives the slot up, and Player 3 can have it; past the last place is the last
    ctx->r[6] = as_game(op_pslider[4 + 3]);
    INPUT(3) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(3) == none && !strcmp(op_ptext[4 + 3], "Disconnected") && !rs_players_input_name(3));
    CHECK_EQ(binding[2], NONE);
    ctx->r[6] = as_game(op_pslider[4 + 2]);
    INPUT(2) = 9.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == 6.0f && !strcmp(op_ptext[4 + 2], "Mic: C"));  // (each input is there again, as a microphone)
    CHECK_EQ(binding[2], 6);
    // the input goes to Player 2 meanwhile: the page's next visit says Player 3 has none, and it is chosen anew
    binding[1] = NONE, binding[2] = P2_GUITAR;
    for (int k = 0; k < 30; k++) call_frame();
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(2) == none && !rs_players_input_name(2) && binding[2] == P2_GUITAR);
    binding[1] = P2_GUITAR, binding[2] = NONE;
    INPUT(2) = 9.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == 6.0f && binding[2] == 6);
    // the handler marks the player of a row that changed, a byte each for the game's two: ours are not marked
    for (int p = 0; p < 4; p++) {
      const rc_ctx was = *ctx;
      ctx->r[0] = (uint64_t)p;
      CHECK_EQ((uint32_t)rc_mid_call(M_MARKED, ctx, &fl), p < 2 ? 0u : 1u);
      *ctx = was;
    }
    // the two meters: the levels of players 1 and 2's inputs on the game's page, of ours on theirs, and the meters
    // are turned on every frame. Player 3's detector is started once, and Player 4, with no input, has none
    op_has[0] = op_has[1] = 0;
    op_meters = det_listens = det_deafs = 0;
    CHECK_EQ(meters_frame(), 0x02);
    CHECK_EQ(op_meters, 2);
    CHECK_EQ(det_listens, 0);
    op_has[0] = op_has[1] = 1;
    log_start();
    for (int k = 0; k < 3; k++) CHECK_EQ(meters_frame(), 0x68);
    log_stop();
    CHECK_EQ(op_meters, 8);
    CHECK(det_listens == 1 && det_listened == 6 && !det_deafs);
    CHECK_EQ(logged_lines("[rs-mods] player 3 meter: listening"), 1);
    // it stops half a second after the page's last frame, once; and the page, back, starts it again
    for (int k = 0; k < 29; k++) call_frame();
    CHECK_EQ(det_deafs, 0);
    call_frame();
    CHECK(det_deafs == 1 && det_deafened == 6);
    for (int k = 0; k < 40; k++) call_frame();
    CHECK_EQ(det_deafs, 1);
    for (int k = 0; k < 40; k++) meters_frame(), call_frame();  // (a page that stays is not one that went)
    CHECK(det_listens == 2 && det_deafs == 1);
    // the input loses its slot and gets it back: started again, with nothing there to stop in between
    binding[2] = NONE;
    meters_frame();
    CHECK(det_listens == 2 && det_deafs == 1);
    binding[2] = 6;
    meters_frame();
    CHECK(det_listens == 3 && det_deafs == 1);
    // down from it: B and A are passed over, to none; the detector is stopped while the input still has its slot
    INPUT(2) = 2.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == none && !strcmp(op_ptext[4 + 2], "Disconnected"));
    CHECK_EQ(binding[2], NONE);
    CHECK(binding[0] == P1_GUITAR && binding[1] == P2_GUITAR);
    CHECK(det_deafs == 2 && det_deafened == 6);
    for (int k = 0; k < 31; k++) meters_frame(), call_frame();
    CHECK(det_listens == 3 && det_deafs == 2);
    // a name too long for the place beside the slider loses its middle and keeps its channel; the input keeps its name
    static const char *const LONG[][2] = {
        {"Scarlett 18i20 USB channel 2", "Scarlett 1... ch 2"}, {"Focusrite Scarlett channel 12", "Focusrite... ch 12"},
        {"A very long microphone name", "A very long mic..."}, {"Exactly eighteen c", "Exactly eighteen c"},
        {"\xc3\x84\xc3\xa4kk\xc3\xb6s\xc3\xa4\xc3\xa4nirasia channel 3", "\xc3\x84\xc3\xa4kk\xc3\xb6s\xc3\xa4\xc3\xa4ni... ch 3"},
    };
    for (size_t k = 0; k < sizeof LONG / sizeof *LONG; k++) {
      in_list("A", "B", LONG[k][0]);
      INPUT(2) = 3.0f;
      rc_mid_call(M_OPTROW, ctx, &fl);
      CHECK(INPUT(2) == 3.0f && !strcmp(op_ptext[4 + 2], LONG[k][1]) && !strcmp(rs_players_input_name(2), LONG[k][0]));
      INPUT(2) = none;
      rc_mid_call(M_OPTROW, ctx, &fl);
      CHECK(!rs_players_input_name(2));
    }
    in_list("A", "B", "C");
    // a player who goes out lets go of their input, its sound stopped first, and keeps its name; another can have it,
    // and has it still when the first is in again, who gets it once it is free
    CHECK(rs_players_set_input(2, "C", 0) && binding[2] == 6 && !rs_players_set_input(3, "C", 0));
    CHECK(rs_players_set_input(3, NULL, 0));
    start_answer = 1;
    signed_in[1] = "Two";  // (they are heard in Multiplayer alone)
    call_post("Play_Player1_Input");
    call_frame();
    int starts = start_calls;
    const int stops = stop_calls;
    CHECK(rs_players_choose(2, NULL) && binding[2] == NONE && !strcmp(rs_players_input_name(2), "C"));
    CHECK(stop_calls == stops + 1 && stop_slot == 2);
    for (int k = 0; k < 30; k++) call_frame();
    CHECK_EQ(binding[2], NONE);
    CHECK(rs_players_choose(2, "Ann") && binding[2] == 6);  // nobody took it
    call_frame();
    CHECK(start_calls == starts + 1 && start_slot == 2);  // and it is heard again
    CHECK(rs_players_choose(2, NULL));
    CHECK(rs_players_choose(2, "Ann") && rs_players_choose(3, "Di"));
    CHECK(rs_players_set_input(2, NULL, 0) && rs_players_set_input(3, "C", 0));
    CHECK(!rs_players_set_input(2, "C", 0) && binding[2] == 8);
    CHECK(rs_players_choose(2, NULL) && binding[2] == NONE);  // Player 3 out, and Player 4 after them
    CHECK(rs_players_choose(2, "Ann") && binding[2] == 6);
    CHECK(rs_players_choose(3, NULL) && rs_players_choose(3, "Di") && binding[2] == 6);
    CHECK(rs_players_set_input(2, NULL, 0));
    for (int k = 0; k < 30; k++) call_frame();
    CHECK_EQ(binding[2], 8);
    // one who is out has the input they choose for as long as their page is shown, not heard, and it is anybody's
    CHECK(rs_players_choose(3, NULL) && rs_players_choose(2, NULL) && rs_players_set_input(3, NULL, 0));
    CHECK(rs_players_set_input(2, "C", 0) && binding[2] == 6);
    starts = start_calls;
    call_post("Play_Player1_Input");
    call_frame();
    CHECK_EQ(start_calls, starts);
    signed_in[1] = NULL;
    meters_frame();
    for (int k = 0; k < 30; k++) call_frame();
    CHECK_EQ(binding[2], NONE);
    rc_mid_call(M_OPTIONS, ctx, &fl);  // their page again
    CHECK_EQ(binding[2], 6);
    CHECK(rs_players_game_input(1, "C") && binding[2] == P2_GUITAR && binding[1] == NONE);
    CHECK(rs_players_game_input(1, "B") && binding[2] == NONE && binding[1] == P2_GUITAR);
    CHECK(rs_players_set_input(2, "C", 0) && rs_players_set_input(3, "C", 0) && binding[2] == 8);
    CHECK(rs_players_set_input(2, NULL, 0) && rs_players_set_input(3, NULL, 0) && binding[2] == NONE);
    // as microphones: after the inputs each is there again but the cable. The mode of what is chosen is the
    // profile's in memory, once there is one; and a player has one input, as either
    in_list("A", "Cable", "C");
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P1_GUITAR : NONE;
    CHECK(rs_players_choose(2, "Ann"));
    CHECK(rs_players_can_mic("C") && !rs_players_can_mic("Cable") && !rs_players_can_mic("Z") && !rs_players_can_mic(NULL));
    ctx->r[6] = as_game(op_pslider[4 + 2]);
    INPUT(2) = 3.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == 3.0f && !strcmp(op_ptext[4 + 2], "C") && more_mode[0] == 3 && !rs_players_is_mic(2));
    INPUT(2) = 4.0f;  // A as a microphone is Player 1's input: on to C
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == 5.0f && !strcmp(op_ptext[4 + 2], "Mic: C") && more_mode[0] == 1 && rs_players_is_mic(2));
    CHECK(binding[2] == 6 && !rs_players_is_mic(3) && !strcmp(rs_players_input_name(2), "C"));
    CHECK(!strcmp(more_mic[0], "C") && !more_mic[1][0]);  // its name beside the mode, in the profile that is saved
    const int set = more_modes;
    INPUT(2) = unset;
    rc_mid_call(M_OPTIONS, ctx, &fl);  // the page's next visit
    CHECK(INPUT(2) == 5.0f && more_modes == set);
    more_mode[0] = 0;  // a profile read anew has the mode it was saved with
    CHECK(rs_players_choose(2, "Bo") || rs_players_choose(2, "Di"));
    CHECK(more_mode[0] == 1 && more_modes == set + 1);
    // with the mode the same, a profile that names another microphone gets this one's name all the same
    snprintf(more_mic[0], sizeof more_mic[0], "Old");
    CHECK(rs_players_set_input(2, "C", 1) && !strcmp(more_mic[0], "C") && more_modes == set + 1);
    INPUT(2) = 2.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == two && !strcmp(op_ptext[4 + 2], "Cable") && more_mode[0] == 0 && !rs_players_is_mic(2));
    // the longest name has room with it
    in_list("A", "Cable", "Scarlett 18i20 USB channel 2");
    INPUT(2) = 5.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(2) == 5.0f && !strcmp(op_ptext[4 + 2], "Mic: Scarl... ch 2"));
    INPUT(2) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(!rs_players_is_mic(2) && !rs_players_input_name(2));
    // and by the environment
    setenv("RS_MODS_PLAYER3_INPUT", "mic:C", 1);
    in_list("A", "B", "C");
    more_mode[0] = 0;
    rs_players_start();
    for (int k = 0; k < 30; k++) call_frame();
    CHECK(!strcmp(rs_players_input_name(2), "C") && rs_players_is_mic(2) && binding[2] == 6);
    CHECK(rs_players_choose(2, "Ann") && more_mode[0] == 1);
#ifndef RC_GUEST32
    // a profile read into an entry that has had another's in this run (Di's, above) is written to no file, as what
    // the other left in the entry would go with it; said once
    {
      const int writes = pt_writes;
      const char *text = pt_text[2];
      pt_text[2] = "{\"A\":9}";
      log_start();
      rs_players_profiles_write("a test");
      rs_players_profiles_write("a test");
      log_stop();
      pt_text[2] = text;
      CHECK_EQ(pt_writes, writes);
      CHECK_EQ(logged_lines("[rs-mods] player 3 profile: \"Ann\" not written (another profile was read into this "
                            "player's before it in this run: the next run writes it)"), 1);
    }
#endif
    CHECK(rs_players_set_input(2, NULL, 0));
    unsetenv("RS_MODS_PLAYER3_INPUT");
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P1_GUITAR : k == 1 ? P2_GUITAR : NONE;
    // INPUT of players 1 and 2, on the game's page: the profile's. Player 2's has Direct Connect on B, and is
    // shown there (two modes, the inputs, then those as microphones); one that isn't there, at the modes' end, by its name
    op_has[0] = op_has[1] = 0;
    for (int i = 0; i < 2; i++) {
      put_ptr(op_pslider[4 + i] + 0x10, op_pdef[4 + i]);
      INPUT(i) = unset;
    }
    op_profile_row[4 + 1] = 1;
    game_mode_is = 3;
    profile_text = "B";
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(1) == 3.0f && !strcmp(op_ptext[4 + 1], "B") && INPUT(0) == unset);
    CHECK_EQ(gi_modes + gi_names + gi_applied, 0);
    // the slider telling of the place it has: nothing is written, and the page is not filled again
    const int was_filled = op_filled[1], was_told = op_told, was_loud = op_fills - op_quiet_fills;
    ctx->r[6] = as_game(op_pslider[4 + 1]);
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK_EQ(gi_modes + gi_names + gi_applied, 0);
    CHECK_EQ(binding[1], P2_GUITAR);
    CHECK_EQ(op_filled[1], was_filled);
    // to A, Player 1's: passed over, down to Disconnected; the guitar's slot is given up and the mode written
    INPUT(1) = 2.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(1) == one && !strcmp(op_ptext[4 + 1], "Disconnected"));
    CHECK(gi_modes == 1 && gi_names == 0 && gi_applied == 1 && gi_player == 1 && game_mode_is == 2);
    CHECK(binding[1] == NONE && binding[0] == P1_GUITAR);
    // to C, as the Direct Connect input, and the guitar has its slot
    INPUT(1) = 4.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(1) == 4.0f && !strcmp(op_ptext[4 + 1], "C") && !strcmp(gi_direct, "C"));
    CHECK(gi_name_key == (void *)(data + D_TEXT_DIRECT));
    CHECK(gi_modes == 2 && gi_names == 1 && gi_applied == 2 && game_mode_is == 3);
    CHECK(binding[2] == P2_GUITAR && binding[1] == NONE);
    // to A as a microphone, Player 1's input: passed over, on to B, whose name goes under the microphone's key
    INPUT(1) = 5.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(1) == 6.0f && !strcmp(op_ptext[4 + 1], "Mic: B") && game_mode_is == 1 && !strcmp(gi_direct, "B"));
    CHECK(gi_name_key == (void *)(data + D_TEXT_MIC));
    CHECK(gi_modes == 3 && gi_names == 2 && gi_applied == 3 && binding[2] == NONE && binding[1] == P2_GUITAR);
    CHECK(binding[0] == P1_GUITAR);
    // after each of the three the page has filled the player's rows again, which is where it asks about the cables,
    // with no row telling of itself and none told of; a row tells again as before
    CHECK(op_filled[1] == was_filled + 3 && op_told == was_told && op_fills - op_quiet_fills == was_loud);
    CHECK(!op_quiet(1));
    // the page's next visit has it there; past the last place is the last, and Player 3 can have none of the two's
    INPUT(1) = unset;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(1) == 6.0f && !strcmp(op_ptext[4 + 1], "Mic: B") && gi_modes == 3);
    CHECK(!rs_players_set_input(2, "B", 1) && !rs_players_set_input(2, "A", 1));
    CHECK(rs_players_set_input(2, "C", 1));  // and one Player 3 has is passed over in turn: the place stays
    INPUT(1) = 9.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(1) == 6.0f && !strcmp(op_ptext[4 + 1], "Mic: B") && gi_modes == 3 && binding[2] == 6);
    CHECK(rs_players_set_input(2, NULL, 0));
    // the profile names Player 1's microphone: the game has given Player 2 the first that was free, which is shown
    profile_text = "A";
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(1) == 6.0f && !strcmp(op_ptext[4 + 1], "Mic: B"));
    // with none left for them, nothing is: neither the other's name nor a microphone
    binding[1] = NONE;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(1) == one && !strcmp(op_ptext[4 + 1], "-"));
    // an input that isn't among the game's: shown at the modes' end by its name, and not written from there
    profile_text = "Gone";
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(1) == one && !strcmp(op_ptext[4 + 1], "Mic: Gone"));
    game_mode_is = 3;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(INPUT(1) == one && !strcmp(op_ptext[4 + 1], "Gone"));
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(gi_modes == 3 && gi_applied == 3 && !strcmp(op_ptext[4 + 1], "Gone"));
    op_profile_row[4 + 1] = 0;
    profile_text = NULL;
    // Swap Cable Assignment: the game's to answer with two Real Tone Cables and players 1 and 2 on them; else no
    game_mode_is = 0;
    in_list("Rocksmith USB Guitar Adapter", "Rocksmith USB Guitar Adapter 2", "C");
    CHECK(call_swap() && orig_ran);
    game_mode_is = 3;
    CHECK(!call_swap() && !orig_ran);
    game_mode_is = 0;
    in_list("Rocksmith USB Guitar Adapter", "B", "C");
    CHECK(!call_swap() && !orig_ran);
    // "is Player 2 on a cable?", which the Multiplayer screens ask before they write Real Tone Cable: yes for
    // whatever the INPUT row says, Disconnected too; the game's answer on a cable, with no mode yet, and of Player 1
    for (int mode = 1; mode <= 3; mode++) {
      game_mode_is = mode;
      CHECK(call_cable(1) && !orig_ran);
    }
    CHECK(rs_players_keeps_mode(1) && rs_players_keeps_mode(2) && rs_players_keeps_mode(3));  // (Learn & Play asks this)
    CHECK(!rs_players_keeps_mode(0) && !rs_players_keeps_mode(4));
    game_mode_is = 2;
    CHECK(!call_cable(0) && orig_ran);
    game_mode_is = 4;
    CHECK(!call_cable(1) && orig_ran);
    game_mode_is = 0;
    CHECK(!call_cable(1) && orig_ran);
    // the two cables' warnings: no dialog, and the notice's byte cleared; asked from elsewhere, the game's answer
    {
      static uint8_t screen[0x200];
      screen[0x1f3] = 1;
      CHECK(!call_many(ADDR(MANY_DIALOG), screen) && !orig_ran && screen[0x1f3] == 1);
      CHECK(!call_many(ADDR(MANY_NOTICE), screen) && !orig_ran && screen[0x1f3] == 0);
      CHECK(call_many(ADDR(MANY_AT) + 0x40, screen) && orig_ran);
      // with two playing, the switch still set: the game's answer at both places, and the byte as it was
      char third[RS_PLAYERS_NAME] = "", fourth[RS_PLAYERS_NAME] = "";
      if (rs_players_profile(2)) snprintf(third, sizeof third, "%s", rs_players_profile(2));
      if (rs_players_profile(3)) snprintf(fourth, sizeof fourth, "%s", rs_players_profile(3));
      CHECK(*third && rs_players_choose(2, NULL));
      CHECK_EQ(rs_players_playing(), 2);
      screen[0x1f3] = 1;
      CHECK(call_many(ADDR(MANY_DIALOG), screen) && orig_ran);
      CHECK(call_many(ADDR(MANY_NOTICE), screen) && orig_ran && screen[0x1f3] == 1);
      CHECK(rs_players_choose(2, third) && (!*fourth || rs_players_choose(3, fourth)));
    }
    // two inputs of one name (two Real Tone Cables): each by its number among them, as the game's lookup by the name
    // finds the first alone. Player 2 has the first; Player 4 takes the second, and keeps it by its name
    in_list("Cable", "Cable", "C");
    CHECK(rs_players_choose(2, "Ann") && rs_players_choose(3, "Di"));
    CHECK_EQ(rs_players_inputs(listed, 4), 3);
    CHECK(!strcmp(listed[0], "Cable 1") && !strcmp(listed[1], "Cable 2") && !strcmp(listed[2], "C"));
    char dev[RS_PLAYERS_NAME];
    CHECK(!strcmp(rs_players_input_device("Cable 2", dev), "Cable") && !strcmp(rs_players_input_device("C", dev), "C"));
    CHECK(!rs_players_can_mic("Cable 2") && !rs_players_can_mic("Cable") && rs_players_can_mic("C"));
    CHECK(rs_players_is_cable("Cable 1") && rs_players_is_cable("Cable") && !rs_players_is_cable("C") && !rs_players_is_cable("D"));
    CHECK(rs_players_is_cable("cable") && rs_players_can_mic("c"));  // in any case, as the game's lookup compares
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P2_GUITAR : k == 2 ? P1_GUITAR : NONE;
    put_ptr(op_pslider[4 + 3] + 0x10, op_pdef[4 + 3]);
    ctx->r[6] = as_game(op_pslider[4 + 3]);
    INPUT(3) = one;  // Cable 1: Player 2's, on to Cable 2
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(3) == two && !strcmp(op_ptext[4 + 3], "Cable 2") && !strcmp(rs_players_input_name(3), "Cable 2"));
    CHECK(binding[1] == 8 && binding[0] == P2_GUITAR);
    CHECK(!rs_players_set_input(2, "Cable 2", 0) && rs_players_set_input(2, NULL, 0));  // Player 4's now
    // exchanged: Player 2 to Disconnected, Player 4 to Cable 1, Player 2 to Cable 2 (the profile gets its device's name)
    CHECK(rs_players_game_input(1, NULL) && binding[0] == NONE);
    CHECK(rs_players_set_input(3, "Cable 1", 0) && binding[0] == 8 && binding[1] == NONE);
    CHECK(rs_players_game_input(1, "Cable 2") && binding[1] == P2_GUITAR && binding[0] == 8);
    CHECK(!rs_players_game_input(1, "Cable 1"));
    // Player 2's Direct Connect inputs: the cables are not among them (theirs is the first place)
    {
      const uint64_t r6 = ctx->r[6];
      const int was_mode = game_mode_is;
      int32_t was[SLOTS];
      memcpy(was, binding, sizeof was);
      for (int k = 0; k < SLOTS; k++) binding[k] = NONE;
      put_ptr(op_pslider[4 + 1] + 0x10, op_pdef[4 + 1]);
      ctx->r[6] = as_game(op_pslider[4 + 1]);
      game_mode_is = 2;
      INPUT(1) = one;
      rc_mid_call(M_OPTROW, ctx, &fl);
      INPUT(1) = two;  // C, the first and only one
      rc_mid_call(M_OPTROW, ctx, &fl);
      CHECK(INPUT(1) == two && !strcmp(op_ptext[4 + 1], "C") && !strcmp(gi_direct, "C") && game_mode_is == 3);
      INPUT(1) = 9.0f;  // past the last: C again, as a microphone, and no cable as one
      rc_mid_call(M_OPTROW, ctx, &fl);
      CHECK(INPUT(1) == 3.0f && !strcmp(op_ptext[4 + 1], "Mic: C") && game_mode_is == 1 && binding[2] == P2_GUITAR);
      // Real Tone Cable while one of the two is left; not with both another player's
      binding[0] = P1_GUITAR, binding[1] = 8;
      INPUT(1) = none;
      rc_mid_call(M_OPTROW, ctx, &fl);
      CHECK(INPUT(1) == 3.0f && !strcmp(op_ptext[4 + 1], "Mic: C") && game_mode_is == 1 && binding[2] == P2_GUITAR);
      binding[1] = NONE;
      INPUT(1) = none;
      rc_mid_call(M_OPTROW, ctx, &fl);
      CHECK(INPUT(1) == none && !strcmp(op_ptext[4 + 1], "Real Tone Cable") && game_mode_is == 0 && binding[2] == NONE);
      CHECK(rs_players_game_input(1, NULL));
      memcpy(binding, was, sizeof was);
      game_mode_is = was_mode;
      ctx->r[6] = r6;
    }
    // a bare name, as an earlier run kept it: the first of the name
    CHECK(rs_players_set_input(3, NULL, 0) && rs_players_set_input(3, "Cable", 0) && binding[0] == 8);
    CHECK(rs_players_set_input(3, NULL, 0));
    // a long name keeps its number in sight
    in_list("Rocksmith USB Guitar Adapter", "Rocksmith USB Guitar Adapter", "C");
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P2_GUITAR : NONE;
    INPUT(3) = two;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(INPUT(3) == two && !strcmp(op_ptext[4 + 3], "Rocksmith USB... 2"));
    INPUT(3) = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P1_GUITAR : k == 1 ? P2_GUITAR : NONE;
    in_list(NULL, NULL, NULL);
    CHECK_EQ(rs_players_inputs(listed, 4), 0);
    CHECK(rs_players_choose(3, NULL));
    #undef INPUT
    // PROFILE of Player 2, on the game's page, by the game's sign-in. Nobody is signed in: the first place, and
    // CONTINUE does nothing. (A page without the row is the game's.)
    #define PROFILE2 (*(float *)(void *)(op_pslider[1] + 0xb8))
    game_mode_is = 2;
    gi_player = 1;
    si_fill();
    CHECK(rs_players_choose(2, "Ann"));
    signed_in[0] = "Someone", signed_in[1] = NULL;
    CHECK(press_runs("ready"));
    op_profile_row[1] = 1;
    PROFILE2 = unset;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(PROFILE2 == none && !press_runs("ready") && press_runs("cableswap"));
    // MULTIPLAYER goes straight there while a saved profile is free for Player 2, and else by the game's screen for one;
    // another button changes nothing, nor does an overlay without the way kept
    CHECK(!menu_asks("multiplayer") && !mm_sets);
    mm_kept = 1;
    CHECK(!menu_asks("multiplayer") && !mm_sets);
    static const char *const every[SV_SAVED] = {"Ann", "Ann", "Ann", "Ann"};
    const char *names_were[SV_SAVED];
    memcpy(names_were, SV_NAME, sizeof names_were);
    memcpy(SV_NAME, every, sizeof every);  // all of them Player 3's
    CHECK(!menu_asks("multiplayerX") && !mm_sets);
    CHECK(menu_asks("multiplayer") && menu_asks("multiplayer") && mm_sets == 1);
    CHECK(menu_asks("ge") && mm_sets == 1);
    signed_in[1] = "Ann";  // (as Player 1's would be)
    CHECK(menu_asks("multiplayer"));
    signed_in[1] = NULL;
    memcpy(SV_NAME, names_were, sizeof names_were);
    CHECK(!menu_asks("multiplayer") && mm_sets == 2);
    sv_there = 0;  // no list to read: the row would have none
    CHECK(menu_asks("multiplayer") && mm_sets == 3);
    sv_there = 1;
    CHECK(!menu_asks("multiplayer") && mm_sets == 4);
    // one step on: Ann is Player 3's, so Di, shown at once and signed in when the slider has rested a while
    ctx->r[6] = as_game(op_pslider[1]);
    PROFILE2 = one;
    CHECK(press_runs("ProfileP2"));  // (the focus is on the row)
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE2 == two && !strcmp(op_ptext[1], "Di"));
    for (int k = 0; k < 44; k++) meters_frame();
    CHECK(si_ases + si_starts + si_outs == 0 && !op_quiet(1));
    si_busy = 1;
    rc_mid_call(M_SIGNED, ctx, &fl);  // (of an earlier one)
    const int applied = gi_applied, p2_fills = op_filled[1], p2_told = op_told;
    for (int k = 0; k < 4; k++) meters_frame();
    CHECK(si_ases == 1 && si_starts == 3 && si_outs == 0 && si_as == 1 && op_quiet(1));
    // while it is signed in the row stays, CONTINUE waits, and Player 4 can't have it
    PROFILE2 = 3.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE2 == two && !strcmp(op_ptext[1], "Di") && !press_runs("ready"));
    si_busy = 0;
    for (int k = 0; k < 9; k++) meters_frame();
    CHECK(si_starts == 4 && op_filled[1] == p2_fills);
    // the game has it loaded: the rows are filled from it, the input put to work, and each row tells again
    rc_mid_call(M_SIGNED, ctx, &fl);
    for (int k = 0; k < 3; k++) meters_frame();
    CHECK(op_filled[1] == p2_fills + 1 && op_told == p2_told + 4 && gi_applied == applied + 1 && !op_quiet(1));
    CHECK(PROFILE2 == two && !strcmp(op_ptext[1], "Di") && press_runs("ready"));
    // to Bo, and the focus leaves the row: Di is signed out and Bo in, without the wait
    press_runs("ProfileP2");
    PROFILE2 = 3.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(!press_runs("ready"));
    meters_frame();
    CHECK(si_outs == 1 && si_as == 2 && si_ases == 2);
    meters_frame();
    CHECK(si_starts == 5 && op_quiet(1));
    // which fails: nobody is signed in, and the row says so
    signed_in[1] = NULL, si_as = -1;
    meters_frame();
    rc_mid_call(M_OPTROW, ctx, &fl);  // (the slider telling of the place it was set to)
    CHECK(PROFILE2 == none && !strcmp(op_ptext[1], "-") && !op_quiet(1) && !press_runs("ready"));
    // the last place, whose profile the game's list hasn't: as it was, and nothing is asked of the game
    PROFILE2 = 4.0f;
    rc_mid_call(M_OPTROW, ctx, &fl);
    meters_frame();
    CHECK(PROFILE2 == none && si_ases == 2 && si_outs == 1);
    // the page's next visit, Player 2 signed out by the main menu: the last one signed in is taken up again
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(PROFILE2 == two && !press_runs("ready"));
    for (int k = 0; k < 2; k++) meters_frame();
    CHECK(si_as == 1 && si_starts == 6);
    // the guitar still has the slot of the profile before, which the game would leave it: it gets the input this one
    // names, its microphone; and not one that is another player's
    in_list("A", "B", "C");
    for (int k = 0; k < SLOTS; k++) binding[k] = k == 0 ? P1_GUITAR : k == 1 ? P2_GUITAR : NONE;
    game_mode_is = 1;
    profile_text = "C";
    rc_mid_call(M_SIGNED, ctx, &fl);
    for (int k = 0; k < 3; k++) meters_frame();
    CHECK(PROFILE2 == two && press_runs("ready"));
    CHECK(binding[2] == P2_GUITAR && binding[1] == NONE && binding[0] == P1_GUITAR);
    game_mode_is = 2;
    profile_text = NULL;
    in_list(NULL, NULL, NULL);
    // and back to the first place there is no way: the profile stays
    PROFILE2 = none;
    rc_mid_call(M_OPTROW, ctx, &fl);
    CHECK(PROFILE2 == two && !strcmp(op_ptext[1], "Di"));
    // Up and Down go over a player's rows as they are drawn, whatever order the game's sorting left the rows of one
    // place in; once for a page, and a page's other rows stay where they are
    static const char *const sorted[] = {"InputP1", "HandP1", "InstrumentP1", "MaxP1", "ProfileP2", "InstrumentP2",
                                         "InputP2", "StringsP2", "HandP2", "HeadStockP2", "MaxP2", "ready", NULL};
    static const char *const drawn[] = {"InputP1", "InstrumentP1", "HandP1", "MaxP1", "ProfileP2", "InputP2",
                                        "InstrumentP2", "HandP2", "HeadStockP2", "StringsP2", "MaxP2", "ready", NULL};
    meters_frame();  // the page has no list yet: the order waits for it
    CHECK(rows_come(sorted, drawn));
    CHECK(rows_come(sorted, sorted));
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(rows_come(drawn, drawn));
    op_profile_row[1] = 0;
    signed_in[0] = signed_in[1] = NULL;
    rc_mid_call(M_OPTIONS, ctx, &fl);
    #undef PROFILE2
    // the switch unset: nothing is filled, and a change is the game's alone
    no_switches();
    rs_mods_reload_config();
    rs_players_start();
    snprintf(op_id[3], sizeof op_id[3], "MaxP4");
    ctx->r[6] = as_game(op_slider[3]);
    sets = op_slider_sets, fills = op_fills, merges = sv_merges;
    int max_sets = op_max_sets;
    rc_mid_call(M_OPTROW, ctx, &fl);
    ctx->r[6] = as_game(op_pslider[3]);
    rc_mid_call(M_OPTROW, ctx, &fl);
    rc_mid_call(M_OPTIONS, ctx, &fl);
    CHECK(call_swap() && orig_ran);
    game_mode_is = 2;  // and Player 2's Disconnected is the game's to put on a cable
    CHECK(!call_cable(1) && orig_ran && !rs_players_keeps_mode(2));
    game_mode_is = 0;
    CHECK(main_open(M_MAIN) && select_runs("playDuet"));
    op_meters = 0;
    CHECK_EQ(meters_frame(), 0x02);
    CHECK_EQ(op_meters, 0);
    CHECK_EQ(op_max_sets, max_sets);
    CHECK_EQ(op_slider_sets, sets);
    CHECK_EQ(op_fills, fills);
    CHECK_EQ(sv_merges, merges);
    #undef SLIDER
    CHECK_EQ(op_keys, 0);  // every key freed, every reference given back
    CHECK_EQ(op_bad, 0);
    op_on = 0;
  }
  unsetenv("RS_MODS_PLAYER3_INPUT");
  unsetenv("RS_MODS_PLAYER3_PROFILE");
  unsetenv("RS_MODS_PLAYER4_PROFILE");
#endif
}

// A step's file questions: one the step before had "no" for is asked of the archive this step mounted alone, by
// the path from its mount point, and the whole file system is asked whenever that is not known to be enough.
static void file_questions(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  fs_reset();
  CHECK_EQ(frame(), 1);
  step("data", fs_arch[0], 3);  // the first step: nothing known
  CHECK_EQ(arch_asks[0], 1);    // its appid.appid
  CHECK_EQ(whole_asks, 3);
  CHECK(asks_answered && !step_found[0] && !step_found[1] && !step_found[2]);
  step("Data", fs_arch[1], 3);  // the second: its own archive alone, whatever the mount point's case
  CHECK_EQ(whole_asks, 3);
  CHECK_EQ(arch_asks[1], 4);
  CHECK(!strcmp(arch_asked, "shaders/generated/c.sha1"));
  CHECK(asks_answered && !step_found[0] && !step_found[1] && !step_found[2]);
  // an archive that brings one of the files: its "yes" goes to the whole file system, whose answer is the game's
  arch_has[2] = "shaders/generated/b.sha1";
  whole_has = QUESTION[1];
  step("data", fs_arch[2], 3);
  CHECK_EQ(whole_asks, 4);
  CHECK(!strcmp(whole_asked, QUESTION[1]));
  CHECK(!step_found[0] && step_found[1] && !step_found[2]);
  step("data", fs_arch[0], 3);  // and a "yes" is not kept: the whole file system again, and the others alone
  CHECK_EQ(whole_asks, 5);
  CHECK(!step_found[0] && step_found[1] && !step_found[2]);
  CHECK_EQ(arch_asks[0], 1 + 1 + 2);
  whole_has = 0;  // (gone again)
  step("data", fs_arch[1], 3);
  CHECK_EQ(whole_asks, 6);  // b: last "yes"
  // something mounted outside a step: nothing is known in the next one
  mounts("data", fs_arch[2]);
  step("data", fs_arch[0], 3);
  CHECK_EQ(whole_asks, 9);
  step("data", fs_arch[1], 3);
  CHECK_EQ(whole_asks, 9);
  // a mount point a path can't be taken from, an archive that does not answer for its appid.appid, a step that
  // mounts nothing: the whole file system
  step("data/songs", fs_arch[0], 3);
  CHECK_EQ(whole_asks, 12);
  arch_appid[1] = 0;
  step("data", fs_arch[1], 3);
  CHECK_EQ(whole_asks, 15);
  arch_appid[1] = 1;
  step(0, 0, 3);
  CHECK_EQ(whole_asks, 18);
  // a file that is not under the step's mount point can't have come with it
  int at_other = arch_asks[0];
  step("other", fs_arch[0], 3);
  CHECK_EQ(whole_asks, 18);
  CHECK_EQ(arch_asks[0], at_other + 1);
  CHECK(asks_answered && !step_found[0]);
  // the mounting's end: each question once more to the whole file system, and the count in the log
  CHECK_EQ(rs_mods_mount_listed(), 0);
  CHECK_EQ(whole_asks, 21);
  log_start();
  rs_mods_mount_end();
  log_stop();
  CHECK(STARTS(logged, "[rs-mods] DLC: 11 archives mounted in 1 frames, "));
  CHECK_EQ(logged_lines("[rs-mods] DLC: 15 of the steps' 33 file questions asked of the step's archive alone"), 1);
  // the next mounting knows nothing of the last one's answers
  fs_reset();
  CHECK_EQ(frame(), 1);
  step("data", fs_arch[0], 3);
  CHECK_EQ(whole_asks, 3);
  rs_mods_mount_listed();
  ends_quietly();
  // RS_MODS_FIXES=0: the questions are the game's own
  rs_mods_cfg.fixes = 0;
  fs_reset();
  CHECK_EQ(frame(), 0);
  step("data", fs_arch[0], 3);
  CHECK(!asks_answered);
  step("data", fs_arch[1], 3);
  CHECK(!asks_answered);
  CHECK_EQ(whole_asks, 6);
  CHECK_EQ(arch_asks[0] + arch_asks[1], 0);
  ends_quietly();
  rs_mods_cfg.fixes = 1;
  // An answer that was not the file system's (the file is there, by a way this does not know): the check at the
  // mounting's end finds it, says so, and the questions are the game's own for the rest of the run.
  fs_reset();
  CHECK_EQ(frame(), 1);
  step("data", fs_arch[0], 3);
  whole_has = QUESTION[2];
  step("data", fs_arch[1], 3);
  CHECK(asks_answered && !step_found[2]);
  log_start();
  CHECK_EQ(rs_mods_mount_listed(), 0);
  rs_mods_mount_end();
  log_stop();
  CHECK(strstr(logged, "[rs-mods] DLC: data/shaders/generated/c.sha1 is there, and a step was told it was not: "));
  CHECK_EQ(frame(), 1);
  step("data", fs_arch[0], 3);
  CHECK(!asks_answered);
  step("data", fs_arch[1], 3);
  CHECK(!asks_answered && step_found[2]);
  ends_quietly();
  no_switches();
  rs_mods_reload_config();
}

// A mounting that does not go by the book: an enumeration the game starts while the flag is held, a flag cleared
// outside the update, steps one a frame, a mounting whose steps ask nothing, and a question asked before the
// step's mount.
static void mounting_edges(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  uint8_t *unnamed = response_named("", 1);
  // The game starts an enumeration while the flag is held for manifests: the hold ends, the new archives are
  // stepped as a mounting of their own, and the manifests still to come are waited for with it.
  fs_reset();
  CHECK_EQ(frame(), 1);
  rs_mods_mounting(1);
  manifest_asked();
  manifest_asked();
  rs_mods_mounting(0);
  rs_mods_mount_took();
  CHECK_EQ(rs_mods_mount_listed(), 1);
  CHECK(rs_mods_mount_holding());
  log_start();
  rs_mods_mount_restarted();
  log_stop();
  CHECK(STARTS(logged, "[rs-mods] DLC: a new enumeration with 2 song manifests of the last one still to come\n"));
  CHECK(strstr(logged, "[rs-mods] DLC: 1 archives mounted in 1 frames, "));
  CHECK(!rs_mods_mount_holding());
  CHECK_EQ(frame(), 1);  // the next update: steps again
  step("data", fs_arch[0], 3);
  CHECK(asks_answered);
  CHECK_EQ(whole_asks, 3);  // a first step: nothing is known from the mounting before
  manifest_answered(unnamed);
  CHECK_EQ(rs_mods_mount_listed(), 1);  // one of the two is still to come
  manifest_answered(unnamed);
  CHECK(!rs_mods_mount_waiting());
  ends_quietly();
  log_start();
  rs_mods_mount_restarted();  // with no hold: nothing
  log_stop();
  CHECK(!*logged);
  // The flag cleared by something else than the update that found it set: the next mounting starts clean.
  CHECK_EQ(frame(), 1);
  rs_mods_mounting(1);
  manifest_asked();
  rs_mods_mounting(0);
  rs_mods_mount_took();
  CHECK_EQ(rs_mods_mount_listed(), 1);
  log_start();
  CHECK_EQ(rs_mods_mount_frame(0), 0);
  log_stop();
  CHECK(STARTS(logged, "[rs-mods] DLC: the mounting ended outside its update, after 1 archives in 1 frames\n"));
  CHECK(!rs_mods_mount_holding());
  manifest_answered(unnamed);
  CHECK_EQ(frame(), 1);
  CHECK(!rs_mods_mount_holding());
  CHECK_EQ(rs_mods_mount_listed(), 0);
  log_start();
  rs_mods_mount_end();
  log_stop();
  CHECK(STARTS(logged, "[rs-mods] DLC: 0 archives mounted in 1 frames, "));
  // A step a frame (a budget of 0): the questions are the game's own, as with the fixes off; so is a step with
  // nothing being installed.
  fs_reset();
  rs_mods_cfg.budget_s = 0;
  CHECK_EQ(frame(), 0);
  step("data", fs_arch[0], 3);
  step("data", fs_arch[1], 3);
  CHECK(!asks_answered);
  CHECK_EQ(arch_asks[0] + arch_asks[1], 0);
  ends_quietly();
  rs_mods_reload_config();
  CHECK_EQ(rs_mods_mount_frame(0), 0);
  step("data", fs_arch[0], 3);
  CHECK(!asks_answered);
  // A mounting whose steps asked nothing checks nothing at its end: the answers kept are an earlier mounting's.
  fs_reset();
  CHECK_EQ(frame(), 1);
  step("data", fs_arch[0], 3);
  step("data", fs_arch[1], 3);
  CHECK_EQ(rs_mods_mount_listed(), 0);
  ends_quietly();
  int asked = whole_asks;
  whole_has = QUESTION[0];  // (a file that came since)
  CHECK_EQ(frame(), 1);
  step(0, 0, 0);
  log_start();
  CHECK_EQ(rs_mods_mount_listed(), 0);
  rs_mods_mount_end();
  log_stop();
  CHECK_EQ(whole_asks, asked);
  CHECK(!strstr(logged, "is there, and a step was told"));
  // A question a step asked before its mount is not known for the step after: the archive it then mounted may
  // have the file.
  fs_reset();
  CHECK_EQ(frame(), 1);
  step("data", fs_arch[0], 1);
  rs_mods_mounting(1);
  CHECK(!asks(QUESTION[0]));
  arch_has[1] = "shaders/generated/a.sha1";
  whole_has = QUESTION[0];
  mounts("data", fs_arch[1]);
  rs_mods_mounting(0);
  rs_mods_mount_took();
  step("data", fs_arch[2], 1);
  CHECK(step_found[0]);  // the whole file system's answer, not the third archive's alone
  log_start();
  CHECK_EQ(rs_mods_mount_listed(), 0);
  rs_mods_mount_end();
  log_stop();
  CHECK(!strstr(logged, "is there, and a step was told"));
  no_switches();
  rs_mods_reload_config();
}

// --- the white loading screen: a menu movie's request that the locator refuses is asked again when its file is
// indexed. The game's request is the function behind game_request: it runs the mid points as the game's does (its
// start, the locator call and its answer), and the answer is the test's. The points are driven here as the game
// would reach them.
static int request_calls, locator_accepts;  // requests made through the game's function; its answer to the next
static const void *request_movie;
static uint32_t request_id[2];
static uint8_t *mid_frame;                  // a block standing for the frame of the points: ebp / rbp is 0x600 into it
#define MID_FRAME (mid_frame + 0x600)
static void set_frame(void) { ctx->r[5] = as_game(MID_FRAME); }
static void put_string(uint8_t *str, const char *text) {  // a game string behind a pointer at its start
  size_t n = strlen(text);
  uint8_t *heap = game_alloc((uint32_t)n + 1);
  memcpy(heap, text, n + 1);
  put_ptr(str, heap);
  put_ptr(str + rc_off("efd_str_size"), heap + n);
  put_ptr(str + rc_off("efd_str_inline"), heap + n + 1);
}
// A movie object: its first word, and its URI (null: none, the string empty)
static uint8_t *menu_movie(const char *name) {
  uint8_t *m = game_alloc(0x200);
  put_ptr(m, vtable_of_movies);
  put_string(m + rc_off("menu_movie_uri"), name ? name : "");
  return m;
}
static void mid_asked(const void *movie, uint32_t lo, uint32_t hi) {
  uint32_t fl = 0, words[2] = {lo, hi};
  set_frame();
#ifdef RC_GUEST32
  ctx->r[6] = as_game(movie);
  memcpy(MID_FRAME + 8, words, 8);
#else
  ctx->r[7] = as_game(movie);
  ctx->r[6] = as_game(words);
#endif
  CHECK_EQ((uint32_t)rc_mid_call(M_ASKED, ctx, &fl), 0);
}
static void mid_locate(void) {
  uint32_t fl = 0;
  set_frame();
  CHECK_EQ((uint32_t)rc_mid_call(M_LOCATE, ctx, &fl), 0);
}
static void mid_located(int accepted) {
  uint32_t fl = 0;
  set_frame();
  ctx->r[0] = 0x55aa5500u | (uint32_t)(accepted ? 1 : 0);  // al is the answer
  CHECK_EQ((uint32_t)rc_mid_call(M_LOCATED, ctx, &fl), 0);
}
// the indexing thread's: a file was indexed, its name and extension in the writer's local
static void mid_indexed(const char *file) {
  uint32_t fl = 0;
  set_frame();
  put_string(MID_FRAME + rc_off("file_index_name"), file);
  CHECK_EQ((uint32_t)rc_mid_call(M_INDEXED, ctx, &fl), 0);
}
// the request as the game makes it: asked, the locator called, answered
static void request_mids(const void *movie, uint32_t lo, uint32_t hi, int accepted) {
  mid_asked(movie, lo, hi);
  mid_locate();
  mid_located(accepted);
}
static void game_request(const void *movie, uint32_t lo, uint32_t hi) {
  request_calls++;
  request_movie = movie;
  request_id[0] = lo, request_id[1] = hi;
  request_mids(movie, lo, hi, locator_accepts);
}
static int frames_ask(void) {  // the requests a frame makes
  int before = request_calls;
  call_frame();
  return request_calls - before;
}

static void menu_retry(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  mid_frame = game_alloc(0x800);
  vtable_of_movies = game_alloc(16);
  uint8_t *movie = menu_movie("urn:application:x-shockwave-flash:titlescreen");
  // the game's request: the locator says no. Nothing is asked again before the file is indexed
  log_start();
  request_mids(movie, 7, 9, 0);
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] menu load: 'titlescreen' was rejected (not indexed yet); waiting for the "
                        "indexer"), 1);
  CHECK_EQ(frames_ask(), 0);
  mid_indexed("cache.xml");
  mid_indexed("titlescreen2.gfx");  // a name that goes on
  mid_indexed("titlescre.gfx");
  CHECK_EQ(frames_ask(), 0);
  // its file is indexed (any case, any extension): the next frame asks once, with the id the game gave, and the
  // movie goes with its answer. In Learn & Play's form the movie is in eax and the id's words are on the stack.
  request_calls = 0;
  locator_accepts = 1;
  mid_indexed("TitleScreen.GFX");
  log_start();
  CHECK_EQ(frames_ask(), 1);
  log_stop();
  CHECK(request_movie == movie);
  CHECK(request_id[0] == 7 && request_id[1] == 9);
  CHECK_EQ(logged_lines("[rs-mods] menu load: 'titlescreen' is indexed now; asking again (request 2)"), 1);
  CHECK_EQ(logged_lines("[rs-mods] menu load: 'titlescreen' accepted after 2 requests"), 1);
  CHECK_EQ(frames_ask(), 0);  // accepted: it is not in the table, and a later file of its name asks nothing
  mid_indexed("titlescreen.gfx");
  CHECK_EQ(frames_ask(), 0);

  // refused again: it waits for the next file of that name, once each
  uint8_t *other = menu_movie("urn:application:x-shockwave-flash:mainmenu");
  request_mids(other, 1, 2, 0);
  locator_accepts = 0;
  mid_indexed("mainmenu.gfx");
  log_start();
  CHECK_EQ(frames_ask(), 1);
  CHECK_EQ(frames_ask(), 0);
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] menu load: 'mainmenu' rejected again (request 2)"), 1);
  locator_accepts = 1;
  mid_indexed("MAINMENU.gfx");
  log_start();
  CHECK_EQ(frames_ask(), 1);
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] menu load: 'mainmenu' accepted after 3 requests"), 1);

  // two movies at once, one file: only its movie is asked
  uint8_t *a = menu_movie("urn:application:x-shockwave-flash:a");
  uint8_t *b = menu_movie("urn:application:x-shockwave-flash:b");
  request_mids(a, 3, 0, 0);
  request_mids(b, 4, 0, 0);
  mid_indexed("b.gfx");
  CHECK_EQ(frames_ask(), 1);
  CHECK(request_movie == b);
  mid_indexed("a.gfx");
  CHECK_EQ(frames_ask(), 1);
  CHECK(request_movie == a);

  // a movie the game let go (its first word is not what it was): not asked, and out of the table
  uint8_t *gone = menu_movie("urn:application:x-shockwave-flash:gone");
  request_mids(gone, 5, 0, 0);
  memset(gone, 0xdd, 16);
  mid_indexed("gone.gfx");
  CHECK_EQ(frames_ask(), 0);
  put_ptr(gone, vtable_of_movies);
  mid_indexed("gone.gfx");
  CHECK_EQ(frames_ask(), 0);
  // ... or whose name is another by the time (the object's memory used again)
  uint8_t *reused = menu_movie("urn:application:x-shockwave-flash:old");
  request_mids(reused, 6, 0, 0);
  put_string(reused + rc_off("menu_movie_uri"), "urn:application:x-shockwave-flash:new");
  mid_indexed("old.gfx");
  CHECK_EQ(frames_ask(), 0);

  // a request that made no locator call (no URI, a movie with a name that was not asked for): nothing is kept or
  // asked
  uint8_t *none = menu_movie(0);
  mid_asked(none, 8, 0);
  mid_located(0);
  uint8_t *quiet = menu_movie("urn:application:x-shockwave-flash:quiet");
  mid_asked(quiet, 8, 0);
  mid_located(0);  // no mid_locate before: not an answer
  mid_indexed("quiet.gfx");
  CHECK_EQ(frames_ask(), 0);

  // RS_MODS_MENU_RETRY=0: the original, nothing kept
  setenv("RS_MODS_MENU_RETRY", "0", 1);
  rs_mods_reload_config();
  uint8_t *off = menu_movie("urn:application:x-shockwave-flash:off");
  request_mids(off, 9, 0, 0);
  mid_indexed("off.gfx");
  CHECK_EQ(frames_ask(), 0);
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  mid_indexed("off.gfx");
  CHECK_EQ(frames_ask(), 0);  // (it was not kept while the switch was off)

  // the file is never seen indexed: asked again after 5 s, once for each 5 s
  uint8_t *late = menu_movie("urn:application:x-shockwave-flash:late");
  request_mids(late, 10, 0, 0);
  CHECK_EQ(frames_ask(), 0);
  usleep(5100000);
  locator_accepts = 1;
  log_start();
  CHECK_EQ(frames_ask(), 1);
  log_stop();
  CHECK(request_movie == late);
  CHECK_EQ(logged_lines("[rs-mods] menu load: WARNING 'late' still rejected and its file was not seen being indexed; "
                        "asking again anyway (fallback 1 of 6)"), 1);
  CHECK_EQ(frames_ask(), 0);
  no_switches();
  rs_mods_reload_config();
}

// Learn a Song with more than five arrangements: the page, the nodes of its movie definition and the game's functions
// that build and move them, as far as the scroll uses them. The builder runs the mid points as the game's does, over
// the song's records; a focus step runs its own (the menu class's) and moves the focus by the steps it is left with.
#define NNODES 96
typedef struct {
  uint8_t *o, *parent;
  char name[40];
  int attached, refs;
} node_t;
static node_t nodes[NNODES];
static int nnodes;
static char ops[4096];
static char key_names[16][48];
static int nkeys, song_n, song_sel, focus_pos, built_slots, builds;
static char labels[8][64];

static void op(const char *fmt, ...) {
  va_list ap;
  size_t n = strlen(ops);
  va_start(ap, fmt);
  vsnprintf(ops + n, sizeof ops - n, fmt, ap);
  va_end(ap);
  strcat(ops, " ");
}
static void put_word(uint8_t *at, uint64_t w) { memcpy(at, &w, (size_t)rc_guest_ptr_size); }
static uint64_t get_word(const uint8_t *at) {
  uint64_t w = 0;
  memcpy(&w, at, (size_t)rc_guest_ptr_size);
  return w;
}
static node_t *node_new(uint8_t *parent, const char *name) {
  CHECK(nnodes < NNODES);
  node_t *n = &nodes[nnodes++];
  n->o = game_alloc(16);
  put_ptr(n->o, data + D_NODE_VTABLE);
  n->parent = parent;
  snprintf(n->name, sizeof n->name, "%s", name);
  n->attached = parent != NULL;
  n->refs = 1;
  return n;
}
static node_t *node_of(const uint8_t *o) {
  for (int k = 0; k < nnodes; k++)
    if (nodes[k].o == o) return &nodes[k];
  return NULL;
}
static node_t *child_of(const uint8_t *node, const char *name) {
  for (int k = 0; k < nnodes; k++)
    if (nodes[k].attached && nodes[k].parent == node && !strcmp(nodes[k].name, name)) return &nodes[k];
  return NULL;
}
static const char *key_name(const uint8_t *key) {
  uint64_t id = get_word(key);
  CHECK(id && id <= (uint64_t)nkeys);
  return key_names[id - 1];
}
// The text of a game string (in place, or behind a pointer at its start)
static void gs_text(const uint8_t *str, char *out) {
  const uint8_t *end = str + rc_off("efd_str_size"), *inl = str + rc_off("efd_str_inline");
  strcpy(out, get_ptr(inl) == end ? (const char *)str : (const char *)get_ptr(str));
}

static void *g_find(uint8_t *node, const char *name) {
  node_t *n = child_of(node, name);
  return n ? n->o : NULL;
}
static int g_remove(uint8_t *node, uint8_t *key) {
  const char *name = key_name(key);
  node_t *n = child_of(node, name);
  op("remove:%s", name);
  if (n) n->attached = 0;
  return n != NULL;
}
static void g_set(uint8_t *node, uint8_t *key, uint8_t *value) {
  node_t *n = node_of(get_ptr(value));
  CHECK(n && !n->attached);  // a node is given to one parent
  op("set:%s", key_name(key));
  n->parent = node;
  snprintf(n->name, sizeof n->name, "%s", key_name(key));
  n->attached = 1;
}
static void g_key(const char *text, uint8_t *out) {
  CHECK(text && out && nkeys < 16);
  snprintf(key_names[nkeys++], sizeof key_names[0], "%s", text);
  put_word(out, (uint64_t)nkeys);
}
static uint8_t *merge_target;
static void g_merge(uint8_t *target, uint8_t *source, uint32_t replace) {
  CHECK(target && source && target != source && replace == 1);
  merge_target = target;
  op("merge");
}
static void g_ref(uint8_t *node, int add) {
  node_t *n = node_of(node);
  CHECK(n);
  n->refs += add ? 1 : -1;
  op(add ? "ref+" : "ref-");
}
static void g_dtor(uint8_t *record) {
  CHECK(record);
  op("dtor");
}

// the points the way the game reaches them: registers and locals as the tables of this test have them
static int run_mid(int point) {
  uint32_t fl = 0;
  return rc_mid_call(point, ctx, &fl);
}
static int mid_alts(uint8_t *page, uint32_t filled, uint32_t record_offset) {
#ifdef RC_GUEST32
  ctx->r[3] = as_game(page);
  ctx->r[4] = esp0 - 1024;
  wr((uint32_t)ctx->r[4] + 0x6c, filled);
  wr((uint32_t)ctx->r[4] + 0x44, record_offset);
#else
  ctx->r[12] = as_game(page);
  ctx->r[13] = record_offset;
  ctx->r[5] = as_game(MID_FRAME);
  memcpy(MID_FRAME - 0x348, &filled, 4);
#endif
  return run_mid(M_ALT);
}
static void mid_page(int point, uint8_t *page) {  // the points that have the page in one register
#ifdef RC_GUEST32
  ctx->r[point == M_ROOT ? 3 : 7] = as_game(page);
#else
  ctx->r[point == M_ROOT ? 15 : 13] = as_game(page);
#endif
  CHECK_EQ(run_mid(point), 0);
}

static void set_records(uint8_t *vec, uint32_t n) {
  uint8_t *buf = game_alloc(n * OFF("arr_record_size") + 1);
  put_ptr(vec, buf);
  put_ptr(vec + rc_guest_ptr_size, buf + n * OFF("arr_record_size"));
}
static uint32_t records_of(const uint8_t *vec) {
  return (uint32_t)((get_word(vec + rc_guest_ptr_size) - get_word(vec)) / OFF("arr_record_size"));
}
static void show_focus(uint8_t *page) {
  char text[64];
  snprintf(text, sizeof text, "Buttons.altArrangementsP1_slot%d.States", focus_pos + 1);
  put_string(page + OFF("menu_page_focus"), text);
}

// The page's builder: a new root and page node with the recommendation buttons (without their States), the root's
// point, then each record but the selected one through the loop's point; a slot for each that goes on, its Label
static void g_build(uint8_t *page) {
  uint64_t sv[16];
  memcpy(sv, ctx->r, sizeof sv);
  op("build");
  builds++;
  node_t *root = node_new(NULL, "root"), *pn = node_new(root->o, "page");
  put_ptr(page + OFF("menu_page_root"), root->o);
  put_ptr(page + OFF("menu_page_node"), pn->o);
  for (int k = 1; k <= 3; k++) {
    char name[32];
    snprintf(name, sizeof name, "playnext_slot%d", k);
    node_new(pn->o, name);
  }
  mid_page(M_ROOT, page);
  if (!records_of(page + OFF("las_page_records"))) set_records(page + OFF("las_page_records"), (uint32_t)song_n);
  uint32_t selected = (uint32_t)song_sel;
  memcpy(page + OFF("las_page_selected"), &selected, 4);
  built_slots = 0;
  memset(labels, 0, sizeof labels);
  for (uint32_t i = 0; i < (uint32_t)song_n; i++) {
    if (i == selected) continue;
    if (mid_alts(page, (uint32_t)built_slots, i * OFF("arr_record_size"))) continue;  // to the loop's latch
    uint8_t *str = game_alloc(0x20);
    char name[16];
    snprintf(name, sizeof name, "Arr%u", i);
    put_string(str, name);
#ifdef RC_GUEST32
    ctx->r[7] = as_game(str);
#else
    ctx->r[1] = as_game(str);
#endif
    CHECK_EQ(run_mid(M_LABEL), 0);
#ifdef RC_GUEST32
    gs_text(as_host((uint32_t)ctx->r[7]), labels[built_slots]);
#else
    gs_text(as_host(ctx->r[1]), labels[built_slots]);
#endif
    snprintf(name, sizeof name, "altArrangementsP1_slot%d", built_slots + 1);
    node_new(pn->o, name);
    built_slots++;
  }
  memcpy(ctx->r, sv, sizeof sv);
}

// The menu class's focus step: its point first, with the page and the steps; the focus moves by the steps it is left with
static int is_coop(const uint8_t *page) { return get_ptr(page) == data + D_COOP_VTABLE; }
static size_t gstr_size(void) { return (size_t)rc_off("efd_str_inline") + (size_t)rc_guest_ptr_size; }
static uint8_t *ids_of(const uint8_t *page) { return (uint8_t *)page + OFF("menu_page_focus_lists") + 3 * rc_guest_ptr_size; }
static int ids_count(const uint8_t *page) {
  return (int)((get_word(ids_of(page) + rc_guest_ptr_size) - get_word(ids_of(page))) / gstr_size());
}
static void id_text(const uint8_t *page, int pos, char *out) {
  gs_text((const uint8_t *)as_host(get_word(ids_of(page)) + (uint64_t)pos * gstr_size()), out);
}
static void g_focus(uint8_t *page, int steps, int down) {
  uint64_t sv[16];
  memcpy(sv, ctx->r, sizeof sv);
  op(down ? "down" : "up");
#ifdef RC_GUEST32
  int saved;
  memcpy(&saved, MID_FRAME + 8, 4);
  ctx->r[7] = as_game(page);
  ctx->r[5] = as_game(MID_FRAME);
  memcpy(MID_FRAME + 8, &steps, 4);
  CHECK_EQ(run_mid(down ? M_FDOWN : M_FUP), 0);
  memcpy(&steps, MID_FRAME + 8, 4);
  memcpy(MID_FRAME + 8, &saved, 4);
#else
  ctx->r[down ? 13 : 3] = as_game(page);
  ctx->r[12] = (uint64_t)(uint32_t)steps;
  CHECK_EQ(run_mid(down ? M_FDOWN : M_FUP), 0);
  steps = (int)(uint32_t)ctx->r[12];
#endif
  memcpy(ctx->r, sv, sizeof sv);
  focus_pos += down ? steps : -steps;
  if (is_coop(page)) {
    char id[64];
    focus_pos = focus_pos < 0 ? 0 : focus_pos > ids_count(page) - 1 ? ids_count(page) - 1 : focus_pos;
    id_text(page, focus_pos, id);
    put_string(page + OFF("menu_page_focus"), id);
    return;
  }
  focus_pos = focus_pos < 0 ? 0 : focus_pos > built_slots - 1 ? built_slots - 1 : focus_pos;
  show_focus(page);
}

// The co-op list's builder: every record's SortOrder through the point (its position, here the record index, as the
// row), then the movie orders its focus ids by row into the lists the page has at the time (the spare ones in a rebuild)
static double coop_rows[32];
static double mid_coop_sort(uint8_t *page, uint32_t index, double row) {
#ifdef RC_GUEST32
  ctx->r[4] = esp0 - 1024;
  wr((uint32_t)ctx->r[4] + 0x38, index);
  wr((uint32_t)ctx->r[4] + 0x18, (uint32_t)as_game(page));
  ctx->fpu.top = 0;
  ctx->fpu.st[0] = row;
  CHECK_EQ(run_mid(M_CSORT), 0);
  return ctx->fpu.st[ctx->fpu.top & 7];
#else
  uint64_t pg = as_game(page);
  ctx->r[13] = index;
  ctx->r[5] = as_game(MID_FRAME);
  memcpy(MID_FRAME - 0x2e8, &pg, 8);
  memcpy(&ctx->x[0], &row, 8);
  CHECK_EQ(run_mid(M_CSORT), 0);
  memcpy(&row, &ctx->x[0], 8);
  return row;
#endif
}
static uint32_t mid_coop_select(uint8_t *page, uint32_t record) {
#ifdef RC_GUEST32
  ctx->r[1] = record;
  ctx->r[3] = as_game(page);
  CHECK_EQ(run_mid(M_CSEL), 0);
  return (uint32_t)ctx->r[1];
#else
  ctx->r[0] = record;
  ctx->r[14] = as_game(page);
  CHECK_EQ(run_mid(M_CSEL), 0);
  return (uint32_t)ctx->r[0];
#endif
}
static void g_cbuild(uint8_t *page) {
  uint64_t sv[16];
  memcpy(sv, ctx->r, sizeof sv);
  op("cbuild");
  builds++;
  uint8_t *rec = page + OFF("arr_coop_records");
  if (!records_of(rec)) set_records(rec, (uint32_t)song_n);
  uint32_t n = records_of(rec), order[32];
  CHECK(n <= 32);
  for (uint32_t i = 0; i < n; i++) {
    coop_rows[i] = mid_coop_sort(page, i, (double)i);
    order[i] = i;
  }
  for (uint32_t i = 1; i < n; i++)  // by row, then by record
    for (uint32_t j = i; j > 0 && coop_rows[order[j]] < coop_rows[order[j - 1]]; j--) {
      uint32_t t = order[j];
      order[j] = order[j - 1], order[j - 1] = t;
    }
  uint8_t *ids = game_alloc((uint32_t)(n * gstr_size()));
  for (uint32_t i = 0; i < n; i++) {
    char id[48];
    snprintf(id, sizeof id, "Buttons.arrangement%u.States", order[i]);
    put_string(ids + i * gstr_size(), id);
  }
  put_ptr(ids_of(page), ids);
  put_ptr(ids_of(page) + rc_guest_ptr_size, ids + n * gstr_size());
  put_ptr(ids_of(page) + 2 * rc_guest_ptr_size, ids + n * gstr_size());
  memcpy(ctx->r, sv, sizeof sv);
}

// The page as the game opens it: a page update (its point), the builder, the States nodes of the recommendations
static uint8_t *open_page(int records, int selected, uint8_t *vtable) {
  uint8_t *page = game_alloc(0x800);
  put_ptr(page, vtable);
  song_n = records, song_sel = selected;
  mid_page(M_OPEN, page);
  g_build(page);
  node_t *pn = node_of(get_ptr(page + OFF("menu_page_node")));
  for (int k = 1; k <= 3; k++) {
    char name[32];
    snprintf(name, sizeof name, "playnext_slot%d", k);
    node_new(child_of(pn->o, name)->o, "States");
  }
  focus_pos = 0;
  show_focus(page);
  return page;
}
static void check_labels(const char *a, const char *b, const char *c, const char *d) {
  if (strcmp(labels[0], a) || strcmp(labels[1], b) || strcmp(labels[2], c) || strcmp(labels[3], d))
    log_end(), fprintf(stderr, "labels [%s] [%s] [%s] [%s], not [%s] [%s] [%s] [%s]\n", labels[0], labels[1], labels[2], labels[3], a,
            b, c, d);
  CHECK(!strcmp(labels[0], a) && !strcmp(labels[1], b) && !strcmp(labels[2], c) && !strcmp(labels[3], d));
}
// The window moves: Down on the last shown alternate scrolls, the entries are rebuilt with " (-N)" / " (+N)" on the
// first / last, and the focus ends where it was; the rest is the game's step.
static void alt_scroll(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  if (!mid_frame) mid_frame = game_alloc(0x800);
  const uint32_t fl = 0x40;
  (void)fl;
  log_start();
  uint8_t *a = open_page(8, 0, data + D_LAS_VTABLE);  // seven alternates, four of them shown
  CHECK_EQ(built_slots, 4);
  check_labels("Arr1", "Arr2", "Arr3", "Arr4 (+3)");
  CHECK_EQ(records_of(a + OFF("las_page_records")), 8);

  // Down on slot 4: scrolls one, the focus returns to slot 4 through one step up and one down
  focus_pos = 3;
  show_focus(a);
  ops[0] = 0;
  builds = 0;
  g_focus(a, 1, 1);
  CHECK_EQ(builds, 1);
  CHECK_EQ(focus_pos, 3);
  check_labels("Arr2 (-1) ", "Arr3 ", "Arr4 ", "Arr5 (+2) ");
  CHECK(!strcmp(ops, "down dtor dtor dtor dtor dtor dtor dtor dtor remove:altArrangementsP1_slot1 "
                     "remove:altArrangementsP1_slot2 remove:altArrangementsP1_slot3 remove:altArrangementsP1_slot4 "
                     "ref+ remove:States ref+ remove:States ref+ remove:States ref+ build merge ref- set:States ref- "
                     "set:States ref- set:States ref- up down "));
  CHECK(merge_target == get_ptr(a + OFF("menu_page_root")));
  CHECK(child_of(get_ptr(a + OFF("menu_page_node")), "playnext_slot2") &&
        child_of(child_of(get_ptr(a + OFF("menu_page_node")), "playnext_slot2")->o, "States"));  // given to the new buttons
  CHECK_EQ(records_of(a + OFF("las_page_records")), 8);
  // down twice more reaches the end (seven alternates: the window starts at 3 at most); then the step is the game's
  focus_pos = 3;
  show_focus(a);
  g_focus(a, 1, 1);
  check_labels("Arr3 (-2) ", "Arr4 ", "Arr5 ", "Arr6 (+1) ");
  g_focus(a, 1, 1);
  check_labels("Arr4 (-3) ", "Arr5 ", "Arr6 ", "Arr7 ");
  CHECK_EQ(focus_pos, 3);
  builds = 0;
  g_focus(a, 1, 1);  // no more alternates below: the game's step, which stops at the end
  CHECK_EQ(builds, 0);
  CHECK_EQ(focus_pos, 3);
  // Up on slot 3 is the game's step; on slot 1 it scrolls back, and the focus is slot 1 again
  g_focus(a, 1, 0);
  CHECK_EQ(builds, 0);
  CHECK_EQ(focus_pos, 2);
  focus_pos = 0;
  show_focus(a);
  ops[0] = 0;
  g_focus(a, 1, 0);
  CHECK_EQ(builds, 1);
  CHECK_EQ(focus_pos, 0);
  check_labels("Arr3 (-2) ", "Arr4 ", "Arr5 ", "Arr6 (+1) ");
  CHECK(strstr(ops, "build merge") && !strncmp(ops, "up ", 3) && !strcmp(ops + strlen(ops) - strlen("up down up "), "up down up "));

  // a page opened anew starts at the top: the update's point, with records already there, builds it again
  uint8_t *d = game_alloc(0x800);
  put_ptr(d, data + D_LAS_VTABLE);
  song_n = 8, song_sel = 0;
  g_build(d);
  check_labels("Arr3 (-2)", "Arr4", "Arr5", "Arr6 (+1)");  // the window is where the last page left it
  builds = 0;
  mid_page(M_OPEN, d);
  CHECK_EQ(builds, 1);
  check_labels("Arr1 ", "Arr2 ", "Arr3 ", "Arr4 (+3) ");
  builds = 0;
  mid_page(M_OPEN, d);  // the same page, updated again at once: nothing
  CHECK_EQ(builds, 0);

  // five arrangements or fewer: nothing to scroll; the focus steps are the game's, whatever slot they are on
  uint8_t *e = open_page(5, 2, data + D_LAS_VTABLE);
  CHECK_EQ(built_slots, 4);
  check_labels("Arr0", "Arr1", "Arr3", "Arr4");
  focus_pos = 3;
  show_focus(e);
  builds = 0;
  g_focus(e, 1, 1);
  CHECK_EQ(builds, 0);
  CHECK_EQ(focus_pos, 3);
  // another page class is not ours
  uint8_t *o = open_page(8, 0, data + D_OTHER_VTABLE);
  focus_pos = 3;
  show_focus(o);
  builds = 0;
  g_focus(o, 1, 1);
  CHECK_EQ(builds, 0);
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song: a song with more than five arrangements shows four alternates at a "
                        "time; the arrow keys and the mouse wheel scroll the rest"), 1);  // said once
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song: Down, window 0 -> 1 of 7 alternates"), 1);
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song: Down, window 3 -> 3 of 7 alternates"), 1);

  // RS_MODS_ARRANGEMENTS=0 is the original: the builder takes every alternate it is given, the page nothing
  setenv("RS_MODS_ARRANGEMENTS", "0", 1);
  rs_mods_reload_config();
  for (uint32_t filled = 0; filled < 7; filled++) CHECK_EQ(mid_alts(a, filled, OFF("arr_record_size")), 0);
  focus_pos = 3;
  show_focus(a);
  builds = 0;
  g_focus(a, 1, 1);
  CHECK_EQ(builds, 0);
  no_switches();
  rs_mods_reload_config();
}

// The co-op arrangement list: more records than rows: the window over the selected record, the rows, the focus steps
// by record through a list that is not in record order, and Enter naming the focused record.
static int coop_focus_record(const uint8_t *page) {
  char focus[64];
  gs_text((const uint8_t *)page + OFF("menu_page_focus"), focus);
  return rs_mods_coop_focus_index(focus);
}
static void coop_focus_on(uint8_t *page, int record) {
  char id[64], want[64];
  snprintf(want, sizeof want, "Buttons.arrangement%d.States", record);
  for (int k = 0; k < ids_count(page); k++) {
    id_text(page, k, id);
    if (!strcmp(id, want)) focus_pos = k;
  }
  id_text(page, focus_pos, id);
  put_string(page + OFF("menu_page_focus"), id);
}
static void coop_order(const uint8_t *page, int *out) {  // the records in the order of the page's own focus id list
  char id[64];
  for (int k = 0; k < ids_count(page); k++) id_text(page, k, id), out[k] = rs_mods_coop_focus_index(id);
}
static void alt_coop(void) {
  no_switches();
  setenv("RS_MODS_LOG", "1", 1);
  rs_mods_reload_config();
  log_start();
  // twelve records, the tenth selected: the window starts at 3, records 3..10 take rows 0..7, the others a row below
  uint8_t *page = game_alloc(0x800);
  uint32_t sel = 10;
  put_ptr(page, data + D_COOP_VTABLE);
  memcpy(page + OFF("arr_coop_selected"), &sel, 4);
  song_n = 12;
  g_cbuild(page);
  for (int i = 0; i < 12; i++) CHECK_EQ((int)coop_rows[i], i >= 3 && i <= 10 ? i - 3 : 100 + i);
  int order[16], want_entry[12] = {3, 4, 5, 6, 7, 8, 9, 10, 0, 1, 2, 11};
  coop_order(page, order);
  CHECK(!memcmp(order, want_entry, sizeof want_entry));
  // Enter on record 10: the game's map gives the list position (7: the 8th entry), the focused entry's name the record
  coop_focus_on(page, 10);
  CHECK_EQ(focus_pos, 7);
  CHECK_EQ(mid_coop_select(page, (uint32_t)focus_pos), 10);
  CHECK_EQ(mid_coop_select(page, 10), 10);
  // Down: the target is record 11, the window moves to 4, the list stays as it was, the focus is record 11 (position 11)
  ops[0] = 0;
  builds = 0;
  g_focus(page, 1, 1);
  CHECK_EQ(builds, 1);
  CHECK_EQ(coop_focus_record(page), 11);
  // the step the game was given is 0 steps long: ours is the second; the builder runs after its records are destroyed
  CHECK(!strcmp(ops, "down dtor dtor dtor dtor dtor dtor dtor dtor dtor dtor dtor dtor cbuild down "));
  for (int i = 0; i < 12; i++) CHECK_EQ((int)coop_rows[i], i >= 4 && i <= 11 ? i - 4 : 100 + i);
  coop_order(page, order);
  CHECK(!memcmp(order, want_entry, sizeof want_entry));  // the page's own focus lists, not the builder's
  // Up: the target is record 10, which is in the window: no rebuild, four positions back
  builds = 0;
  ops[0] = 0;
  g_focus(page, 1, 0);
  CHECK_EQ(builds, 0);
  CHECK_EQ(coop_focus_record(page), 10);
  CHECK(!strcmp(ops, "up up "));
  // up to record 3, then once more: record 2 is before the window (moves to 2), eight positions the other way
  for (int r = 9; r >= 3; r--) {
    g_focus(page, 1, 0);
    CHECK_EQ(coop_focus_record(page), r);
  }
  builds = 0;
  g_focus(page, 1, 0);
  CHECK_EQ(builds, 1);
  CHECK_EQ(coop_focus_record(page), 2);
  for (int i = 0; i < 12; i++) CHECK_EQ((int)coop_rows[i], i >= 2 && i <= 9 ? i - 2 : 100 + i);
  // eight records or fewer fit: the steps are the game's, no window, rows as the builder has them
  uint8_t *small = game_alloc(0x800);
  sel = 3;
  put_ptr(small, data + D_COOP_VTABLE);
  memcpy(small + OFF("arr_coop_selected"), &sel, 4);
  song_n = 8;
  g_cbuild(small);
  for (int i = 0; i < 8; i++) CHECK_EQ((int)coop_rows[i], i);
  coop_focus_on(small, 2);
  builds = 0;
  ops[0] = 0;
  g_focus(small, 1, 1);
  CHECK_EQ(builds, 0);
  CHECK_EQ(coop_focus_record(small), 3);
  CHECK(!strcmp(ops, "down "));
  // a second player's page has a window of its own (the small one's page is gone: its first word is not the list's now)
  put_ptr(small, NULL);
  uint8_t *other = game_alloc(0x800);
  sel = 0;
  put_ptr(other, data + D_COOP_VTABLE);
  memcpy(other + OFF("arr_coop_selected"), &sel, 4);
  song_n = 12;
  g_cbuild(other);
  for (int i = 0; i < 12; i++) CHECK_EQ((int)coop_rows[i], i < 8 ? i : 100 + i);
  coop_focus_on(page, 5);  // the first page's window is untouched by the second's build
  g_focus(page, 1, 1);
  CHECK_EQ(coop_focus_record(page), 6);
  log_stop();
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song: co-op list scrolled to 4 of 12"), 1);
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song: co-op list scrolled to 2 of 12"), 1);
  CHECK_EQ(logged_lines("[rs-mods] Learn a Song: co-op select Buttons.arrangement10.States -> record 10 (the list "
                        "position gave 7)"), 1);
  setenv("RS_MODS_ARRANGEMENTS", "0", 1);  // the original: the point leaves the rows and the record alone
  rs_mods_reload_config();
  song_n = 12;
  uint8_t *orig = game_alloc(0x800);
  sel = 10;
  put_ptr(orig, data + D_COOP_VTABLE);
  memcpy(orig + OFF("arr_coop_selected"), &sel, 4);
  g_cbuild(orig);
  for (int i = 0; i < 12; i++) CHECK_EQ((int)coop_rows[i], i);
  CHECK_EQ(mid_coop_select(orig, 7), 7);
  no_switches();
  rs_mods_reload_config();
}


// The window arithmetic of the scrollable arrangement lists
static void alt_window(void) {
  // selected 2 of 9 records: alternates are records 0,1,3,4,5,6,7,8 (ranks 0..7)
  int shown[9] = {0};
  for (uint32_t i = 0; i < 9; i++) shown[i] = rs_mods_alt_in_window(i, 2, 0);
  CHECK(shown[0] && shown[1] && !shown[2] && shown[3] && shown[4] && !shown[5] && !shown[8]);
  CHECK(rs_mods_alt_in_window(8, 2, 4) && !rs_mods_alt_in_window(0, 2, 1) && rs_mods_alt_in_window(1, 2, 1));
  CHECK_EQ(rs_mods_alt_scroll(0, 8, 1, 0), 1);
  CHECK_EQ(rs_mods_alt_scroll(4, 8, 1, 0), 4);  // the window ends at the last alternate
  CHECK_EQ(rs_mods_alt_scroll(0, 8, 0, 1), 0);
  CHECK_EQ(rs_mods_alt_scroll(3, 8, 0, 1), 2);
  CHECK_EQ(rs_mods_alt_scroll(0, 4, 1, 0), 0);  // four alternates: nothing to scroll
  char t[16];
  rs_mods_alt_label_tag(1, 0, 8, t, sizeof t); CHECK_EQ(strcmp(t, ""), 0);
  rs_mods_alt_label_tag(4, 0, 8, t, sizeof t); CHECK_EQ(strcmp(t, " (+4)"), 0);
  rs_mods_alt_label_tag(1, 2, 8, t, sizeof t); CHECK_EQ(strcmp(t, " (-2)"), 0);
  rs_mods_alt_label_tag(2, 2, 8, t, sizeof t); CHECK_EQ(strcmp(t, ""), 0);
  rs_mods_alt_label_tag(4, 4, 8, t, sizeof t); CHECK_EQ(strcmp(t, ""), 0);
  CHECK_EQ(rs_mods_coop_window_for(0, 8, 7), 0);  // eight rows fit
  CHECK_EQ(rs_mods_coop_window_for(0, 12, 3), 0);
  CHECK_EQ(rs_mods_coop_window_for(0, 12, 8), 1);
  CHECK_EQ(rs_mods_coop_window_for(5, 12, 6), 4);  // 6 is in rows 5..12 but the list ends at 4..11
  CHECK_EQ(rs_mods_coop_window_for(3, 12, 1), 1);
  CHECK_EQ(rs_mods_coop_window_for(0, 12, 11), 4);
  CHECK(rs_mods_coop_in_window(0, 8, 0) && rs_mods_coop_in_window(11, 8, 0));  // nothing to window
  CHECK(!rs_mods_coop_in_window(2, 12, 3) && rs_mods_coop_in_window(3, 12, 3) && rs_mods_coop_in_window(10, 12, 3) &&
        !rs_mods_coop_in_window(11, 12, 3));
  CHECK_EQ(rs_mods_coop_step(3, 12, 1), 4);
  CHECK_EQ(rs_mods_coop_step(0, 12, -1), 0);   // stops at the ends
  CHECK_EQ(rs_mods_coop_step(11, 12, 5), 11);
  CHECK_EQ(rs_mods_coop_step(5, 12, -9), 0);
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.arrangement3.States"), 3);
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.arrangement.States"), -1);
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.back"), -1);
  CHECK_EQ(rs_mods_coop_focus_index(NULL), -1);
}

// The same arithmetic at its edges: no alternates, exactly as many as the slots (no scroll), one more (the smallest
// scroll), the selected record first, last or not a record, the co-op list at exactly RS_MODS_COOP_ROWS and one more;
// then every list length up to twenty, scrolled from top to bottom and back
static void alt_window_edges(void) {
  char t[16];
  // no records, and a song of one arrangement: nothing shown, nothing to scroll, no tags
  CHECK(!rs_mods_alt_in_window(0, 0, 0));
  CHECK_EQ(rs_mods_alt_scroll(0, 0, 1, 0), 0);
  CHECK_EQ(rs_mods_alt_scroll(0, 0, 0, 1), 0);
  for (uint32_t s = 1; s <= 4; s++) {
    rs_mods_alt_label_tag(s, 0, 0, t, sizeof t);
    CHECK_EQ(t[0], 0);
  }
  // five records, four alternates: all shown, whichever is selected; no tag, no scroll
  for (uint32_t sel = 0; sel < 5; sel++)
    for (uint32_t i = 0; i < 5; i++) CHECK_EQ(rs_mods_alt_in_window(i, sel, 0), i != sel);
  CHECK_EQ(rs_mods_alt_scroll(0, 4, 1, 0), 0);
  rs_mods_alt_label_tag(4, 0, 4, t, sizeof t);
  CHECK_EQ(t[0], 0);
  // six records, five alternates, the selected one last: records 0..3, then 1..4
  CHECK(rs_mods_alt_in_window(0, 5, 0) && rs_mods_alt_in_window(3, 5, 0) && !rs_mods_alt_in_window(4, 5, 0));
  rs_mods_alt_label_tag(4, 0, 5, t, sizeof t);
  CHECK_EQ(strcmp(t, " (+1)"), 0);
  CHECK_EQ(rs_mods_alt_scroll(0, 5, 1, 0), 1);
  CHECK(!rs_mods_alt_in_window(0, 5, 1) && rs_mods_alt_in_window(4, 5, 1) && !rs_mods_alt_in_window(5, 5, 1));
  CHECK_EQ(rs_mods_alt_scroll(1, 5, 1, 0), 1);  // the last alternate is in the last slot
  rs_mods_alt_label_tag(1, 1, 5, t, sizeof t);
  CHECK_EQ(strcmp(t, " (-1)"), 0);
  rs_mods_alt_label_tag(4, 1, 5, t, sizeof t);
  CHECK_EQ(t[0], 0);
  CHECK_EQ(rs_mods_alt_scroll(1, 5, 0, 1), 0);
  // the selected one first: the window starts at record 1
  CHECK(!rs_mods_alt_in_window(0, 0, 0) && rs_mods_alt_in_window(1, 0, 0) && rs_mods_alt_in_window(4, 0, 0) &&
        !rs_mods_alt_in_window(5, 0, 0) && rs_mods_alt_in_window(5, 0, 1) && !rs_mods_alt_in_window(1, 0, 1));
  // a selection that is no record: every record is an alternate
  CHECK(rs_mods_alt_in_window(0, 0xffffffffu, 0) && rs_mods_alt_in_window(3, 0xffffffffu, 0) &&
        !rs_mods_alt_in_window(4, 0xffffffffu, 0));
  // both ways at once, and neither: a step one way (down first), or none
  CHECK_EQ(rs_mods_alt_scroll(1, 8, 1, 1), 2);
  CHECK_EQ(rs_mods_alt_scroll(1, 8, 0, 0), 1);
  // a tag in a buffer too small for it is cut, a buffer of none is left alone
  rs_mods_alt_label_tag(4, 0, 9, t, 3);
  CHECK_EQ(strcmp(t, " ("), 0);
  t[0] = 'x';
  rs_mods_alt_label_tag(4, 0, 9, t, 0);
  CHECK_EQ(t[0], 'x');
  rs_mods_alt_label_tag(4, 0, 1000, t, sizeof t);
  CHECK_EQ(strcmp(t, " (+996)"), 0);

  // every song of up to twenty arrangements, any one selected: from the top, Down to the end and Up back. At every
  // position the window shows min(4, the alternates left from there) of them, each alternate shown in exactly one slot
  // position, the tags count what is out of sight, and Down stops with the last alternate in the window
  for (uint32_t count = 0; count <= 20; count++)
    for (uint32_t sel = 0; sel < (count ? count : 1); sel++) {
      uint32_t alts = count ? count - 1 : 0, offset = 0, last = alts > 4 ? alts - 4 : 0, steps = 0;
      for (;;) {
        uint32_t shown = 0;
        for (uint32_t i = 0; i < count; i++) shown += (uint32_t)rs_mods_alt_in_window(i, sel, offset);
        CHECK_EQ(shown, alts - offset < 4 ? alts - offset : 4);
        uint32_t hidden = 0;
        char a[16], b[16];
        rs_mods_alt_label_tag(1, offset, alts, a, sizeof a);
        rs_mods_alt_label_tag(4, offset, alts, b, sizeof b);
        if (a[0]) hidden += (uint32_t)strtoul(a + 3, NULL, 10);
        if (b[0]) hidden += (uint32_t)strtoul(b + 3, NULL, 10);
        CHECK_EQ(hidden, alts - shown);
        CHECK_EQ(a[0] != 0, offset > 0);
        uint32_t next = rs_mods_alt_scroll(offset, alts, 1, 0);
        if (next == offset) break;
        CHECK_EQ(next, offset + 1);
        offset = next, steps++;
        CHECK(steps <= 20);
      }
      CHECK_EQ(offset, last);
      while (offset) {
        uint32_t next = rs_mods_alt_scroll(offset, alts, 0, 1);
        CHECK_EQ(next, offset - 1);
        offset = next;
      }
      CHECK_EQ(rs_mods_alt_scroll(0, alts, 0, 1), 0);
    }

  // the co-op list: none, eight (all shown, no window) and nine records (one row to scroll)
  CHECK_EQ(rs_mods_coop_window_for(0, 0, 0), 0);
  CHECK_EQ(rs_mods_coop_step(0, 0, 1), 0);
  CHECK_EQ(rs_mods_coop_step(0, 0, -1), 0);
  CHECK_EQ(rs_mods_coop_window_for(3, 8, 7), 0);  // a stale offset of a longer list
  for (uint32_t i = 0; i < 8; i++) CHECK(rs_mods_coop_in_window(i, 8, 0));
  CHECK_EQ(rs_mods_coop_window_for(0, 9, 7), 0);
  CHECK_EQ(rs_mods_coop_window_for(0, 9, 8), 1);
  CHECK_EQ(rs_mods_coop_window_for(1, 9, 0), 0);
  CHECK_EQ(rs_mods_coop_window_for(5, 9, 4), 1);  // an offset past the last window is pulled back to it
  CHECK_EQ(rs_mods_coop_window_for(0, 9, 20), 1); // a selection past the end: the last window
  CHECK(!rs_mods_coop_in_window(8, 9, 0) && rs_mods_coop_in_window(8, 9, 1) && !rs_mods_coop_in_window(0, 9, 1));
  CHECK_EQ(rs_mods_coop_step(7, 9, 1), 8);
  CHECK_EQ(rs_mods_coop_step(8, 9, 1), 8);
  CHECK_EQ(rs_mods_coop_step(1, 9, -1), 0);
  CHECK_EQ(rs_mods_coop_step(0, 9, 0), 0);
  // every list of up to twenty records, from every offset, onto every record: the window shows it, moved no further
  // than it has to (not at all when it is shown already), never past the last window
  for (uint32_t count = 1; count <= 20; count++) {
    uint32_t last = count > RS_MODS_COOP_ROWS ? count - RS_MODS_COOP_ROWS : 0;
    for (uint32_t from = 0; from <= count; from++)
      for (uint32_t sel = 0; sel < count; sel++) {
        uint32_t o = rs_mods_coop_window_for(from, count, sel), start = from > last ? last : from;
        CHECK(o <= last && rs_mods_coop_in_window(sel, count, o));
        if (count > RS_MODS_COOP_ROWS && rs_mods_coop_in_window(sel, count, start)) CHECK_EQ(o, start);
        else if (count > RS_MODS_COOP_ROWS) CHECK_EQ(o, sel < start ? sel : sel - RS_MODS_COOP_ROWS + 1);
      }
  }
  // the focused button's record: the digits after "arrangement", and nothing else
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.arrangement12.States"), 12);
  CHECK_EQ(rs_mods_coop_focus_index("arrangement0"), 0);
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.arrangement99999999.States"), -1);
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.altArrangementsP1_slot1.States"), -1);  // Learn a Song's slots: not co-op
  CHECK_EQ(rs_mods_coop_focus_index("Buttons.arrangementX1.States"), -1);
}

// The sound parameters the menus follow: the game's functions that change their list and the walk of it, each with a
// thread's own context and stack, as the game thread and the sound thread have them.
#ifdef RC_GUEST32
typedef uint32_t cache_stack;
#else
typedef uint64_t cache_stack;
#endif
typedef struct {
  rc_ctx c;         // (first: a function of the game's is given this, and finds the rest)
  cache_stack *sp;  // the return address's place, of a few words
  void (*middle)(void);  // what the next function does in its middle, once
} cache_thread;
static cache_thread game_thread, sound_thread;
static atomic_int cache_ran[NALL];
static uint8_t *cache_name;

static void cache_body(rc_ctx *c, int point) {
  const int change = point == CACHE_ADD || point == CACHE_DROP;
  const uint64_t sp = c->r[4];
  void (*const middle)(void) = ((cache_thread *)c)->middle;
  // the game gets its own arguments, whatever the hooks saw
#ifdef RC_GUEST32
  if (change) CHECK(rd((uint32_t)sp + 4) == obj_guest && (uint32_t)c->r[0] == as_game(cache_name));
  if (point == SERVICE_END) CHECK_EQ((uint32_t)c->r[1], obj_guest);
#else
  if (change) CHECK(as_host(c->r[7]) == obj && as_host(c->r[6]) == cache_name);
  if (point == SERVICE_END) CHECK(as_host(c->r[7]) == obj);
#endif
  atomic_fetch_add(&cache_ran[point], 1);
  ((cache_thread *)c)->middle = NULL;
  if (middle) middle();
  c->r[0] = 2;
#ifdef RC_GUEST32
  c->ret_to = rd((uint32_t)sp);
  c->r[4] = sp + 4 + (change ? 4 : 0);
#else
  c->r[4] = sp + 8;
#endif
}
static void o_cache_add(rc_ctx *c) { cache_body(c, CACHE_ADD); }
static void o_cache_drop(rc_ctx *c) { cache_body(c, CACHE_DROP); }
static void o_cache_update(rc_ctx *c) { cache_body(c, CACHE_UPDATE); }
static void o_service_end(rc_ctx *c) { cache_body(c, SERVICE_END); }

// A call of POINT as thread T makes it: how often the game's function ran in it
static int cache_call(cache_thread *t, int point) {
  static const rc_fn game[] = {o_cache_add, o_cache_drop, o_cache_update, o_service_end};
  const int before = atomic_load(&cache_ran[point]);
  t->sp[0] = (cache_stack)RET;
#ifdef RC_GUEST32
  const int change = point == CACHE_ADD || point == CACHE_DROP;  // (theirs has the service on the stack)
  t->sp[1] = change ? obj_guest : 0;
  t->c.r[4] = as_game(t->sp);
  t->c.r[0] = as_game(cache_name), t->c.r[1] = obj_guest, t->c.ret_to = 0;
#else
  t->c.r[4] = (uint64_t)(uintptr_t)t->sp;
  t->c.r[7] = point == CACHE_UPDATE ? 0 : (uint64_t)(uintptr_t)obj, t->c.r[6] = (uint64_t)(uintptr_t)cache_name;
#endif
  rc_hook_call(point, &t->c, game[point - CACHE_ADD]);
#ifdef RC_GUEST32
  CHECK_EQ(t->c.ret_to, RET);
  CHECK_EQ((uint32_t)t->c.r[4], as_game(t->sp) + (change ? 8 : 4));  // the function's own `ret`, run or left out
#else
  CHECK_EQ(t->c.r[4], (uint64_t)(uintptr_t)(t->sp + 1));
#endif
  if (point == SERVICE_END) CHECK_EQ(t->c.r[0], 2);
  return atomic_load(&cache_ran[point]) - before;
}

static void *a_walk(void *ran) {  // the sound thread's
  *(int *)ran = cache_call(&sound_thread, CACHE_UPDATE);
  return NULL;
}
static int walks_now;  // the walks that ran when the sound thread came by in the middle of a change
static void walk_now(void) {
  pthread_t t;
  CHECK(!pthread_create(&t, NULL, a_walk, &walks_now) && !pthread_join(t, NULL));  // (one that waited would never end)
}
static void end_drops(void) {  // the service's end takes a parameter out itself
  CHECK_EQ(cache_call(&game_thread, CACHE_DROP), 1);
}
static atomic_int walking, coming, changed_in_walk, came_alone;
static int changes_ran(void) { return cache_ran[CACHE_ADD] + cache_ran[CACHE_DROP] + cache_ran[SERVICE_END]; }
static void long_walk(void) {
  atomic_store(&walking, 1);
  while (!atomic_load(&coming)) usleep(100);  // (however long the game thread is kept from its processor)
  usleep(100000);  // it comes with a change, and waits
  changed_in_walk = changes_ran();
  atomic_store(&walking, 0);
}
static void nobody_walks(void) { came_alone = !atomic_load(&walking); }

static void sound_lock(int on) {
  alarm(60);  // (two that wait for each other: the test ends there, killed, and does not hang)
  cache_name = game_alloc(64);
  game_thread.c = sound_thread.c = *ctx;
  game_thread.sp = game_alloc(256), sound_thread.sp = game_alloc(256);
  game_thread.sp += 16, sound_thread.sp += 16;
  static const int changes[] = {CACHE_ADD, CACHE_DROP, SERVICE_END};
  for (int k = 0; k < 3; k++) {
    // a walk while the list changes is left out, at once; the next one runs
    walks_now = -1, game_thread.middle = walk_now;
    CHECK_EQ(cache_call(&game_thread, changes[k]), 1);
    CHECK_EQ(walks_now, !on);  // (the original: it walks a list that is changing)
    CHECK_EQ(cache_call(&sound_thread, CACHE_UPDATE), 1);
    if (!on) continue;
    // a change while the sound thread walks waits for the walk's end
    const int before = changes_ran();
    int ran = -1;
    pthread_t t;
    sound_thread.middle = long_walk, game_thread.middle = nobody_walks, came_alone = coming = 0;
    CHECK(!pthread_create(&t, NULL, a_walk, &ran));
    while (!atomic_load(&walking)) usleep(100);
    atomic_store(&coming, 1);
    CHECK_EQ(cache_call(&game_thread, changes[k]), 1);
    CHECK(!pthread_join(t, NULL));
    CHECK_EQ(ran, 1);
    CHECK_EQ(changed_in_walk, before);
    CHECK_EQ(came_alone, 1);
  }
  // the end may take a parameter out itself; and nothing is left taken after it
  game_thread.middle = end_drops;
  CHECK_EQ(cache_call(&game_thread, SERVICE_END), 1);
  walk_now();
  CHECK_EQ(walks_now, 1);
  alarm(0);
}

// With the switch off the points have no hook of the fix's: in a process of its own, as a hook is never taken back
static void sound_lock_off(void) {
  fflush(NULL);
  const pid_t p = fork();
  CHECK(p >= 0);
  if (!p) {
    no_switches();
    setenv("RS_MODS_LOG", "1", 1);
    setenv("RS_MODS_SOUND_LOCK", "0", 1);
    log_start();
    rs_mods_start();
    log_stop();
    CHECK_EQ(logged_lines("[rs-mods] lock on the menus' sound parameters: off"), 1);
    sound_lock(0);
    _exit(0);
  }
  int status = -1;
  CHECK_EQ(waitpid(p, &status, 0), p);
  CHECK_EQ(status, 0);
}

// The sound banks of a tone: the sound engine tells of one on its own thread, and the game hears of it on the game
// thread, before or after the tone system's work of a frame, in the order they came
#define BANKS_MOST 80
static struct { char name[160]; pthread_t by; int in_update; } bank_heard[BANKS_MOST];
static atomic_int banks_heard;
static int updating, heard_before;  // the tone system's work runs now; the banks heard of as it began
static uint8_t *bank_string;
static char *bank_text;

static void o_bank(rc_ctx *c) {
  char name[160];
#ifdef RC_GUEST32
  const uint8_t *s = as_host(rd((uint32_t)c->r[4] + 4));
#else
  const uint8_t *s = as_host(c->r[7]);
#endif
  const int inside = get_ptr(s + rc_off("efd_str_inline")) == (void *)(s + rc_off("efd_str_size"));
  const char *text = inside ? (const char *)s : get_ptr(s), *end = get_ptr(s + rc_off("efd_str_size"));
  CHECK(end - text == (long)strlen(text) && strlen(text) < sizeof name);
  strcpy(name, text);
  const int k = atomic_fetch_add(&banks_heard, 1);
  CHECK(k < BANKS_MOST);
  strcpy(bank_heard[k].name, name);
  bank_heard[k].by = pthread_self(), bank_heard[k].in_update = updating;
#ifdef RC_GUEST32
  c->ret_to = rd((uint32_t)c->r[4]), c->r[4] += 4;
#else
  c->r[4] += 8;
#endif
  c->r[0] = 77;
}
static void o_tones(rc_ctx *c) {
  void (*const middle)(void) = ((cache_thread *)c)->middle;
#ifdef RC_GUEST32
  CHECK_EQ((uint32_t)c->r[0], obj_guest);
#else
  CHECK(as_host(c->r[7]) == obj);
#endif
  updating = 1, heard_before = banks_heard;
  ((cache_thread *)c)->middle = NULL;
  if (middle) middle();
  updating = 0;
#ifdef RC_GUEST32
  c->ret_to = rd((uint32_t)c->r[4]), c->r[4] += 4;
#else
  c->r[4] += 8;
#endif
  c->r[0] = 2;
}
static void bank_or_tones(cache_thread *t, int point, uint64_t arg) {
  t->sp[0] = (cache_stack)RET;
#ifdef RC_GUEST32
  t->sp[1] = (cache_stack)arg;
  t->c.r[4] = as_game(t->sp), t->c.r[0] = arg, t->c.ret_to = 0;
#else
  t->c.r[4] = (uint64_t)(uintptr_t)t->sp, t->c.r[7] = (uint64_t)(uintptr_t)as_host(arg);
#endif
  rc_hook_call(point, &t->c, point == BANK ? o_bank : o_tones);
#ifdef RC_GUEST32
  CHECK_EQ(t->c.ret_to, RET);
  CHECK_EQ((uint32_t)t->c.r[4], as_game(t->sp) + 4);
#else
  CHECK_EQ(t->c.r[4], (uint64_t)(uintptr_t)(t->sp + 1));
#endif
}
static cache_thread again_thread;
static void bank_again(uint64_t name) { bank_or_tones(&again_thread, BANK, name); }  // the fix's own call of it
static void *bank_there(void *name) {  // the sound engine's thread: its string is gone after the call
  const size_t n = strlen(name);
  if (n < (size_t)rc_off("efd_str_size")) {
    strcpy((char *)bank_string, name);
    put_ptr(bank_string + rc_off("efd_str_size"), bank_string + n);
    put_ptr(bank_string + rc_off("efd_str_inline"), bank_string + rc_off("efd_str_size"));
  } else {
    strcpy(bank_text, name);
    put_ptr(bank_string, bank_text), put_ptr(bank_string + rc_off("efd_str_size"), bank_text + n);
    put_ptr(bank_string + rc_off("efd_str_inline"), bank_text + 256);
  }
  bank_or_tones(&sound_thread, BANK, as_game(bank_string));
  memset(bank_string, 0xee, 64), memset(bank_text, 0xee, 256);
  return NULL;
}
static void bank_comes(const char *name) {
  pthread_t t;
  CHECK(!pthread_create(&t, NULL, bank_there, (void *)(uintptr_t)name) && !pthread_join(t, NULL));
}
static void bank_in_the_middle(void) { bank_comes("amp_in_the_middle_of_it.bnk"); }

static void tone_banks(int on) {
  alarm(60);
  bank_string = game_alloc(64), bank_text = game_alloc(256);
  game_thread.c = sound_thread.c = again_thread.c = *ctx;
  cache_thread *const all[] = {&game_thread, &sound_thread, &again_thread};
  for (int k = 0; k < 3; k++) all[k]->sp = (cache_stack *)game_alloc(256) + 16, all[k]->middle = NULL;
  const pthread_t me = pthread_self();
  // two that came before a frame's work: heard of on the game thread, before it, in their order
  bank_comes("a.bnk"), bank_comes("pedal_germaniumdrive.bnk");
  CHECK_EQ(banks_heard, on ? 0 : 2);
  bank_or_tones(&game_thread, TONES, as_game(obj));
  CHECK_EQ(game_thread.c.r[0], 2);
  CHECK_EQ(banks_heard, 2);
  CHECK_EQ(heard_before, 2);
  CHECK(!strcmp(bank_heard[0].name, "a.bnk") && !strcmp(bank_heard[1].name, "pedal_germaniumdrive.bnk"));
  for (int k = 0; k < 2; k++) CHECK(!!pthread_equal(bank_heard[k].by, me) == on);
  // one that comes while the game asks for its banks: not until that is done, and in the same frame
  game_thread.middle = bank_in_the_middle;
  bank_or_tones(&game_thread, TONES, as_game(obj));
  CHECK_EQ(game_thread.c.r[0], 2);  // (what the work gave back, not the bank's call)
  CHECK_EQ(banks_heard, 3);
  CHECK(!strcmp(bank_heard[2].name, "amp_in_the_middle_of_it.bnk") && bank_heard[2].in_update == !on);
  CHECK(!!pthread_equal(bank_heard[2].by, me) == on);
  bank_or_tones(&game_thread, TONES, as_game(obj));  // and each once
  CHECK_EQ(banks_heard, 3);
  if (on) {
    // more than there is room for, and a name there is no room for: at once, as in the original
    char name[160];
    banks_heard = 0;
    for (int k = 0; k < 66; k++) snprintf(name, sizeof name, "bank%02d.bnk", k), bank_comes(name);
    CHECK_EQ(banks_heard, 2);
    memset(name, 'x', 150), strcpy(name + 150, ".bnk");
    bank_comes(name);
    CHECK_EQ(banks_heard, 3);
    CHECK(!strcmp(bank_heard[2].name, name) && !pthread_equal(bank_heard[2].by, me));
    bank_or_tones(&game_thread, TONES, as_game(obj));
    CHECK_EQ(banks_heard, 67);
    CHECK_EQ(heard_before, 67);
    for (int k = 0; k < 64; k++) {
      snprintf(name, sizeof name, "bank%02d.bnk", k);
      CHECK(!strcmp(bank_heard[3 + k].name, name));
    }
    bank_comes("after.bnk");  // and there is room again
    CHECK_EQ(banks_heard, 67);
    bank_or_tones(&game_thread, TONES, as_game(obj));
    CHECK_EQ(banks_heard, 68);
  }
  alarm(0);
}

// With the switch off, the original: the engine's thread tells the game, whatever that is doing. And with
// RS_MODS_LONG_PLAY off, the numbers of the game's archives are left alone
static void tone_banks_off(void) {
  fflush(NULL);
  const pid_t p = fork();
  CHECK(p >= 0);
  if (!p) {
    no_switches();
    setenv("RS_MODS_LOG", "1", 1);
    setenv("RS_MODS_TONE_BANKS", "0", 1);
    setenv("RS_MODS_LONG_PLAY", "0", 1);
    log_start();
    rs_mods_start();
    log_stop();
    CHECK_EQ(logged_lines("[rs-mods] tones' sound banks told on the game's thread: off"), 1);
    CHECK_EQ(logged_lines("[rs-mods] archives in one sitting: 100, as in the original"), 1);
    CHECK(!rc_edit_is_on("archive_numbers"));
    tone_banks(0);
    _exit(0);
  }
  int status = -1;
  CHECK_EQ(waitpid(p, &status, 0), p);
  CHECK_EQ(status, 0);
}

// the Microphone and Direct Connect device list: no Real Tone Cable, first, between or last; inline and heap
// names moved down whole, each with its own input index; nothing but cables: nothing
static void input_list(void) {
  const char *a[] = {"*Rocksmith USB Guitar Adapter", "Mic", "*Rocksmith USB Guitar Adapter", "A long interface name 1",
                     "B", "*C"};
  const char *a_left[] = {"Mic:11", "A long interface name 1:13", "B:14"};
  CHECK(list_run(a, 6, a_left, 3) == 3);
  const char *b[] = {"Mic", "A long interface name 1"};
  const char *b_left[] = {"Mic:10", "A long interface name 1:11"};
  CHECK(list_run(b, 2, b_left, 2) == 2);
  const char *c[] = {"*Rocksmith USB Guitar Adapter", "*C"};
  CHECK(list_run(c, 2, c, 0) == 0);
  CHECK(list_run(c, 0, c, 0) == 0);
}

int main(void) {
#ifdef RC_GUEST32
  CHECK(!rc32_mem_init());
  ctx = rc32_thread_ctx();
  esp0 = (uint32_t)ctx->r[4];
  obj_guest = rc32_alloc(256);
  obj = RC32_H(obj_guest);
  CHECK(!rc32_mem_commit(DATA, D_SIZE));
  data = RC32_H(DATA);
#else
  static rc_ctx c64;
  static uint8_t image[D_SIZE];
  ctx = &c64;
  obj = calloc(1, 256);
  data = image;
  rc_slide = (uint64_t)(uintptr_t)image - DATA;
  put_ptr(data + D_TONE, pt_database);
#endif
  // the image's data: the ten slots, and the two pointers to the profile keys' text
  binding = (int32_t *)(data + D_BINDING);
  strcpy((char *)data + D_TEXT_DIRECT, "DirectKey");
  strcpy((char *)data + D_TEXT_MIC, "MicKey");
  put_ptr(data + D_KEY_DIRECT, data + D_TEXT_DIRECT);
  put_ptr(data + D_KEY_MIC, data + D_TEXT_MIC);
  strcpy((char *)data + D_TEXT_MODE, "Mode");
  put_ptr(data + D_KEY_MODE, data + D_TEXT_MODE);
  put_ptr(data + D_NODE_VTABLE, as_host(ADDR(G_ADDREF)));  // the nodes' reference methods (the 32-bit runtime calls
  put_ptr(data + D_NODE_VTABLE + rc_guest_ptr_size, as_host(ADDR(G_RELEASE)));  // these; the 64-bit test dispatches by slot)
  input_obj = game_alloc(64);
  manager_obj = game_alloc(0x20 + 10 * 0x20);
  text_heap = game_alloc(TEXT_HEAP);
  // the file system objects: in Learn & Play's kind of image each has a vtable with the question's function
  uint8_t *vtable = game_alloc(64);
  put_ptr(vtable + rc_off("fs_exists_slot") * rc_guest_ptr_size, as_host(ADDR(FSEXISTS)));
  fs_whole = game_alloc(16);
  put_ptr(fs_whole, vtable);
  for (int k = 0; k < ARCHIVES; k++) put_ptr(fs_arch[k] = game_alloc(16), vtable);
  switches();
  log_lines();
  sound_lock_off();
  tone_banks_off();
  start();
  sound_lock(1);
  tone_banks(1);
  intro();
  ownership();
  saved_input();
  input_list();
  skip_tuner();
  menu_retry();
  alt_scroll();
  alt_coop();
  alt_window();
  alt_window_edges();
  manifests();
  mounting_edges();
  file_questions();
  overlay_names();
  open_file();
  players();
  players_scene();
  players_results();
  players_pause();
  players_names();
  players_layout();
  players_arrangement();
  player_inputs();
  printf("mods_shared: ok (%s)\n", rc_guest_ptr_size == 4 ? "32-bit guest" : "64-bit guest");
  return 0;
}
