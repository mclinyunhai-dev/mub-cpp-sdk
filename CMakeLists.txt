cmake_minimum_required(VERSION 3.16)
project(mub-cpp-sdk VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Network)

add_library(mub-cpp-sdk STATIC
    src/mub_client.cpp
    src/mub_client.h
)
add_library(mub::cpp ALIAS mub-cpp-sdk)

target_include_directories(mub-cpp-sdk PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include/mub>
)
target_link_libraries(mub-cpp-sdk PUBLIC
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
)
target_compile_definitions(mub-cpp-sdk PUBLIC MUB_SDK_VERSION="1.0.0")

include(GNUInstallDirs)
install(TARGETS mub-cpp-sdk ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES src/mub_client.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/mub)
