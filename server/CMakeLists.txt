cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(koda_server LANGUAGES C CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../core" "${CMAKE_BINARY_DIR}/koda_core")
endif()

file(GLOB_RECURSE KODA_SERVER_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
)

add_executable(koda_server ${KODA_SERVER_SOURCES})
target_include_directories(koda_server PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(koda_server PRIVATE koda_core)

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
