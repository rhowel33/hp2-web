# Copies a finished browser build into engine/<hash>/ and points engine.json at it, for index.html.
# The linker rewrites SurrealEngine.js and SurrealEngine.wasm in place, so a page that loaded while a build
# was linking could get the new script with the old wasm, and fail to start. Each build gets its own folder
# instead and engine.json changes last, so a page always loads the script and wasm of one build.
#
# Usage: cmake -DBUILD_DIR=<folder with SurrealEngine.js and SurrealEngine.wasm> -P publish-engine.cmake

file(SHA256 "${BUILD_DIR}/SurrealEngine.js" js_hash)
file(SHA256 "${BUILD_DIR}/SurrealEngine.wasm" wasm_hash)
string(SHA256 hash "${js_hash}${wasm_hash}")
string(SUBSTRING "${hash}" 0 12 hash)
set(engine_dir "${BUILD_DIR}/engine")

# Fill a temporary folder and rename it, so the folder never exists half copied
if(NOT EXISTS "${engine_dir}/${hash}")
	file(REMOVE_RECURSE "${engine_dir}/${hash}.tmp")
	file(COPY "${BUILD_DIR}/SurrealEngine.js" "${BUILD_DIR}/SurrealEngine.wasm" DESTINATION "${engine_dir}/${hash}.tmp")
	file(RENAME "${engine_dir}/${hash}.tmp" "${engine_dir}/${hash}")
endif()

file(WRITE "${BUILD_DIR}/engine.json.tmp" "{\"dir\": \"engine/${hash}/\"}\n")
file(RENAME "${BUILD_DIR}/engine.json.tmp" "${BUILD_DIR}/engine.json")

# Keep the two newest older builds, for pages that read engine.json just before this one replaced it
file(GLOB builds LIST_DIRECTORIES true "${engine_dir}/*")
set(older)
foreach(build IN LISTS builds)
	if(NOT build STREQUAL "${engine_dir}/${hash}")
		file(TIMESTAMP "${build}/SurrealEngine.wasm" time "%Y%m%d%H%M%S")
		list(APPEND older "${time}|${build}")
	endif()
endforeach()
list(SORT older ORDER DESCENDING)
list(LENGTH older count)
if(count GREATER 2)
	list(SUBLIST older 2 -1 old_builds)
	foreach(entry IN LISTS old_builds)
		string(REGEX REPLACE "^[0-9]*\\|" "" build "${entry}")
		file(REMOVE_RECURSE "${build}")
	endforeach()
endif()

message(STATUS "Published the browser build as engine/${hash}")
