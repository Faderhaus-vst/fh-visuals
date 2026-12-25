cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbVisuals VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)
include(Engine/FhVisEngine.cmake)

# Ein-/Ausgabe außerhalb der Engine: MP4 (Media Foundation), Spout, System-Audio (WASAPI Loopback)
if(WIN32)
    set(VISUALS_MP4 Io/Mp4Writer.cpp)
    set(VISUALS_IO ${VISUALS_MP4} Io/SpoutSender.cpp Io/LoopbackCapture.cpp)
else()   # Linux: ffmpeg und PulseAudio/PipeWire des Systems, kein Spout
    set(VISUALS_MP4 Io/Mp4WriterLinux.cpp)
    set(VISUALS_IO ${VISUALS_MP4} Io/SpoutSenderLinux.cpp Io/LoopbackCaptureLinux.cpp)
endif()
set(VISUALS_APP Source/VisualHost.cpp Source/VisualsEditor.cpp Source/SceneBrowser.cpp Source/SceneSettings.cpp Source/OutputWindow.cpp Source/MidiLearn.cpp Source/Plugin.cpp)

pb_add_plugin(PbVisuals
    NAME        "FH Visuals"
    CODE        Vsul
    STANDALONE
    MIDI_INPUT
    CATEGORIES  Fx Analyzer
    SOURCES     ${VISUALS_IO} ${VISUALS_APP}
    DSP_SOURCES Engine/AudioFeatures.cpp Engine/DrumDetector.cpp Engine/Library/Crypto.cpp
    TEST        Tests/VisualsTest.cpp
    STRINGS     Source/Strings.cpp)

fhvis_engine_add(PbVisuals)
# Vorschauen der eingebauten Szenen (Kacheln im Browser)
file(GLOB FHVIS_BUILTIN_PREVIEWS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Resources/previews/*.jpg)
juce_add_binary_data(PbVisualsPreviews SOURCES ${FHVIS_BUILTIN_PREVIEWS})
target_link_libraries(PbVisuals PRIVATE PbVisualsPreviews)
target_include_directories(PbVisuals PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Io ${CMAKE_CURRENT_SOURCE_DIR}/Tools)
target_include_directories(PbVisualsTest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Engine ${CMAKE_CURRENT_SOURCE_DIR}/Tools)

# Offline-Renderer: Bilder + MP4 der Szenen aus dem Testsignal (zum Prüfen, Beispielvideos)
juce_add_console_app(FhVisualsRender PRODUCT_NAME "FhVisualsRender")
target_sources(FhVisualsRender PRIVATE Tools/RenderTool.cpp ${VISUALS_MP4})
fhvis_engine_add(FhVisualsRender)
target_include_directories(FhVisualsRender PRIVATE Tools Io)
# Szenen-Pakete (Quelle): das Szenen-Repo neben diesem (fh-visuals-scenes/scenes)
set(FHVIS_SCENES_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../fh-visuals-scenes/scenes")
target_compile_definitions(FhVisualsRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 FHVIS_SCENES_SRC="${FHVIS_SCENES_SRC}")
target_link_libraries(FhVisualsRender PRIVATE juce::juce_audio_formats juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Szenen-Pakete und signierter Katalog (für das Szenen-Repo)
juce_add_console_app(FhSceneTool PRODUCT_NAME "FhSceneTool")
target_sources(FhSceneTool PRIVATE Tools/SceneTool.cpp Engine/Library/Crypto.cpp Engine/Library/SceneManifest.cpp Engine/Library/SceneStore.cpp)
target_include_directories(FhSceneTool PRIVATE Engine)
target_compile_definitions(FhSceneTool PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(FhSceneTool PRIVATE juce::juce_core juce::juce_graphics
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(FhSceneTool PRIVATE /utf-8)
endif()

# Prüfung am ganzen Plugin + Engine: Durchlauf bitgenau, deterministischer Export, keine GL-Fehler, ohne Compute
add_executable(PbVisualsPluginTest Tests/PluginTest.cpp)
target_link_libraries(PbVisualsPluginTest PRIVATE PbVisuals)
target_compile_definitions(PbVisualsPluginTest PRIVATE $<TARGET_PROPERTY:PbVisuals,COMPILE_DEFINITIONS> FHVIS_SCENES_SRC="${FHVIS_SCENES_SRC}")
target_include_directories(PbVisualsPluginTest PRIVATE $<TARGET_PROPERTY:PbVisuals,INCLUDE_DIRECTORIES>)
target_compile_features(PbVisualsPluginTest PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(PbVisualsPluginTest PRIVATE /utf-8)
endif()
add_test(NAME PbVisualsPluginTest COMMAND PbVisualsPluginTest)

# Plugin entfernen, während es den Szenen-Katalog lädt (langsamer Server auf diesem Rechner)
add_executable(PbVisualsCloseTest Tests/CloseTest.cpp)
target_link_libraries(PbVisualsCloseTest PRIVATE PbVisuals)
target_compile_definitions(PbVisualsCloseTest PRIVATE $<TARGET_PROPERTY:PbVisuals,COMPILE_DEFINITIONS>)
target_include_directories(PbVisualsCloseTest PRIVATE $<TARGET_PROPERTY:PbVisuals,INCLUDE_DIRECTORIES>)
target_compile_features(PbVisualsCloseTest PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(PbVisualsCloseTest PRIVATE /utf-8)
endif()
add_test(NAME PbVisualsCloseTest COMMAND PbVisualsCloseTest)

design_system_add_test()
