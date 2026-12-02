cmake_minimum_required(VERSION 3.20)

if(NOT TARGET koda_core OR NOT TARGET koda_json)
  message(FATAL_ERROR
    "koda_tools must be configured after the Core dependency targets"
  )
endif()

file(GLOB_RECURSE KODA_TOOLS_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
)

add_library(koda_tools STATIC ${KODA_TOOLS_SOURCES})
set_target_properties(koda_tools PROPERTIES
  POSITION_INDEPENDENT_CODE ON
)
target_include_directories(koda_tools
  PUBLIC
    "${CMAKE_CURRENT_LIST_DIR}/.."
  PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../core"
)
target_link_libraries(koda_tools
  PUBLIC
    koda_core
  PRIVATE
    koda_json
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(koda_tools PRIVATE -Wall -Wextra -Wpedantic)
elseif(MSVC)
  target_compile_options(koda_tools PRIVATE /W4)
endif()
