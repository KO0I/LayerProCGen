add_executable(layerprocgen_tests
    smoke_test.cpp
    common/coordinate_test.cpp
    common/fixed_test.cpp
    common/point_test.cpp
    common/bounds_test.cpp
    common/random_hash_test.cpp
    common/floating_origin_test.cpp
    core/rolling_grid_test.cpp
    core/work_tracker_test.cpp
    core/object_pool_test.cpp
    core/main_thread_action_queue_test.cpp
    save_state/save_state_test.cpp)
target_link_libraries(layerprocgen_tests PRIVATE LayerProCGen::layerprocgen Catch2::Catch2WithMain)
lpcg_enable_warnings(layerprocgen_tests)
lpcg_enable_sanitizers(layerprocgen_tests)
include(Catch)
catch_discover_tests(layerprocgen_tests)
