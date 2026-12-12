# The launcher's subset of jpd002/Play--Framework, patched for mingw.
set(SU_FRAMEWORK_DIR ${CMAKE_BINARY_DIR}/framework)
set(SU_FRAMEWORK_PATCHES
	${CMAKE_CURRENT_LIST_DIR}/patches/framework-mingw-compile.patch
	${CMAKE_CURRENT_LIST_DIR}/patches/framework-xp-metrics.patch
	# libstdc++ forces C99 printf on C++ code, where a wide %s means char*. The launcher's mean wchar_t*.
	${CMAKE_CURRENT_LIST_DIR}/patches/framework-wide-format.patch
	${CMAKE_CURRENT_LIST_DIR}/patches/framework-null-document.patch)

# Patch a private copy, redone only when the source or a patch changes.
set(patch_key "${framework_SOURCE_DIR}")
foreach(patch_file ${SU_FRAMEWORK_PATCHES})
	file(SHA256 ${patch_file} patch_hash)
	string(APPEND patch_key " ${patch_hash}")
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patch_file})
endforeach()

set(current_key "")
if(EXISTS ${SU_FRAMEWORK_DIR}/.patch-key)
	file(READ ${SU_FRAMEWORK_DIR}/.patch-key current_key)
endif()
if(NOT current_key STREQUAL patch_key)
	find_program(SU_PATCH_EXECUTABLE patch REQUIRED)
	file(REMOVE_RECURSE ${SU_FRAMEWORK_DIR})
	file(COPY ${framework_SOURCE_DIR}/include ${framework_SOURCE_DIR}/src ${framework_SOURCE_DIR}/License.txt
		DESTINATION ${SU_FRAMEWORK_DIR})
	foreach(patch_file ${SU_FRAMEWORK_PATCHES})
		execute_process(COMMAND ${SU_PATCH_EXECUTABLE} -p1 --binary --forward -i ${patch_file}
			WORKING_DIRECTORY ${SU_FRAMEWORK_DIR}
			COMMAND_ERROR_IS_FATAL ANY)
	endforeach()
	file(WRITE ${SU_FRAMEWORK_DIR}/.patch-key "${patch_key}")
endif()

add_library(framework_xp STATIC)
foreach(name
	Base64 Config MemStream PathUtils PtrStream StdStream StdStreamUtils Stream Utf8 string_cast
	xml/FilteringNodeIterator xml/Node xml/Parser xml/Utils xml/Writer
	win32/ActiveXHost win32/Button win32/ComboBox win32/DefaultFonts win32/DefaultWndClass win32/Dialog
	win32/Edit win32/Progress win32/Rect win32/ScrollBar win32/Static win32/WebBrowser win32/Window)
	target_sources(framework_xp PRIVATE ${SU_FRAMEWORK_DIR}/src/${name}.cpp)
endforeach()

# compat/framework maps Framework's mixed case SDK includes onto mingw's lower case headers.
target_include_directories(framework_xp PUBLIC
	${CMAKE_CURRENT_LIST_DIR}/compat/framework
	${SU_FRAMEWORK_DIR}/include)
target_compile_definitions(framework_xp PUBLIC UNICODE _UNICODE)
target_compile_options(framework_xp PRIVATE -w)
# The COM reference counts pass ULONG* to Interlocked*, which only MSVC accepts.
set_source_files_properties(
	${SU_FRAMEWORK_DIR}/src/win32/ActiveXHost.cpp
	${SU_FRAMEWORK_DIR}/src/win32/WebBrowser.cpp
	PROPERTIES COMPILE_OPTIONS -fpermissive)
target_link_libraries(framework_xp PUBLIC boost_xp comctl32 gdi32 ole32 oleaut32 shell32 user32 uuid advapi32)
