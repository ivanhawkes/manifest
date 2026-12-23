# Cross-module suites belong here, not in the effects type module.
add_executable(manifest_effects_tests EffectsIntegrationTests.cpp)
target_link_libraries(manifest_effects_tests PRIVATE Manifest::Game manifest_test_helpers doctest::doctest_with_main manifest_warnings)
target_compile_options(manifest_effects_tests PRIVATE -ffp-contract=off)
target_compile_definitions(manifest_effects_tests PRIVATE MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}")
add_dependencies(manifest_effects_tests manifest_mod)
add_test(NAME effects COMMAND manifest_effects_tests)

# cmake/RunShard.cmake, the runner of the sharded suites (manifest_add_sharded_tests): a shard past the last
# case runs none and passes; one that cannot count the cases, or whose case fails, fails.
set(MANIFEST_SHARD_RUNNER -P ${PROJECT_SOURCE_DIR}/cmake/RunShard.cmake)
set(MANIFEST_SHARD_FAILS_A_CASE ${BASH_PROGRAM} -c
    "[[ \"$*\" == *--count* ]] && echo 'passing the current filters: 1' || exit 1" shard)
add_test(NAME shard_runner_empty_shard
    COMMAND ${CMAKE_COMMAND} -DSHARD=99 -DSHARDS=100 ${MANIFEST_SHARD_RUNNER} $<TARGET_FILE:manifest_effects_tests>)
add_test(NAME shard_runner_cannot_count COMMAND ${CMAKE_COMMAND} -DSHARD=1 -DSHARDS=1 ${MANIFEST_SHARD_RUNNER}
    ${CMAKE_COMMAND} -E false)
add_test(NAME shard_runner_failed_case COMMAND ${CMAKE_COMMAND} -DSHARD=1 -DSHARDS=1 ${MANIFEST_SHARD_RUNNER}
    ${MANIFEST_SHARD_FAILS_A_CASE})
set_tests_properties(shard_runner_cannot_count shard_runner_failed_case PROPERTIES WILL_FAIL TRUE)

# The trading fixture's whole loop, from the directory and the pack (W09).
add_executable(manifest_fixture_tests FixtureTests.cpp)
target_link_libraries(manifest_fixture_tests PRIVATE Manifest::Game manifest_host Manifest::Space manifest_test_helpers doctest::doctest_with_main manifest_warnings)
target_compile_options(manifest_fixture_tests PRIVATE -ffp-contract=off)
target_compile_definitions(manifest_fixture_tests PRIVATE
    MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}"
    MANIFEST_MOD_PACK="${MANIFEST_PACK}"
    MANIFEST_FIXTURE_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/overlays/quick-batches"
    MANIFEST_TRADER_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/overlays/one-trader"
    MANIFEST_FREIGHTER_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/overlays/freighter"
    MANIFEST_CARRIER_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/overlays/carrier"
    MANIFEST_CLIMB_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/overlays/climb"
    MANIFEST_POWER_OVERLAY="${CMAKE_CURRENT_SOURCE_DIR}/overlays/power")
add_dependencies(manifest_fixture_tests manifest_pack)
# Its longest cases are suites of their own, run beside the rest; the rest is every case they do
# not match, so a case added or renamed still runs.
set(MANIFEST_FIXTURE_CRUISE "*cruise fast-forwarded is the one stepped*")
set(MANIFEST_FIXTURE_ALONE "*no client trade alone*")
set(MANIFEST_FIXTURE_PRICES "*shortage pulls a cargo in*,*Eight days of two traders*")
set(MANIFEST_FIXTURE_BURN "*On the manned drive*")
set(MANIFEST_FIXTURE_TRAFFIC "*neighbouring stations of one orbit*")
set(MANIFEST_FIXTURE_GOVERNANCE "*governance fixture's project*")
set(MANIFEST_FIXTURE_DEVELOPMENT "*development fixture's homeworld*")
set(MANIFEST_FIXTURE_CARRIER "*pulse carrier between the yards*")
set(MANIFEST_FIXTURE_CLIMB "*climbs from its first rank to its last*")
set(MANIFEST_FIXTURE_POWER "*outgrows its power*,*with no power electrifies*,*builds a chip fab*,*held by its compute*,*ranks the skills of the industry*,*builds a nuclear plant*,*no more than the wind and sun*")
add_test(NAME fixture COMMAND manifest_fixture_tests
    "--test-case-exclude=${MANIFEST_FIXTURE_CRUISE},${MANIFEST_FIXTURE_ALONE},${MANIFEST_FIXTURE_PRICES},${MANIFEST_FIXTURE_BURN},${MANIFEST_FIXTURE_TRAFFIC},${MANIFEST_FIXTURE_GOVERNANCE},${MANIFEST_FIXTURE_DEVELOPMENT},${MANIFEST_FIXTURE_CARRIER},${MANIFEST_FIXTURE_CLIMB},${MANIFEST_FIXTURE_POWER}")
add_test(NAME fixture_cruise COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_CRUISE}")
add_test(NAME fixture_alone COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_ALONE}")
add_test(NAME fixture_prices COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_PRICES}")
add_test(NAME fixture_burn COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_BURN}")
add_test(NAME fixture_traffic COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_TRAFFIC}")
add_test(NAME fixture_governance COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_GOVERNANCE}")
add_test(NAME fixture_development COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_DEVELOPMENT}")
add_test(NAME fixture_carrier COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_CARRIER}")
add_test(NAME fixture_climb COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_CLIMB}")
add_test(NAME fixture_power COMMAND manifest_fixture_tests "--test-case=${MANIFEST_FIXTURE_POWER}")
# The fixtures pin state hashes, which the shipped release build has to give as the debug build does: the
# gate's release pass runs the suites labelled fingerprint (docs/build-and-gates.md, "What a gate runs").
set_tests_properties(fixture fixture_cruise fixture_burn fixture_traffic fixture_governance
    PROPERTIES LABELS fingerprint)
# The trade scenarios a change of the game's balance is checked with: scripts/balance.sh runs them, and the
# gate only with --balance.
set_tests_properties(
    fixture_alone fixture_prices fixture_development fixture_carrier fixture_climb fixture_power PROPERTIES LABELS "balance;fingerprint")

add_executable(manifest_data_tests DataTests.cpp)
target_link_libraries(manifest_data_tests PRIVATE Manifest::Game Jettison::Reflect Jettison::Vfs manifest_test_helpers manifest_warnings)
target_compile_definitions(manifest_data_tests PRIVATE DOCTEST_CONFIG_IMPLEMENT)
target_compile_options(manifest_data_tests PRIVATE -ffp-contract=off)
add_dependencies(manifest_data_tests manifest_mod)
add_test(NAME data COMMAND manifest_data_tests "${MANIFEST_MOD_DIRECTORY}")

add_test(NAME packaging COMMAND "${BASH_PROGRAM}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging-refusals.sh"
    "${MANIFEST_DATA_SOURCE_DIR}")

add_executable(manifest_mod_tests ModTests.cpp)
target_link_libraries(manifest_mod_tests PRIVATE Jettison::Vfs yaml-cpp::yaml-cpp manifest_test_helpers doctest::doctest_with_main manifest_warnings)
target_compile_definitions(manifest_mod_tests PRIVATE
    MANIFEST_MOD_DIRECTORY="${MANIFEST_MOD_DIRECTORY}"
    MANIFEST_MOD_PACK="${MANIFEST_PACK}"
    MANIFEST_HAS_CLIENT=$<BOOL:${MANIFEST_BUILD_CLIENT}>)
add_dependencies(manifest_mod_tests manifest_pack)
add_test(NAME mod COMMAND manifest_mod_tests)

# The SDK import boundary under a parent that provides the SDK (H01): configures only, no build.
add_test(NAME sdk_import COMMAND "${CMAKE_COMMAND}"
    "-DMANIFEST_ROOT=${PROJECT_SOURCE_DIR}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sdk-import"
    "-DGENERATOR=${CMAKE_GENERATOR}" "-DCXX=${CMAKE_CXX_COMPILER}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/sdk-import/check.cmake")
set_target_properties(manifest_effects_tests manifest_fixture_tests manifest_data_tests manifest_mod_tests PROPERTIES FOLDER "Test")
