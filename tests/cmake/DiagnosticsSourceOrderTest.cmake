if(NOT DEFINED PUYA_SOL OR NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL, SOURCE_DIR, and OUTPUT_ROOT are required")
endif()

get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "diagnostics-source-order-test-output")
    message(FATAL_ERROR
        "refusing to clean unexpected diagnostics test output: ${OUTPUT_ROOT}")
endif()

file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}")

# The lowering's warnings and errors print in source order, whatever order it visits the functions in: the helper
# defined last is lowered first.
execute_process(
    COMMAND "${PUYA_SOL}"
        --source "${SOURCE_DIR}/DiagnosticsSourceOrder.sol"
        --output-dir "${OUTPUT_ROOT}/out"
        --no-puya
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)
set(output "${stdout}\n${stderr}")
if(NOT result EQUAL 1)
    message(FATAL_ERROR "expected the denied block.chainid to fail the build, got '${result}':\n${output}")
endif()

string(REGEX MATCHALL "DiagnosticsSourceOrder\\.sol:[0-9]+ (warning|error)" diagnostics "${output}")
set(lines "")
foreach(diagnostic IN LISTS diagnostics)
    string(REGEX REPLACE "^.*\\.sol:([0-9]+) (warning|error)$" "\\1 \\2" entry "${diagnostic}")
    list(APPEND lines "${entry}")
endforeach()
set(expected "15 warning" "16 error" "20 warning" "25 warning" "26 error")
if(NOT lines STREQUAL expected)
    message(FATAL_ERROR "diagnostics out of source order: got '${lines}', expected '${expected}':\n${output}")
endif()

# The summary error comes after the held diagnostics, not among them.
string(FIND "${output}" "AWST generation failed." summary_index)
string(FIND "${output}" "DiagnosticsSourceOrder.sol:26 error" last_index)
if(summary_index LESS last_index)
    message(FATAL_ERROR "'AWST generation failed.' printed before the diagnostics it sums up:\n${output}")
endif()
