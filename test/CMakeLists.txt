cmake_minimum_required(VERSION 3.10)
project(DrogonController_test CXX)

find_package(OpenSSL REQUIRED)

add_executable(${PROJECT_NAME}
    test_main.cc
    ${CMAKE_SOURCE_DIR}/utils/ServerFetcher.cc
)

target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(${PROJECT_NAME} PRIVATE Drogon::Drogon OpenSSL::Crypto)

ParseAndAddDrogonTests(${PROJECT_NAME})
