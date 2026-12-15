cmake_minimum_required(VERSION 3.10)

project(MakeDIY VERSION 11.11)

# Smart CNC UI uses C++14 lambda init-captures; keep builds consistent across platforms.
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)

if(MSVC)
    add_compile_options(/MP)
endif()

add_subdirectory(src/customwidgets)
add_subdirectory(src/candle)
add_subdirectory(src/designerplugins)
add_subdirectory(src/scriptbindings/qtbindings)