# Ships in space: Jettison's physics, docks, lanes and cruise in the hosted world, its stations and
# the ships parked on their pads, and a ship's journey from one venue to another
# (docs/travel.md). Below company, which parks a new player's ship through it.
manifest_add_module(travel
	DEPENDS
		content
		world
		command
	HEADERS
		include/manifest/travel/Customs.h
		include/manifest/travel/Passengers.h
		include/manifest/travel/Raids.h
		include/manifest/travel/Travel.h
	SOURCES
		src/Customs.cpp
		src/Passengers.cpp
		src/Raids.cpp
		src/Travel.cpp
	TESTS
		tests/BookingTests.cpp
		tests/CustomsTests.cpp
		tests/PassengerTests.cpp
		tests/RaidTests.cpp
		tests/RescueTests.cpp
		tests/TravelTests.cpp
	PUBLIC_LIBRARIES
		Jettison::Dock
		Jettison::Physics
		Jettison::Sim
		Jettison::Transit
	PRIVATE_LIBRARIES
		Jettison::Ai
		Jettison::Core
		Jettison::Profile
		Jettison::Reflect
		Jettison::Time
		Manifest::Space
		Jettison::Spatial
)
if(TARGET manifest_travel_tests)
	target_link_libraries(manifest_travel_tests PRIVATE manifest_host manifest_company manifest_query Jettison::Vfs)
	target_compile_definitions(manifest_travel_tests PRIVATE
		MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}"
		MANIFEST_MOD_PACK="${MANIFEST_PACK}"
		MANIFEST_PULSE_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/pulse"
		MANIFEST_MOON_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/moon"
		MANIFEST_BOOKINGS_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/bookings"
		MANIFEST_RAIDERS_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/raiders"
		MANIFEST_CUSTOMS_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/tests/overlays/customs")
	add_dependencies(manifest_travel_tests manifest_pack)
endif()
