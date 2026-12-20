# Regions' public projects and their procurement (W12, docs/governance.md, "Projects and the queue"): a
# project's inputs gathered, consumed once and worked at its region's workshop, unlocking its recipe
# there.
manifest_add_module(procurement
	DEPENDS
		content
		world
		command
		trade
	HEADERS
		include/manifest/procurement/Freight.h
		include/manifest/procurement/Procurement.h
	SOURCES
		src/Auction.cpp
		src/Auction.h
		src/Freight.cpp
		src/Procurement.cpp
	TESTS
		tests/ProcurementTests.cpp
	PUBLIC_LIBRARIES
		Jettison::Sim
	PRIVATE_LIBRARIES
		Jettison::Core
		Jettison::Math
		Jettison::Profile
		Jettison::Reflect
		Jettison::Time
)
if(TARGET manifest_procurement_tests)
	target_link_libraries(manifest_procurement_tests PRIVATE manifest_company manifest_host manifest_query Jettison::Vfs)
	target_compile_definitions(manifest_procurement_tests PRIVATE MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}")
	add_dependencies(manifest_procurement_tests manifest_pack)
endif()
