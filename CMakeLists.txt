cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
project(DA2Mastering VERSION 1.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Point JUCE_DIR at an existing checkout to build offline
set(JUCE_DIR "" CACHE PATH "Local JUCE checkout")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

set(FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND FORMATS AU)
endif()

# The manifest helper has to run on the build machine, so it is skipped when cross-compiling
set(VST3_MANIFEST TRUE)
if(CMAKE_CROSSCOMPILING)
    set(VST3_MANIFEST FALSE)
endif()

juce_add_plugin(DA2Mastering
    VST3_AUTO_MANIFEST ${VST3_MANIFEST}
    PRODUCT_NAME "DA-2 Mastering DAC"
    COMPANY_NAME "Reference Audio"
    BUNDLE_ID com.referenceaudio.da2mastering
    PLUGIN_MANUFACTURER_CODE RfAu
    PLUGIN_CODE Da2m
    FORMATS ${FORMATS}
    VST3_CATEGORIES Fx Mastering
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(DA2Assets NAMESPACE Assets SOURCES
    Assets/faceplate_off.png
    Assets/faceplate_on.png
    Assets/layout.json
    Faceplate/fonts/BarlowCondensed-Medium.ttf)

target_sources(DA2Mastering PRIVATE Source/Plugin.cpp Source/Editor.cpp)
target_compile_definitions(DA2Mastering PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(DA2Mastering
    PRIVATE DA2Assets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(render Tests/render.cpp)
target_compile_features(render PRIVATE cxx_std_17)

juce_add_console_app(hosttest PRODUCT_NAME hosttest)
target_sources(hosttest PRIVATE Tests/hosttest.cpp)
juce_generate_juce_header(hosttest)
target_compile_definitions(hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(hosttest PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_recommended_config_flags)
