# FH Visuals Engine: Quelltexte in ein JUCE-Ziel einbinden (Plugin, App, FH Viewer).
#
#   include("<Pfad>/Engine/FhVisEngine.cmake")
#   fhvis_engine_add(MeinZiel)          # braucht juce::juce_opengl, juce_dsp, juce_graphics im Ziel
#
# Windows, OpenGL >= 3.3 (4.3 für Compute). Media Foundation für Videos (Bibliotheken per #pragma comment).

set(FHVIS_ENGINE_DIR ${CMAKE_CURRENT_LIST_DIR})
set(FHVIS_ENGINE_SOURCES
    ${FHVIS_ENGINE_DIR}/Gl.cpp
    ${FHVIS_ENGINE_DIR}/Shaders.cpp
    ${FHVIS_ENGINE_DIR}/GlContext.cpp
    ${FHVIS_ENGINE_DIR}/AudioFeatures.cpp
    ${FHVIS_ENGINE_DIR}/DrumDetector.cpp
    ${FHVIS_ENGINE_DIR}/Library/Crypto.cpp
    ${FHVIS_ENGINE_DIR}/Library/SceneManifest.cpp
    ${FHVIS_ENGINE_DIR}/Library/SceneStore.cpp
    ${FHVIS_ENGINE_DIR}/Palettes.cpp
    ${FHVIS_ENGINE_DIR}/Engine.cpp
    ${FHVIS_ENGINE_DIR}/Media.cpp
    ${FHVIS_ENGINE_DIR}/Models.cpp
    ${FHVIS_ENGINE_DIR}/VideoReader.cpp
    ${FHVIS_ENGINE_DIR}/scenes/Scenes.cpp
    ${FHVIS_ENGINE_DIR}/scenes/FractalScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/FluidScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/ParticleScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/ImageScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/ModelScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/RaymarchScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/CoralScene.cpp
    ${FHVIS_ENGINE_DIR}/scenes/SandScene.cpp
    ${FHVIS_ENGINE_DIR}/LoopExport.cpp)

if(NOT WIN32)
    list(TRANSFORM FHVIS_ENGINE_SOURCES REPLACE "/VideoReader.cpp" "/VideoReaderLinux.cpp")
endif()

file(GLOB FHVIS_SHADER_FILES CONFIGURE_DEPENDS ${FHVIS_ENGINE_DIR}/shaders/*.glsl ${FHVIS_ENGINE_DIR}/shaders/manifests/*.json)
set(FHVIS_SHADERS_CPP ${CMAKE_BINARY_DIR}/fhvis_generated/FhVisShaders.cpp)
add_custom_command(OUTPUT ${FHVIS_SHADERS_CPP}
    COMMAND ${CMAKE_COMMAND} -DDIR=${FHVIS_ENGINE_DIR}/shaders -DOUT=${FHVIS_SHADERS_CPP} -P ${FHVIS_ENGINE_DIR}/EmbedShaders.cmake
    DEPENDS ${FHVIS_SHADER_FILES} ${FHVIS_ENGINE_DIR}/EmbedShaders.cmake
    COMMENT "FH Visuals: Shader einbetten")

function(fhvis_engine_add target)
    target_sources(${target} PRIVATE ${FHVIS_ENGINE_SOURCES} ${FHVIS_SHADERS_CPP})
    target_include_directories(${target} PRIVATE ${FHVIS_ENGINE_DIR})
    target_link_libraries(${target} PRIVATE juce::juce_opengl juce::juce_dsp)
    if(NOT WIN32)
        target_link_libraries(${target} PRIVATE EGL)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endfunction()
