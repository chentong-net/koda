cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(koda_core LANGUAGES C CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
endif()

find_package(Threads REQUIRED)

set(KODA_THIRD_PARTY_DIR "${CMAKE_CURRENT_LIST_DIR}/../third_party")
option(
  KODA_ENABLE_OPENSSL
  "Build bundled OpenSSL and the default cpp-httplib HTTP client"
  ON
)

add_library(koda_httplib INTERFACE)
target_include_directories(koda_httplib INTERFACE
  "${KODA_THIRD_PARTY_DIR}/cpp-httplib"
)

if(KODA_ENABLE_OPENSSL)
  find_package(Perl REQUIRED)
  find_program(KODA_OPENSSL_MAKE_PROGRAM make REQUIRED)
  include(ExternalProject)

  set(KODA_OPENSSL_SOURCE_DIR "${KODA_THIRD_PARTY_DIR}/openssl")
  set(KODA_OPENSSL_PREFIX_DIR "${CMAKE_BINARY_DIR}/third_party/openssl")
  set(KODA_OPENSSL_INSTALL_DIR "${KODA_OPENSSL_PREFIX_DIR}/install")
  set(KODA_OPENSSL_SSL_LIBRARY "${KODA_OPENSSL_INSTALL_DIR}/lib/libssl.a")
  set(KODA_OPENSSL_CRYPTO_LIBRARY "${KODA_OPENSSL_INSTALL_DIR}/lib/libcrypto.a")

  ExternalProject_Add(
    koda_openssl_build
    SOURCE_DIR "${KODA_OPENSSL_SOURCE_DIR}"
    PREFIX "${KODA_OPENSSL_PREFIX_DIR}"
    CONFIGURE_COMMAND
      "${CMAKE_COMMAND}"
      "-DOPENSSL_SOURCE_DIR=${KODA_OPENSSL_SOURCE_DIR}"
      "-DOPENSSL_BINARY_DIR=<BINARY_DIR>"
      "-DOPENSSL_INSTALL_DIR=${KODA_OPENSSL_INSTALL_DIR}"
      "-DPERL_EXECUTABLE=${PERL_EXECUTABLE}"
      -P "${CMAKE_CURRENT_LIST_DIR}/configure_openssl.cmake"
    BUILD_COMMAND "${KODA_OPENSSL_MAKE_PROGRAM}" -j4
    INSTALL_COMMAND "${KODA_OPENSSL_MAKE_PROGRAM}" install_sw
    BUILD_BYPRODUCTS
      "${KODA_OPENSSL_SSL_LIBRARY}"
      "${KODA_OPENSSL_CRYPTO_LIBRARY}"
    BUILD_IN_SOURCE OFF
    UPDATE_DISCONNECTED ON
  )

  add_library(koda_openssl_ssl STATIC IMPORTED GLOBAL)
  set_target_properties(koda_openssl_ssl PROPERTIES
    IMPORTED_LOCATION "${KODA_OPENSSL_SSL_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${KODA_OPENSSL_INSTALL_DIR}/include"
  )
  add_dependencies(koda_openssl_ssl koda_openssl_build)

  add_library(koda_openssl_crypto STATIC IMPORTED GLOBAL)
  set_target_properties(koda_openssl_crypto PROPERTIES
    IMPORTED_LOCATION "${KODA_OPENSSL_CRYPTO_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${KODA_OPENSSL_INSTALL_DIR}/include"
  )
  add_dependencies(koda_openssl_crypto koda_openssl_build)

  target_compile_definitions(koda_httplib INTERFACE CPPHTTPLIB_OPENSSL_SUPPORT)
  target_link_libraries(koda_httplib INTERFACE
    koda_openssl_ssl
    koda_openssl_crypto
  )

  if(APPLE)
    target_link_libraries(koda_httplib INTERFACE
      "-framework Security"
      "-framework CoreFoundation"
      "-framework CFNetwork"
    )
  endif()
endif()

add_library(koda_json INTERFACE)
target_include_directories(koda_json INTERFACE
  "${KODA_THIRD_PARTY_DIR}/json/single_include"
)

add_library(koda_tomlplusplus INTERFACE)
target_include_directories(koda_tomlplusplus INTERFACE
  "${KODA_THIRD_PARTY_DIR}/tomlplusplus"
)

set(
  KODA_HTTPLIB_HTTP_CLIENT_SOURCE
  "${CMAKE_CURRENT_LIST_DIR}/http/httplib_http_client.cpp"
)
set(
  KODA_UNAVAILABLE_HTTP_CLIENT_SOURCE
  "${CMAKE_CURRENT_LIST_DIR}/http/unavailable_http_client.cpp"
)

file(GLOB_RECURSE KODA_CORE_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
)
list(REMOVE_ITEM KODA_CORE_SOURCES
  "${KODA_HTTPLIB_HTTP_CLIENT_SOURCE}"
  "${KODA_UNAVAILABLE_HTTP_CLIENT_SOURCE}"
)
if(KODA_ENABLE_OPENSSL)
  list(APPEND KODA_CORE_SOURCES "${KODA_HTTPLIB_HTTP_CLIENT_SOURCE}")
else()
  list(APPEND KODA_CORE_SOURCES "${KODA_UNAVAILABLE_HTTP_CLIENT_SOURCE}")
endif()

add_library(koda_core STATIC ${KODA_CORE_SOURCES})
target_include_directories(koda_core PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
target_link_libraries(koda_core
  PUBLIC
    Threads::Threads
    koda_json
    koda_tomlplusplus
)
if(KODA_ENABLE_OPENSSL)
  target_link_libraries(koda_core PRIVATE koda_httplib)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(koda_core PRIVATE -Wall -Wextra -Wpedantic)
elseif(MSVC)
  target_compile_options(koda_core PRIVATE /W4)
endif()
