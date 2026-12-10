cmake_minimum_required(VERSION 3.21.3)
project(puya-sol VERSION 0.1.0 LANGUAGES C CXX)

include(CTest)
include(ExternalProject)
include(GNUInstallDirs)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING
		"Build type (Debug, Release, RelWithDebInfo, or MinSizeRel)" FORCE)
	set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
		Debug Release RelWithDebInfo MinSizeRel)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Reuse object files across rebuilds and across branches. Automatic: it engages
# whenever ccache is on PATH (replacing a launcher passed with -D), and the build
# works unchanged without it.
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
	set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}" CACHE STRING "" FORCE)
	set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}" CACHE STRING "" FORCE)
	message(STATUS "ccache enabled: ${CCACHE_PROGRAM}")
else()
	message(STATUS "ccache not found — install ccache to enable it")
endif()

# Solidity is built as a separate top-level CMake project because its CMake
# modules intentionally use CMAKE_SOURCE_DIR. Keeping its binary tree under the
# puya-sol binary directory prevents ignored or stale artifacts in the source
# submodule from being linked accidentally.
set(SOLIDITY_DIR "${CMAKE_SOURCE_DIR}/solidity")
set(SOLIDITY_BUILD_DIR "${CMAKE_BINARY_DIR}/solidity")

include("${CMAKE_SOURCE_DIR}/cmake/VerifySolidityCheckout.cmake")
puya_sol_verify_solidity_checkout(
	"${CMAKE_SOURCE_DIR}"
	"${SOLIDITY_DIR}"
	SOLIDITY_COMMIT
)
message(STATUS "Pinned Solidity revision: ${SOLIDITY_COMMIT}")

# The pin is a release tag: an empty prerelease.txt (ignored by Solidity's git)
# makes solc report the release version, as official builds do, so pragmas such
# as `^0.8.39` accept it. Any other checkout keeps solc's nightly version.
set(SOLIDITY_RELEASE_COMMIT "ce47f2c8e97779e7df8b844648d3c14f6e4af292") # v0.8.39
if(SOLIDITY_COMMIT STREQUAL SOLIDITY_RELEASE_COMMIT)
	file(WRITE "${SOLIDITY_DIR}/prerelease.txt" "")
else()
	file(REMOVE "${SOLIDITY_DIR}/prerelease.txt")
endif()

# Solidity requires Boost 1.83 or newer. Use normal CMake discovery instead of
# a developer-specific path. When a root hint is supplied, prevent FindBoost
# from combining headers from that root with incompatible system libraries.
set(Boost_NO_BOOST_CMAKE ON CACHE BOOL "Use CMake's FindBoost module")
set(Boost_NO_WARN_NEW_VERSIONS ON CACHE BOOL
	"Suppress FindBoost warnings for supported Boost releases")
set(Boost_USE_STATIC_LIBS ON CACHE BOOL "Link Boost statically")
if(NOT DEFINED Boost_NO_SYSTEM_PATHS)
	if((DEFINED BOOST_ROOT AND NOT BOOST_ROOT STREQUAL "")
		OR (DEFINED Boost_ROOT AND NOT Boost_ROOT STREQUAL "")
		OR (DEFINED ENV{BOOST_ROOT} AND NOT "$ENV{BOOST_ROOT}" STREQUAL ""))
		set(Boost_NO_SYSTEM_PATHS ON CACHE BOOL
			"Only search the explicitly selected Boost root")
	else()
		set(Boost_NO_SYSTEM_PATHS OFF CACHE BOOL
			"Allow normal system Boost discovery")
	endif()
endif()
find_package(Boost 1.83 REQUIRED COMPONENTS
	filesystem
	program_options
	unit_test_framework
)
find_package(Threads REQUIRED)

set(SOLIDITY_ARCHIVES
	"${SOLIDITY_BUILD_DIR}/libsolidity/${CMAKE_STATIC_LIBRARY_PREFIX}solidity${CMAKE_STATIC_LIBRARY_SUFFIX}"
	"${SOLIDITY_BUILD_DIR}/libyul/${CMAKE_STATIC_LIBRARY_PREFIX}yul${CMAKE_STATIC_LIBRARY_SUFFIX}"
	"${SOLIDITY_BUILD_DIR}/libevmasm/${CMAKE_STATIC_LIBRARY_PREFIX}evmasm${CMAKE_STATIC_LIBRARY_SUFFIX}"
	"${SOLIDITY_BUILD_DIR}/liblangutil/${CMAKE_STATIC_LIBRARY_PREFIX}langutil${CMAKE_STATIC_LIBRARY_SUFFIX}"
	"${SOLIDITY_BUILD_DIR}/libsmtutil/${CMAKE_STATIC_LIBRARY_PREFIX}smtutil${CMAKE_STATIC_LIBRARY_SUFFIX}"
	"${SOLIDITY_BUILD_DIR}/libsolutil/${CMAKE_STATIC_LIBRARY_PREFIX}solutil${CMAKE_STATIC_LIBRARY_SUFFIX}"
)

set(SOLIDITY_CMAKE_CACHE_ARGS
	"-DCMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE}"
	"-DCMAKE_C_COMPILER:FILEPATH=${CMAKE_C_COMPILER}"
	"-DCMAKE_CXX_COMPILER:FILEPATH=${CMAKE_CXX_COMPILER}"
	"-DONLY_BUILD_SOLIDITY_LIBRARIES:BOOL=ON"
	"-DTESTS:BOOL=OFF"
	"-DTOOLS:BOOL=OFF"
	"-DPEDANTIC:BOOL=ON"
	"-DBoost_NO_BOOST_CMAKE:BOOL=${Boost_NO_BOOST_CMAKE}"
	"-DBoost_NO_SYSTEM_PATHS:BOOL=${Boost_NO_SYSTEM_PATHS}"
	"-DBoost_NO_WARN_NEW_VERSIONS:BOOL=${Boost_NO_WARN_NEW_VERSIONS}"
	"-DBoost_USE_STATIC_LIBS:BOOL=${Boost_USE_STATIC_LIBS}"
	"-DBoost_INCLUDE_DIR:PATH=${Boost_INCLUDE_DIR}"
)
foreach(boost_var IN ITEMS
	BOOST_ROOT
	Boost_ROOT
	Boost_LIBRARY_DIR_DEBUG
	Boost_LIBRARY_DIR_RELEASE
	Boost_FILESYSTEM_LIBRARY_DEBUG
	Boost_FILESYSTEM_LIBRARY_RELEASE
	Boost_PROGRAM_OPTIONS_LIBRARY_DEBUG
	Boost_PROGRAM_OPTIONS_LIBRARY_RELEASE
	Boost_UNIT_TEST_FRAMEWORK_LIBRARY_DEBUG
	Boost_UNIT_TEST_FRAMEWORK_LIBRARY_RELEASE
)
	if(DEFINED ${boost_var} AND NOT "${${boost_var}}" STREQUAL ""
		AND NOT "${${boost_var}}" MATCHES "NOTFOUND$")
		list(APPEND SOLIDITY_CMAKE_CACHE_ARGS
			"-D${boost_var}:PATH=${${boost_var}}")
	endif()
endforeach()
# Compiler flags given at configure time (CMAKE_CXX_FLAGS, or CXXFLAGS on a first configure) also build Solidity, so a
# toolchain workaround such as `-include vector` (seen with Homebrew Clang 23's libc++; see
# docs/src/content/docs/getting-started/building.md) reaches both builds.
if(CMAKE_C_FLAGS)
	list(APPEND SOLIDITY_CMAKE_CACHE_ARGS "-DCMAKE_C_FLAGS:STRING=${CMAKE_C_FLAGS}")
endif()
if(CMAKE_CXX_FLAGS)
	list(APPEND SOLIDITY_CMAKE_CACHE_ARGS "-DCMAKE_CXX_FLAGS:STRING=${CMAKE_CXX_FLAGS}")
endif()
if(CMAKE_C_COMPILER_LAUNCHER)
	list(APPEND SOLIDITY_CMAKE_CACHE_ARGS
		"-DCMAKE_C_COMPILER_LAUNCHER:FILEPATH=${CMAKE_C_COMPILER_LAUNCHER}")
endif()
if(CMAKE_CXX_COMPILER_LAUNCHER)
	list(APPEND SOLIDITY_CMAKE_CACHE_ARGS
		"-DCMAKE_CXX_COMPILER_LAUNCHER:FILEPATH=${CMAKE_CXX_COMPILER_LAUNCHER}")
endif()

add_custom_target(puya-sol-verify-solidity-checkout
	COMMAND "${CMAKE_COMMAND}"
		"-DPUYA_SOL_ROOT_DIR=${CMAKE_SOURCE_DIR}"
		"-DPUYA_SOL_SOLIDITY_DIR=${SOLIDITY_DIR}"
		-P "${CMAKE_SOURCE_DIR}/cmake/VerifySolidityCheckout.cmake"
	COMMENT "Verifying pinned Solidity checkout"
	VERBATIM
)

ExternalProject_Add(puya-sol-solidity
	PREFIX "${CMAKE_BINARY_DIR}/_deps/solidity-subbuild"
	SOURCE_DIR "${SOLIDITY_DIR}"
	BINARY_DIR "${SOLIDITY_BUILD_DIR}"
	DOWNLOAD_COMMAND ""
	UPDATE_COMMAND ""
	PATCH_COMMAND ""
	CMAKE_CACHE_ARGS ${SOLIDITY_CMAKE_CACHE_ARGS}
	INSTALL_COMMAND ""
	BUILD_ALWAYS ON
	BUILD_BYPRODUCTS ${SOLIDITY_ARCHIVES}
	USES_TERMINAL_CONFIGURE ON
	USES_TERMINAL_BUILD ON
)
add_dependencies(puya-sol-solidity puya-sol-verify-solidity-checkout)

add_custom_target(puya-sol-verify-solidity-build
	COMMAND "${CMAKE_COMMAND}"
		"-DPUYA_SOL_SOLIDITY_BUILD_DIR=${SOLIDITY_BUILD_DIR}"
		"-DPUYA_SOL_SOLIDITY_COMMIT=${SOLIDITY_COMMIT}"
		"-DPUYA_SOL_STATIC_LIBRARY_PREFIX=${CMAKE_STATIC_LIBRARY_PREFIX}"
		"-DPUYA_SOL_STATIC_LIBRARY_SUFFIX=${CMAKE_STATIC_LIBRARY_SUFFIX}"
		-P "${CMAKE_SOURCE_DIR}/cmake/VerifySolidityBuild.cmake"
	DEPENDS puya-sol-solidity
	COMMENT "Verifying pinned Solidity build identity"
	VERBATIM
)

set(solidity_library_index 0)
foreach(solidity_library IN ITEMS solidity yul evmasm langutil smtutil solutil)
	list(GET SOLIDITY_ARCHIVES ${solidity_library_index} solidity_archive)
	set(solidity_target "puya_sol_${solidity_library}")
	add_library(${solidity_target} STATIC IMPORTED GLOBAL)
	set_target_properties(${solidity_target} PROPERTIES
		IMPORTED_LOCATION "${solidity_archive}"
	)
	math(EXPR solidity_library_index "${solidity_library_index} + 1")
endforeach()

# Include paths. solc's, its dependencies' and Boost's headers are system headers: the warnings below are the
# compiler's own.
include_directories(${CMAKE_SOURCE_DIR}/src)
include_directories(SYSTEM
	${SOLIDITY_DIR}
	${SOLIDITY_DIR}/deps/nlohmann-json/include
	${SOLIDITY_DIR}/deps/fmtlib/include
	${SOLIDITY_DIR}/deps/range-v3/include
	${SOLIDITY_BUILD_DIR}/include
	${Boost_INCLUDE_DIRS}
)

# fmt is header-only in solidity
add_definitions(-DFMT_HEADER_ONLY=1)

# Warnings on for the compiler, its driver and its tests (the solc build sets its own).
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
	add_compile_options(-Wall -Wextra)
endif()

# Every compiler source except the driver, built once and linked by the binary
# and the unit tests. Static initializers must not depend on link order.
file(GLOB_RECURSE PUYA_SOL_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM PUYA_SOL_CORE_SOURCES "${CMAKE_SOURCE_DIR}/src/driver/main.cpp")
add_library(puya-sol-core STATIC ${PUYA_SOL_CORE_SOURCES})
add_dependencies(puya-sol-core puya-sol-verify-solidity-build)
target_compile_definitions(puya-sol-core PRIVATE PUYA_SOL_VERSION="${PROJECT_VERSION}")
# Link the archives produced by the pinned, CMake-managed Solidity build. Keep
# dependency order from the top-level Solidity target for static linking.
target_link_libraries(puya-sol-core PUBLIC
	puya_sol_solidity
	puya_sol_yul
	puya_sol_evmasm
	puya_sol_langutil
	puya_sol_smtutil
	puya_sol_solutil
	Boost::filesystem
	Threads::Threads
)

add_executable(puya-sol src/driver/main.cpp)
target_link_libraries(puya-sol PRIVATE puya-sol-core)

set(PUYA_SOL_STDLIB_SOURCE "${CMAKE_SOURCE_DIR}/src/libs/AVM.sol")
set(PUYA_SOL_STDLIB_DESTINATION
	"${CMAKE_BINARY_DIR}/${CMAKE_INSTALL_DATADIR}/puya-sol/libs/AVM.sol")
add_custom_command(
	OUTPUT "${PUYA_SOL_STDLIB_DESTINATION}"
	COMMAND "${CMAKE_COMMAND}" -E make_directory
		"${CMAKE_BINARY_DIR}/${CMAKE_INSTALL_DATADIR}/puya-sol/libs"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different
		"${PUYA_SOL_STDLIB_SOURCE}"
		"${PUYA_SOL_STDLIB_DESTINATION}"
	DEPENDS "${PUYA_SOL_STDLIB_SOURCE}"
	COMMENT "Staging puya-sol Solidity standard library"
	VERBATIM
)
add_custom_target(puya-sol-stdlib DEPENDS "${PUYA_SOL_STDLIB_DESTINATION}")
add_dependencies(puya-sol
	puya-sol-stdlib
	puya-sol-verify-solidity-build
)

# Precompile what most translation units parse: awst/Node.h and solc's two
# AST headers (Types.h reaches 126 of 161 units, AST.h 110). A PCH is
# force-included into every source, so the units that see solc only through
# builder/solc/SolcFwd.h compile against the complete types too; that header
# still limits what they name. Measured 2026-11-11, clean build at four jobs:
# 8m58s to 5m53s wall, 28m52s to 18m36s CPU; the .gch grows from 99 to 428 MB.
# CMake keeps the old timestamp on cmake_pch.hxx when this list changes: delete
# the .gch once for the change to take effect.
target_precompile_headers(puya-sol-core PRIVATE
	"${CMAKE_SOURCE_DIR}/src/awst/Node.h"
	<libsolidity/ast/AST.h>
	<libsolidity/ast/Types.h>
	<map>
	<memory>
	<optional>
	<string>
	<variant>
	<vector>
)

# A dangling-reference bug in the solc AST wrapper once survived a build with
# warnings off. Keep this high-signal lifetime diagnostic fatal.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	target_compile_options(puya-sol-core PRIVATE -Werror=return-local-addr)
	target_compile_options(puya-sol PRIVATE -Werror=return-local-addr)
endif()

install(TARGETS puya-sol RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${PUYA_SOL_STDLIB_SOURCE}"
	DESTINATION "${CMAKE_INSTALL_DATADIR}/puya-sol/libs")
install(FILES LICENSE NOTICE.md DESTINATION "${CMAKE_INSTALL_DOCDIR}")

set(PUYA_SOL_BUILD_MANIFEST "${CMAKE_BINARY_DIR}/puya-sol-build-manifest.txt")
add_custom_target(puya-sol-build-manifest ALL
	COMMAND "${CMAKE_COMMAND}"
		"-DPUYA_SOL_ROOT_DIR=${CMAKE_SOURCE_DIR}"
		"-DPUYA_SOL_BINARY=$<TARGET_FILE:puya-sol>"
		"-DPUYA_SOL_OUTPUT=${PUYA_SOL_BUILD_MANIFEST}"
		"-DPUYA_SOL_SOLIDITY_COMMIT=${SOLIDITY_COMMIT}"
		"-DPUYA_SOL_STDLIB=${PUYA_SOL_STDLIB_SOURCE}"
		"-DPUYA_SOL_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
		"-DPUYA_SOL_BUILD_TYPE=${CMAKE_BUILD_TYPE}"
		"-DPUYA_SOL_BOOST_VERSION=${Boost_VERSION_STRING}"
		"-DPUYA_SOL_BOOST_INCLUDE_DIR=${Boost_INCLUDE_DIR}"
		"-DPUYA_SOL_BOOST_FILESYSTEM_LIBRARY=${Boost_FILESYSTEM_LIBRARY_RELEASE}"
		-P "${CMAKE_SOURCE_DIR}/cmake/WriteBuildManifest.cmake"
	DEPENDS puya-sol "${CMAKE_SOURCE_DIR}/cmake/WriteBuildManifest.cmake"
	BYPRODUCTS "${PUYA_SOL_BUILD_MANIFEST}"
	COMMENT "Recording build provenance"
	VERBATIM
)
# `puya-sol --version` reads the commit of the build from it.
install(FILES "${PUYA_SOL_BUILD_MANIFEST}" DESTINATION "${CMAKE_INSTALL_DATADIR}/puya-sol")

if(BUILD_TESTING)
	add_executable(puya-sol-termination-tests tests/cpp/TerminationTests.cpp)
	target_link_libraries(puya-sol-termination-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-termination COMMAND puya-sol-termination-tests)
	add_test(NAME puya-sol-source-identity
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/source-identity-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/SourceIdentityTest.cmake)
	add_test(NAME puya-sol-main-driver
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/main-driver-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/MainDriverTest.cmake)
	add_test(NAME puya-sol-finish-backend
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/finish-backend-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/FinishBackendTest.cmake)
	add_test(NAME puya-sol-include-direction
		COMMAND ${CMAKE_COMMAND}
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/src
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/IncludeDirectionTest.cmake)

	add_executable(puya-sol-storage-word-cache-tests tests/cpp/StorageWordCacheTests.cpp)
	target_link_libraries(puya-sol-storage-word-cache-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-storage-word-cache COMMAND puya-sol-storage-word-cache-tests)

	add_executable(puya-sol-runner-tests tests/cpp/PuyaRunnerTests.cpp)
	target_link_libraries(puya-sol-runner-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-runner-paths COMMAND puya-sol-runner-tests)

	add_executable(puya-sol-source-map-tests tests/cpp/SourceMapTests.cpp)
	target_link_libraries(puya-sol-source-map-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-source-map COMMAND puya-sol-source-map-tests)

	add_executable(puya-sol-wtype-tests tests/cpp/WTypeTests.cpp)
	target_link_libraries(puya-sol-wtype-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-wtype-equivalence COMMAND puya-sol-wtype-tests)

	add_executable(puya-sol-type-check-tests tests/cpp/TypeCheckTests.cpp)
	target_link_libraries(puya-sol-type-check-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-type-check COMMAND puya-sol-type-check-tests)

	add_executable(puya-sol-type-mapper-tests tests/cpp/TypeMapperTests.cpp)
	target_link_libraries(puya-sol-type-mapper-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-type-mapper COMMAND puya-sol-type-mapper-tests)
	add_test(NAME puya-sol-type-function-rejection COMMAND puya-sol-type-mapper-tests function)
	add_test(NAME puya-sol-type-udvt-rejection COMMAND puya-sol-type-mapper-tests udvt)
	add_test(NAME puya-sol-type-conversion-rules COMMAND puya-sol-type-mapper-tests conversion)

	add_executable(puya-sol-encoded-size-tests tests/cpp/EncodedSizeTests.cpp)
	target_link_libraries(puya-sol-encoded-size-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-encoded-size COMMAND puya-sol-encoded-size-tests)
	add_test(NAME puya-sol-encoded-size-diagnostics
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/cli-validation
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/encoded-size-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/EncodedSizeTest.cmake)

	add_executable(puya-sol-scratch-layout-tests tests/cpp/ScratchLayoutTests.cpp)
	target_link_libraries(puya-sol-scratch-layout-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-scratch-layout COMMAND puya-sol-scratch-layout-tests)
	add_test(
		NAME puya-sol-cli-memory-slots
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/CliMemorySlotsTest.cmake
	)
	add_test(
		NAME puya-sol-cli-divergence-policy
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/cli-validation
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/divergence-policy-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/DivergencePolicyTest.cmake
	)
	add_test(
		NAME puya-sol-cli-diagnostics-source-order
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/cli-validation
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/diagnostics-source-order-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/DiagnosticsSourceOrderTest.cmake
	)
	add_test(
		NAME puya-sol-cli-xchain-validation
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_FILE=${CMAKE_SOURCE_DIR}/tests/cli-validation/Minimal.sol
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/xchain-cli-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/XchainCliValidationTest.cmake
	)
	add_test(
		NAME puya-sol-cli-removed-options
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/RemovedCliOptionsTest.cmake
	)
	add_test(
		NAME puya-sol-cli-source-policy
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/cli-validation
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/source-policy-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/SourcePolicyTest.cmake
	)
	add_test(
		NAME puya-sol-cli-names-and-paths
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/cli-validation
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/names-and-paths-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/NamesAndPathsTest.cmake
	)
	add_test(
		NAME puya-sol-cli-reentry-frame-setup
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/cli-validation
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/reentry-frame-setup-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/ReentryFrameSetupTest.cmake
	)
	add_test(
		NAME puya-sol-cli-evm-layout-options
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_FILE=${CMAKE_SOURCE_DIR}/tests/cli-validation/Minimal.sol
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/evm-layout-options-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/EvmLayoutOptionsTest.cmake
	)

	add_executable(puya-sol-function-names-tests tests/cpp/FunctionNamesTests.cpp)
	target_link_libraries(puya-sol-function-names-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-function-names COMMAND puya-sol-function-names-tests)

	add_executable(puya-sol-logger-tests tests/cpp/LoggerTests.cpp)
	target_link_libraries(puya-sol-logger-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-logger COMMAND puya-sol-logger-tests)

	add_executable(puya-sol-hex-bytes-tests tests/cpp/HexBytesTests.cpp)
	target_link_libraries(puya-sol-hex-bytes-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-hex-bytes COMMAND puya-sol-hex-bytes-tests)

	add_executable(puya-sol-awst-serializer-tests tests/cpp/AWSTSerializerTests.cpp)
	target_link_libraries(puya-sol-awst-serializer-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-awst-serializer COMMAND puya-sol-awst-serializer-tests)

	add_executable(puya-sol-artifact-writer-tests tests/cpp/ArtifactWriterTests.cpp)
	target_link_libraries(puya-sol-artifact-writer-tests PRIVATE puya-sol-core)
	add_test(NAME puya-sol-artifact-writers
		COMMAND puya-sol-artifact-writer-tests)

	add_test(
		NAME puya-sol-arc4-stdlib
		COMMAND ${CMAKE_COMMAND}
			-DPUYA_SOL=$<TARGET_FILE:puya-sol>
			-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/arc4-stdlib
			-DOUTPUT_ROOT=${CMAKE_BINARY_DIR}/arc4-stdlib-test-output
			-P ${CMAKE_SOURCE_DIR}/tests/cmake/Arc4StdlibTest.cmake
	)
endif()
