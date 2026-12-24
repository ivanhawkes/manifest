# Standing trade policies and their jobs, run by the world for a player's ship or an NPC's through the
# players' own commands (docs/policies.md).
manifest_add_module(policy
	DEPENDS
		content
		world
		command
		trade
		travel
		company
		procurement
	HEADERS
		include/manifest/policy/Policy.h
		include/manifest/policy/TradeScripts.h
	SOURCES
		src/Policy.cpp
		src/TradeScripts.cpp
	TESTS
		tests/PolicyTests.cpp
	PUBLIC_LIBRARIES
		Jettison::Sim
	PRIVATE_LIBRARIES
		Jettison::Core
		Jettison::Math
		Jettison::Physics
		Jettison::Reflect
		Jettison::Script
		Jettison::Time
		Manifest::Space
)
if(TARGET manifest_policy_tests)
	target_link_libraries(manifest_policy_tests PRIVATE manifest_host manifest_query Manifest::Space Jettison::Vfs)
	target_compile_definitions(manifest_policy_tests PRIVATE MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}")
	add_dependencies(manifest_policy_tests manifest_pack)

	# The example mod (mods/steady), and a module in C of scripts that rank by one fact or fail, each in
	# its own way. An imported SDK has no jettison_add_script, and its suite none of these cases.
	if(COMMAND jettison_add_script)
		# The compiler jettison_add_script runs for C is a variable of the SDK's own source directory.
		get_target_property(sdk_core Jettison::Core SOURCE_DIR)
		cmake_path(GET sdk_core PARENT_PATH sdk_engine)
		cmake_path(GET sdk_engine PARENT_PATH sdk_source)
		get_directory_property(JETTISON_SCRIPT_COMPILER
			DIRECTORY "${sdk_source}" DEFINITION JETTISON_SCRIPT_COMPILER)
		set(ranks "${CMAKE_CURRENT_BINARY_DIR}/test-scripts/ranks.wasm")
		jettison_add_script(manifest_policy_test_ranks
			OUTPUT "${ranks}"
			SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/scripts/ranks.c")
		add_dependencies(manifest_policy_tests manifest_policy_test_ranks)
		manifest_use_steady(manifest_policy_tests)
		target_sources(manifest_policy_tests PRIVATE tests/TradeScriptsTests.cpp)
		target_compile_definitions(manifest_policy_tests PRIVATE
			MANIFEST_POLICY_RANKS="${ranks}")
	endif()
endif()
