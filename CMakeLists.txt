cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

project(Quell VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(QUELL_COPY_AFTER_BUILD "Install the plugin into the user's VST3 folder after building" OFF)
option(QUELL_BUILD_TOOLS "Build the UI snapshot tool" ON)
set(QUELL_JUCE_TAG "9.0.7" CACHE STRING "JUCE version fetched when no local ./JUCE checkout exists")

# Use ./JUCE if it has been cloned next to this file, otherwise fetch it.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${QUELL_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(QUELL_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/dsp/ResonanceEngine.h)

set(QUELL_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)

juce_add_plugin(Quell
    PRODUCT_NAME "Quell"
    COMPANY_NAME "Quell Audio"
    BUNDLE_ID "com.quellaudio.quell"
    PLUGIN_MANUFACTURER_CODE Qlla
    PLUGIN_CODE Quel
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx Dynamics EQ
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Quell PRIVATE ${QUELL_SOURCES})
target_compile_definitions(Quell PUBLIC ${QUELL_DEFINITIONS})
target_link_libraries(Quell
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# JUCE writes moduleinfo.json into the bundle after signing it, which leaves the signature's
# resource seal stale. Re-sign (ad hoc) as the last build step, then optionally install.
if(APPLE)
    get_target_property(QUELL_VST3_BUNDLE Quell_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    add_custom_command(TARGET Quell_VST3 POST_BUILD
        COMMAND codesign --force --deep --sign - "${QUELL_VST3_BUNDLE}"
        COMMENT "Signing Quell.vst3 (ad hoc)"
        VERBATIM)

    if(QUELL_COPY_AFTER_BUILD)
        set(QUELL_VST3_DIR "$ENV{HOME}/Library/Audio/Plug-Ins/VST3")
        add_custom_command(TARGET Quell_VST3 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${QUELL_VST3_DIR}"
            COMMAND ${CMAKE_COMMAND} -E rm -rf "${QUELL_VST3_DIR}/Quell.vst3"
            COMMAND ditto "${QUELL_VST3_BUNDLE}" "${QUELL_VST3_DIR}/Quell.vst3"
            COMMENT "Installing Quell.vst3 into ${QUELL_VST3_DIR}"
            VERBATIM)
    endif()
endif()

# Offline DSP tests (no JUCE needed)
add_executable(quell_engine_test Tests/engine_test.cpp)

# Renders the editor to a PNG, for checking the UI without a host
if(QUELL_BUILD_TOOLS)
    juce_add_console_app(QuellSnapshot PRODUCT_NAME "QuellSnapshot")
    target_sources(QuellSnapshot PRIVATE Tools/snapshot.cpp ${QUELL_SOURCES})
    target_compile_definitions(QuellSnapshot PRIVATE ${QUELL_DEFINITIONS})
    target_link_libraries(QuellSnapshot
        PRIVATE
            juce::juce_audio_utils
            juce::juce_recommended_config_flags)

    # Loads the built .vst3 through JUCE's VST3 host, the way a DAW would
    juce_add_console_app(QuellHostTest PRODUCT_NAME "QuellHostTest")
    target_sources(QuellHostTest PRIVATE Tools/host_test.cpp)
    target_compile_definitions(QuellHostTest PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(QuellHostTest
        PRIVATE
            juce::juce_audio_processors
            juce::juce_gui_basics
            juce::juce_recommended_config_flags)
    add_dependencies(QuellHostTest Quell_VST3)
endif()
