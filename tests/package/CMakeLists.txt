cmake_minimum_required(VERSION 3.16)
project(openconf_consumer LANGUAGES C CXX)

find_package(openconf 1.0 CONFIG REQUIRED)

add_executable(openconf_c_consumer main.c)
target_compile_features(openconf_c_consumer PRIVATE c_std_11)
target_link_libraries(openconf_c_consumer PRIVATE openconf::openconf)

add_executable(openconf_cpp_consumer main.cpp)
target_compile_features(openconf_cpp_consumer PRIVATE cxx_std_11)
target_link_libraries(openconf_cpp_consumer PRIVATE openconf::openconf)
