cmake_minimum_required(VERSION 3.22)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DAW_VERSION_NUM)
string(STRIP "${DAW_VERSION_NUM}" DAW_VERSION_NUM)

set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(STUDIO_FREE "Compila PalcoDawLite - StudioFree (solo lo Studio, programma separato)" OFF)
if(STUDIO_FREE)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION_STUDIOFREE" DAW_VERSION_NUM)
    string(STRIP "${DAW_VERSION_NUM}" DAW_VERSION_NUM)
    set(APP PalcoDawLite-StudioFree)
    set(APP_TITLE "PalcoDawLite - StudioFree")
    set(APP_BUNDLE com.peppe.palcodawlite.studiofree)
else()
    set(APP PalcoDawLite)
    set(APP_TITLE "PalcoDaw Lite")
    set(APP_BUNDLE com.peppe.palcodawlite)
endif()

project(PalcoDawLite VERSION ${DAW_VERSION_NUM}.0.0)
set(CMAKE_CXX_STANDARD 17)

# JUCE: cartella JUCE accanto al progetto principale, altrimenti scaricata
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE/CMakeLists.txt")
    add_subdirectory(../JUCE JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(LINUX_HOST ON)      # Ubuntu: anche plugin LV2 e LADSPA, e scheda audio via JACK/PipeWire
endif()

juce_add_gui_app(${APP}
    PRODUCT_NAME "${APP}"
    COMPANY_NAME "Giuseppe Madonia"
    COMPANY_COPYRIGHT "(c) 2026 Giuseppe Madonia"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icona.png"
    BUNDLE_ID "${APP_BUNDLE}"
    DOCUMENT_EXTENSIONS pdaw
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "${APP_TITLE} usa la scheda audio per registrare.")

if(STUDIO_FREE)
    juce_add_binary_data(PalcoRemote SOURCES Resources/ableton12.xml Resources/ableton10.xml
        Resources/fonts/Inter-Medium.ttf Resources/fonts/Inter-SemiBold.ttf)
else()
    juce_add_binary_data(PalcoRemote SOURCES Remote/telecomando.html Resources/ableton12.xml Resources/ableton10.xml
        Resources/fonts/Inter-Medium.ttf Resources/fonts/Inter-SemiBold.ttf)
endif()

file(GLOB LAME_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/lame/*.c")

target_sources(${APP} PRIVATE
    Source/Main.cpp Source/Project.cpp Source/AudioEngine.cpp Source/PluginHost.cpp
    Source/ResourceCheck.cpp Source/StartScreen.cpp Source/ProjectView.cpp Source/Mixer.cpp Source/TrackLook.cpp
    Source/Exporter.cpp Source/AndroidExport.cpp Source/OurPlugins.cpp Source/AlsWriter.cpp Source/MidiWatch.cpp Source/Templates.cpp Source/EqEditor.cpp Source/EqPresets.cpp Source/Style.cpp
    Source/ProjectFiles.cpp Source/ProjectPack.cpp Source/PluginFix.cpp Source/PluginChooser.cpp Source/AudioImporter.cpp
    Source/SystemProbe.cpp Source/MidiEditor.cpp Source/Cleaner.cpp Source/CleanPanel.cpp Source/Lang.cpp
    ${LAME_SOURCES})
if(STUDIO_FREE)
    target_sources(${APP} PRIVATE Source/LangEn.cpp)
    target_compile_definitions(${APP} PRIVATE PALCO_STUDIO_FREE=1)
else()
    target_sources(${APP} PRIVATE Source/RemoteServer.cpp Source/RemoteControl.cpp Source/RemotePanel.cpp Source/WifiInfo.cpp Source/StressTest.cpp
        ThirdParty/qrcodegen/qrcodegen.cpp)
endif()

set_source_files_properties(${LAME_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_DEFINITIONS "HAVE_CONFIG_H=1;_USE_MATH_DEFINES=1")

target_compile_definitions(${APP} PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="${APP_TITLE}"
    JUCE_APPLICATION_VERSION_STRING="${DAW_VERSION_NUM}"
    DAW_VERSION_TEXT="V${DAW_VERSION_NUM}"
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_PLUGINHOST_LV2=$<BOOL:${LINUX_HOST}> JUCE_PLUGINHOST_LADSPA=$<BOOL:${LINUX_HOST}> JUCE_JACK=$<BOOL:${LINUX_HOST}> JUCE_JACK_CLIENT_NAME="${APP_TITLE}")

if(WIN32 AND DEFINED ASIO_SDK_DIR AND EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
    message(STATUS "ASIO abilitato: ${ASIO_SDK_DIR}")
    target_include_directories(${APP} PRIVATE "${ASIO_SDK_DIR}/common")
    target_compile_definitions(${APP} PRIVATE JUCE_ASIO=1)
endif()

if(APPLE)
    target_link_libraries(${APP} PRIVATE "-framework IOKit" "-framework CoreFoundation")
endif()

target_link_libraries(${APP} PRIVATE
    PalcoRemote
    juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
