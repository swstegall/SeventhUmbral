# Pinned third party sources. Override one with -DFETCHCONTENT_SOURCE_DIR_<NAME>=<path>.
include(FetchContent)

# SOURCE_SUBDIR names a directory that does not exist: fetch only, targets are defined here.
FetchContent_Declare(framework
	URL https://github.com/jpd002/Play--Framework/archive/198a6bf846687a3c506d164b28c63887899522e0.tar.gz
	URL_HASH SHA256=bb26174f3e801bf1a531a11d2be17f022dff024f15d0ae20a81ac7d2db3e1fcc
	SOURCE_SUBDIR no-cmake)
FetchContent_Declare(boost
	URL https://archives.boost.io/release/1.69.0/source/boost_1_69_0.tar.bz2
		https://downloads.sourceforge.net/project/boost/boost/1.69.0/boost_1_69_0.tar.bz2
	INACTIVITY_TIMEOUT 60
	URL_HASH SHA256=8f32d4617390d1c2d16f26a27ab60d97807b35440d45891fa340fc2648b04406
	SOURCE_SUBDIR no-cmake)
FetchContent_Declare(zlib
	URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
	URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
	SOURCE_SUBDIR no-cmake)
# Only winpthreads is used; the version matches the toolchain's headers.
FetchContent_Declare(mingww64
	# The second URL is Debian's byte identical copy, for when SourceForge is down.
	URL https://downloads.sourceforge.net/project/mingw-w64/mingw-w64/mingw-w64-release/mingw-w64-v10.0.0.tar.bz2
		http://deb.debian.org/debian/pool/main/m/mingw-w64/mingw-w64_10.0.0.orig.tar.bz2
	URL_HASH SHA256=ba6b430aed72c63a3768531f6a3ffc2b0fde2c57a3b251450dcf489a894f0894
	SOURCE_SUBDIR no-cmake)
FetchContent_Declare(mbedtls
	URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-2.28.10/mbedtls-2.28.10.tar.bz2
	URL_HASH SHA256=19e5b81fdac0fe22009b9e2bdcd52d7dcafbf62bc67fc59cf0a76b5b5540d149)

FetchContent_MakeAvailable(framework boost zlib mingww64)

set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(mbedtls)
set_source_files_properties(${mbedtls_SOURCE_DIR}/library/platform.c TARGET_DIRECTORY mbedcrypto
	PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/xp/mbedtls_platform_xp.h")

# Debian's libwinpthread is built for a newer Windows and imports GetTickCount64 (Vista).
# Rebuilt as objects so these definitions win over the toolchain's archive.
set(WINPTHREADS_DIR ${mingww64_SOURCE_DIR}/mingw-w64-libraries/winpthreads)
set(WINPTHREADS_SOURCES)
foreach(name barrier clock cond misc mutex nanosleep ref rwlock sched sem spinlock thread)
	list(APPEND WINPTHREADS_SOURCES ${WINPTHREADS_DIR}/src/${name}.c)
endforeach()
add_library(winpthreads_xp OBJECT ${WINPTHREADS_SOURCES})
target_include_directories(winpthreads_xp PRIVATE ${WINPTHREADS_DIR}/include ${WINPTHREADS_DIR}/src)
target_compile_definitions(winpthreads_xp PRIVATE IN_WINPTHREAD WIN32_LEAN_AND_MEAN WINPTHREAD_DBG=1 __USE_MINGW_ANSI_STDIO=0)

add_library(zlib_xp STATIC)
foreach(name adler32 compress crc32 deflate infback inffast inflate inftrees trees uncompr zutil)
	target_sources(zlib_xp PRIVATE ${zlib_SOURCE_DIR}/${name}.c)
endforeach()
target_include_directories(zlib_xp SYSTEM PUBLIC ${zlib_SOURCE_DIR})

add_library(boost_xp STATIC)
foreach(name codecvt_error_category operations path path_traits portability unique_path utf8_codecvt_facet windows_file_codecvt)
	target_sources(boost_xp PRIVATE ${boost_SOURCE_DIR}/libs/filesystem/src/${name}.cpp)
endforeach()
target_sources(boost_xp PRIVATE ${boost_SOURCE_DIR}/libs/system/src/error_code.cpp)
target_include_directories(boost_xp SYSTEM PUBLIC ${boost_SOURCE_DIR})
target_compile_definitions(boost_xp PUBLIC BOOST_ALL_NO_LIB BOOST_USE_WINAPI_VERSION=0x0501)
target_link_libraries(boost_xp PUBLIC advapi32)
