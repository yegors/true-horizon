# The app's one native library: the panel's own firmware code (firmware/panel), compiled as it is
# for the desktop checks. It gives the app the panel's readers (terrain regions, the navigation
# database, the approach pack); the app has no simulator of its own. Nothing of the panel's is
# copied into the app.
cmake_minimum_required(VERSION 3.22)
project(th CXX)
set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../..)
add_library(th SHARED th_jni.cpp)
target_compile_features(th PRIVATE cxx_std_17)
target_include_directories(th PRIVATE ${ROOT}/tests/host ${ROOT}/firmware/libraries/PodLink/src ${ROOT})
target_compile_options(th PRIVATE -O2 -fvisibility=hidden -Wno-unused-function -Wno-format-security)
target_link_options(th PRIVATE -Wl,-z,max-page-size=16384)
target_link_libraries(th log)
