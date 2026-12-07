if(NOT DEFINED PUYA_SOL OR NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL, SOURCE_DIR, and OUTPUT_ROOT are required")
endif()

get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "reentry-frame-setup-test-output")
    message(FATAL_ERROR
        "refusing to clean unexpected frame setup output: ${OUTPUT_ROOT}")
endif()

file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}")

# A program that calls out under --reentrant-calls reads its frame
# applications (the helper __ov_frames; without frames it calls out with no
# frame, as its constructor does). They are created by a reserved case of the
# EVM calldata switch: `expected_route` says whether the AWST must hold that
# case (its selector 0xfffffffe, as the AWST writes bytes) beside the helper.
function(run_case case_name source_name expected_result expected_text expected_route)
    set(case_output "${OUTPUT_ROOT}/${case_name}")
    execute_process(
        COMMAND "${PUYA_SOL}"
            --source "${SOURCE_DIR}/${source_name}"
            --output-dir "${case_output}"
            --no-puya
            --reentrant-calls
            ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
    )
    set(output "${stdout}\n${stderr}")
    if(NOT "${result}" STREQUAL "${expected_result}")
        message(FATAL_ERROR
            "${case_name} returned '${result}', expected "
            "'${expected_result}':\n${output}")
    endif()
    if(NOT expected_text STREQUAL "")
        string(FIND "${output}" "${expected_text}" match_index)
        if(match_index EQUAL -1)
            message(FATAL_ERROR
                "${case_name} output did not contain "
                "'${expected_text}':\n${output}")
        endif()
    endif()
    if(NOT expected_result EQUAL 0)
        if(EXISTS "${case_output}/awst.json")
            message(FATAL_ERROR "${case_name} emitted AWST despite the error")
        endif()
        return()
    endif()
    file(READ "${case_output}/awst.json" awst)
    string(FIND "${awst}" "__ov_frames" frames_index)
    string(FIND "${awst}" "\"|NsB~\"" route_index)
    if(expected_route AND (frames_index EQUAL -1 OR route_index EQUAL -1))
        message(FATAL_ERROR "${case_name}: expected the read of the frames and the route that sets them up")
    endif()
    if(NOT expected_route AND NOT frames_index EQUAL -1)
        message(FATAL_ERROR "${case_name}: the program reads frames that no route sets up")
    endif()
endfunction()

set(no_route "creates its frame applications through a route of the EVM calldata router")

# The EVM profile routes every call through that switch.
run_case(evm_delegatable ReentryCallOut.sol 0 "" TRUE --contract-abi evm --delegatable --delegate-calls)
# The ARC-4 profile has the switch only with --evm-calldata-routes, also when
# no method of the contract has an EVM route of its own.
run_case(arc4_delegatable ReentryCallOut.sol 1 "${no_route}" FALSE --delegatable --delegate-calls)
run_case(arc4_calldata_routes ReentryCallOut.sol 0 "" TRUE --delegatable --delegate-calls --evm-calldata-routes)
run_case(arc4_calldata_routes_only_fallback ReentryCallOutFallback.sol 0 "" TRUE
    --delegatable --delegate-calls --evm-calldata-routes)
# A contract that calls itself is delegatable under --self-calls, without --delegatable or --delegate-calls.
run_case(arc4_self_call SelfCall.sol 1 "${no_route}" FALSE --self-calls --allow-divergence low-level-call-outcome)
run_case(evm_self_call SelfCall.sol 0 "" TRUE --contract-abi evm --self-calls
    --allow-divergence low-level-call-outcome)
# A program that is not delegatable keeps no frames and compiles under ARC-4.
run_case(arc4_plain ReentryCallOut.sol 0 "" FALSE)
