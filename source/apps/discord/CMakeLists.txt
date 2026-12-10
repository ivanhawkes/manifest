# The Discord endpoint for a dedicated server's players (L01, D-151): /join, answered with the member's
# token, seen by them alone (docs/server.md, "Join from Discord"). Linux only, on POSIX sockets.
manifest_add_module(discord
	DEPENDS
		remote
		host
	HEADERS
		include/manifest/discord/Http.h
		include/manifest/discord/Interactions.h
	SOURCES
		src/Http.cpp
		src/Interactions.cpp
	TESTS
		tests/DiscordTests.cpp
	PUBLIC_LIBRARIES
		Jettison::Vfs
	PRIVATE_LIBRARIES
		Jettison::Net
		Jettison::Reflect
		Jettison::Serialise
		sodium
		yaml-cpp::yaml-cpp
)
set_target_properties(manifest_discord PROPERTIES FOLDER "Apps")

add_executable(manifest-discord main.cpp)
set_target_properties(manifest-discord PROPERTIES FOLDER "Apps")
target_link_libraries(manifest-discord PRIVATE Manifest::Discord Manifest::Host manifest_warnings)
manifest_distributed(manifest-discord)

if(MANIFEST_BUILD_TESTS AND BUILD_TESTING)
	# The suite signs as Discord does, with a key pair of its own.
	target_link_libraries(manifest_discord_tests PRIVATE sodium)
	# The endpoint's socket: what it refuses before a signature is checked, and its limit by address.
	add_test(NAME discord_smoke COMMAND "${BASH_PROGRAM}" "${CMAKE_CURRENT_SOURCE_DIR}/discord-smoke.sh"
		$<TARGET_FILE:manifest-discord>)
endif()

if(MANIFEST_FUZZ)
	# The fuzz targets (docs/build-and-gates.md, "Fuzzing"): the endpoint and the accounts it edits are
	# instrumented for coverage, and no library, so the fuzzer explores the project's own code. Each
	# target's replay of its seeds is a test.
	target_compile_options(manifest_discord PRIVATE -fsanitize=fuzzer-no-link)
	target_compile_options(manifest_remote PRIVATE -fsanitize=fuzzer-no-link)
	foreach(name request interaction)
		set(target manifest_fuzz_discord_${name})
		string(SUBSTRING "${name}" 0 1 first)
		string(SUBSTRING "${name}" 1 -1 rest)
		string(TOUPPER "${first}" first)
		add_executable(${target} fuzz/${first}${rest}.cpp)
		set_target_properties(${target} PROPERTIES FOLDER "Fuzz")
		target_link_libraries(${target} PRIVATE Manifest::Discord sodium manifest_warnings)
		target_link_options(${target} PRIVATE -fsanitize=fuzzer)
		add_test(NAME fuzz_discord_${name}
			COMMAND ${target} -runs=0 "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/seeds/${name}")
		set_tests_properties(fuzz_discord_${name} PROPERTIES FAIL_REGULAR_EXPRESSION "INFO: +0 files found")
	endforeach()
endif()
