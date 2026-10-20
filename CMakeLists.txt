cmake_minimum_required(VERSION 3.22)
project(plants_war LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(pugixml REQUIRED)

# --- Ядро: чистый C++20, без Godot ---
add_library(pw_core STATIC
  core/src/ani.cpp
  core/src/data.cpp
  core/src/grid.cpp
  core/src/mapgen.cpp
  core/src/model.cpp
  core/src/world.cpp
  core/src/bot.cpp
  core/src/progress.cpp
)
target_include_directories(pw_core PUBLIC core/include)
target_link_libraries(pw_core PUBLIC pugixml::pugixml)
target_compile_options(pw_core PRIVATE -Wall -Wextra)

# --- Консольные проверки ядра ---
add_executable(pw_tests core/tests/main.cpp)
target_link_libraries(pw_tests PRIVATE pw_core)

# --- GDExtension ---
option(PW_BUILD_GDEXT "Build the Godot extension" ON)
if(PW_BUILD_GDEXT)
  # template_debug — для редактора и разработки; для экспорта tools/export_linux.sh собирает template_release отдельно.
  set(PW_GODOTCPP_TARGET "template_debug" CACHE STRING "godot-cpp target")
  set(PW_GDEXT_OUT "${CMAKE_SOURCE_DIR}/bin" CACHE PATH "где лежит libplantswar")
  set(GODOTCPP_TARGET "${PW_GODOTCPP_TARGET}" CACHE STRING "" FORCE)
  add_subdirectory(extern/godot-cpp)
  add_library(pw_gdext SHARED
    gdext/src/register_types.cpp
    gdext/src/pw_game.cpp
    gdext/src/pw_models.cpp
  )
  target_link_libraries(pw_gdext PRIVATE pw_core godot::cpp)
  set_target_properties(pw_gdext PROPERTIES
    OUTPUT_NAME "plantswar"
    LIBRARY_OUTPUT_DIRECTORY "${PW_GDEXT_OUT}"
  )
endif()
