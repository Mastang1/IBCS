cmake_minimum_required(VERSION 3.16)
project(ibcs_dependencies NONE)
include(ExternalProject)

# Use extraction time for changed archives on CMake >= 3.24.
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(prefix "${CMAKE_BINARY_DIR}/prefix")
set(common_args -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${prefix}"
                -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF)
foreach(var IN ITEMS CMAKE_TOOLCHAIN_FILE CMAKE_SYSROOT CMAKE_C_COMPILER CMAKE_CXX_COMPILER
                     CMAKE_C_COMPILER_TARGET CMAKE_CXX_COMPILER_TARGET)
  if(DEFINED ${var})
    list(APPEND common_args "-D${var}=${${var}}")
  endif()
endforeach()

function(vendor name version sha256)
  set(archive "${CMAKE_CURRENT_SOURCE_DIR}/${name}-${version}.tar.gz")
  if(NOT EXISTS "${archive}")
    message(FATAL_ERROR "IBCS: missing offline archive: ${archive}")
  endif()
  # ExternalProject can skip its download step on a warm build. Check every configure.
  file(SHA256 "${archive}" actual)
  if(NOT actual STREQUAL sha256)
    message(FATAL_ERROR "IBCS: SHA256 mismatch: ${archive} (got ${actual})")
  endif()
  ExternalProject_Add(${name}
    URL "${archive}" URL_HASH "SHA256=${sha256}"
    UPDATE_COMMAND "" PATCH_COMMAND ""
    CMAKE_ARGS ${common_args} ${ARGN}
    LOG_CONFIGURE ON LOG_BUILD ON LOG_INSTALL ON LOG_OUTPUT_ON_FAILURE ON)
endfunction()

vendor(libzmq 4.3.5 bf49c5645ca462840793122afe46933ec2337144787f6909ffbf309b868c467c
  -DBUILD_SHARED=ON -DBUILD_STATIC=OFF -DBUILD_TESTS=OFF
  -DWITH_DOC=OFF -DWITH_DOCS=OFF -DENABLE_DRAFTS=OFF -DENABLE_CPACK=OFF
  -DWITH_OPENPGM=OFF -DWITH_NORM=OFF -DWITH_VMCI=OFF -DWITH_LIBSODIUM=OFF
  -DENABLE_WS=OFF -DWITH_TLS=OFF -DENABLE_CURVE=OFF -DWITH_PERF_TOOL=OFF
  -DWITH_LIBBSD=OFF)
vendor(cppzmq 4.10.0 f81f348da8d6284318ca17f699252c2efcf4f910ffe29aea0b04814c889d4855
  "-DZeroMQ_DIR=${prefix}/lib/cmake/ZeroMQ" -DCPPZMQ_BUILD_TESTS=OFF
  -DENABLE_DRAFTS=OFF DEPENDS libzmq)
if(IBCS_BUILD_TESTS)
  vendor(googletest 1.14.0 02e4eea7dbdc353ac7fbd981a918c5cf9141f6a777b70182b6e8f66b1c79409e
    -DBUILD_GMOCK=OFF -DINSTALL_GTEST=ON -Dgtest_build_tests=OFF -Dgtest_build_samples=OFF)
endif()
