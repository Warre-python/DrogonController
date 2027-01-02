# CMakeList.txt : CMake project for DrogonController, include source and define
# project specific logic here.
#
cmake_minimum_required (VERSION 3.10)

# Visual Studio's developer prompt points VCPKG_ROOT at VS's bundled vcpkg tree,
# which may not contain this project's packages. Prefer a vcpkg installation
# that actually provides Drogon before the toolchain is loaded by project().
if (WIN32)
  if (DEFINED VCPKG_TARGET_TRIPLET AND NOT "${VCPKG_TARGET_TRIPLET}" STREQUAL "")
    set(_drogon_vcpkg_triplet "${VCPKG_TARGET_TRIPLET}")
  else()
    set(_drogon_vcpkg_triplet "x64-windows")
  endif()
  foreach(_vcpkg_candidate IN ITEMS "$ENV{VCPKG_ROOT}" "C:/Tools/vcpkg" "C:/vcpkg" "$ENV{USERPROFILE}/vcpkg")
    if (EXISTS "${_vcpkg_candidate}/installed/${_drogon_vcpkg_triplet}/share/drogon/DrogonConfig.cmake")
      unset(CMAKE_TOOLCHAIN_FILE)
      set(CMAKE_TOOLCHAIN_FILE "${_vcpkg_candidate}/scripts/buildsystems/vcpkg.cmake"
          CACHE FILEPATH "Path to a CMake toolchain file" FORCE)
      unset(VCPKG_INSTALLED_DIR)
      set(VCPKG_INSTALLED_DIR "${_vcpkg_candidate}/installed"
          CACHE PATH "The directory which contains the installed libraries for each triplet" FORCE)
      unset(_VCPKG_INSTALLED_DIR)
      set(_VCPKG_INSTALLED_DIR "${VCPKG_INSTALLED_DIR}"
          CACHE PATH "The directory which contains the installed libraries for each triplet" FORCE)
      break()
    endif()
  endforeach()
  unset(_vcpkg_candidate)
  unset(_drogon_vcpkg_triplet)
endif()

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("DrogonController" LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Drogon CONFIG REQUIRED)

# Discover sources only in the real source folders. Globbing the whole tree
# watches generated files under out/ and causes spurious reconfigure loops.
set(PROJECT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/main.cc")
set(PROJECT_SOURCE_DIRS controllers db filters utils)
foreach(_source_dir IN LISTS PROJECT_SOURCE_DIRS)
  if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_source_dir}")
    file(GLOB_RECURSE _dir_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/${_source_dir}/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/${_source_dir}/*.cc"
        "${CMAKE_CURRENT_SOURCE_DIR}/${_source_dir}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/${_source_dir}/*.hpp"
    )
    list(APPEND PROJECT_SOURCES ${_dir_sources})
  endif()
endforeach()
unset(_dir_sources)
unset(_source_dir)

add_executable (DrogonController ${PROJECT_SOURCES} "minecraft/Downloader.cc" "minecraft/ServerProcess.h" "minecraft/ServerProcess.cc" "minecraft/ServerManager.h" "minecraft/ServerManager.cc")

find_package(OpenSSL REQUIRED)
target_include_directories(DrogonController PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(DrogonController PRIVATE Drogon::Drogon OpenSSL::Crypto)

find_program(DROGON_CTL_COMMAND drogon_ctl)
if (DROGON_CTL_COMMAND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/views")
  drogon_create_views(DrogonController "${CMAKE_CURRENT_SOURCE_DIR}/views"
                      "${CMAKE_CURRENT_BINARY_DIR}/views")
endif()

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/config.json
    ${CMAKE_CURRENT_BINARY_DIR}/config.json
    COPYONLY
)
add_custom_command(TARGET DrogonController POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config.json"
        "$<TARGET_FILE_DIR:DrogonController>/config.json"
)
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/static")
  add_custom_command(TARGET DrogonController POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_CURRENT_SOURCE_DIR}/static"
          "$<TARGET_FILE_DIR:DrogonController>/static"
  )
endif()

enable_testing()
add_subdirectory(test)
