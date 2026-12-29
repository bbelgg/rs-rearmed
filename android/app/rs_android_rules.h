// The offline rule's decisions of the app, plain C so that a test holds a release's and a test build's to them
// (android/test/rules_test.c). A build for tests is one compiled with RS_ANDROID_TEST; no switch makes one of a
// release.
#ifndef RS_ANDROID_RULES_H
#define RS_ANDROID_RULES_H

extern const int rs_android_test_build;
// May the game start? FILTER_SET: the network guard's system-call filter is in force. Without it a release never
// starts. A test build does where CPU, the system's own processor (ro.product.cpu.abi), is an x86: an emulator that
// translates the app's arm64 code, whose kernel sees other calls than the code makes.
int rs_android_rules_start(int filter_set, const char *cpu);
// A test build's switches, HOME/debug.env: a line NAME=VALUE each. None that weakens the network guard or keeps the
// stored login. A release doesn't open the file.
int rs_android_rules_switch(const char *name);  // may the file set NAME?
void rs_android_rules_switches(const char *home);
#endif
