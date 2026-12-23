cmake_minimum_required(VERSION 3.22)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" V)
string(STRIP "${V}" V)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(PeppeAmp VERSION ${V}.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(PAMP_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE" CACHE PATH "JUCE 8.0.4")
set(PAMP_NAM "${CMAKE_CURRENT_SOURCE_DIR}/../NeuralAmpModelerCore" CACHE PATH "motore NAM (con Dependencies/eigen)")
add_subdirectory("${PAMP_JUCE}" JUCE)

# motore: compilato sempre alla massima velocita, senza istruzioni AVX (il tablet Atom non le ha)
file(GLOB NAM_SRC "${PAMP_NAM}/NAM/*.cpp" "${PAMP_NAM}/NAM/wavenet/*.cpp" "${PAMP_NAM}/NAM/standard/a2/*.cpp")
add_library(namcore OBJECT ${NAM_SRC})
target_include_directories(namcore PUBLIC "${PAMP_NAM}" "${PAMP_NAM}/Dependencies/nlohmann")
target_include_directories(namcore SYSTEM PUBLIC "${PAMP_NAM}/Dependencies/eigen")
target_compile_definitions(namcore PUBLIC NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST NOMINMAX WIN32_LEAN_AND_MEAN)
set_target_properties(namcore PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
if(MSVC)
    target_compile_options(namcore PRIVATE $<$<CONFIG:Release>:/O2>)
    target_compile_options(namcore PUBLIC /bigobj)
else()
    target_compile_options(namcore PRIVATE $<$<CONFIG:Release>:-O3>)
endif()

set(F VST3 Standalone)
if(APPLE)
    list(APPEND F AU)
endif()
juce_add_plugin(PeppeAmp
    COMPANY_NAME "Giuseppe Madonia"
    COMPANY_COPYRIGHT "(c) 2026 Giuseppe Madonia"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icona.png"
    BUNDLE_ID "com.peppe.peppeamp"
    PLUGIN_MANUFACTURER_CODE Pepp
    PLUGIN_CODE Pam1
    PRODUCT_NAME "PeppeAmp"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Peppe Amp usa l'ingresso audio per la chitarra."
    VST3_CATEGORIES Fx Distortion Mono
    VST3_AUTO_MANIFEST FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    FORMATS ${F})
target_sources(PeppeAmp PRIVATE Source/AmpModel.cpp Source/Processor.cpp Source/Editor.cpp)
# i pezzi del motore si registrano da soli all'avvio: vanno messi nei programmi finali, altrimenti il linker li scarta
foreach(T ${F})
    target_sources(PeppeAmp_${T} PRIVATE $<TARGET_OBJECTS:namcore>)
endforeach()
target_include_directories(PeppeAmp PRIVATE $<TARGET_PROPERTY:namcore,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(PeppeAmp PRIVATE $<TARGET_PROPERTY:namcore,INTERFACE_COMPILE_DEFINITIONS>)
target_compile_definitions(PeppeAmp PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0 PAMP_VERSION_NUM=${V})
if(WIN32 AND DEFINED ASIO_SDK_DIR AND EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
    message(STATUS "ASIO abilitato")
    target_include_directories(PeppeAmp PRIVATE "${ASIO_SDK_DIR}/common")
    target_compile_definitions(PeppeAmp PUBLIC JUCE_ASIO=1)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(PeppeAmp PUBLIC JUCE_JACK=1 JUCE_JACK_CLIENT_NAME="PeppeAmp")
endif()
target_link_libraries(PeppeAmp PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

option(PAMP_TEST "programma di prova del suono" OFF)
if(PAMP_TEST)
    juce_add_console_app(pamptest)
    target_sources(pamptest PRIVATE tools/prova.cpp Source/AmpModel.cpp Source/Processor.cpp $<TARGET_OBJECTS:namcore>)
    target_include_directories(pamptest PRIVATE Source $<TARGET_PROPERTY:namcore,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(pamptest PRIVATE $<TARGET_PROPERTY:namcore,INTERFACE_COMPILE_DEFINITIONS> JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 PAMP_VERSION_NUM=${V} PAMP_TESTING=1 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(pamptest PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()
