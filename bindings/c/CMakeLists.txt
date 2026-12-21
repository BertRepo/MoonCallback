cmake_minimum_required(VERSION 3.15)
project(MoonCallback VERSION 0.1.0 LANGUAGES C)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

set(core "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_library(mooncallback STATIC "${core}/mooncallback.c")
add_library(MoonCallback::mooncallback ALIAS mooncallback)
target_compile_features(mooncallback PRIVATE c_std_11)
target_include_directories(mooncallback PUBLIC
  "$<BUILD_INTERFACE:${core}>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(mooncallback PUBLIC Threads::Threads)

set(config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/MoonCallback")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/MoonCallbackConfigVersion.cmake"
  COMPATIBILITY SameMinorVersion)
install(TARGETS mooncallback EXPORT MoonCallbackTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES "${core}/mooncallback.h" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT MoonCallbackTargets NAMESPACE MoonCallback:: DESTINATION "${config_dir}")
install(FILES MoonCallbackConfig.cmake "${CMAKE_CURRENT_BINARY_DIR}/MoonCallbackConfigVersion.cmake"
  DESTINATION "${config_dir}")
