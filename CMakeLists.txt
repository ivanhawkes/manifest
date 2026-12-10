cmake_minimum_required(VERSION 3.28)

project(Manifest VERSION 0.0.1 DESCRIPTION "Civilisation trade simulation for Jettison" LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# No C++ modules are used; keep compile commands directly usable by clang-tidy.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# As in Jettison, a host consuming the library does not inherit its test build. Testing is enabled
# without include(CTest), whose dashboard targets (Experimental and the rest) submit to a dashboard
# Manifest has not, and are the top directory's, which a gate building what a change reaches builds.
option(MANIFEST_BUILD_TESTS "Build Manifest's test suites" ${PROJECT_IS_TOP_LEVEL})
if(MANIFEST_BUILD_TESTS)
    option(BUILD_TESTING "Build the testing tree" ON)
    if(BUILD_TESTING)
        enable_testing()
    endif()
endif()
include(FetchContent)
option(MANIFEST_BUILD_TUI "Build the development terminal interface" ${PROJECT_IS_TOP_LEVEL})
option(MANIFEST_BUILD_CLIENT "Build the graphical client, on the engine's shell" ${PROJECT_IS_TOP_LEVEL})
option(MANIFEST_WERROR "Treat project warnings as errors" OFF)
option(MANIFEST_CCACHE "Compile through ccache when available" ON)
option(MANIFEST_FUZZ "Build the fuzz targets and register their seed replays with CTest" OFF)
if(MANIFEST_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(MANIFEST_CCACHE_PROGRAM ccache)
    if(MANIFEST_CCACHE_PROGRAM)
        set(CMAKE_C_COMPILER_LAUNCHER "${MANIFEST_CCACHE_PROGRAM}")
        set(CMAKE_CXX_COMPILER_LAUNCHER "${MANIFEST_CCACHE_PROGRAM}")
    endif()
endif()

add_subdirectory(source/external)

# The engine owns the SDK versions and ABI settings. Link its warnings privately, so
# consumers inherit the API and dependencies, without inheriting our build policy.
add_library(manifest_warnings INTERFACE)
target_link_libraries(manifest_warnings INTERFACE jettison_warnings)
if(MANIFEST_WERROR)
    target_compile_options(manifest_warnings INTERFACE -Werror)
endif()

# ─── Generated Game Data ───
# The YAML is edited as separate files under data/, and data/build.sh, which needs yq (mikefarah
# v4), writes the engine's definition records from it, one file per definition, under
# data/definitions.
set(MANIFEST_DATA_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data")
set(MANIFEST_DEFINITIONS_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/data/definitions")

# The records are named by their IDs, so the directory stands for them, through a stamp.
set(MANIFEST_DATA_OUTPUTS "${CMAKE_CURRENT_BINARY_DIR}/data/definitions.stamp")

find_program(YQ_EXECUTABLE NAMES yq)
find_program(BASH_PROGRAM NAMES bash)

if(YQ_EXECUTABLE AND NOT BASH_PROGRAM)
    message(FATAL_ERROR "data/build.sh needs bash, and bash was not found.")
endif()

if(NOT YQ_EXECUTABLE AND MANIFEST_BUILD_TESTS AND BUILD_TESTING)
    # A missing yq takes the generated documents and the data test suite with it.
    # Refuse the configure rather than configure a test suite that runs nothing.
    message(FATAL_ERROR
        "yq (mikefarah/yq v4) was not found: the definition records cannot be built "
        "and the data test suite cannot run. Activate the development shell "
        "(direnv allow) or install mikefarah/yq v4. Build without the tests with "
        "-DBUILD_TESTING=OFF.")
endif()

if(YQ_EXECUTABLE)
    execute_process(
        COMMAND "${YQ_EXECUTABLE}" --version
        OUTPUT_VARIABLE YQ_VERSION_STRING
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE
    )
    if(NOT YQ_VERSION_STRING MATCHES "mikefarah" AND NOT YQ_VERSION_STRING MATCHES "[ (]v?4[.0-9]*[ )]?$")
        message(WARNING
            "data/build.sh expects mikefarah/yq v4; found '${YQ_VERSION_STRING}'. "
            "The records may not build.")
    endif()

    # Every source file under data/ is a document yq loads on its own, and the files
    # refer to each other by id - itemId, skillId, categoryId, ageId - so no anchor has
    # to survive the trip from one file to the next: any yq v4 builds the data. The
    # development shell pins v4.54.1, and that is the version the records are tested with,
    # which is what the warning is about.
    set(MANIFEST_YQ_TESTED_VERSION "4.54.1")
    if(NOT YQ_VERSION_STRING MATCHES "${MANIFEST_YQ_TESTED_VERSION}")
        message(WARNING
            "The records are tested with mikefarah/yq v${MANIFEST_YQ_TESTED_VERSION}, the "
            "version the development shell pins; found '${YQ_VERSION_STRING}'. The script is "
            "plain v4 syntax and the source files link by id, so a v4 of any version "
            "should build it. Use the devenv shell for the tested version, or configure "
            "with -DBUILD_TESTING=OFF.")
    endif()

    # Only the source YAML, never what build.sh writes into data/ when it is run by hand.
    file(GLOB_RECURSE MANIFEST_DATA_INPUTS CONFIGURE_DEPENDS
        "${MANIFEST_DATA_SOURCE_DIR}/*.yaml"
        "${MANIFEST_DATA_SOURCE_DIR}/*.yml"
    )
    list(FILTER MANIFEST_DATA_INPUTS EXCLUDE REGEX "/data/(core-config|definitions)/")

    add_custom_command(
        OUTPUT ${MANIFEST_DATA_OUTPUTS}
        COMMAND "${BASH_PROGRAM}" "${MANIFEST_DATA_SOURCE_DIR}/build.sh"
            "${MANIFEST_DEFINITIONS_OUTPUT_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/data/definitions.stamp"
        DEPENDS "${MANIFEST_DATA_SOURCE_DIR}/build.sh" ${MANIFEST_DATA_INPUTS}
        WORKING_DIRECTORY "${MANIFEST_DATA_SOURCE_DIR}"
        COMMENT "Writing the definition records into data/definitions"
        VERBATIM
    )

    add_custom_target(manifest_data DEPENDS ${MANIFEST_DATA_OUTPUTS})
endif()


include(cmake/ManifestModule.cmake)
include(cmake/Distribution.cmake)
set(MANIFEST_MOD_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mods/manifest")
# Where a distribution's executables find it (Manifest::Host::DefaultContent).
set(MANIFEST_PACK "${CMAKE_CURRENT_BINARY_DIR}/share/manifest/manifest.pack")
# The servers a client of this build pins the keys of, beside the content (Manifest::Host::DefaultServers).
set(MANIFEST_SERVERS "${CMAKE_CURRENT_BINARY_DIR}/share/manifest/servers.yaml")
configure_file(source/apps/manifest/servers.yaml "${MANIFEST_SERVERS}" COPYONLY)
add_subdirectory(source)

# Manifest's own models (docs/art-standards.md): the art source tree cooked by the engine's cook into
# the build tree, its record kept there between builds, so only what changed is cooked again.
set(MANIFEST_COOKED_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/cooked")
add_custom_target(manifest_cook
    COMMAND jettison_cook "${CMAKE_CURRENT_SOURCE_DIR}/art/source" "${MANIFEST_COOKED_DIRECTORY}"
    COMMENT "Cooking Manifest's art source tree"
    VERBATIM)
add_dependencies(manifest_cook jettison_cook)

# A mod is content, not a native shared library. Keep its virtual paths stable in
# both directory and pack form; the C++ systems remain a host-side library for now.
add_custom_target(manifest_mod
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${MANIFEST_MOD_DIRECTORY}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${MANIFEST_MOD_DIRECTORY}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/mods/manifest/mod.yaml" "${MANIFEST_MOD_DIRECTORY}/mod.yaml"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${MANIFEST_DEFINITIONS_OUTPUT_DIR}" "${MANIFEST_MOD_DIRECTORY}/defs"
    # Authored as the records themselves, so staged as they are.
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scenarios" "${MANIFEST_MOD_DIRECTORY}/defs/scenarios"
    # The graphical client's scene, screens and their words, at the paths the engine's shell reads.
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/mods/manifest/scene" "${MANIFEST_MOD_DIRECTORY}/scene"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/mods/manifest/ui" "${MANIFEST_MOD_DIRECTORY}/ui"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/mods/manifest/strings" "${MANIFEST_MOD_DIRECTORY}/strings"
    # The cooked models and their library, not the cook's record.
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${MANIFEST_COOKED_DIRECTORY}/models" "${MANIFEST_MOD_DIRECTORY}/models"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${MANIFEST_COOKED_DIRECTORY}/materials" "${MANIFEST_MOD_DIRECTORY}/materials"
    VERBATIM)
add_dependencies(manifest_mod manifest_cook)
# The client's fallback face for Japanese, fetched by source/external, loaded from fonts/ by the shell.
if(MANIFEST_BUILD_CLIENT)
    add_custom_command(TARGET manifest_mod POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${MANIFEST_MOD_DIRECTORY}/fonts"
        COMMAND ${CMAKE_COMMAND} -E copy
            "${MANIFEST_NOTO_SANS_JP}" "${MANIFEST_MOD_DIRECTORY}/fonts/NotoSansJP-Regular.otf"
        VERBATIM)
endif()
if(TARGET manifest_data)
    add_dependencies(manifest_mod manifest_data)
else()
    # Packaging without yq must fail, rather than ship a directory missing its game data.
    add_custom_command(TARGET manifest_mod PRE_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "manifest_mod requires mikefarah/yq v4"
        COMMAND ${CMAKE_COMMAND} -E false)
endif()

# The staged directory is validated with each scenario before it is packed, and the pack after, its
# content manifest the directory's to the byte: content the host would refuse is never packed, and a
# pack that loads differently fails the build. The validator does not depend on what it validates.
file(GLOB MANIFEST_SCENARIOS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/scenarios/*.yaml")
# And the one data/build.sh makes of trading and its additions.
list(APPEND MANIFEST_SCENARIOS "${CMAKE_CURRENT_SOURCE_DIR}/data/scenario-additions/stargates.yaml")
set(MANIFEST_VALIDATED_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/validated")
set(manifest_validate_mod_commands)
set(manifest_validate_pack_commands)
foreach(scenario_file IN LISTS MANIFEST_SCENARIOS)
    cmake_path(GET scenario_file STEM scenario)
    set(manifests "${MANIFEST_VALIDATED_DIRECTORY}/${scenario}")
    list(APPEND manifest_validate_mod_commands
        COMMAND manifest-validate --content "${MANIFEST_MOD_DIRECTORY}" --scenario ${scenario}
            --manifest "${manifests}.directory.manifest")
    list(APPEND manifest_validate_pack_commands
        COMMAND manifest-validate --content "${MANIFEST_PACK}"
            --scenario ${scenario} --manifest "${manifests}.pack.manifest"
        COMMAND ${CMAKE_COMMAND} -E compare_files
            "${manifests}.directory.manifest" "${manifests}.pack.manifest")
endforeach()
add_custom_target(manifest_validate_mod
    COMMAND ${CMAKE_COMMAND} -E make_directory "${MANIFEST_VALIDATED_DIRECTORY}"
    ${manifest_validate_mod_commands}
    COMMENT "Validating the staged content with each scenario"
    VERBATIM)
add_dependencies(manifest_validate_mod manifest_mod manifest-validate)
jettison_add_pack(manifest_pack
    SOURCE "${MANIFEST_MOD_DIRECTORY}"
    OUTPUT "${MANIFEST_PACK}"
    DEPENDS manifest_validate_mod)
add_custom_target(manifest_validate_pack
    ${manifest_validate_pack_commands}
    COMMENT "Validating the pack with each scenario, against the staged content"
    VERBATIM)
add_dependencies(manifest_validate_pack manifest_pack)

if(MANIFEST_DISTRIBUTION AND MANIFEST_BUILD_TESTS AND BUILD_TESTING)
    set(distributed
        $<TARGET_FILE:manifest> $<TARGET_FILE:manifest-token> $<TARGET_FILE:manifest-validate>)
    if(MANIFEST_BUILD_TUI)
        list(APPEND distributed $<TARGET_FILE:manifest_tui>)
    endif()
    add_test(NAME distribution
        COMMAND "${BASH_PROGRAM}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-distribution.sh" ${distributed})
endif()
