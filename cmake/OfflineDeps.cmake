# Prepare imported packages before the existing EXACT / ABI checks. Keep
# third-party flags, install rules and caches outside the product project.
function(ibcs_prepare_dependencies)
  set(src "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
  set(out "${CMAKE_CURRENT_BINARY_DIR}/_deps")
  file(GLOB archives CONFIGURE_DEPENDS "${src}/*.tar.gz" "${IBCS_ROOT}/third_party/*.tar.gz")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               "${src}/CMakeLists.txt" "${IBCS_ROOT}/third_party/CMakeLists.txt"
               "${IBCS_ROOT}/third_party/Vendor.cmake"
               "${IBCS_ROOT}/third_party/RecordRuntime.cmake" ${archives})

  set(args)
  foreach(var IN ITEMS CMAKE_TOOLCHAIN_FILE CMAKE_SYSROOT CMAKE_C_COMPILER CMAKE_CXX_COMPILER
                       CMAKE_C_COMPILER_TARGET CMAKE_CXX_COMPILER_TARGET)
    if(DEFINED ${var})
      list(APPEND args "-D${var}=${${var}}")
    endif()
  endforeach()
  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${src}" -B "${out}"
                          -G "${CMAKE_GENERATOR}" ${args} RESULT_VARIABLE rc)
  if(NOT rc STREQUAL "0")
    message(FATAL_ERROR "IBCS: offline dependency configuration failed")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${out}" --config Release
                  RESULT_VARIABLE rc)
  if(NOT rc STREQUAL "0")
    message(FATAL_ERROR "IBCS: offline dependency build failed in ${out}")
  endif()
  set(CMAKE_PREFIX_PATH "${out}/prefix" PARENT_SCOPE)
endfunction()
