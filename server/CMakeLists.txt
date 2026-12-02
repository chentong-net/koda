cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(koda_server LANGUAGES C CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../core" "${CMAKE_BINARY_DIR}/koda_core")
endif()

set(KODA_SERVER_ARTIFACT "EXECUTABLE" CACHE STRING
  "Koda Server artifact type: EXECUTABLE, STATIC, or SHARED"
)
set_property(CACHE KODA_SERVER_ARTIFACT PROPERTY STRINGS
  EXECUTABLE STATIC SHARED
)
string(TOUPPER "${KODA_SERVER_ARTIFACT}" KODA_SERVER_ARTIFACT)
if(NOT KODA_SERVER_ARTIFACT MATCHES "^(EXECUTABLE|STATIC|SHARED)$")
  message(FATAL_ERROR
    "KODA_SERVER_ARTIFACT must be EXECUTABLE, STATIC, or SHARED"
  )
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND
   KODA_SERVER_ARTIFACT STREQUAL "EXECUTABLE" AND
   NOT TARGET koda_tools)
  add_subdirectory(
    "${CMAKE_CURRENT_LIST_DIR}/../tools"
    "${CMAKE_BINARY_DIR}/koda_tools"
  )
endif()

file(GLOB_RECURSE KODA_SERVER_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
)

if(KODA_SERVER_ARTIFACT STREQUAL "EXECUTABLE")
  add_executable(koda_server ${KODA_SERVER_SOURCES})
elseif(KODA_SERVER_ARTIFACT STREQUAL "STATIC")
  list(REMOVE_ITEM KODA_SERVER_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/main.cpp"
  )
  add_library(koda_server STATIC ${KODA_SERVER_SOURCES})
elseif(KODA_SERVER_ARTIFACT STREQUAL "SHARED")
  list(REMOVE_ITEM KODA_SERVER_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/main.cpp"
  )
  add_library(koda_server SHARED ${KODA_SERVER_SOURCES})
  set_target_properties(koda_server PROPERTIES
    POSITION_INDEPENDENT_CODE ON
  )
endif()

target_include_directories(koda_server PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
if(KODA_SERVER_ARTIFACT STREQUAL "EXECUTABLE")
  target_link_libraries(koda_server PRIVATE
    koda_tools
    koda_core
    koda_httplib
  )
else()
  target_link_libraries(koda_server PUBLIC
    koda_core
    koda_httplib
  )
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(koda_server PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wno-deprecated-declarations
  )
elseif(MSVC)
  target_compile_options(koda_server PRIVATE /W4)
endif()
