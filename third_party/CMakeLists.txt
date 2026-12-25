cmake_minimum_required(VERSION 3.16)
project(ibcs_dependencies NONE)
include(Vendor.cmake)

vendor(libzmq 4.3.5 bf49c5645ca462840793122afe46933ec2337144787f6909ffbf309b868c467c
  -DBUILD_SHARED=ON -DBUILD_STATIC=OFF -DBUILD_TESTS=OFF
  -DWITH_DOC=OFF -DWITH_DOCS=OFF -DENABLE_DRAFTS=OFF -DENABLE_CPACK=OFF
  -DWITH_OPENPGM=OFF -DWITH_NORM=OFF -DWITH_VMCI=OFF -DWITH_LIBSODIUM=OFF
  -DENABLE_WS=OFF -DWITH_TLS=OFF -DENABLE_CURVE=OFF -DWITH_PERF_TOOL=OFF
  -DWITH_LIBBSD=OFF)
# Record the actual output at build time, never re-baseline it on reconfigure.
ExternalProject_Add_Step(libzmq record_runtime
  COMMAND "${CMAKE_COMMAND}" "-Dlibdir=${prefix}/lib"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/RecordRuntime.cmake"
  DEPENDEES install
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/RecordRuntime.cmake")
vendor(cppzmq 4.10.0 f81f348da8d6284318ca17f699252c2efcf4f910ffe29aea0b04814c889d4855
  "-DZeroMQ_DIR=${prefix}/lib/cmake/ZeroMQ" -DCPPZMQ_BUILD_TESTS=OFF
  -DENABLE_DRAFTS=OFF DEPENDS libzmq)
