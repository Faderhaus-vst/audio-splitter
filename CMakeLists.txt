cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: die fertige .exe läuft ohne extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird von release.ps1 hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(AudioSplitter VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)

juce_add_gui_app(AudioSplitter
    PRODUCT_NAME "Audio Splitter"
    COMPANY_NAME "Faderhaus"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.svg"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon_small.svg"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

# Icon für das Symbol im Infobereich
juce_add_binary_data(AudioSplitterData SOURCES Resources/icon_small.svg)

# Gemeinsames Designsystem (Schrift, Farben, Formen, Icons) + Kontrast-Test
design_system_add(AudioSplitter)
design_system_add_test()

target_sources(AudioSplitter
    PRIVATE
        Source/Main.cpp
        Source/SplitterEngine.cpp
        Source/MainComponent.cpp
        Source/Platform.cpp
        Source/Lang.cpp
        Source/UiCommon.cpp
        Source/ui/FhKit.cpp
        Source/ui/FhLookAndFeel.cpp)

target_compile_definitions(AudioSplitter
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_ASIO=0
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=0
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:AudioSplitter,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:AudioSplitter,JUCE_VERSION>")

target_link_libraries(AudioSplitter
    PRIVATE
        AudioSplitterData
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Test für den Taktausgleich (läuft im Release-Workflow vor dem Bauen der App)
juce_add_console_app(DriftTest PRODUCT_NAME "DriftTest")
target_sources(DriftTest PRIVATE Tests/DriftTest.cpp)
target_compile_definitions(DriftTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(DriftTest
    PRIVATE
        juce::juce_audio_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(MSVC)
    target_compile_options(AudioSplitter PRIVATE /utf-8)
    target_compile_options(DriftTest PRIVATE /utf-8)
endif()

# Prüfung der Zweisprachigkeit ("keine fehlende Übersetzung"), läuft im Release-Workflow
juce_add_console_app(AudioSplitterI18nTest PRODUCT_NAME "AudioSplitterI18nTest")
target_sources(AudioSplitterI18nTest PRIVATE Tests/I18nTest.cpp Source/Lang.cpp)
target_compile_definitions(AudioSplitterI18nTest PRIVATE
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    I18N_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_link_libraries(AudioSplitterI18nTest
    PRIVATE
        juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(AudioSplitterI18nTest PRIVATE /utf-8)
endif()

# Logik der Oberfläche ohne GUI: Gerätenamen kürzen, Sync-Abstand, Zahlenformat (läuft wie die anderen Tests)
juce_add_console_app(AudioSplitterUiLogicTest PRODUCT_NAME "AudioSplitterUiLogicTest")
target_sources(AudioSplitterUiLogicTest PRIVATE Tests/UiLogicTest.cpp Source/Lang.cpp)
target_compile_definitions(AudioSplitterUiLogicTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(AudioSplitterUiLogicTest
    PRIVATE
        juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(AudioSplitterUiLogicTest PRIVATE /utf-8)
endif()
