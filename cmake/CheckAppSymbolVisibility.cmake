# Verify that Clef.app does not export internal JUCE, Tracktion or HarfBuzz symbols
# or defined non-private weak external symbols that dyld could coalesce with hosted plugins.
if(NOT APP_BINARY OR NOT EXISTS "${APP_BINARY}")
    message(FATAL_ERROR "APP_BINARY does not exist: ${APP_BINARY}")
endif()

execute_process(
    COMMAND nm -m "${APP_BINARY}"
    OUTPUT_VARIABLE nm_meta
    RESULT_VARIABLE nm_meta_rc
)
if(NOT nm_meta_rc EQUAL 0)
    message(FATAL_ERROR "nm -m failed with exit code ${nm_meta_rc}")
endif()

string(REPLACE "\n" ";" nm_meta_lines "${nm_meta}")
set(leaked_weak "")
foreach(line IN LISTS nm_meta_lines)
    if(line MATCHES "weak external" AND NOT line MATCHES "private external" AND NOT line MATCHES "\\(undefined\\)")
        list(APPEND leaked_weak "${line}")
    endif()
endforeach()

if(leaked_weak)
    list(LENGTH leaked_weak leaked_weak_count)
    if(leaked_weak_count GREATER 10)
        list(SUBLIST leaked_weak 0 10 leaked_weak_sample)
    else()
        set(leaked_weak_sample "${leaked_weak}")
    endif()
    string(JOIN "\n  " sample_str ${leaked_weak_sample})
    message(FATAL_ERROR "Clef exports ${leaked_weak_count} non-private weak external symbol(s) that can coalesce with hosted plugins:\n  ${sample_str}")
endif()

execute_process(
    COMMAND nm -gU "${APP_BINARY}"
    OUTPUT_VARIABLE nm_exported
    RESULT_VARIABLE nm_exported_rc
)
if(NOT nm_exported_rc EQUAL 0)
    message(FATAL_ERROR "nm -gU failed with exit code ${nm_exported_rc}")
endif()

string(REPLACE "\n" ";" nm_exported_lines "${nm_exported}")
set(leaked_internal "")
foreach(line IN LISTS nm_exported_lines)
    if(line MATCHES "(4juce|9tracktion|_hb_|hb_ot_|harfbuzz|2OT[0-9])")
        list(APPEND leaked_internal "${line}")
    endif()
endforeach()

if(leaked_internal)
    list(LENGTH leaked_internal leaked_internal_count)
    if(leaked_internal_count GREATER 10)
        list(SUBLIST leaked_internal 0 10 leaked_internal_sample)
    else()
        set(leaked_internal_sample "${leaked_internal}")
    endif()
    string(JOIN "\n  " sample_str ${leaked_internal_sample})
    message(FATAL_ERROR "Clef exports ${leaked_internal_count} internal JUCE/Tracktion/HarfBuzz symbol(s):\n  ${sample_str}")
endif()
