# Keep the default installation minimal. Add these files only on request.
install(FILES "${IBCS_ROOT}/sdk/CMakeLists.txt" DESTINATION . COMPONENT SDK EXCLUDE_FROM_ALL)
install(FILES "${IBCS_ROOT}/sdk/examples/rpc_client.c" "${IBCS_ROOT}/sdk/examples/rpc_server.c"
              "${IBCS_ROOT}/sdk/examples/stream_tx.c" "${IBCS_ROOT}/sdk/examples/stream_rx.c"
        DESTINATION examples COMPONENT SDK EXCLUDE_FROM_ALL)
install(FILES "${IBCS_ROOT}/sdk/docs/quick-start.md" "${IBCS_ROOT}/sdk/docs/api-reference.md"
              "${IBCS_ROOT}/sdk/docs/integration-manual.md"
        DESTINATION docs COMPONENT SDK EXCLUDE_FROM_ALL)

install(FILES "${IBCS_ROOT}/third_party/licenses/libzmq.LICENSE"
              "${IBCS_ROOT}/third_party/licenses/cppzmq.LICENSE"
              "${IBCS_ROOT}/sdk/THIRD-PARTY.md"
        DESTINATION licenses COMPONENT SDK EXCLUDE_FROM_ALL)
get_filename_component(IBCS_ZMQ_REAL "${_libzmq_location}" REALPATH)
get_filename_component(IBCS_ZMQ_FILENAME "${IBCS_ZMQ_REAL}" NAME)
get_filename_component(IBCS_ZMQ_LIBDIR "${_libzmq_location}" DIRECTORY)
get_filename_component(_soname_target "${IBCS_ZMQ_LIBDIR}/libzmq.so.5" REALPATH)
if(NOT _soname_target STREQUAL IBCS_ZMQ_REAL)
  message(FATAL_ERROR "IBCS: libzmq.so.5 must refer to the selected binary")
endif()
configure_file("${IBCS_ROOT}/cmake/InstallRuntime.cmake.in"
               "${CMAKE_CURRENT_BINARY_DIR}/InstallRuntime.cmake" @ONLY)
install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/InstallRuntime.cmake"
        COMPONENT SDK EXCLUDE_FROM_ALL)
