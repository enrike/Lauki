cmake_minimum_required(VERSION 3.22)

# macOS: minimum version (for a universal build pass -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
# Windows: static C++ runtime (no Visual C++ redistributable needed)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(Lauki VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE (AGPLv3, compatible with Lauki's GPLv3). To use a local copy:
#   cmake -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.6
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Formats: Standalone + VST3 + LV2 everywhere, AU on macOS (as in Slicer and the ixi-juce-guide; Lauki also keeps LV2
# on Windows and macOS).
set(LAUKI_FORMATS Standalone VST3 LV2)
if(APPLE)
    list(APPEND LAUKI_FORMATS AU)
endif()

juce_add_plugin(Lauki
    PRODUCT_NAME "Lauki"
    COMPANY_NAME "ixi audio"
    COMPANY_WEBSITE "https://www.ixi-audio.net"
    BUNDLE_ID net.ixi-audio.lauki
    PLUGIN_MANUFACTURER_CODE Ixia
    PLUGIN_CODE Lauk
    FORMATS ${LAUKI_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    LV2URI "https://www.ixi-audio.net/lauki"
    COPY_PLUGIN_AFTER_BUILD FALSE)

set(LAUKI_SOURCES
    plugin/Source/dsp/LaukiDSP.cpp
    plugin/Source/Model.cpp
    plugin/Source/SampleRecorder.cpp
    plugin/Source/PluginProcessor.cpp
    plugin/Source/PluginEditor.cpp
    plugin/Source/ixi/standalone/FullScreen.cpp
    plugin/Source/ui/LaukiLookAndFeel.cpp
    plugin/Source/ui/ArenaComponent.cpp
    plugin/Source/ui/InspectorComponent.cpp
    plugin/Source/ui/TopBar.cpp)
# own Standalone app (Options menu = Audio/MIDI Settings only); compiles to nothing outside the Standalone
target_sources(Lauki PRIVATE ${LAUKI_SOURCES} plugin/Source/StandaloneApp.cpp)
# JuceHeader.h: the files copied from ixi-juce-guide templates/ include it, and are kept identical to the guide
juce_generate_juce_header(Lauki)

# the four presets inside the app (ixi-juce-guide §5 "Presets"): BinaryData::_1_Calm_json ...
juce_add_binary_data(LaukiAssets SOURCES plugin/Resources/ixi_logo.png
    plugin/Resources/brickslow.flac   # the sound of the first start
    "presets/1 Calm.json" "presets/2 Rhythm.json" "presets/3 Melody.json" "presets/4 Extreme.json")

set(LAUKI_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    LAUKI_VERSION="${PROJECT_VERSION}")   # shown next to the title (same as the tag, see CLAUDE.md)
target_compile_definitions(Lauki PUBLIC ${LAUKI_DEFINITIONS} JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
# Linux Standalone: JACK as well as ALSA, so with PipeWire (pipewire-jack) or jackd Lauki is a client of its own
# in qpwgraph / Helvum / Carla. JUCE loads libjack at run time (no new dependency); the headers come from libjack-dev.
if(UNIX AND NOT APPLE)
    target_compile_definitions(Lauki PUBLIC JUCE_JACK=1)
endif()

target_link_libraries(Lauki
    PRIVATE
        LaukiAssets
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# DSP tests (no JUCE dependency)
option(LAUKI_BUILD_TESTS "Build DSP tests" ON)
if(LAUKI_BUILD_TESTS)
    add_executable(lauki_dsp_tests plugin/tests/dsp_tests.cpp plugin/Source/dsp/LaukiDSP.cpp)
    enable_testing()
    add_test(NAME dsp_44k COMMAND lauki_dsp_tests 44100)
    add_test(NAME dsp_48k COMMAND lauki_dsp_tests 48000)
    add_test(NAME dsp_96k COMMAND lauki_dsp_tests 96000)

    # Integration test: Processor + Model + Editor (needs an X server, e.g. xvfb-run)
    juce_add_gui_app(lauki_plugin_tests PRODUCT_NAME "lauki_plugin_tests")
    target_sources(lauki_plugin_tests PRIVATE
        plugin/tests/plugin_tests.cpp
        ${LAUKI_SOURCES})
    if(NOT MSVC)   # a processor (200 KB) goes on the heap: MSVC adds up the locals of a function and Windows gives 1 MB of stack
        set_source_files_properties(plugin/tests/plugin_tests.cpp PROPERTIES COMPILE_OPTIONS "-Werror=frame-larger-than=200000")
    endif()
    juce_generate_juce_header(lauki_plugin_tests)
    target_compile_definitions(lauki_plugin_tests PRIVATE ${LAUKI_DEFINITIONS} JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(lauki_plugin_tests PRIVATE LaukiAssets
        juce::juce_audio_utils juce::juce_audio_formats
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    add_test(NAME plugin_integration COMMAND lauki_plugin_tests)

    # Test host: loads the built VST3 and LV2 binaries (like a DAW)
    juce_add_gui_app(lauki_host_tests PRODUCT_NAME "lauki_host_tests")
    target_sources(lauki_host_tests PRIVATE plugin/tests/host_tests.cpp)
    target_compile_definitions(lauki_host_tests PRIVATE
        JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_LV2=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(lauki_host_tests PRIVATE
        juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics
        juce::juce_recommended_config_flags)
    add_dependencies(lauki_host_tests Lauki_VST3 Lauki_LV2)
    add_test(NAME host_vst3_lv2 COMMAND lauki_host_tests
        "$<GENEX_EVAL:$<TARGET_PROPERTY:Lauki_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
        "$<GENEX_EVAL:$<TARGET_PROPERTY:Lauki_LV2,JUCE_PLUGIN_ARTEFACT_FILE>>")
endif()
