# D131: muscriptor.cpp (MIT), the audio-to-MIDI engine, from cmake/fetch-dependencies.sh (D130). Only
# Source/MuscriptorBackend.cpp includes it; that file and the engine are C++23, the rest of Clef stays C++20.
set(MUSCRIPTOR_DIR "${CMAKE_SOURCE_DIR}/.dependencies/muscriptor.cpp" CACHE PATH "muscriptor.cpp checkout")
set(MUSCRIPTOR_GGML_DIR "${CMAKE_SOURCE_DIR}/.dependencies/ggml" CACHE PATH "ggml checkout muscriptor.cpp pins")
if(NOT EXISTS "${MUSCRIPTOR_DIR}/cpp/CMakeLists.txt" OR NOT EXISTS "${MUSCRIPTOR_GGML_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Run cmake/fetch-dependencies.sh: muscriptor.cpp or ggml is missing.")
endif()

# ggml's Metal sources are Objective-C (.m), which the app's own targets do not enable.
if(APPLE)
    enable_language(OBJC)
endif()

function(clef_add_muscriptor)
    set(FETCHCONTENT_SOURCE_DIR_GGML "${MUSCRIPTOR_GGML_DIR}" CACHE PATH "" FORCE)
    # Without a deployment target the engine would force 11.0 on every target; keep this Mac's, as before it.
    if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
        execute_process(COMMAND sw_vers -productVersion OUTPUT_VARIABLE host OUTPUT_STRIP_TRAILING_WHITESPACE)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "${host}")
    endif()
    # Precompiled shaders need Xcode's Metal toolchain; without it they are compiled on the first run.
    if(APPLE)
        execute_process(COMMAND xcrun -sdk macosx metal --version RESULT_VARIABLE metal OUTPUT_QUIET ERROR_QUIET)
        if(NOT metal EQUAL 0)
            set(MUSCRIPTOR_METAL_PRECOMPILED OFF CACHE BOOL "" FORCE)
        endif()
    endif()
    add_subdirectory("${MUSCRIPTOR_DIR}/cpp" "${CMAKE_BINARY_DIR}/muscriptor" EXCLUDE_FROM_ALL)
endfunction()
clef_add_muscriptor()

add_library(ClefTranscription STATIC Source/MuscriptorBackend.cpp)
set_target_properties(ClefTranscription PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)
target_include_directories(ClefTranscription PUBLIC "${CMAKE_SOURCE_DIR}/Source")
target_link_libraries(ClefTranscription PRIVATE muscriptor_ggml)
# JUCE headers only: the modules are compiled once, by the executables that link this.
target_include_directories(ClefTranscription PRIVATE $<TARGET_PROPERTY:ComposerSession,INCLUDE_DIRECTORIES>)
target_compile_definitions(ClefTranscription PRIVATE $<TARGET_PROPERTY:ComposerSession,COMPILE_DEFINITIONS>)

# The executables that transcribe: links the engine and ships its Metal shaders next to them.
function(clef_link_transcription target)
    target_link_libraries(${target} PRIVATE ClefTranscription)
    if(APPLE)
        muscriptor_add_metal_library(${target})
    endif()
endfunction()
