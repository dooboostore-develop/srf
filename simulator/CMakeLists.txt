find_package(Threads REQUIRED)

# 3D 강체 물리: MuJoCo (접촉·마찰·관절·모터). 설치된 것을 먼저 쓰고, 없으면 고정 버전을 받아 mujoco 라이브러리만 빌드한다
#   (EXCLUDE_FROM_ALL: 예제·플러그인은 빌드하지 않는다 — sdf 플러그인은 새 clang 에서 -Werror 로 깨진다)
find_package(mujoco 3.3 CONFIG QUIET)
if(NOT mujoco_FOUND)
  include(FetchContent)
  FetchContent_Declare(mujoco
    GIT_REPOSITORY https://github.com/google-deepmind/mujoco.git
    GIT_TAG 3.3.0
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL)
  set(MUJOCO_BUILD_EXAMPLES OFF CACHE INTERNAL "")
  set(MUJOCO_BUILD_SIMULATE OFF CACHE INTERNAL "")
  set(MUJOCO_BUILD_TESTS OFF CACHE INTERNAL "")
  set(MUJOCO_TEST_PYTHON_UTIL OFF CACHE INTERNAL "")
  FetchContent_MakeAvailable(mujoco)
  message(STATUS "srf/simulator: MuJoCo 3.3.0 (받아서 빌드)")
endif()

# 물리/월드 + 런타임: Qt 없이도 빌드된다. 구체 로봇/월드는 assets 라이브러리에 둔다.
add_library(srf_simulator_core STATIC
  core/world.cpp
  core/runner.cpp
  core/snapshot.cpp
  core/simulator.cpp
  core/physics.cpp
)
add_library(srf::simulator ALIAS srf_simulator_core)

target_include_directories(srf_simulator_core
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/core
)

target_link_libraries(srf_simulator_core PUBLIC srf::core Threads::Threads mujoco::mujoco)
target_compile_features(srf_simulator_core PUBLIC cxx_std_20)
target_compile_options(srf_simulator_core PRIVATE -Wall -Wextra -Wpedantic)

# 바로 쓸 수 있는 월드/오브젝트/ROS 어댑터. 앱은 필요한 것만 골라 쓰거나
# 자기 월드/로봇을 만들어 Simulator에 직접 넣으면 된다.
add_library(srf_simulator_assets STATIC
  worlds/maze_world.cpp
  worlds/room_world.cpp
  objects/puck.cpp
  objects/obstacle.cpp
  robots/turtlebot/turtlebot.cpp
)
add_library(srf::simulator_assets ALIAS srf_simulator_assets)
target_include_directories(srf_simulator_assets
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(srf_simulator_assets PUBLIC srf::simulator)
target_compile_features(srf_simulator_assets PUBLIC cxx_std_20)
target_compile_options(srf_simulator_assets PRIVATE -Wall -Wextra -Wpedantic)

# 진실(월드/로봇) 화면과 시뮬레이터 실행기: Qt6가 필요하다.
find_package(Qt6 6.4 QUIET COMPONENTS Core Gui Widgets)
if(Qt6_FOUND)
  if(APPLE AND TARGET WrapOpenGL::WrapOpenGL)
    get_target_property(_srf_simulator_wrap_libs WrapOpenGL::WrapOpenGL INTERFACE_LINK_LIBRARIES)
    if(_srf_simulator_wrap_libs)
      list(FILTER _srf_simulator_wrap_libs EXCLUDE REGEX "AGL")
      set_target_properties(WrapOpenGL::WrapOpenGL PROPERTIES
        INTERFACE_LINK_LIBRARIES "${_srf_simulator_wrap_libs}")
    endif()
  endif()
  set(CMAKE_AUTOMOC ON)
  add_library(srf_simulator_qt STATIC
    core/simulator_window.cpp
    include/srf/simulator/simulator_window.hpp
  )
  add_library(srf::simulator_qt ALIAS srf_simulator_qt)
  target_include_directories(srf_simulator_qt
    PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
      $<INSTALL_INTERFACE:include>
  )
  target_link_libraries(srf_simulator_qt PUBLIC
    srf::simulator Qt6::Core Qt6::Gui Qt6::Widgets)
  target_compile_options(srf_simulator_qt PRIVATE -Wall -Wextra -Wpedantic)

  if(SRF_BUILD_EXAMPLES AND TARGET srf::viz)
    add_executable(srf_simulator
      apps/demo/main.cpp
      apps/demo/robot_bridge.cpp
      apps/demo/map_publisher.cpp
    )
    target_include_directories(srf_simulator PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/apps/demo)
    target_link_libraries(srf_simulator PRIVATE
      srf::simulator_assets
      srf::simulator_qt
      srf::viz
    )
    target_compile_definitions(srf_simulator PRIVATE
      SRF_SIMULATOR_URDF="${CMAKE_CURRENT_SOURCE_DIR}/robots/turtlebot/turtlebot.urdf"
    )
    target_compile_options(srf_simulator_core PRIVATE -Wall -Wextra -Wpedantic)
  endif()
else()
  message(STATUS "srf/simulator: Qt6를 찾지 못해 SimulatorWindow/앱은 건너뛴다")
endif()

if(SRF_BUILD_TESTS)
  add_executable(srf_simulator_tests
    tests/test_sim.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../engine/tests/test_main.cpp
  )
  target_include_directories(srf_simulator_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../engine/tests)
  target_link_libraries(srf_simulator_tests PRIVATE srf::simulator_assets)
  target_compile_definitions(srf_simulator_tests PRIVATE
    SRF_SIMULATOR_URDF="${CMAKE_CURRENT_SOURCE_DIR}/robots/turtlebot/turtlebot.urdf"
  )
  target_compile_options(srf_simulator_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME srf_simulator_tests COMMAND srf_simulator_tests)
endif()

install(TARGETS srf_simulator_core srf_simulator_assets ARCHIVE DESTINATION lib)
if(Qt6_FOUND)
  install(TARGETS srf_simulator_qt ARCHIVE DESTINATION lib)
endif()
install(DIRECTORY include/ DESTINATION include)
