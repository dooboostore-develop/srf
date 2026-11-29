# bag 라이브러리 (srf::bag): 앱의 프로세스 안 녹화·재생과 `srf bag` 명령이 같이 쓴다.
add_subdirectory(bag)

if(NOT SRF_BUILD_TOOLS)
  return()
endif()

# `srf` 명령: 실행 파일은 하나, 하위 명령은 폴더별 (bag/, topic/, service/)
add_executable(srf_cli
  main.cpp
  common.cpp
  bag/record.cpp
  bag/play.cpp
  bag/info.cpp
  bag/export.cpp
  bag/report.cpp
  bag/summary.cpp
  topic/list.cpp
  topic/hz.cpp
  topic/echo.cpp
  topic/discover.cpp
  service/call.cpp)
set_target_properties(srf_cli PROPERTIES OUTPUT_NAME srf)
target_include_directories(srf_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(srf_cli PRIVATE srf::bag srf::core)
target_compile_options(srf_cli PRIVATE -Wall -Wextra)
install(TARGETS srf_cli RUNTIME DESTINATION bin)
