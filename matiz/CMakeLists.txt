cmake_minimum_required(VERSION 3.22)
project(Matiz VERSION 1.4.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Pruebas del motor y de las ayudas (sin JUCE, en cualquier sistema). Por grupos, para lanzarlas a la vez.
enable_testing()
add_executable(MatizEngineTests tests/EngineTests.cpp)
target_include_directories(MatizEngineTests PRIVATE Source)
foreach(group RANGE 0 6)
    add_test(NAME MatizEngine${group} COMMAND MatizEngineTests ${group})
endforeach()
set_tests_properties(MatizEngine6 PROPERTIES RUN_SERIAL TRUE) # mide CPU
add_executable(MatizAssistTests tests/AssistTests.cpp)
target_include_directories(MatizAssistTests PRIVATE Source)
add_test(NAME MatizAssist COMMAND MatizAssistTests)

option(MATIZ_ENGINE_ONLY "Compilar solo el motor y sus pruebas" OFF)
if(MATIZ_ENGINE_ONLY)
    return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(MATIZ_FORMATS AU Standalone)
else()
    set(MATIZ_FORMATS VST3 Standalone)
endif()

include(Source/shared/Look.cmake)
juce_add_plugin(Matiz
    COMPANY_NAME "Manuel"
    PLUGIN_MANUFACTURER_CODE Mnul
    PLUGIN_CODE Mtiz
    FORMATS ${MATIZ_FORMATS}
    PRODUCT_NAME "Matiz"
    BUNDLE_ID "com.manuel.matiz"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Matiz PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Matiz PUBLIC Source)
target_compile_definitions(Matiz PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Matiz
    PRIVATE
        juce::juce_audio_utils
        LookFonts
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# Pruebas del plugin completo: guardar y reabrir, tiempo real frente a bounce, capturas de la interfaz.
add_executable(MatizPluginTests tests/PluginTests.cpp)
target_link_libraries(MatizPluginTests PRIVATE Matiz LookFonts juce::juce_audio_utils)
add_test(NAME MatizPluginTests COMMAND MatizPluginTests)
