if(NOT DEFINED ENV{COMMONLIB_SSE_FOLDER})
  message(FATAL_ERROR "Missing COMMONLIB_SSE_FOLDER environment variable")
endif()

include(cmake/lib/copyOutputs.cmake)
include(cmake/lib/autoCollectSources.cmake)

add_src_folder(src)
add_include_folder(include)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

cmake_minimum_required(VERSION 3.21)

set(AUTHOR_NAME "Apodeictic")
set(PRODUCT_NAME "Merit")
project(${PRODUCT_NAME} VERSION 0.1.0.0 LANGUAGES CXX)

if(NOT DEFINED MOD_FOLDER)
  set(MOD_FOLDER "C:/Lumina/mods/Merit")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)

configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in
  ${CMAKE_CURRENT_BINARY_DIR}/version.rc
  @ONLY
)

set(RESOURCE_FILE ${CMAKE_CURRENT_BINARY_DIR}/version.rc)
set(RESOURCE_OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/version.res)

add_custom_command(
  OUTPUT ${RESOURCE_OUTPUT}
  COMMAND rc /fo ${RESOURCE_OUTPUT} ${RESOURCE_FILE}
  DEPENDS ${RESOURCE_FILE}
)

add_custom_target(Resource ALL DEPENDS ${RESOURCE_OUTPUT})

set(ENABLE_SKYRIM_SE ON CACHE BOOL " " FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL " " FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL " " FORCE)
set(BUILD_TESTS OFF CACHE BOOL " " FORCE)

add_subdirectory("$ENV{COMMONLIB_SSE_FOLDER}" ${CMAKE_CURRENT_BINARY_DIR}/_deps/clib-build)
get_target_property(COMMONLIB_SRC_DIR CommonLibSSE SOURCE_DIR)

file(
  GLOB_RECURSE
  sources
  ${CMAKE_CURRENT_BINARY_DIR}/version.rc
  ${sources}
)

source_group(
  TREE ${CMAKE_CURRENT_SOURCE_DIR}
  FILES ${headers} ${sources}
)

include(${COMMONLIB_SRC_DIR}/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(
  ${PROJECT_NAME}
  AUTHOR ${AUTHOR_NAME}
  SOURCES ${headers} ${sources}
)

find_package(tomlplusplus CONFIG REQUIRED)
find_path(FLICK_API_INCLUDE_DIRS "FUCK_API.h" REQUIRED)

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE include/PCH.h)
target_include_directories(
  ${PROJECT_NAME}
  PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${FLICK_API_INCLUDE_DIRS}
)
target_link_libraries(
  ${PROJECT_NAME}
  PRIVATE
  tomlplusplus::tomlplusplus
)

if(CMAKE_BUILD_TYPE STREQUAL "Release" AND IS_DIRECTORY "${MOD_FOLDER}")
  add_custom_command(
    TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E rm -f
            "${MOD_FOLDER}/SKSE/Plugins/${PRODUCT_NAME}.pdb"
    VERBATIM
  )
endif()

if(IS_DIRECTORY "${MOD_FOLDER}")
  copyOutputs("${MOD_FOLDER}")
else()
  message(WARNING "MOD_FOLDER not found, the build will not deploy: ${MOD_FOLDER}")
endif()
