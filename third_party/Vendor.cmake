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
