if(NOT DEFINED PUYA_SOL OR NOT DEFINED OUTPUT_ROOT)
    message(FATAL_ERROR "PUYA_SOL and OUTPUT_ROOT are required")
endif()
get_filename_component(output_leaf "${OUTPUT_ROOT}" NAME)
if(NOT output_leaf STREQUAL "main-driver-test-output")
    message(FATAL_ERROR "refusing to clean unexpected test output: ${OUTPUT_ROOT}")
endif()
file(REMOVE_RECURSE "${OUTPUT_ROOT}")
file(MAKE_DIRECTORY "${OUTPUT_ROOT}/input/left" "${OUTPUT_ROOT}/input/right")
set(input "${OUTPUT_ROOT}/input")
file(WRITE "${input}/Minimal.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract C { function value() external pure returns(uint256) { return 17; } }\n")

function(run_case name expected text)
    execute_process(COMMAND "${PUYA_SOL}" --no-puya ${ARGN}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if(NOT "${result}" STREQUAL "${expected}")
        message(FATAL_ERROR "${name}: exit '${result}', expected '${expected}':\n${output}\n${errors}")
    endif()
    string(FIND "${output}\n${errors}" "${text}" found)
    if(NOT text STREQUAL "" AND found EQUAL -1)
        message(FATAL_ERROR "${name}: missing '${text}':\n${output}\n${errors}")
    endif()
    set(case_stdout "${output}" PARENT_SCOPE)
    set(case_stderr "${errors}" PARENT_SCOPE)
endfunction()

run_case(missing-source 2 "--source requires <file>" --source)
run_case(missing-source-before-option 2 "--source requires <file>" --source --output-dir ignored)
run_case(missing-budget 2 "--ensure-budget requires <f:N>" --ensure-budget)
run_case(unknown-option 2 "Unknown option: --no-such-option" --no-such-option)
run_case(help 0 "Valid names:" --help)
if(NOT case_stdout MATCHES "max [0-9]+" OR NOT case_stdout MATCHES "--ensure-budget")
    message(FATAL_ERROR "generated help lost option metadata")
endif()
run_case(help-short 0 "Valid names:" -h)
# --version: the project version, the solc the compiler is built on, and the commit the build manifest records.
run_case(version 0 "" --version)
if(NOT case_stdout MATCHES "^puya-sol [0-9]+\\.[0-9]+\\.[0-9]+\nsolc: 0\\.8\\.[0-9]+\\+commit\\.[0-9a-f]+"
        OR NOT case_stdout MATCHES "\ncommit: [0-9a-f]+")
    message(FATAL_ERROR "--version does not name the compiler, its solc and its commit:\n${case_stdout}")
endif()

# --ensure-budget: a signature selects one overload, a bare name every
# overload; unmatched keys fail. The retired --opup-budget is rejected.
file(WRITE "${input}/Budget.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract B {\n uint256 public g;\n mapping(address => uint256) public m;\n function f(uint256 a) external pure returns (uint256) { return a; }\n function f(address a) external pure returns (address) { return a; }\n function ap(function (uint256) pure returns (uint256) op, uint256 x) internal pure returns (uint256) { return op(x); }\n function sq(uint256 x) internal pure returns (uint256) { return x * x; }\n function k(uint256 x) external pure returns (uint256) { return ap(sq, x); }\n}\n")
function(expect_budget name budget count)
    run_case("${name}" 0 "" --source "${input}/Budget.sol" --output-dir "${OUTPUT_ROOT}/${name}" ${ARGN})
    file(READ "${OUTPUT_ROOT}/${name}/awst.json" awst)
    string(REGEX MATCHALL "\"value\":${budget}[,}]" hits "${awst}")
    list(LENGTH hits found)
    if(NOT found EQUAL count)
        message(FATAL_ERROR "${name}: ${found} ensure_budget(${budget}) calls, expected ${count}")
    endif()
endfunction()
run_case(budget-unmatched 1 "--ensure-budget 'nope' matches no function" --source "${input}/Budget.sol"
    --output-dir "${OUTPUT_ROOT}/budget-unmatched" --ensure-budget nope:5)
run_case(budget-unmatched-signature 1 "--ensure-budget 'f(uint8)' matches no function" --source "${input}/Budget.sol"
    --output-dir "${OUTPUT_ROOT}/budget-unmatched-signature" --ensure-budget "f(uint8):5")
expect_budget(budget-signature 777 1 --ensure-budget "f(uint256):777")
expect_budget(budget-overloads 778 2 --ensure-budget f:778)
expect_budget(budget-getter 780 1 --ensure-budget "m(address):780")
expect_budget(budget-function-type 781 1 --ensure-budget "ap(function (uint256) pure returns (uint256),uint256):781")
run_case(opup-retired 2 "Unknown option: --opup-budget" --source "${input}/Budget.sol"
    --output-dir "${OUTPUT_ROOT}/opup-retired" --opup-budget 779)

# Distinct paths can collide after solc strips base/include prefixes. Neither
# source order is allowed to choose which body wins. Real path aliases remain
# legal and are already covered by SourceIdentityTest.cmake.
foreach(side left right)
    file(WRITE "${input}/${side}/Same.sol" "pragma solidity ^0.8.20; contract C { function ${side}() external pure returns(uint256) { return 1; } }")
endforeach()
foreach(first left right)
    if(first STREQUAL "left")
        set(second right)
    else()
        set(second left)
    endif()
    set(destination "${OUTPUT_ROOT}/collision-${first}")
    run_case("collision-${first}" 1 "Source unit name collision detected"
        --source "${input}/${first}/Same.sol" --source "${input}/${second}/Same.sol"
        --import-path "${input}/${first}" --import-path "${input}/${second}"
        --output-dir "${destination}")
    if(EXISTS "${destination}/awst.json" OR EXISTS "${destination}/artifact-manifest.json")
        message(FATAL_ERROR "colliding source units published artifacts")
    endif()
endforeach()

# Output/log failures must be ordinary diagnostics, never SIGABRT. Disabling
# log output must bypass only the log file, not the output-directory checks.
file(WRITE "${OUTPUT_ROOT}/not-a-directory" "preserve")
foreach(logs IN ITEMS enabled disabled)
    set(flags)
    if(logs STREQUAL "disabled")
        set(flags --no-output-logs)
    endif()
    run_case("file-output-${logs}" 1 "Cannot create artifact output directory"
        --source "${input}/Minimal.sol" --output-dir "${OUTPUT_ROOT}/not-a-directory" ${flags})
endforeach()
file(READ "${OUTPUT_ROOT}/not-a-directory" untouched)
if(NOT untouched STREQUAL "preserve")
    message(FATAL_ERROR "invalid output directory overwrote an existing file")
endif()
file(MAKE_DIRECTORY "${OUTPUT_ROOT}/log-blocked/puya-sol.log")
run_case(log-blocked 1 "Cannot open compilation log" --source "${input}/Minimal.sol"
    --output-dir "${OUTPUT_ROOT}/log-blocked")
run_case(log-disabled 0 "" --source "${input}/Minimal.sol"
    --output-dir "${OUTPUT_ROOT}/log-blocked" --no-output-logs)

# Option-only validation precedes filesystem writes and source reads. An
# invalid new configuration must not even truncate a prior compilation log.
file(MAKE_DIRECTORY "${OUTPUT_ROOT}/early")
file(WRITE "${OUTPUT_ROOT}/early/puya-sol.log" "previous log")
file(WRITE "${OUTPUT_ROOT}/early/artifact-manifest.json" "previous marker")
set(early --source "${input}/absent.sol" --output-dir "${OUTPUT_ROOT}/early")
run_case(version-early 2 "Unknown EVM version" ${early} --evm-version definitely-not-a-fork)
run_case(xchain-abi-early 2 "requires --contract-abi evm" ${early}
    --xchain-template eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee)
run_case(xchain-placeholder-early 2 "owner placeholder exactly once" ${early}
    --contract-abi evm --xchain-template 0011)
file(READ "${OUTPUT_ROOT}/early/puya-sol.log" old_log)
file(READ "${OUTPUT_ROOT}/early/artifact-manifest.json" old_marker)
if(NOT old_log STREQUAL "previous log" OR NOT old_marker STREQUAL "previous marker")
    message(FATAL_ERROR "invalid options modified prior artifacts")
endif()

# Successful analysis still reports solc warnings with their IDs/locations.
file(WRITE "${input}/Warnings.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract W {\nfunction f(uint256 unused) external pure returns(uint256) { return 1; }\n}\n")
run_case(warnings 0 "Unused function parameter" --source "${input}/Warnings.sol"
    --output-dir "${OUTPUT_ROOT}/warnings" --dump-awst)
if(NOT case_stderr MATCHES "Warning[^\n]*5667" OR NOT case_stderr MATCHES "Warnings.sol:4:")
    message(FATAL_ERROR "solc warning lost its ID or source range: ${case_stderr}")
endif()
file(READ "${OUTPUT_ROOT}/warnings/awst.json" awst)
if(NOT awst STREQUAL case_stdout)
    message(FATAL_ERROR "--dump-awst must match the published bytes exactly")
endif()
run_case(quiet-warnings 0 "" --source "${input}/Warnings.sol"
    --output-dir "${OUTPUT_ROOT}/quiet-warnings" --log-level error)
if(case_stderr MATCHES "Warning|Unused function parameter")
    message(FATAL_ERROR "solc warnings ignored the requested log level")
endif()

# Solc's formatter supplies secondary locations without a local reimplementation.
file(WRITE "${input}/Duplicate.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract D { function f() public {} function f() public {} }\n")
run_case(secondary-location 1 "Other declaration is here" --source "${input}/Duplicate.sol"
    --output-dir "${OUTPUT_ROOT}/secondary-location")
if(NOT case_stderr MATCHES "Duplicate.sol:3:" OR EXISTS "${OUTPUT_ROOT}/secondary-location/awst.json")
    message(FATAL_ERROR "failed analysis lost its range or emitted AWST: ${case_stderr}")
endif()

# A remapping that solc's parser refuses is a usage error, before any source is read.
run_case(remapping-without-equals 2 "--remapping expects [context:]prefix=target, got 'lib'"
    --source "${input}/Minimal.sol" --output-dir "${OUTPUT_ROOT}/remapping-without-equals" --remapping lib)
run_case(remapping-without-prefix 2 "--remapping expects [context:]prefix=target, got '=lib/'"
    --source "${input}/Minimal.sol" --output-dir "${OUTPUT_ROOT}/remapping-without-prefix" --remapping "=lib/")

# A remapping with an absolute target reads the file the remapped name spells, as solc does without a base path.
# The target is not searched for other imports: `utils/Math.sol` stays the one under the import path.
set(remap "${input}/remap")
file(WRITE "${remap}/main/src/Main.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nimport \"utils/Math.sol\";\nimport \"@lib/Other.sol\";\ncontract Main { function f() external pure returns (uint256) { return Math.fromMain() + Other.two(); } }\n")
file(WRITE "${remap}/main/src/utils/Math.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nlibrary Math { function fromMain() internal pure returns (uint256) { return 1; } }\n")
file(WRITE "${remap}/ext/lib/Other.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nlibrary Other { function two() internal pure returns (uint256) { return 2; } }\n")
file(WRITE "${remap}/ext/lib/utils/Math.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nlibrary Math { function fromTarget() internal pure returns (uint256) { return 100; } }\n")
run_case(remapping-absolute-target 0 "" --source "${remap}/main/src/Main.sol" --import-path "${remap}/main/src"
    --remapping "@lib/=${remap}/ext/lib/" --output-dir "${OUTPUT_ROOT}/remapping-absolute-target")
# solc looks an absolute name up under the base path as well: a tree that keeps `/puyasol-no-such-root/lib/Other.sol`
# at `<import path>/puyasol-no-such-root/lib/Other.sol` compiles, though the remapping's target is not on this machine.
file(WRITE "${remap}/mirror/src/Main.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nimport \"@lib/Other.sol\";\ncontract Main { function f() external pure returns (uint256) { return Other.two(); } }\n")
file(WRITE "${remap}/mirror/puyasol-no-such-root/lib/Other.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nlibrary Other { function two() internal pure returns (uint256) { return 2; } }\n")
run_case(remapping-absolute-target-under-base 0 "" --source "${remap}/mirror/src/Main.sol" --import-path "${remap}/mirror"
    --remapping "@lib/=/puyasol-no-such-root/lib/" --output-dir "${OUTPUT_ROOT}/remapping-absolute-target-under-base")
# An absolute import outside the allowed directories is refused.
file(WRITE "${remap}/main/src/Outside.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\nimport \"${remap}/ext/lib/Other.sol\";\ncontract Outside { function f() external pure returns (uint256) { return Other.two(); } }\n")
run_case(absolute-import-not-allowed 1 "File outside of allowed directories" --source "${remap}/main/src/Outside.sol"
    --output-dir "${OUTPUT_ROOT}/absolute-import-not-allowed")

# An address packed beside other fields is reported once for each declaration, not again for each access.
file(WRITE "${input}/PackedAddress.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract PackedAddress {\n address owner;\n uint64 stamp;\n struct Entry { address who; uint32 n; }\n Entry entry;\n function set(address a, uint64 s) external { owner = a; stamp = s; entry.who = a; entry.n = 1; }\n function get() external view returns (address, uint64, address) { return (owner, stamp, entry.who); }\n}\n")
run_case(packed-address-reported-once 1 "`owner`: an address packed beside other fields" --source "${input}/PackedAddress.sol"
    --output-dir "${OUTPUT_ROOT}/packed-address-reported-once")
string(REGEX MATCHALL "an address packed beside other fields" packed_reports "${case_stdout}\n${case_stderr}")
list(LENGTH packed_reports packed_count)
if(NOT packed_count EQUAL 2)
    message(FATAL_ERROR "packed-address-reported-once: ${packed_count} reports for 2 declarations:\n${case_stdout}\n${case_stderr}")
endif()

# --output-evm-abi: solc's JSON ABI of the contract, for the EVM profile only; a compile without the option removes
# the file an earlier one left.
run_case(evm-abi-needs-evm-profile 2 "--output-evm-abi requires --contract-abi evm" --source "${input}/Minimal.sol"
    --output-dir "${OUTPUT_ROOT}/evm-abi" --output-evm-abi)
if(EXISTS "${OUTPUT_ROOT}/evm-abi")
    message(FATAL_ERROR "evm-abi-needs-evm-profile: the refused options wrote an output folder")
endif()
run_case(evm-abi 0 "" --source "${input}/Minimal.sol" --output-dir "${OUTPUT_ROOT}/evm-abi" --contract-abi evm
    --output-evm-abi)
file(READ "${OUTPUT_ROOT}/evm-abi/C.abi.json" abi)
string(JSON abi_name GET "${abi}" 0 name)
string(JSON abi_output GET "${abi}" 0 outputs 0 type)
string(JSON abi_entries LENGTH "${abi}")
if(NOT abi_name STREQUAL "value" OR NOT abi_output STREQUAL "uint256" OR NOT abi_entries EQUAL 1)
    message(FATAL_ERROR "evm-abi: C.abi.json is not the ABI of the contract:\n${abi}")
endif()
file(READ "${OUTPUT_ROOT}/evm-abi/artifact-manifest.json" manifest)
if(NOT manifest MATCHES "\"path\": \"C.abi.json\",[ \n]*\"role\": \"frontend-evm-abi\"")
    message(FATAL_ERROR "evm-abi: the manifest does not record C.abi.json:\n${manifest}")
endif()
run_case(evm-abi-not-asked 0 "" --source "${input}/Minimal.sol" --output-dir "${OUTPUT_ROOT}/evm-abi" --contract-abi evm)
if(EXISTS "${OUTPUT_ROOT}/evm-abi/C.abi.json")
    message(FATAL_ERROR "evm-abi-not-asked: the JSON ABI of an earlier compile is still there")
endif()

# A refused type is the error of the compile. The lowering goes on from a placeholder to report what else it finds,
# and a check of its own that fails there is not reported as the compiler's.
file(WRITE "${input}/FixedPoint.sol" "// SPDX-License-Identifier: MIT\npragma solidity ^0.8.20;\ncontract F { function f() external pure { fixed16x2 b = -3.25; b; } }\n")
run_case(refused-type-is-the-only-error 1 "unsupported type 'fixed16x2'" --source "${input}/FixedPoint.sol"
    --output-dir "${OUTPUT_ROOT}/fixed-point")
if("${case_stdout}\n${case_stderr}" MATCHES "Internal compiler error" OR EXISTS "${OUTPUT_ROOT}/fixed-point/awst.json")
    message(FATAL_ERROR "refused-type-is-the-only-error: an internal error follows the refusal, or an AWST was written:\n${case_stderr}")
endif()
