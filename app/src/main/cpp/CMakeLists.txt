cmake_minimum_required(VERSION 3.22.1)
project(zonebattle CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_library(zonebattle SHARED native.cpp)
target_link_libraries(zonebattle GLESv3 log)
# debug APK me bhi C++ poora optimize ho, warna game atakta hai
target_compile_options(zonebattle PRIVATE -O3)
