cmake_minimum_required(VERSION 3.22)

project(MateoDAW VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# static runtime: no Visual C++ redistributable needed on the target PC
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT DEFINED JUCE_DIR)
    set(JUCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/JUCE)
endif()
add_subdirectory(${JUCE_DIR} JUCE)

juce_add_gui_app(MateoDAW
    PRODUCT_NAME  "Mateo DAW"
    COMPANY_NAME  "Mateo"
    VERSION       0.1.0
    ICON_BIG      ${CMAKE_CURRENT_SOURCE_DIR}/icon.png)

target_sources(MateoDAW PRIVATE
    Main.cpp
    Engine.cpp
    ArrangeView.cpp
    MixerView.cpp
    MainComponent.cpp)

# ---- ASIO (Steinberg ASIO SDK is not redistributable: put asio.h, asiosys.h, iasiodrv.h next to this file) ----
set(MATEO_ASIO_DIR "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/iasiodrv.h")
    set(MATEO_ASIO_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/asiosdk/common/iasiodrv.h")
    set(MATEO_ASIO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/asiosdk/common")
endif()

if(MATEO_ASIO_DIR)
    message(STATUS "ASIO SDK found in ${MATEO_ASIO_DIR} - building with ASIO")
    target_include_directories(MateoDAW PRIVATE "${MATEO_ASIO_DIR}")
    target_compile_definitions(MateoDAW PRIVATE JUCE_ASIO=1)
else()
    message(WARNING "ASIO SDK not found - building WITHOUT ASIO (WASAPI / DirectSound only)")
endif()

target_compile_definitions(MateoDAW PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:MateoDAW,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:MateoDAW,JUCE_VERSION>")

target_link_libraries(MateoDAW
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
