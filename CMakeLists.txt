cmake_minimum_required(VERSION 3.20)

project(shmring-core VERSION 0.1.0 LANGUAGES CXX)

add_library(shmring-core INTERFACE)
add_library(shmring::core ALIAS shmring-core)

target_include_directories(shmring-core INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)

target_compile_features(shmring-core INTERFACE cxx_std_20)

if(NOT WIN32)
    target_link_libraries(shmring-core INTERFACE rt)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS shmring-core
    EXPORT shmring-coreTargets)

install(DIRECTORY include/shmring
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT shmring-coreTargets
    FILE shmring-coreTargets.cmake
    NAMESPACE shmring::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shmring-core)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/shmring-coreConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/shmring-coreConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shmring-core)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/shmring-coreConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/shmring-coreConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/shmring-coreConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shmring-core)

option(SHMRING_BUILD_EXAMPLES "Build producer/consumer examples" ON)
if(SHMRING_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()