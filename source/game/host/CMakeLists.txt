# Manifest composed into Jettison's host: its package policy and start-up. Not in Manifest::Game,
# so the model library never depends on the host that will drive it.
manifest_add_module(host
	DEPENDS
		content
		world
		command
		travel
		company
		trade
		policy
		procurement
	HEADERS
		include/manifest/host/ActivityLog.h
		include/manifest/host/Journal.h
		include/manifest/host/Locations.h
		include/manifest/host/RunningTime.h
		include/manifest/host/Start.h
		include/manifest/host/WorldDirectory.h
	SOURCES
		src/ActivityLog.cpp
		src/Journal.cpp
		src/Locations.cpp
		src/RunningTime.cpp
		src/Start.cpp
		src/WorldDirectory.cpp
	TESTS
		tests/HostTests.cpp
		tests/JournalTests.cpp
	PUBLIC_LIBRARIES
		Jettison::Core
		Jettison::Host
	PRIVATE_LIBRARIES
		Jettison::Jobs
		Jettison::Platform
		Jettison::Time
)

# The trees the build is made from, taken again at every build (cmake/Revision.cmake). The SDK's
# checkout is found from one of its targets, whether it was fetched at the pin or given locally.
find_package(Git REQUIRED)
get_target_property(sdk_directory Jettison::Core SOURCE_DIR)
set(revision "${CMAKE_CURRENT_BINARY_DIR}/Revision.cpp")
add_custom_target(manifest_revision
	COMMAND "${CMAKE_COMMAND}" "-DGIT=${GIT_EXECUTABLE}" "-DGAME=${PROJECT_SOURCE_DIR}"
		"-DSDK=${sdk_directory}" "-DVERSION=${PROJECT_VERSION}"
		"-DWORK=${CMAKE_CURRENT_BINARY_DIR}/revision"
		"-DIN=${CMAKE_CURRENT_SOURCE_DIR}/src/Revision.cpp.in" "-DOUT=${revision}"
		-P "${PROJECT_SOURCE_DIR}/cmake/Revision.cmake"
	BYPRODUCTS "${revision}"
	VERBATIM)
target_sources(manifest_host PRIVATE "${revision}")
add_dependencies(manifest_host manifest_revision)

if(TARGET manifest_host_tests)
	target_link_libraries(manifest_host_tests PRIVATE Jettison::Vfs)
	target_compile_definitions(manifest_host_tests PRIVATE
		MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}"
		MANIFEST_MOD_PACK="${MANIFEST_PACK}"
		MANIFEST_HOST_OVERLAYS="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays")
	# Also what stages the content the manifest executable's checks start from.
	add_dependencies(manifest_host_tests manifest_pack)

	# The keeper overlay's script, compiled as a mod's is, against the bindings Manifest's types make
	# (tests/scripts/jettison_script.rs, which the suite checks are this build's); the suite puts it
	# beside the overlay. In Rust: a C script's compiler is a variable of the engine's own scope, which a
	# fetching game does not see.
	# An imported SDK (source/test/sdk-import) has no jettison_add_script, and its suite no such case.
	if(COMMAND jettison_add_script)
		set(keeper "${CMAKE_CURRENT_BINARY_DIR}/test-scripts/keeper.wasm")
		jettison_add_script(manifest_host_test_keeper
			OUTPUT "${keeper}"
			SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/scripts/keeper.rs")
		add_dependencies(manifest_host_tests manifest_host_test_keeper)
		target_compile_definitions(manifest_host_tests PRIVATE
			MANIFEST_HOST_KEEPER="${keeper}"
			MANIFEST_HOST_SCRIPTS="${CMAKE_CURRENT_SOURCE_DIR}/tests/scripts"
			MANIFEST_HOST_SCRIPT_OUTPUT="${CMAKE_CURRENT_BINARY_DIR}")
	endif()
endif()
