cmake_minimum_required(VERSION 3.22)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PAF_VERSION_NUM)
string(STRIP "${PAF_VERSION_NUM}" PAF_VERSION_NUM)

set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(PeppeAntiFeedback VERSION ${PAF_VERSION_NUM}.0.0)
set(CMAKE_CXX_STANDARD 17)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(PAF_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND PAF_FORMATS AU)
endif()

juce_add_plugin(PeppeAntiFeedback
    COMPANY_NAME "Giuseppe Madonia"
    COMPANY_COPYRIGHT "(c) 2026 Giuseppe Madonia"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icona.png"
    BUNDLE_ID "com.peppe.antifeedback"
    PLUGIN_MANUFACTURER_CODE Pepp
    PLUGIN_CODE Paf1
    PRODUCT_NAME "PeppeAntiFeedback"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "PeppeAntiFeedback usa l'ingresso audio per eliminare il Larsen."
    VST3_CATEGORIES Fx EQ
    VST3_AUTO_MANIFEST FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    FORMATS ${PAF_FORMATS})

target_sources(PeppeAntiFeedback PRIVATE
    Source/Engine.cpp Source/Profile.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Look.cpp Source/Touch.cpp)

juce_add_binary_data(PafRisorse SOURCES Resources/fonts/Inter-Medium.ttf Resources/fonts/Inter-SemiBold.ttf)

target_compile_definitions(PeppeAntiFeedback PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 PAF_VERSION_TEXT="V${PAF_VERSION_NUM}")

if(WIN32 AND DEFINED ASIO_SDK_DIR AND EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
    message(STATUS "ASIO abilitato: ${ASIO_SDK_DIR}")
    target_include_directories(PeppeAntiFeedback PRIVATE "${ASIO_SDK_DIR}/common")
    target_compile_definitions(PeppeAntiFeedback PUBLIC JUCE_ASIO=1)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(PeppeAntiFeedback PUBLIC JUCE_JACK=1 JUCE_JACK_CLIENT_NAME="PeppeAntiFeedback")
endif()

target_link_libraries(PeppeAntiFeedback PRIVATE PafRisorse
    juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
