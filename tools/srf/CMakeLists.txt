# `srf` 명령: srf bag record/play/info, srf topic list/hz/echo
add_executable(srf_cli main.cpp)
set_target_properties(srf_cli PROPERTIES OUTPUT_NAME srf)
target_link_libraries(srf_cli PRIVATE srf::bag srf::core)
target_compile_options(srf_cli PRIVATE -Wall -Wextra)
install(TARGETS srf_cli RUNTIME DESTINATION bin)
