# The audio code both editions share. Its sources go into the Mac build's override module
# (tools/ws7/recomp/overrides/build.sh) and Learn & Play's libwinaudio.a (win-x86/shims/audio/Makefile); here
# only the tests, on the host's architecture.
set(RS_AUDIO_SOURCES rs_audio_input.c rs_audio_host.c rs_audio_fake.c)
set(RS_AUDIO_FRAMEWORKS "-framework CoreAudio" "-framework CoreFoundation")
add_executable(rs_audio_input_test test/rs_audio_input_test.c ${RS_AUDIO_SOURCES})
target_include_directories(rs_audio_input_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rs_audio_input_test PRIVATE ${RS_AUDIO_FRAMEWORKS})
add_test(NAME audio.input COMMAND rs_audio_input_test)
# the test input (rs_audio_fake.h): runs its device for about a second; --off without the switch; --live fed by a
# made-up capture for 3 s; --cables two cables (RS_AUDIO_FAKE_CABLES) at once
add_executable(rs_audio_fake_test test/rs_audio_fake_test.c ${RS_AUDIO_SOURCES})
target_include_directories(rs_audio_fake_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rs_audio_fake_test PRIVATE ${RS_AUDIO_FRAMEWORKS})
add_test(NAME audio.fake COMMAND rs_audio_fake_test)
add_test(NAME audio.fake.off COMMAND rs_audio_fake_test --off)
add_test(NAME audio.fake.live COMMAND rs_audio_fake_test --live)
add_test(NAME audio.fake.cables COMMAND rs_audio_fake_test --cables)
# the inputs' levels of the Mac game's device list (tools/ws7/recomp/overrides/src/audio_devs.c), kept by input when
# another takes the live test input's place
rs_target_names(mac-x64 rsa_target_dir)
add_executable(rs_audio_level_test test/rs_audio_level_test.c
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides/src/audio_devs.c ${RS_AUDIO_SOURCES})
target_include_directories(rs_audio_level_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${rsa_target_dir}
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides/src
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/runtime)
target_link_libraries(rs_audio_level_test PRIVATE ${RS_AUDIO_FRAMEWORKS})
add_test(NAME audio.level COMMAND rs_audio_level_test)
# the Mac game's sound rendered when the output asks for it (tools/ws7/recomp/overrides/src/audio_ask.c, audio_out.c)
add_executable(rs_audio_ask_test test/rs_audio_ask_test.c
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides/src/audio_ask.c
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides/src/audio_out.c ${RS_AUDIO_SOURCES})
target_include_directories(rs_audio_ask_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${rsa_target_dir}
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides/src
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/runtime)
target_link_libraries(rs_audio_ask_test PRIVATE "-framework AudioToolbox" ${RS_AUDIO_FRAMEWORKS})
add_test(NAME audio.ask COMMAND rs_audio_ask_test)
# what the Mac game queues of a guitar input's buffers, with a smaller block too (overrides/src/audio_chan.c)
add_executable(rs_audio_slot_test test/rs_audio_slot_test.c ${RS_AUDIO_SOURCES})
target_include_directories(rs_audio_slot_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${rsa_target_dir}
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/overrides/src
  ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/runtime)
target_link_libraries(rs_audio_slot_test PRIVATE ${RS_AUDIO_FRAMEWORKS})
add_test(NAME audio.slot COMMAND rs_audio_slot_test)
# which USB input the iOS audio session is asked for (ios/compat/rs_usb_pick.h), without a session
add_executable(rs_usb_pick_test test/rs_usb_pick_test.c)
target_include_directories(rs_usb_pick_test PRIVATE ${CMAKE_SOURCE_DIR}/ios/compat)
add_test(NAME audio.ios.pick COMMAND rs_usb_pick_test)
