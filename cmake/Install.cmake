# 安装布局（06 §3.2）：公开头平铺到 include/，共享库到 lib/，CMake 包配置
# 导出 IBCS::ibcs 并随接口传播配置定义；ibcs_core 与测试目标不安装。
include(CMakePackageConfigHelpers)
set(IBCS_INSTALL_CMAKEDIR "lib/cmake/IBCS")
install(TARGETS ibcs EXPORT IBCSTargets
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin)
install(FILES "${IBCS_ROOT}/include/ibcs.h" "${IBCS_ROOT}/include/ibcs_config.h" DESTINATION include)
install(EXPORT IBCSTargets
        FILE IBCSTargets.cmake
        NAMESPACE IBCS::
        DESTINATION "${IBCS_INSTALL_CMAKEDIR}")
configure_package_config_file(
    "${IBCS_ROOT}/cmake/IBCSConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/IBCSConfig.cmake"
    INSTALL_DESTINATION "${IBCS_INSTALL_CMAKEDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/IBCSConfig.cmake"
        DESTINATION "${IBCS_INSTALL_CMAKEDIR}")


# A source-only checkout can still build and install the minimal package.
if(EXISTS "${IBCS_ROOT}/sdk/CMakeLists.txt")
  include("${IBCS_ROOT}/cmake/SDK.cmake")
endif()
