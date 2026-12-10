# A fuzz target: <name>, built from its source as manifest_fuzz_<name>, its seeds seeds/<name> and its
# dictionary dictionaries/<name>.dict, as Jettison's scripts/fuzz.sh reads a target given --sources
# source/apps/discord/fuzz. Its replay, every seed run once, is a test, which fails on no seeds.
function(manifest_add_fuzz_target name)
	cmake_parse_arguments(PARSE_ARGV 1 fuzz "" "SOURCE" "")
	set(target manifest_fuzz_${name})
	add_executable(${target} ${fuzz_SOURCE})
	set_target_properties(${target} PROPERTIES FOLDER "Fuzz")
	target_link_libraries(${target} PRIVATE Manifest::Discord sodium manifest_warnings)
	target_link_options(${target} PRIVATE -fsanitize=fuzzer)
	add_test(NAME fuzz_${name} COMMAND ${target} -runs=0 "${CMAKE_CURRENT_SOURCE_DIR}/seeds/${name}")
	set_tests_properties(fuzz_${name} PROPERTIES FAIL_REGULAR_EXPRESSION "INFO: +0 files found")
endfunction()

manifest_add_fuzz_target(discord_request SOURCE Request.cpp)
manifest_add_fuzz_target(discord_interaction SOURCE Interaction.cpp)
