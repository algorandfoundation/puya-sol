# Includes between the source folders point down the folder order below (lowest first): a file includes its own
# folder and the folders below it. An include that points up fails this test.
#
# cmake -DSOURCE_DIR=<repository>/src -P IncludeDirectionTest.cmake

set(ORDER support awst solc types context avm abi storage memory calls router analysis yul ast postpasses program driver)

# The folder of a path relative to src/: the folder under builder/, a top-level folder, or `support` for the
# files at the root.
function(folder_of rel out)
	if(rel MATCHES "^builder/([^/]+)/")
		set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
	elseif(rel MATCHES "^([^/]+)/")
		set(${out} "${CMAKE_MATCH_1}" PARENT_SCOPE)
	else()
		set(${out} "support" PARENT_SCOPE)
	endif()
endfunction()

file(GLOB_RECURSE files RELATIVE "${SOURCE_DIR}" "${SOURCE_DIR}/*.cpp" "${SOURCE_DIR}/*.h" "${SOURCE_DIR}/*.hpp")
list(SORT files)
set(found "")
set(failed FALSE)
foreach(rel IN LISTS files)
	folder_of("${rel}" from)
	list(FIND ORDER "${from}" from_rank)
	if(from_rank EQUAL -1)
		message(SEND_ERROR "${rel}: the folder '${from}' has no place in the folder order")
		set(failed TRUE)
		continue()
	endif()
	file(STRINGS "${SOURCE_DIR}/${rel}" lines REGEX "^[ \t]*#include \"")
	foreach(line IN LISTS lines)
		string(REGEX REPLACE "^[ \t]*#include \"([^\"]+)\".*$" "\\1" inc "${line}")
		if(NOT EXISTS "${SOURCE_DIR}/${inc}")
			continue()
		endif()
		folder_of("${inc}" to)
		list(FIND ORDER "${to}" to_rank)
		if(to_rank GREATER from_rank)
			list(APPEND found "${rel} -> ${inc}")
		endif()
	endforeach()
endforeach()
list(SORT found)

foreach(entry IN LISTS found)
	message(SEND_ERROR "include against the folder order: ${entry}")
	set(failed TRUE)
endforeach()
if(failed)
	message(FATAL_ERROR "include direction check failed")
endif()
message(STATUS "every include between folders points down the folder order")
