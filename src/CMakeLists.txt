# M2-M6 内部实现静态库：PIC、默认隐藏符号，仅由测试与共享库私有链接。
add_library(ibcs_core STATIC endpoint.cpp deadline.cpp
                             context.cpp stream_queue.cpp
                             transport.cpp channel.cpp server.cpp)
set_target_properties(ibcs_core PROPERTIES
                      POSITION_INDEPENDENT_CODE ON
                      CXX_VISIBILITY_PRESET hidden
                      VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(ibcs_core PRIVATE
                           ${CMAKE_CURRENT_SOURCE_DIR}
                           ${IBCS_ROOT}/include)
target_compile_definitions(ibcs_core PRIVATE ${IBCS_CONFIG_DEFINITIONS})
target_link_libraries(ibcs_core PRIVATE cppzmq)
ibcs_enable_project_warnings(ibcs_core)

# M1 公开 C ABI 共享库：默认隐藏，api.cpp 已实现定义显式默认可见，
# 并以版本脚本白名单限制导出；编译期配置定义向消费方公开传播。
add_library(ibcs_api OBJECT api.cpp)
set_target_properties(ibcs_api PROPERTIES POSITION_INDEPENDENT_CODE ON
                      CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(ibcs_api PRIVATE . "${IBCS_ROOT}/include")
target_compile_definitions(ibcs_api PRIVATE ${IBCS_CONFIG_DEFINITIONS})
ibcs_enable_project_warnings(ibcs_api)

add_library(ibcs SHARED $<TARGET_OBJECTS:ibcs_api>)
set_target_properties(ibcs PROPERTIES
                      OUTPUT_NAME ibcs_v3
                      LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
                      INSTALL_RPATH "$ORIGIN"
                      LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ibcs.map"
                      CXX_VISIBILITY_PRESET hidden
                      VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(ibcs PUBLIC
                           $<BUILD_INTERFACE:${IBCS_ROOT}/include>
                           $<INSTALL_INTERFACE:include>)
target_compile_definitions(ibcs PUBLIC ${IBCS_CONFIG_DEFINITIONS})
target_link_libraries(ibcs PRIVATE ibcs_core)
target_link_options(ibcs PRIVATE
                    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/ibcs.map")

add_library(IBCS::ibcs ALIAS ibcs)
