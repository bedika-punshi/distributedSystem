cmake_minimum_required(VERSION 3.22)
project(DistributedBlobStorage CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# -DSANITIZE=thread or -DSANITIZE=address,undefined
set(SANITIZE "" CACHE STRING "Sanitizers to enable")
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -fno-omit-frame-pointer -g -O1)
  add_link_options(-fsanitize=${SANITIZE})
endif()

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GRPC REQUIRED IMPORTED_TARGET grpc++)
pkg_check_modules(PROTOBUF REQUIRED IMPORTED_TARGET protobuf)
find_program(PROTOC protoc REQUIRED)
find_program(GRPC_CPP_PLUGIN grpc_cpp_plugin REQUIRED)

# Protobuf / gRPC code is always generated, never committed.
set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GEN_DIR})
set(PROTO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/proto)
set(GEN_SRCS)
foreach(name storage)
  set(outs ${GEN_DIR}/${name}.pb.cc ${GEN_DIR}/${name}.pb.h
           ${GEN_DIR}/${name}.grpc.pb.cc ${GEN_DIR}/${name}.grpc.pb.h)
  add_custom_command(
    OUTPUT ${outs}
    COMMAND ${PROTOC} -I${PROTO_DIR} --cpp_out=${GEN_DIR} --grpc_out=${GEN_DIR}
            --plugin=protoc-gen-grpc=${GRPC_CPP_PLUGIN} ${PROTO_DIR}/${name}.proto
    DEPENDS ${PROTO_DIR}/${name}.proto
    VERBATIM)
  list(APPEND GEN_SRCS ${outs})
endforeach()

add_library(blob_proto STATIC ${GEN_SRCS})
target_include_directories(blob_proto SYSTEM PUBLIC ${GEN_DIR})
target_link_libraries(blob_proto PUBLIC PkgConfig::GRPC PkgConfig::PROTOBUF Threads::Threads)

add_library(blob_core STATIC
  ChecksumManager.cpp Coordinator.cpp HashRing.cpp HeartbeatManager.cpp
  LRUCache.cpp MetadataManager.cpp Murmur3.cpp StatsManager.cpp StorageNode.cpp)
target_include_directories(blob_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(blob_core PUBLIC Threads::Threads)

add_executable(grpc_server grpc_server.cpp grpc/StorageServiceImpl.cpp)
target_link_libraries(grpc_server PRIVATE blob_core blob_proto)

add_executable(grpc_client_app grpc_client_main.cpp grpc_client/StorageClient.cpp)
target_link_libraries(grpc_client_app PRIVATE blob_core blob_proto)

# ---- tests ----
option(BUILD_TESTS "Build unit tests" ON)
find_package(GTest QUIET)
if(BUILD_TESTS AND GTest_FOUND)
  enable_testing()
  include(GoogleTest)
  add_executable(unit_tests
    tests/hash_ring_test.cpp)
  target_link_libraries(unit_tests PRIVATE blob_core GTest::gtest_main)
  gtest_discover_tests(unit_tests DISCOVERY_MODE PRE_TEST)
elseif(BUILD_TESTS)
  message(WARNING "GoogleTest not found: tests will not be built")
endif()
