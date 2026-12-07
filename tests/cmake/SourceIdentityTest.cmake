file(MAKE_DIRECTORY "${OUTPUT_ROOT}/input")
set(input "${OUTPUT_ROOT}/input")
file(WRITE "${input}/Base.sol"
	"pragma solidity ^0.8.20; contract Base { function f() public pure returns(uint64) { return 7; } }")
file(WRITE "${input}/Derived.sol"
	"pragma solidity ^0.8.20; import 'Base.sol'; import {Base as AliasBase} from 'aliases////Base.sol'; contract Derived is Base {}")

# Explicit and imported paths must be normalized by solc to ONE source unit.
execute_process(COMMAND "${PUYA_SOL}"
	--source "${input}/Derived.sol" --source "${input}/./Base.sol"
	--import-path "${input}" --import-path "${input}/."
	--remapping "aliases////Base.sol=Base.sol"
	--no-puya --output-dir "${OUTPUT_ROOT}/aliases"
	RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
	message(FATAL_ERROR "source aliases failed: ${output}\n${errors}")
endif()
file(READ "${OUTPUT_ROOT}/aliases/awst.json" awst)
string(JSON root_count LENGTH "${awst}")
if(NOT root_count EQUAL 2)
	message(FATAL_ERROR "expected two distinct declarations, got ${root_count}")
endif()
foreach(i RANGE 0 1)
	string(JSON id GET "${awst}" ${i} id)
	string(JSON name GET "${awst}" ${i} name)
	if(NOT id STREQUAL "${name}.sol:${name}")
		message(FATAL_ERROR "contract identity must come from solc: ${id}")
	endif()
	string(JSON method_count LENGTH "${awst}" ${i} methods)
	math(EXPR last_method "${method_count} - 1")
	foreach(j RANGE 0 ${last_method})
		string(JSON cref GET "${awst}" ${i} methods ${j} cref)
		string(JSON member GET "${awst}" ${i} methods ${j} member_name)
		if(member STREQUAL "f")
			# A location names its source by solc's source unit name, written as a rooted path.
			string(JSON source_file GET "${awst}" ${i} methods ${j} source_location file)
			if(NOT source_file STREQUAL "/Base.sol")
				message(FATAL_ERROR "inherited method lost its source identity: ${source_file}")
			endif()
		endif()
		if(NOT cref STREQUAL id)
			message(FATAL_ERROR "method owner ${cref} does not match ${id}")
		endif()
	endforeach()
endforeach()

# Identical bytes do not prove identity: different source units can resolve
# their imports differently. Colliding names follow solc: each contract is
# emitted under its filesystem-friendly fully qualified name.
foreach(name A B)
	file(WRITE "${input}/${name}.sol"
		"pragma solidity ^0.8.20; contract C { function f() public pure returns(uint64) { return 1; } }")
endforeach()
execute_process(COMMAND "${PUYA_SOL}"
	--source "${input}/A.sol" --source "${input}/B.sol" --import-path "${input}"
	--no-puya --output-dir "${OUTPUT_ROOT}/collision"
	RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if(NOT result EQUAL 0)
	message(FATAL_ERROR "colliding contract names must compile under solc's qualified artifact names: ${output}\n${errors}")
endif()
file(READ "${OUTPUT_ROOT}/collision/awst.json" collision_awst)
foreach(expected_name A_sol_C B_sol_C)
	string(FIND "${collision_awst}" "${expected_name}" found_name)
	if(found_name EQUAL -1)
		message(FATAL_ERROR "expected qualified artifact name ${expected_name} in the AWST: ${output}\n${errors}")
	endif()
endforeach()

# The spelling of --source does not change a contract's id.
foreach(spelling A.sol ./A.sol ../input/A.sol)
	string(MAKE_C_IDENTIFIER "${spelling}" tag)
	execute_process(COMMAND "${PUYA_SOL}" --source "${spelling}" --no-puya --output-dir "${OUTPUT_ROOT}/spelling${tag}"
		WORKING_DIRECTORY "${input}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
	if(NOT result EQUAL 0)
		message(FATAL_ERROR "--source ${spelling} failed: ${output}\n${errors}")
	endif()
	file(READ "${OUTPUT_ROOT}/spelling${tag}/awst.json" spelled_awst)
	string(JSON spelled_id GET "${spelled_awst}" 0 id)
	if(NOT spelled_id STREQUAL "input/A.sol:C")
		message(FATAL_ERROR "--source ${spelling} gave contract id ${spelled_id}, expected input/A.sol:C")
	endif()
endforeach()

# The AWST of the same sources is the same bytes wherever the project is checked out, and names no directory of the
# machine: not the project's, and not the compiler's for the bundled library, whose `logicsig` modifier is lowered
# into the program.
foreach(checkout first second)
	set(project "${OUTPUT_ROOT}/${checkout}/project")
	file(MAKE_DIRECTORY "${project}/src")
	file(WRITE "${project}/src/Lib.sol"
		"pragma solidity ^0.8.20;\nlibrary Lib { function twice(uint64 x) internal pure returns (uint64) { return 2 * x; } }\n")
	file(WRITE "${project}/src/Main.sol"
		"pragma solidity ^0.8.20;\nimport './Lib.sol';\nimport {LogicSig, Txn} from 'libs/AVM.sol';\n"
		"contract Cap is LogicSig { function approve() external view logicsig returns (bool) { return Txn.fee() <= Lib.twice(1000); } }\n"
		"contract Main { function f(uint64 x) external pure returns (uint64) { return Lib.twice(x); } }\n")
	execute_process(COMMAND "${PUYA_SOL}" --source src/Main.sol --no-puya --output-dir "${OUTPUT_ROOT}/${checkout}/out"
		WORKING_DIRECTORY "${project}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
	if(NOT result EQUAL 0)
		message(FATAL_ERROR "the ${checkout} checkout failed: ${output}\n${errors}")
	endif()
	file(READ "${OUTPUT_ROOT}/${checkout}/out/awst.json" awst_${checkout})
endforeach()
if(NOT awst_first STREQUAL awst_second)
	message(FATAL_ERROR "the AWST of the same sources differs between two checkouts")
endif()
get_filename_component(compiler_folder "${PUYA_SOL}" DIRECTORY)
foreach(directory "${OUTPUT_ROOT}" "${compiler_folder}")
	string(FIND "${awst_first}" "${directory}" named)
	if(NOT named EQUAL -1)
		message(FATAL_ERROR "the AWST names the directory ${directory}")
	endif()
endforeach()
# The backend takes a file as a rooted path only: a source unit name is written under `/`.
foreach(unit src/Main.sol src/Lib.sol libs/AVM.sol)
	if(NOT awst_first MATCHES "\"file\": ?\"/${unit}\"")
		message(FATAL_ERROR "no location of the AWST names the source unit ${unit}")
	endif()
endforeach()

# The frontend's own errors name the source as solc's do, by its source unit name.
file(WRITE "${OUTPUT_ROOT}/first/project/src/SelfCall.sol"
	"pragma solidity ^0.8.20;\ncontract SelfCall {\n    function g() external pure returns (uint64) { return 1; }\n"
	"    function f() external view returns (uint64) { return this.g(); }\n}\n")
execute_process(COMMAND "${PUYA_SOL}" --source src/SelfCall.sol --no-puya --output-dir "${OUTPUT_ROOT}/first/self-call"
	WORKING_DIRECTORY "${OUTPUT_ROOT}/first/project" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if(NOT result EQUAL 1 OR NOT errors MATCHES "(^|\n)src/SelfCall.sol:4 error: contract `SelfCall` calls itself here")
	message(FATAL_ERROR "the refusal does not name src/SelfCall.sol:4 (exit ${result}):\n${errors}")
endif()
