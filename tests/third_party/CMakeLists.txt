cmake_minimum_required(VERSION 3.16)
project(ibcs_host_dependencies NONE)
add_subdirectory(../../third_party runtime)
include(../../third_party/Vendor.cmake)

vendor(googletest 1.14.0 02e4eea7dbdc353ac7fbd981a918c5cf9141f6a777b70182b6e8f66b1c79409e
  -DBUILD_GMOCK=OFF -DINSTALL_GTEST=ON -Dgtest_build_tests=OFF -Dgtest_build_samples=OFF)
