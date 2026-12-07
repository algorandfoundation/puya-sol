if(NOT DEFINED PUYA_SOL OR NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL, SOURCE_DIR, and OUTPUT_ROOT are required")
endif()

get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "names-and-paths-test-output")
    message(FATAL_ERROR
        "refusing to clean unexpected names-and-paths output: ${OUTPUT_ROOT}")
endif()

# A previous run may have left the unreadable directory behind.
if(EXISTS "${OUTPUT_ROOT}")
    execute_process(COMMAND chmod -R u+rwx "${OUTPUT_ROOT}")
endif()
file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}")

function(run_case case_name source_name expected_result expected_text)
    set(case_output "${OUTPUT_ROOT}/${case_name}")
    set(source "${SOURCE_DIR}/${source_name}")
    if(IS_ABSOLUTE "${source_name}")
        set(source "${source_name}")
    endif()
    execute_process(
        COMMAND "${PUYA_SOL}"
            --source "${source}"
            --output-dir "${case_output}"
            --no-puya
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
    if(expected_result EQUAL 0 AND NOT EXISTS "${case_output}/awst.json")
        message(FATAL_ERROR "${case_name} did not emit awst.json:\n${output}")
    endif()
endfunction()

# `$` is a Solidity identifier character: contract, library and child names
# that carry it are artifact names, and an event keeps it in its ARC-28 name.
run_case(dollar_names_default DollarNames.sol 0 "")
run_case(dollar_names_evm DollarNames.sol 0 "" --contract-abi evm --events evm)
file(READ "${OUTPUT_ROOT}/dollar_names_default/awst.json" dollar_awst)
foreach(event_signature "\"$Moved(uint256)\"" "\"$Ping()\"")
    string(FIND "${dollar_awst}" "${event_signature}" event_index)
    if(event_index EQUAL -1)
        message(FATAL_ERROR "dollar_names_default: no ARC-28 signature ${event_signature} in awst.json")
    endif()
endforeach()

# Two events that log one ARC-28 signature are rejected (`$E` and `_E` do not
# collide: names are exact); EVM logs keep them apart.
run_case(event_collision_default EventNameCollision.sol 1
    "log the same ARC-28 event signature `E(uint256)`")
run_case(event_collision_evm EventNameCollision.sol 0 "" --events evm)

# An external function implemented as public with memory parameters: every
# virtual lookup accepts the data-location change solc's own lookup asserts on.
run_case(virtual_data_location_default VirtualDataLocation.sol 0 "")
run_case(virtual_data_location_evm VirtualDataLocation.sol 0 ""
    --contract-abi evm --events evm)

# A remapping target or import path this user cannot stat (a verified build's
# /root/... directory) is absent, never a filesystem error. As root the
# directory stays readable and the case only checks the compile succeeds.
set(locked "${OUTPUT_ROOT}/locked")
file(MAKE_DIRECTORY "${locked}/inner")
execute_process(COMMAND chmod 000 "${locked}")
run_case(unreadable_paths Minimal.sol 0 ""
    --remapping "lockedlib/=${locked}/inner/"
    --import-path "${locked}/inner")
execute_process(COMMAND chmod 755 "${locked}")

# The AWST, the backend's options and the manifest are JSON, whose text is
# UTF-8. A documentation comment or a path with another byte is an error that
# says so; a plain comment is not carried and compiles.
string(ASCII 233 not_utf8)
set(generated "${OUTPUT_ROOT}/generated")
file(MAKE_DIRECTORY "${generated}")
set(header "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\n")
file(WRITE "${generated}/ContractComment.sol"
    "${header}/// @title caf${not_utf8}\ncontract C { function f() external {} }\n")
file(WRITE "${generated}/FunctionComment.sol"
    "${header}contract C {\n    /// @notice caf${not_utf8}\n    function f() external {}\n}\n")
file(WRITE "${generated}/FreeFunctionComment.sol"
    "${header}/// @dev caf${not_utf8}\nfunction one() pure returns (uint256) { return 1; }\n"
    "contract C { function f() external pure returns (uint256) { return one(); } }\n")
file(WRITE "${generated}/PlainComment.sol"
    "${header}// caf${not_utf8}\ncontract C { /* caf${not_utf8} */ function f() external {} }\n")
file(WRITE "${generated}/caf${not_utf8}.sol" "${header}contract C { function f() external {} }\n")
foreach(commented "ContractComment.sol:3" "FunctionComment.sol:4" "FreeFunctionComment.sol:3")
    string(REGEX REPLACE "\\.sol:.*" "" name "${commented}")
    run_case("not_utf8_${name}" "${generated}/${name}.sol" 1
        "${commented} error: documentation comment is not valid UTF-8")
endforeach()
run_case(not_utf8_plain_comment "${generated}/PlainComment.sol" 0 "")
run_case(not_utf8_source_name "${generated}/caf${not_utf8}.sol" 1 "path is not valid UTF-8: ")
run_case("not_utf8_output_${not_utf8}" Minimal.sol 1 "path is not valid UTF-8: ")
