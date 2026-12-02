cmake_minimum_required(VERSION 3.25)
project(srf_ros2_bridge LANGUAGES CXX)

# SRF와 ROS 2를 잇는 브리지. srf 최상위 빌드에는 들어가지 않는다 (ROS가 있는 환경에서만 이 패키지를 빌드한다).
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(builtin_interfaces REQUIRED)
find_package(std_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(nav_msgs REQUIRED)
find_package(tf2_msgs REQUIRED)
find_package(std_srvs REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(nav2_msgs QUIET)  # 있으면 NavigateToPose 액션을 잇는다

set(SRF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "srf 저장소 루트")
if(NOT TARGET srf::core)
  add_subdirectory(${SRF_ROOT}/engine srf_engine)
endif()

set(SRF_ROS2_MSG_TARGETS
  rclcpp::rclcpp
  ${builtin_interfaces_TARGETS}
  ${std_msgs_TARGETS}
  ${geometry_msgs_TARGETS}
  ${sensor_msgs_TARGETS}
  ${nav_msgs_TARGETS}
  ${tf2_msgs_TARGETS}
  ${std_srvs_TARGETS}
  rclcpp_action::rclcpp_action)

# 헤더(ros2_bridge.hpp)는 rclcpp를 포함하지 않는다. ROS는 링크할 때만 붙는다.
add_library(srf_ros2_bridge STATIC src/ros2_bridge.cpp)
add_library(srf::ros2_bridge ALIAS srf_ros2_bridge)
target_include_directories(srf_ros2_bridge PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
target_link_libraries(srf_ros2_bridge PUBLIC srf::core ${SRF_ROS2_MSG_TARGETS})
target_compile_options(srf_ros2_bridge PRIVATE -Wall -Wextra)
if(nav2_msgs_FOUND)
  target_link_libraries(srf_ros2_bridge PUBLIC ${nav2_msgs_TARGETS})
  target_compile_definitions(srf_ros2_bridge PUBLIC SRF_ROS2_HAS_NAV2=1)
  message(STATUS "srf_ros2_bridge: nav2_msgs 있음 — NavigateToPose 액션을 잇는다")
else()
  message(STATUS "srf_ros2_bridge: nav2_msgs 없음 — 액션 잇기 없이 빌드")
endif()

# 독립 프로세스 모드: SRF 로봇에 피어로 붙고 ROS 2와 잇는다.
add_executable(srf_ros2_bridge_node src/bridge_node.cpp)
target_link_libraries(srf_ros2_bridge_node PRIVATE srf_ros2_bridge)

# srf bag(MCAP, SRF 인코딩) → ROS 2 bag(CDR) 변환기. rosbag2_cpp 가 있을 때만.
find_package(rosbag2_cpp QUIET)
if(rosbag2_cpp_FOUND)
  if(NOT TARGET srf::bag)
    add_subdirectory(${SRF_ROOT}/tools/srf/bag srf_bag)
  endif()
  add_executable(srf_bag_to_ros2 src/bag_to_ros2.cpp)
  target_include_directories(srf_bag_to_ros2 PRIVATE src)
  target_link_libraries(srf_bag_to_ros2 PRIVATE srf_ros2_bridge srf::bag rosbag2_cpp::rosbag2_cpp)
  install(TARGETS srf_bag_to_ros2 DESTINATION lib/${PROJECT_NAME})
else()
  message(STATUS "srf_ros2_bridge: rosbag2_cpp 없음 — srf_bag_to_ros2 없이 빌드")
endif()

install(TARGETS srf_ros2_bridge_node DESTINATION lib/${PROJECT_NAME})

if(BUILD_TESTING)
  # srf 테스트 프레임워크(test_framework.hpp + test_main.cpp)를 그대로 쓴다.
  add_executable(srf_ros2_bridge_test test/test_ros2_bridge.cpp ${SRF_ROOT}/engine/tests/test_main.cpp)
  target_include_directories(srf_ros2_bridge_test PRIVATE ${SRF_ROOT}/engine/tests)
  target_link_libraries(srf_ros2_bridge_test PRIVATE srf_ros2_bridge)
  add_test(NAME srf_ros2_bridge_test COMMAND srf_ros2_bridge_test)
endif()

ament_package()
