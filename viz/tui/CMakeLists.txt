# 터미널 Viz (FTXUI). 설치된 FTXUI 6+ (brew ftxui 등)를 먼저 쓰고, 없으면 고정 버전을 받아 빌드한다.
find_package(ftxui 6 CONFIG QUIET)  # 6부터 OnRender() (Ubuntu 26.04 apt는 5.0이라 받아서 빌드)
if(NOT ftxui_FOUND)
  include(FetchContent)
  FetchContent_Declare(ftxui
    GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
    GIT_TAG v6.1.9
    GIT_SHALLOW TRUE)
  set(FTXUI_BUILD_EXAMPLES OFF CACHE INTERNAL "")
  set(FTXUI_BUILD_DOCS OFF CACHE INTERNAL "")
  set(FTXUI_ENABLE_INSTALL OFF CACHE INTERNAL "")
  FetchContent_MakeAvailable(ftxui)
  message(STATUS "srf/viz/tui: FTXUI v6.1.9 (받아서 빌드)")
else()
  message(STATUS "srf/viz/tui: FTXUI ${ftxui_VERSION} (설치된 것)")
endif()

add_library(srf_viz_tui_core STATIC core/viz_tui.cpp)
add_library(srf::viz_tui ALIAS srf_viz_tui_core)
target_include_directories(srf_viz_tui_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_link_libraries(srf_viz_tui_core PUBLIC srf::core ftxui::component ftxui::dom ftxui::screen)
target_compile_options(srf_viz_tui_core PRIVATE -Wall -Wextra -Wpedantic)

# 코어 TUI 플러그인 (topics, teleop, log)
add_library(srf_viz_tui_plugins STATIC
  plugins/topics_plugin.cpp
  plugins/teleop_plugin.cpp
  plugins/log_plugin.cpp
  plugins/resources_plugin.cpp
  plugins/registry.cpp)
add_library(srf::viz_tui_plugins ALIAS srf_viz_tui_plugins)
target_link_libraries(srf_viz_tui_plugins PUBLIC srf::viz_tui)
target_compile_options(srf_viz_tui_plugins PRIVATE -Wall -Wextra -Wpedantic)

add_executable(srf_viz_tui main.cpp)
target_link_libraries(srf_viz_tui PRIVATE srf::viz_tui_plugins)

if(SRF_BUILD_TESTS)
  add_executable(srf_viz_tui_tests tests.cpp)
  target_link_libraries(srf_viz_tui_tests PRIVATE srf::viz_tui_plugins)
  add_test(NAME srf_viz_tui_tests COMMAND srf_viz_tui_tests)
endif()

# 프로젝트별 TUI 플러그인/앱 (예: srf-default-ws/viz/tui). 프로젝트가 자기 main을 가진다.
set(SRF_VIZ_TUI_PROJECT_DIR "" CACHE PATH "Optional project-specific viz/tui plugin/app directory")
if(SRF_VIZ_TUI_PROJECT_DIR)
  add_subdirectory(${SRF_VIZ_TUI_PROJECT_DIR} ${CMAKE_CURRENT_BINARY_DIR}/project)
endif()

install(TARGETS srf_viz_tui_core srf_viz_tui_plugins srf_viz_tui ARCHIVE DESTINATION lib RUNTIME DESTINATION bin)
install(DIRECTORY include/ DESTINATION include)
