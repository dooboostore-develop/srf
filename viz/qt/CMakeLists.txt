find_package(Qt6 6.4 QUIET COMPONENTS Core Gui Widgets)

if(NOT Qt6_FOUND)
  message(STATUS "srf/viz/qt: Qt6를 찾지 못해 viz 패키지를 건너뛴다 (qt6-base-dev 설치 필요)")
  return()
endif()

# Homebrew Qt 6.9의 macOS config는 이미 제거된 AGL.framework를 링크하려 한다.
# 실제 Qt6는 AGL을 쓰지 않으므로 링크 목록에서만 빼 준다 (Ubuntu/Docker에는 해당 없음).
if(APPLE AND TARGET WrapOpenGL::WrapOpenGL)
  get_target_property(_srf_wrap_opengl_libs WrapOpenGL::WrapOpenGL INTERFACE_LINK_LIBRARIES)
  if(_srf_wrap_opengl_libs)
    list(FILTER _srf_wrap_opengl_libs EXCLUDE REGEX "AGL")
    set_target_properties(WrapOpenGL::WrapOpenGL PROPERTIES INTERFACE_LINK_LIBRARIES "${_srf_wrap_opengl_libs}")
  endif()
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

add_library(srf_viz STATIC
  core/viz_model.cpp
  core/viz_window.cpp
  core/viz.cpp
  core/viz_cli.cpp
  core/map_view.cpp
  core/scene_view.cpp
  include/srf/viz/viz_model.hpp
  include/srf/viz/viz_window.hpp
  include/srf/viz/viz.hpp
  include/srf/viz/viz_cli.hpp
  include/srf/viz/map_view.hpp
  include/srf/viz/scene_view.hpp
  include/srf/viz/key_bindings.hpp
  include/srf/viz/costmap_color.hpp
)

add_library(srf::viz ALIAS srf_viz)

target_include_directories(srf_viz
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(srf_viz
  PUBLIC
    srf::core
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

target_compile_options(srf_viz PRIVATE -Wall -Wextra -Wpedantic)

# 코어 Viz 플러그인: 기본 패널을 VizWindow에서 떼어낸 LEGO 부품.
add_library(srf_viz_plugins STATIC
  plugins/teleop_plugin.cpp
  plugins/slam_plugin.cpp
  plugins/navigation_plugin.cpp
  plugins/manipulator_plugin.cpp
  plugins/resources_plugin.cpp
  plugins/registry.cpp
  include/srf/viz/plugins/registry.hpp
  include/srf/viz/plugins/teleop_plugin.hpp
  include/srf/viz/plugins/slam_plugin.hpp
  include/srf/viz/plugins/navigation_plugin.hpp
  include/srf/viz/plugins/manipulator_plugin.hpp
  include/srf/viz/plugins/resources_plugin.hpp
)
add_library(srf::viz_plugins ALIAS srf_viz_plugins)
target_include_directories(srf_viz_plugins
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(srf_viz_plugins PUBLIC srf::viz)
target_compile_options(srf_viz_plugins PRIVATE -Wall -Wextra -Wpedantic)

# viz 패키지 단독 실행기: 빈 그리드와 패널을 띄워 viz 자체를 시험한다.
add_executable(srf_viz_app main.cpp)
target_link_libraries(srf_viz_app PRIVATE srf::viz srf::viz_plugins)

# 프로젝트별 Viz 플러그인/앱 (예: srf-default-ws/viz/qt). 프로젝트가 자기 viz-main을 가진다.
set(SRF_VIZ_PROJECT_DIR "" CACHE PATH "Optional project-specific viz plugin/app directory")
if(SRF_VIZ_PROJECT_DIR)
  add_subdirectory(${SRF_VIZ_PROJECT_DIR} ${CMAKE_CURRENT_BINARY_DIR}/project)
endif()

install(TARGETS srf_viz srf_viz_plugins ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
