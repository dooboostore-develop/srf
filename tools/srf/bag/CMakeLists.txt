# srf::bag — MCAP 녹화/재생 라이브러리 (rosbag2_cpp에 해당). 엔진에만 의존한다.
# 같은 폴더의 record.cpp/play.cpp/info.cpp는 `srf bag` 명령(tools/srf/CMakeLists.txt)이다.
find_package(Threads REQUIRED)

add_library(srf_bag STATIC
  src/mcap.cpp
  src/recorder.cpp
  src/player.cpp)
add_library(srf::bag ALIAS srf_bag)
target_include_directories(srf_bag PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(srf_bag PUBLIC srf::core Threads::Threads)
target_compile_options(srf_bag PRIVATE -Wall -Wextra -Wpedantic)

# zstd 압축 (선택): 있으면 --compress zstd로 쓰고 읽는다. 없으면 압축 없이만.
find_path(ZSTD_INCLUDE_DIR zstd.h HINTS /opt/homebrew/include /usr/local/include)
find_library(ZSTD_LIBRARY zstd HINTS /opt/homebrew/lib /usr/local/lib)
if(ZSTD_INCLUDE_DIR AND ZSTD_LIBRARY)
  target_include_directories(srf_bag PRIVATE ${ZSTD_INCLUDE_DIR})
  target_link_libraries(srf_bag PRIVATE ${ZSTD_LIBRARY})
  target_compile_definitions(srf_bag PRIVATE SRF_BAG_HAS_ZSTD=1)
  message(STATUS "srf bag: zstd 압축 사용 가능")
else()
  message(STATUS "srf bag: zstd 없음 — 압축 없이 녹화한다")
endif()

if(SRF_BUILD_TESTS)
  add_executable(srf_bag_tests tests/test_bag.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../../../engine/tests/test_main.cpp)
  target_include_directories(srf_bag_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../../engine/tests)
  target_link_libraries(srf_bag_tests PRIVATE srf::bag)
  add_test(NAME srf_bag_tests COMMAND srf_bag_tests)
endif()
