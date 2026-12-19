cmake_minimum_required(VERSION 3.22)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DAW_VERSION_NUM)
string(STRIP "${DAW_VERSION_NUM}" DAW_VERSION_NUM)

set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(PeppeDaw VERSION ${DAW_VERSION_NUM}.0.0)
set(CMAKE_CXX_STANDARD 17)

# JUCE: cartella JUCE accanto al progetto principale, altrimenti scaricata
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE/CMakeLists.txt")
    add_subdirectory(../JUCE JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_gui_app(PeppeDaw
    PRODUCT_NAME "PeppeDaw"
    COMPANY_NAME "Peppe"
    BUNDLE_ID "com.peppe.daw"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Peppe Daw usa la scheda audio per registrare.")

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" PAF_VERSION_NUM)
string(STRIP "${PAF_VERSION_NUM}" PAF_VERSION_NUM)

file(GLOB SHINE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/shine/*.c")

target_sources(PeppeDaw PRIVATE
    Source/Main.cpp Source/Project.cpp Source/AudioEngine.cpp Source/PluginHost.cpp
    Source/ResourceCheck.cpp Source/StartScreen.cpp Source/ProjectView.cpp Source/Mixer.cpp
    Source/Exporter.cpp Source/AlsWriter.cpp
    ../Source/Engine.cpp ../Source/Profile.cpp ../Source/PluginProcessor.cpp ../Source/PluginEditor.cpp
    ${SHINE_SOURCES})

if(MSVC)
    set_source_files_properties(${SHINE_SOURCES} PROPERTIES COMPILE_DEFINITIONS "__attribute__(x)=")
endif()
set_source_files_properties(${SHINE_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

target_compile_definitions(PeppeDaw PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="Peppe Daw"
    JUCE_APPLICATION_VERSION_STRING="${DAW_VERSION_NUM}"
    DAW_VERSION_TEXT="V${DAW_VERSION_NUM}"
    PAF_VERSION_TEXT="V${PAF_VERSION_NUM}"
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_PLUGINHOST_LV2=0 JUCE_PLUGINHOST_LADSPA=0)

if(WIN32 AND DEFINED ASIO_SDK_DIR AND EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
    message(STATUS "ASIO abilitato: ${ASIO_SDK_DIR}")
    target_include_directories(PeppeDaw PRIVATE "${ASIO_SDK_DIR}/common")
    target_compile_definitions(PeppeDaw PRIVATE JUCE_ASIO=1)
endif()

target_link_libraries(PeppeDaw PRIVATE
    juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
