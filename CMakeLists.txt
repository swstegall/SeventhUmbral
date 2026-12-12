cmake_minimum_required(VERSION 3.25)
project(SeventhUmbralLauncher C CXX RC)

if(NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
	message(FATAL_ERROR "Configure with -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-w64-mingw32.cmake (see tools/build-release.sh).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

include(cmake/Dependencies.cmake)
include(cmake/Framework.cmake)

set(SU_LAUNCHER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/launcher)
set(SU_COMMON_DIR ${CMAKE_CURRENT_SOURCE_DIR}/common)
set(SU_API_DIR ${SU_LAUNCHER_DIR}/api CACHE PATH "Sources of the bahamut API client")

file(GLOB launcher_sources CONFIGURE_DEPENDS ${SU_LAUNCHER_DIR}/*.cpp)
file(GLOB api_sources CONFIGURE_DEPENDS ${SU_API_DIR}/*.cpp)

configure_file(cmake/xp/manifest.rc.in ${CMAKE_CURRENT_BINARY_DIR}/manifest.rc @ONLY)

add_executable(Launcher WIN32
	${launcher_sources}
	${SU_COMMON_DIR}/GameInstallInfo.cpp
	${SU_COMMON_DIR}/BLOWFISH.C
	${SU_LAUNCHER_DIR}/Res.rc
	${CMAKE_CURRENT_BINARY_DIR}/manifest.rc)

set_source_files_properties(${launcher_sources} ${SU_COMMON_DIR}/GameInstallInfo.cpp PROPERTIES
	COMPILE_OPTIONS "-include;${SU_LAUNCHER_DIR}/Pch.h;-include;${CMAKE_CURRENT_SOURCE_DIR}/cmake/compat/xp_compat.h")
# Types.h uses static_assert, which C11 only provides through assert.h.
set_source_files_properties(${SU_COMMON_DIR}/BLOWFISH.C PROPERTIES COMPILE_OPTIONS "-include;assert.h;-w")
set_source_files_properties(${SU_LAUNCHER_DIR}/Res.rc PROPERTIES
	OBJECT_DEPENDS "${SU_LAUNCHER_DIR}/resource.h;${SU_LAUNCHER_DIR}/icon.ico;${SU_LAUNCHER_DIR}/null_login.html")
set_source_files_properties(${CMAKE_CURRENT_BINARY_DIR}/manifest.rc PROPERTIES
	OBJECT_DEPENDS ${SU_LAUNCHER_DIR}/manifest.xml)

target_include_directories(Launcher PRIVATE ${SU_LAUNCHER_DIR})
target_link_libraries(Launcher PRIVATE framework_xp zlib_xp winpthreads_xp comctl32 wininet shell32 ole32 ws2_32)
target_link_options(Launcher PRIVATE -municode -s)

# An object library, so every import of the API client reaches the XP check even while unused.
if(api_sources)
	add_library(bahamut_api OBJECT ${api_sources})
	target_link_libraries(bahamut_api PUBLIC mbedtls mbedx509 mbedcrypto ws2_32 advapi32)
	target_link_libraries(Launcher PRIVATE bahamut_api)
endif()
