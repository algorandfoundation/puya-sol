if(NOT DEFINED PUYA_SOL)
    message(FATAL_ERROR "PUYA_SOL is required")
endif()

set(removed_options
    --split-contracts
    --allow-mid-function-split
    --split-config
    --force-delegate
    --fn-split
    --pin-to-main
    --deploy-pure-helpers
    --pure-helper-split
    --legacy-source-rewrite
    --proxy-adaptation
    --evm-memory-layout
    --evm-layout
    --runtime-delegate-boxes
    --runtime-programs
    --generic-storage-access
    --native-address
    --reentry-overlays
)

# Removed options whose behaviour another option now has: the error names it.
set(replaced_options
    "--reentry-overlays=--reentrant-calls"
)

execute_process(
    COMMAND "${PUYA_SOL}" --help
    RESULT_VARIABLE help_result
    OUTPUT_VARIABLE help_output
    ERROR_VARIABLE help_stderr
)
if(NOT help_result EQUAL 0)
    message(FATAL_ERROR "--help failed (${help_result}):\n${help_stderr}")
endif()

foreach(option IN LISTS removed_options)
    string(FIND "${help_output}" "${option}" help_index)
    if(NOT help_index EQUAL -1)
        message(FATAL_ERROR "removed option ${option} is still advertised")
    endif()

    execute_process(
        COMMAND "${PUYA_SOL}" "${option}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    set(output "${stdout}\n${stderr}")
    if(NOT "${result}" STREQUAL "2")
        message(FATAL_ERROR
            "removed option ${option} returned '${result}', expected '2':\n${output}")
    endif()
    string(FIND "${output}" "Unknown option: ${option}" error_index)
    if(error_index EQUAL -1)
        message(FATAL_ERROR
            "removed option ${option} did not produce an unknown-option error:\n${output}")
    endif()
endforeach()

foreach(pair IN LISTS replaced_options)
    string(REPLACE "=" ";" parts "${pair}")
    list(GET parts 0 option)
    list(GET parts 1 replacement)
    execute_process(
        COMMAND "${PUYA_SOL}" "${option}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    string(FIND "${stdout}\n${stderr}" "Unknown option: ${option} (removed: use ${replacement})" replacement_index)
    if(replacement_index EQUAL -1)
        message(FATAL_ERROR
            "removed option ${option} did not name ${replacement}:\n${stdout}\n${stderr}")
    endif()
endforeach()
