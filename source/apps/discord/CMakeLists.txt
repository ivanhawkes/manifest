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
