file(MAKE_DIRECTORY
  "${OPENSSL_BINARY_DIR}/apps/include"
  "${OPENSSL_BINARY_DIR}/include/openssl"
)

execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env "PERL=${PERL_EXECUTABLE}"
    "${OPENSSL_SOURCE_DIR}/Configure"
    "--prefix=${OPENSSL_INSTALL_DIR}"
    "--openssldir=${OPENSSL_INSTALL_DIR}/ssl"
    no-shared
    no-tests
    no-apps
    no-docs
  WORKING_DIRECTORY "${OPENSSL_BINARY_DIR}"
  RESULT_VARIABLE result
)

if(NOT result EQUAL 0)
  message(FATAL_ERROR "OpenSSL configure failed with exit code ${result}")
endif()
