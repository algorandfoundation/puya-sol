if(NOT DEFINED PUYA_SOL OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL and OUTPUT_ROOT are required")
endif()
get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "finish-backend-test-output")
    message(FATAL_ERROR "refusing to clean unexpected test output: ${OUTPUT_ROOT}")
endif()
file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}")
set(source "${OUTPUT_ROOT}/Family.sol")
file(WRITE "${source}" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract Child { function one() external pure returns (uint256) { return 1; } }\ncontract Parent { function make() external returns (address) { return address(new Child()); } }\n")
# A backend that writes what Puya writes for the two programs, next to the AWST it is given.
set(backend "${OUTPUT_ROOT}/backend.sh")
file(WRITE "${backend}" "#!/bin/sh\nout=$(dirname \"$2\")\nfor program in Child Parent; do\n  for part in approval clear; do\n    printf '#pragma version 11\\nint 1 // %s %s\\n' \"$program\" \"$part\" > \"$out/$program.$part.teal\"\n    printf '\\013\\201\\001 %s %s' \"$program\" \"$part\" > \"$out/$program.$part.bin\"\n  done\n  printf '{\"name\": \"%s\"}\\n' \"$program\" > \"$out/$program.arc56.json\"\ndone\n")
file(CHMOD "${backend}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
set(out "${OUTPUT_ROOT}/out")
# The EVM profile, so that the manifest carries lifecycle routes too.
set(compile --source "${source}" --output-dir "${out}" --child-programs-via-box --contract-abi evm --no-output-logs)

function(run name expected text)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(NOT "${result}" STREQUAL "${expected}")
        message(FATAL_ERROR "${name}: exit '${result}', expected '${expected}':\n${output}\n${errors}")
    endif()
    string(FIND "${output}\n${errors}" "${text}" found)
    if(NOT text STREQUAL "" AND found EQUAL -1)
        message(FATAL_ERROR "${name}: missing '${text}':\n${output}\n${errors}")
    endif()
endfunction()

# The folder a frontend run and the backend leave, ready for the finishing step.
function(prepare)
    file(REMOVE_RECURSE "${out}")
    run(frontend 0 "" "${PUYA_SOL}" ${compile} --no-puya)
    run(backend 0 "" "${backend}" --awst "${out}/awst.json" --options "${out}/options.json" --log-level info)
endfunction()

function(expect_phase name phase)
    file(READ "${out}/artifact-manifest.json" manifest)
    string(FIND "${manifest}" "\"phase\": \"${phase}\"" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "${name}: the manifest is not in phase ${phase}:\n${manifest}")
    endif()
endfunction()

# A refused folder keeps its frontend manifest. The status: 1 for frontend artifacts that cannot be read, 3 for
# backend artifacts that do not check out.
function(refused name status text)
    run("${name}" ${status} "${text}" "${PUYA_SOL}" --finish-backend --output-dir "${out}")
    if(EXISTS "${out}/artifact-manifest.json")
        expect_phase("${name}" frontend-only)
    endif()
endfunction()

# One run with the backend, kept as the reference.
run(full 0 "built " "${PUYA_SOL}" ${compile} --puya-path "${backend}")
expect_phase(full backend-complete)
file(RENAME "${out}" "${OUTPUT_ROOT}/full")

# The same folder in three steps: every file equals the reference, byte for byte.
prepare()
expect_phase(frontend frontend-only)
run(finish 0 "built " "${PUYA_SOL}" --finish-backend --output-dir "${out}")
function(expect_full_run name)
    file(GLOB expected RELATIVE "${OUTPUT_ROOT}/full" "${OUTPUT_ROOT}/full/*")
    file(GLOB finished RELATIVE "${out}" "${out}/*")
    if(NOT "${expected}" STREQUAL "${finished}")
        message(FATAL_ERROR "${name}: files differ from a full run's:\n${expected}\n${finished}")
    endif()
    list(LENGTH expected count)
    if(NOT count EQUAL 13)
        message(FATAL_ERROR "${name}: ${count} files, expected the frontend's 3 and 10 of the backend:\n${expected}")
    endif()
    foreach(file IN LISTS expected)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${OUTPUT_ROOT}/full/${file}" "${out}/${file}"
            RESULT_VARIABLE differs)
        if(differs)
            message(FATAL_ERROR "${name}: ${file} differs from a full run's")
        endif()
    endforeach()
endfunction()
expect_full_run(finish)
file(READ "${out}/artifact-manifest.json" manifest)
if(NOT manifest MATCHES "\"childPrograms\": \\[[ \n]*\"Child\"")
    message(FATAL_ERROR "finish: the manifest does not list the child created from a box:\n${manifest}")
endif()

# A finished folder is not a frontend's: it is refused and left as it is.
run(finished-twice 1 "phase 'backend-complete' is not a frontend's" "${PUYA_SOL}" --finish-backend --output-dir "${out}")
expect_full_run(finished-twice)

# The mode compiles nothing.
run(with-source 2 "--finish-backend compiles no source" "${PUYA_SOL}" --finish-backend ${compile})

prepare()
file(REMOVE "${out}/artifact-manifest.json")
refused(manifest-missing 1 "Cannot read frontend artifacts")

prepare()
file(APPEND "${out}/awst.json" " ")
refused(awst-altered 1 "awst.json differs from its record")

prepare()
file(READ "${out}/artifact-manifest.json" manifest)
string(REPLACE "\"role\": \"backend-options\"" "\"role\": \"frontend-awst\"" altered "${manifest}")
file(WRITE "${out}/artifact-manifest.json" "${altered}")
refused(manifest-altered 1 "unexpected record 'options.json'")

prepare()
file(WRITE "${out}/artifact-manifest.json" "{")
run(manifest-not-json 1 "Cannot read frontend artifacts: invalid JSON" "${PUYA_SOL}" --finish-backend --output-dir "${out}")

# The backend's outputs are checked as after a backend run.
prepare()
file(REMOVE "${out}/Parent.arc56.json")
refused(artifact-missing 3 "Backend artifact validation failed: missing backend artifact")

prepare()
file(WRITE "${out}/Child.clear.teal" "")
refused(artifact-empty 3 "Backend artifact validation failed: backend artifact is empty")

prepare()
file(REMOVE "${out}/Child.approval.bin")
refused(child-missing 3 "Backend artifact validation failed")

prepare()
string(REPEAT "0123456789abcdef" 1025 oversized)
file(WRITE "${out}/Child.approval.bin" "${oversized}")
refused(child-oversized 3 "Backend artifact validation failed")

# --output-evm-abi: the JSON ABI files are the frontend's, and the finishing step keeps their records.
set(compile ${compile} --output-evm-abi)
run(full-abi 0 "built " "${PUYA_SOL}" ${compile} --puya-path "${backend}")
file(RENAME "${out}" "${OUTPUT_ROOT}/full-abi")
prepare()
run(finish-abi 0 "built " "${PUYA_SOL}" --finish-backend --output-dir "${out}")
foreach(file IN ITEMS artifact-manifest.json Child.abi.json Parent.abi.json)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${OUTPUT_ROOT}/full-abi/${file}" "${out}/${file}"
        RESULT_VARIABLE differs)
    if(differs)
        message(FATAL_ERROR "finish-abi: ${file} differs from a full run's")
    endif()
endforeach()
file(READ "${out}/artifact-manifest.json" manifest)
if(NOT manifest MATCHES "\"path\": \"Parent.abi.json\",[ \n]*\"role\": \"frontend-evm-abi\"")
    message(FATAL_ERROR "finish-abi: the manifest does not record Parent.abi.json as the frontend's:\n${manifest}")
endif()

prepare()
file(APPEND "${out}/Parent.abi.json" " ")
refused(abi-altered 1 "Parent.abi.json differs from its record")

prepare()
file(REMOVE "${out}/Child.abi.json")
refused(abi-missing 1 "Cannot read frontend artifacts")

prepare()
file(RENAME "${out}/Child.abi.json" "${out}/Other.abi.json")
file(READ "${out}/artifact-manifest.json" manifest)
string(REPLACE "Child.abi.json" "Other.abi.json" altered "${manifest}")
file(WRITE "${out}/artifact-manifest.json" "${altered}")
refused(abi-of-no-program 1 "'Other.abi.json' belongs to no program of the AWST")
