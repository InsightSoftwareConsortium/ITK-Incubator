cmake_minimum_required(VERSION 3.28)
project(Bench CXX)
find_package(
  ITK
  REQUIRED
  COMPONENTS
    ITKCommon
    ITKIOMeta
)
add_executable(bench bench.cxx)
target_link_libraries(bench PRIVATE ${ITK_LIBRARIES})
target_include_directories(bench PRIVATE ${ITK_INCLUDE_DIRS})
add_executable(init_race init_race.cxx)
target_link_libraries(init_race PRIVATE ${ITK_LIBRARIES})
target_include_directories(init_race PRIVATE ${ITK_INCLUDE_DIRS})
add_library(plugin MODULE plugin.cxx)
target_link_libraries(plugin PRIVATE ${ITK_LIBRARIES})
target_include_directories(plugin PRIVATE ${ITK_INCLUDE_DIRS})
add_executable(sync_race sync_race.cxx)
target_link_libraries(
  sync_race
  PRIVATE
    ${ITK_LIBRARIES}
    ${CMAKE_DL_LIBS}
)
target_include_directories(sync_race PRIVATE ${ITK_INCLUDE_DIRS})
