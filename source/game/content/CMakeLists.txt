# The engine-loaded definitions, their validation as one set and its identity. Above types, config,
# progression and effects, which never depend back on it
# (docs/content.md).
manifest_add_module(content
	DEPENDS
		types
		config
		progression
		effects
	HEADERS
		include/manifest/content/Content.h
		include/manifest/content/ContentIdentity.h
		include/manifest/content/Definitions.h
		include/manifest/content/Gear.h
		include/manifest/content/PadPoles.h
		include/manifest/content/Growth.h
		include/manifest/content/NameFilter.h
		include/manifest/content/PolicyScripts.h
	SOURCES
		src/Content.cpp
		src/ContentIdentity.cpp
		src/Definitions.cpp
		src/Gear.cpp
		src/PadPoles.cpp
		src/Growth.cpp
		src/NameFilter.cpp
		src/PolicyScripts.cpp
	TESTS
		tests/ContentTests.cpp
		tests/NameFilterTests.cpp
	PUBLIC_LIBRARIES
		EnTT::EnTT
		Jettison::Dock
		Jettison::Physics
		Jettison::Script
		Jettison::Serialise
		Manifest::Space
		Jettison::Transit
		Jettison::Vfs
	PRIVATE_LIBRARIES
		Jettison::Core
		Jettison::Math
		Jettison::Reflect
		Jettison::Sim
		Jettison::Time
)
if(TARGET manifest_content_tests)
	target_link_libraries(manifest_content_tests PRIVATE Jettison::Dock Jettison::Reflect Jettison::Sim yaml-cpp::yaml-cpp)
	target_compile_definitions(manifest_content_tests PRIVATE
		MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}"
		MANIFEST_MOD_PACK="${MANIFEST_PACK}")
	add_dependencies(manifest_content_tests manifest_pack)
endif()
