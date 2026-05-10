cmake_minimum_required(VERSION 3.20)
project(etw-mini VERSION 0.2.0 LANGUAGES CXX)

option(ETWMINI_BUILD_EXAMPLES "Build examples" ${PROJECT_IS_TOP_LEVEL})

add_library(etw-mini INTERFACE)
add_library(etwmini::etwmini ALIAS etw-mini)
target_compile_features(etw-mini INTERFACE cxx_std_20)
target_include_directories(etw-mini INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_definitions(etw-mini INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(etw-mini INTERFACE advapi32)

if(ETWMINI_BUILD_EXAMPLES)
    add_executable(etwmini-self-trace examples/self_trace.cpp)
    target_link_libraries(etwmini-self-trace PRIVATE etwmini::etwmini)
endif()
