cmake_minimum_required(VERSION 3.16)
project(CompassCADCore VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(derakuma-cpp src/derakuma.cpp)
add_library(CCADCore::Derakuma ALIAS derakuma-cpp)
set_target_properties(derakuma-cpp PROPERTIES EXPORT_NAME Derakuma WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_compile_features(derakuma-cpp PUBLIC cxx_std_17)
target_include_directories(derakuma-cpp PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS assets/fonts/newstroke.bene)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/newstroke.bene" CCORE_FONT_DATA)
configure_file(cmake/editor_font.inc.in "${CMAKE_CURRENT_BINARY_DIR}/generated/editor_font.inc" @ONLY)
unset(CCORE_FONT_DATA)
add_library(CCADCore_core
    src/component.cpp
    src/logic.cpp
    src/core.cpp
    src/editor.cpp
    src/input.cpp
    src/annotations.cpp
    src/drawing_io.cpp)
target_include_directories(CCADCore_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(CCADCore_core PUBLIC derakuma-cpp)
add_library(CCADCore::Core ALIAS CCADCore_core)
set_target_properties(CCADCore_core PROPERTIES EXPORT_NAME Core WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_compile_features(CCADCore_core PUBLIC cxx_std_17)
target_include_directories(CCADCore_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

option(CCORE_BUILD_GTK "Build the GTK 4 drawing demo" OFF)
option(CCORE_BUILD_QT "Build the Qt 6 drawing demo" OFF)
if(CCORE_BUILD_GTK OR CCORE_BUILD_QT)
    set(CCORE_ENABLE_OPENGL ON)
endif()
include(cmake/backends.cmake)
if(TARGET CCADCore_opengl)
    set_target_properties(CCADCore_opengl PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON EXPORT_NAME OpenGL)
    add_library(CCADCore::OpenGL ALIAS CCADCore_opengl)
    install(TARGETS CCADCore_opengl EXPORT CompassCADCoreTargets)
endif()
if(TARGET CCADCore_skia)
    set_target_properties(CCADCore_skia PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON EXPORT_NAME Skia)
    add_library(CCADCore::Skia ALIAS CCADCore_skia)
    install(TARGETS CCADCore_skia EXPORT CompassCADCoreTargets)
endif()
if(CCORE_BUILD_GTK)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4 epoxy)
    add_executable(ccore-gtk tests/gtk/main.cpp)
    target_link_libraries(ccore-gtk PRIVATE CCADCore_opengl PkgConfig::GTK4)
endif()
if(CCORE_BUILD_QT)
    find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL)
    add_executable(ccore-qt tests/qt/main.cpp)
    target_link_libraries(ccore-qt PRIVATE CCADCore_opengl Qt6::Widgets Qt6::OpenGL)
endif()
if(EMSCRIPTEN)
    target_compile_options(CCADCore_core PRIVATE -fexceptions)
    target_compile_options(derakuma-cpp PRIVATE -fexceptions)
    include(cmake/web.cmake)
endif()

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR AND NOT EMSCRIPTEN)
    include(CTest)
    if(BUILD_TESTING)
        foreach(suite core derakuma editor drawing_io)
            add_executable(ccore-${suite}-test tests/${suite}_test.cpp)
            target_link_libraries(ccore-${suite}-test PRIVATE CCADCore_core)
            if(MSVC)
                target_compile_options(ccore-${suite}-test PRIVATE /UNDEBUG)
            else()
                target_compile_options(ccore-${suite}-test PRIVATE -UNDEBUG)
            endif()
            add_test(NAME ${suite} COMMAND ccore-${suite}-test)
            set_tests_properties(${suite} PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        endforeach()
    endif()
endif()

install(TARGETS CCADCore_core derakuma-cpp EXPORT CompassCADCoreTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES assets/fonts/newstroke.bene DESTINATION ${CMAKE_INSTALL_DATADIR}/CompassCADCore/fonts)
install(DIRECTORY third_party/derakuma/ DESTINATION ${CMAKE_INSTALL_DATADIR}/CompassCADCore/licenses/derakuma)
install(EXPORT CompassCADCoreTargets FILE CompassCADCoreConfig.cmake NAMESPACE CCADCore::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CompassCADCore)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/CompassCADCoreConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/CompassCADCoreConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CompassCADCore)
