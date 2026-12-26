cmake_minimum_required(VERSION 3.22)

project(DeBreath VERSION 0.3.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# Pruebas del motor y herramienta de línea de comandos (sin JUCE, compilan en cualquier sistema).
enable_testing()
add_executable(BreathEngineTests tests/BreathEngineTests.cpp)
target_include_directories(BreathEngineTests PRIVATE Source)
add_test(NAME BreathEngineTests COMMAND BreathEngineTests)

add_executable(debreath-cli tools/debreath_cli.cpp)
target_include_directories(debreath-cli PRIVATE Source)

# -DDEBREATH_ENGINE_ONLY=ON compila solo lo anterior, sin descargar JUCE.
option(DEBREATH_ENGINE_ONLY "Compilar solo el motor, pruebas y CLI" OFF)
if(DEBREATH_ENGINE_ONLY)
    return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(DEBREATH_FORMATS AU Standalone)
else()
    set(DEBREATH_FORMATS VST3 Standalone)
endif()

juce_add_plugin(DeBreath
    COMPANY_NAME "Manuel"
    PLUGIN_MANUFACTURER_CODE Mnul
    PLUGIN_CODE Dbrt
    FORMATS ${DEBREATH_FORMATS}
    PRODUCT_NAME "DeBreath"
    BUNDLE_ID "com.manuel.debreath"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(DeBreath PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(DeBreath PRIVATE Source)

target_compile_definitions(DeBreath PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(DeBreath
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Captura de la interfaz en Linux/Windows para revisarla sin Logic (opcional).
option(DEBREATH_SNAPSHOT "Compilar debreath-snapshot" OFF)
if(DEBREATH_SNAPSHOT)
    juce_add_console_app(DeBreathSnapshot PRODUCT_NAME "debreath-snapshot")
    target_sources(DeBreathSnapshot PRIVATE tools/snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(DeBreathSnapshot PRIVATE Source)
    target_compile_definitions(DeBreathSnapshot PRIVATE
        JucePlugin_Name="DeBreath"
        JucePlugin_VersionString="${PROJECT_VERSION}"
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(DeBreathSnapshot PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
