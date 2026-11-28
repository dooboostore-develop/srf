cmake_minimum_required(VERSION 3.25)
project(srf VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# GCC 15 + libstdc++ variant의 -O2 인라인에서 나오는 오탐 (표준 라이브러리 내부).
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  add_compile_options(-Wno-free-nonheap-object -Wno-psabi)
endif()

option(SRF_BUILD_TESTS "Build srf tests" ON)
option(SRF_BUILD_BENCH "Build srf benchmarks" ON)
option(SRF_BUILD_VIZ_WEB "Build srf viz-web gateway" ON)
option(SRF_BUILD_VIZ "Build srf viz (Qt6)" ON)
option(SRF_BUILD_EXAMPLES "Build srf simulator app" ON)

include(CTest)

add_subdirectory(engine)
if(SRF_BUILD_VIZ)
  add_subdirectory(viz)
endif()
add_subdirectory(simulator)
if(SRF_BUILD_VIZ_WEB)
  add_subdirectory(viz-web)
endif()
if(TARGET srf_bench)
  target_link_libraries(srf_bench PRIVATE srf::simulator_assets)
endif()
