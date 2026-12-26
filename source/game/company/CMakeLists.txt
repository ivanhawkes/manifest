# A player's company in the hosted world: its provisioning and its ships' cargo, as commands on the
# one admission path (docs/companies.md, "The commands").
# The cases that start the stargates world take minutes in a Debug build, so they are suites of their own,
# run beside the rest: the expeditions' file, and the three port cases that host the world. `company` is
# every case they do not match, so a case added or renamed still runs. Each of the three is sharded
# (manifest_add_sharded_tests): CTest tests <suite>/1 .. <suite>/<shards>, the cases side by side.
set(MANIFEST_COMPANY_EXPEDITIONS "*ExpeditionTests.cpp")
set(MANIFEST_COMPANY_STARGATES_PORTS
	"*public port is supplied by tender*,*sites serve can have a port built*,*An AI-run region starts its public port*")
manifest_add_module(company
	DEPENDS
		content
		world
		command
		trade
		travel
	HEADERS
		include/manifest/company/Company.h
	SOURCES
		src/Company.cpp
		src/Concessions.cpp
		src/Expeditions.cpp
		src/Frontier.cpp
		src/Lobbies.cpp
		src/Ports.cpp
	TESTS
		tests/CompanyTests.cpp
		tests/ConcessionTests.cpp
		tests/ExpeditionTests.cpp
		tests/PortTests.cpp
		tests/ShipyardTests.cpp
	SHARDS 12
	TEST_ARGUMENTS
		"--source-file-exclude=${MANIFEST_COMPANY_EXPEDITIONS}"
		"--test-case-exclude=${MANIFEST_COMPANY_STARGATES_PORTS}"
	PUBLIC_LIBRARIES
		Jettison::Sim
	PRIVATE_LIBRARIES
		Jettison::Core
		Jettison::Math
		Jettison::Physics
		Jettison::Reflect
		Jettison::Time
)
if(TARGET manifest_company_tests)
	target_link_libraries(manifest_company_tests PRIVATE manifest_host manifest_query Jettison::Vfs)
	target_compile_definitions(manifest_company_tests PRIVATE
		MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}"
		MANIFEST_CROWD_ONLY_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/crowd-only"
		MANIFEST_WIDE_OPEN_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/wide-open")
	add_dependencies(manifest_company_tests manifest_pack)
	manifest_add_sharded_tests(company_expeditions manifest_company_tests 34
		"--source-file=${MANIFEST_COMPANY_EXPEDITIONS}")
	manifest_add_sharded_tests(company_stargates_ports manifest_company_tests 3
		"--test-case=${MANIFEST_COMPANY_STARGATES_PORTS}")
endif()
