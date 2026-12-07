if(NOT DEFINED PUYA_SOL OR NOT DEFINED SOURCE_FILE OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL, SOURCE_FILE, and OUTPUT_ROOT are required")
endif()

get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "evm-layout-options-test-output")
    message(FATAL_ERROR
        "refusing to clean unexpected EVM-layout output: ${OUTPUT_ROOT}")
endif()

file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}")

function(run_option case_name expected_result expected_text)
    set(case_output "${OUTPUT_ROOT}/${case_name}")
    execute_process(
        COMMAND "${PUYA_SOL}"
            ${ARGN}
            --log-level error
            --source "${SOURCE_FILE}"
            --output-dir "${case_output}"
            --no-puya
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    set(output "${stdout}\n${stderr}")
    if(NOT "${result}" STREQUAL "${expected_result}")
        message(FATAL_ERROR
            "${ARGN} returned '${result}', expected '${expected_result}':\n${output}")
    endif()
    if(NOT expected_text STREQUAL "")
        string(FIND "${output}" "${expected_text}" match_index)
        if(match_index EQUAL -1)
            message(FATAL_ERROR
                "${ARGN} did not explain its rejection:\n${output}")
        endif()
    endif()
    if(expected_result STREQUAL "0" AND NOT EXISTS "${case_output}/awst.json")
        message(FATAL_ERROR "${ARGN} emitted no AWST:\n${output}")
    endif()
    if(NOT expected_result STREQUAL "0" AND EXISTS "${case_output}/awst.json")
        message(FATAL_ERROR "${ARGN} emitted AWST despite rejection")
    endif()
endfunction()

# Memory always uses solc's word geometry: the retired layout selectors fail
# before source processing, whatever their mode.
foreach(mode IN ITEMS word packed auto)
    run_option(memory_layout_${mode} 2 "Unknown option: --evm-memory-layout"
        --evm-memory-layout ${mode})
endforeach()
run_option(umbrella_layout 2 "Unknown option: --evm-layout" --evm-layout)
run_option(storage_layout 2 "Unknown option: --evm-storage-layout" --evm-storage-layout)
run_option(memory_layout_default 0 "")

execute_process(
    COMMAND "${PUYA_SOL}" --help
    RESULT_VARIABLE help_result
    OUTPUT_VARIABLE help_output
    ERROR_VARIABLE help_stderr
)
if(NOT help_result EQUAL 0)
    message(FATAL_ERROR "--help failed (${help_result}):\n${help_stderr}")
endif()
foreach(forbidden IN ITEMS
    "--evm-storage-layout"
    "FULL EVM data-location semantics"
    "recommended mode for asm-heavy real-world contracts"
)
    string(FIND "${help_output}" "${forbidden}" match_index)
    if(NOT match_index EQUAL -1)
        message(FATAL_ERROR "--help still advertises '${forbidden}'")
    endif()
endforeach()
