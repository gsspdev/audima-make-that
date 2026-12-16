cmake_minimum_required(VERSION 3.22)

# The built-in camera tracker uses Apple's Vision hand-pose API (macOS 11+).
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(Drift VERSION 0.1.0 LANGUAGES C CXX OBJC OBJCXX)

if(NOT APPLE)
  message(FATAL_ERROR "The Drift plug-in currently builds on macOS only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# JUCE: use a local copy if there is one, otherwise fetch the pinned release.
set(DRIFT_JUCE_PATH "/Applications/JUCE" CACHE PATH "Folder containing JUCE (its CMakeLists.txt)")
if(EXISTS "${DRIFT_JUCE_PATH}/CMakeLists.txt")
  message(STATUS "Drift: using JUCE at ${DRIFT_JUCE_PATH}")
  add_subdirectory("${DRIFT_JUCE_PATH}" juce EXCLUDE_FROM_ALL)
else()
  message(STATUS "Drift: no JUCE at ${DRIFT_JUCE_PATH}; fetching JUCE 8.0.8 from GitHub")
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.8 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(Drift
  PRODUCT_NAME "Drift"
  COMPANY_NAME "Drift"
  BUNDLE_ID "com.driftinstrument.drift"
  PLUGIN_MANUFACTURER_CODE Drft
  PLUGIN_CODE Drif
  FORMATS VST3 AU
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  VST3_CATEGORIES Instrument Synth
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Drift PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginEditor.cpp
  Source/HandLink.cpp
  Source/CameraTracker.mm)
set_source_files_properties(Source/CameraTracker.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")

# JUCE can let a VST3 receive control changes from the host by adding 2,080 extra parameters
# (one per controller per channel). Live only fills in a device's parameters automatically,
# and so only puts them on Push's encoders, for plug-ins with 64 or fewer, so this stays off.
# Controllers that send control changes are read directly instead (Source/ControllerLinks.h).
option(DRIFT_VST3_MIDI_CC_PARAMETERS "Receive host MIDI CCs in the VST3 via extra parameters" OFF)
if(DRIFT_VST3_MIDI_CC_PARAMETERS)
  target_compile_definitions(Drift PUBLIC JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=1)
else()
  target_compile_definitions(Drift PUBLIC JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)
endif()

target_compile_definitions(Drift PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Drift
  PRIVATE
    juce::juce_audio_utils
    juce::juce_audio_devices
    "-framework AVFoundation"
    "-framework Vision"
    "-framework CoreMedia"
    "-framework CoreVideo"
  PUBLIC
    juce::juce_recommended_config_flags)

# The browser hand tracker (page + MediaPipe) travels inside each plug-in bundle, and the
# plug-in serves it from there. Adding files changes the bundle, so it is re-signed (ad hoc).
set(DRIFT_MEDIAPIPE "${CMAKE_CURRENT_SOURCE_DIR}/../vendor/mediapipe")
foreach(format VST3 AU)
  set(resources "$<TARGET_BUNDLE_DIR:Drift_${format}>/Contents/Resources/tracker")
  add_custom_command(TARGET Drift_${format} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/tracker" "${resources}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${resources}/vendor/wasm"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${DRIFT_MEDIAPIPE}/vision_bundle.mjs" "${DRIFT_MEDIAPIPE}/hand_landmarker.task" "${resources}/vendor"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${DRIFT_MEDIAPIPE}/wasm/vision_wasm_internal.js" "${DRIFT_MEDIAPIPE}/wasm/vision_wasm_internal.wasm" "${resources}/vendor/wasm"
    COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:Drift_${format}>"
    COMMENT "Drift ${format}: bundling the browser tracker and signing"
    VERBATIM)
endforeach()

# ---- tests ---------------------------------------------------------------------------------
# The engine, controller maps and synth have no JUCE dependency, so this builds in seconds.
add_executable(drift_tests Tests/tests.cpp)
target_include_directories(drift_tests PRIVATE Source)

# Loads the built VST3 the way a host does and checks MIDI in, MIDI out and audio.
juce_add_console_app(drift_host_test PRODUCT_NAME "drift_host_test")
target_sources(drift_host_test PRIVATE Tests/host_test.cpp)
target_compile_definitions(drift_host_test PRIVATE
  JUCE_PLUGINHOST_VST3=1
  JUCE_PLUGINHOST_AU=1
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(drift_host_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_dependencies(drift_host_test Drift_VST3)

# Renders the editor to a PNG (no DAW needed): drift_ui_snapshot out.png
juce_add_console_app(drift_ui_snapshot PRODUCT_NAME "drift_ui_snapshot")
target_sources(drift_ui_snapshot PRIVATE Tests/ui_snapshot.cpp)
target_compile_definitions(drift_ui_snapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(drift_ui_snapshot PRIVATE Drift juce::juce_audio_utils)
set_target_properties(drift_ui_snapshot PROPERTIES EXCLUDE_FROM_ALL TRUE) # developer tool: build it by name
