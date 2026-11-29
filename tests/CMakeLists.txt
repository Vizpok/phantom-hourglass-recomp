add_executable(test_common test_common.cpp)
target_link_libraries(test_common PRIVATE ntr_common)
add_test(NAME common COMMAND test_common)

# Frame interpolation's stream matching and blending (no melonDS or game data needed).
add_executable(test_gx test_gx.cpp ${PROJECT_SOURCE_DIR}/runtime/src/gx_match.cpp)
target_include_directories(test_gx PRIVATE ${PROJECT_SOURCE_DIR}/runtime/src)
add_test(NAME gx COMMAND test_gx)

# What the DS sees of the host's buttons (taps, mashing) against a game that reads them every second frame.
add_executable(test_input test_input.cpp)
target_include_directories(test_input PRIVATE ${PROJECT_SOURCE_DIR}/runtime/src)
add_test(NAME input COMMAND test_input)

# Local offline achievements evaluator & persistence (RetroAchievements set #14323).
add_executable(test_achievements test_achievements.cpp ${PROJECT_SOURCE_DIR}/frontend/src/achievements.cpp)
target_include_directories(test_achievements PRIVATE ${PROJECT_SOURCE_DIR}/frontend/src ${PROJECT_SOURCE_DIR}/runtime/include)
target_link_libraries(test_achievements PRIVATE SDL3::Headers)
add_test(NAME achievements COMMAND test_achievements)

# Bench tool (not a test): how interpolation pairs two dumped GX scenes (--gx-dump-at-frame).
add_executable(gx_pairs gx_pairs.cpp ${PROJECT_SOURCE_DIR}/runtime/src/gx_match.cpp)
target_include_directories(gx_pairs PRIVATE ${PROJECT_SOURCE_DIR}/runtime/src)

# Where the screens go: the console round both, widescreen, and telling a scene with 3D on both screens.
add_executable(test_layout test_layout.cpp)
target_include_directories(test_layout PRIVATE ${PROJECT_SOURCE_DIR}/frontend/src ${PROJECT_SOURCE_DIR}/runtime/src)
add_test(NAME layout COMMAND test_layout)

# The stylus and the mouse's frame (stylus.hpp, layout.hpp: no SDL).
add_executable(test_stylus test_stylus.cpp)
target_include_directories(test_stylus PRIVATE ${PROJECT_SOURCE_DIR}/frontend/src)
add_test(NAME stylus COMMAND test_stylus)

# The sound when the menu stops the game and lets it go on.
add_executable(test_sound_fade test_sound_fade.cpp)
target_include_directories(test_sound_fade PRIVATE ${PROJECT_SOURCE_DIR}/frontend/src)
add_test(NAME sound_fade COMMAND test_sound_fade)

# The PC's menu, its drawing noted instead of drawn.
add_executable(test_menu test_menu.cpp ${PROJECT_SOURCE_DIR}/frontend/src/menu.cpp
               ${PROJECT_SOURCE_DIR}/frontend/src/controls.cpp ${PROJECT_SOURCE_DIR}/frontend/src/controls_page.cpp)
target_include_directories(test_menu PRIVATE ${PROJECT_SOURCE_DIR}/frontend/src ${PROJECT_SOURCE_DIR}/runtime/include)
target_link_libraries(test_menu PRIVATE SDL3::Headers)
add_test(NAME menu COMMAND test_menu)

# What the keys and the gamepad do: the defaults as they always were, controls.ini, what takes a key from what.
add_executable(test_controls test_controls.cpp ${PROJECT_SOURCE_DIR}/frontend/src/controls.cpp)
target_include_directories(test_controls PRIVATE ${PROJECT_SOURCE_DIR}/frontend/src)
target_link_libraries(test_controls PRIVATE SDL3::Headers)
add_test(NAME controls COMMAND test_controls)
