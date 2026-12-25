# D146: stem separation with Demucs (MIT) in the same runtime; its network is .dependencies/demucs-models, exported by
# Tools/demucs/ (Source/DemucsRuntime.cpp, Source/DemucsBackend.cpp).
# D139: audio-to-MIDI with Dettato (Apache-2.0) in ONNX Runtime 1.27 (MIT). The runtime comes from
# cmake/fetch-dependencies.sh, as do the five networks and the grouper's track head (.dependencies/dettato-models,
# exported by Tools/dettato/). Only Source/OnnxSession.h, for the two runtimes, includes ONNX Runtime.
set(ONNXRUNTIME_DIR "${CMAKE_SOURCE_DIR}/.dependencies/onnxruntime" CACHE PATH "ONNX Runtime release")
set(DETTATO_MODELS_DIR "${CMAKE_SOURCE_DIR}/.dependencies/dettato-models" CACHE PATH "Dettato's exported networks")
set(DEMUCS_MODELS_DIR "${CMAKE_SOURCE_DIR}/.dependencies/demucs-models" CACHE PATH "Demucs's exported network")
set(ONNXRUNTIME_LIBRARY "${ONNXRUNTIME_DIR}/lib/libonnxruntime.1.27.0.dylib")
if(NOT EXISTS "${ONNXRUNTIME_DIR}/include/onnxruntime_cxx_api.h" OR NOT EXISTS "${ONNXRUNTIME_LIBRARY}"
   OR NOT EXISTS "${DETTATO_MODELS_DIR}/transcriber.onnx" OR NOT EXISTS "${DEMUCS_MODELS_DIR}/htdemucs_6s.onnx")
    message(FATAL_ERROR "Run cmake/fetch-dependencies.sh: ONNX Runtime, Dettato's networks or Demucs's are missing.")
endif()

add_library(onnxruntime SHARED IMPORTED)
set_target_properties(onnxruntime PROPERTIES IMPORTED_LOCATION "${ONNXRUNTIME_LIBRARY}"
    IMPORTED_SONAME "@rpath/libonnxruntime.1.dylib" INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_DIR}/include")

add_library(ClefTranscription STATIC Source/DettatoRuntime.cpp Source/DettatoAnalysis.cpp Source/DettatoBackend.cpp
    Source/DemucsRuntime.cpp Source/DemucsBackend.cpp)
target_compile_features(ClefTranscription PUBLIC cxx_std_20)
target_include_directories(ClefTranscription PUBLIC "${CMAKE_SOURCE_DIR}/Source")
target_link_libraries(ClefTranscription PUBLIC ClefDettato ClefDemucs PRIVATE onnxruntime)
# JUCE headers only: the modules are compiled once, by the executables that link this.
target_include_directories(ClefTranscription PRIVATE $<TARGET_PROPERTY:ComposerSession,INCLUDE_DIRECTORIES>)
target_compile_definitions(ClefTranscription PRIVATE ACCELERATE_NEW_LAPACK $<TARGET_PROPERTY:ComposerSession,COMPILE_DEFINITIONS>)

# The executables that transcribe and separate. An app bundle gets the runtime in Frameworks and the models in
# Resources/Dettato and Resources/Demucs;
# other executables find the runtime in the release folder and the models through CLEF_DETTATO_MODELS and CLEF_DEMUCS_MODELS.
function(clef_link_transcription target)
    target_link_libraries(${target} PRIVATE ClefTranscription onnxruntime)
    get_target_property(bundle ${target} MACOSX_BUNDLE)
    if(bundle)
        set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "@executable_path/../Frameworks")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_LIBRARY}"
                    "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks/libonnxruntime.1.dylib"
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/onnxruntime"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_DIR}/LICENSE" "${ONNXRUNTIME_DIR}/ThirdPartyNotices.txt"
                    "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/onnxruntime"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${DETTATO_MODELS_DIR}" "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/Dettato"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${DEMUCS_MODELS_DIR}" "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/Demucs"
            VERBATIM)
    else()
        set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "${ONNXRUNTIME_DIR}/lib")
    endif()
endfunction()
