# srf::bag — MCAP 녹화/재생 (rosbag에 해당). 엔진에만 의존한다.
find_package(Threads REQUIRED)

add_library(srf_bag STATIC
  src/mcap.cpp
  src/recorder.cpp
  src/player.cpp)
add_library(srf::bag ALIAS srf_bag)
target_include_directories(srf_bag PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(srf_bag PUBLIC srf::core Threads::Threads)
target_compile_options(srf_bag PRIVATE -Wall -Wextra -Wpedantic)

if(SRF_BUILD_TESTS)
  add_executable(srf_bag_tests tests/test_bag.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../engine/tests/test_main.cpp)
  target_include_directories(srf_bag_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../engine/tests)
  target_link_libraries(srf_bag_tests PRIVATE srf::bag)
  add_test(NAME srf_bag_tests COMMAND srf_bag_tests)
endif()
