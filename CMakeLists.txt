cmake_minimum_required(VERSION 3.21)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" SFF_VERSION LIMIT_COUNT 1)
string(STRIP "${SFF_VERSION}" SFF_VERSION)
project(SFF VERSION ${SFF_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

option(SFF_VR "Build the Skyrim VR runtime" OFF)
if(SFF_VR)
	set(ENABLE_SKYRIM_SE OFF CACHE BOOL "" FORCE)
	set(ENABLE_SKYRIM_AE OFF CACHE BOOL "" FORCE)
	set(ENABLE_SKYRIM_VR ON CACHE BOOL "" FORCE)
else()
	set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
	set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
	set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
endif()
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)

# SFF_RUNTIME17: build against alandtse's CommonLibSSE-NG 16.10 (Skyrim 1.7.x support,
# Address Library V5). The library ships with the source as extern/clib17.zip and
# build17.bat unpacks it to extern/clib17. Off = the CharmedBaryon build used for 1.5/1.6.
option(SFF_RUNTIME17 "Build for Skyrim 1.7.x (alandtse CommonLibSSE-NG 16.10)" OFF)
if(SFF_VR)
	set(COMMONLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../.tools/CommonLibVR" CACHE PATH "CommonLibVR checkout")
elseif(SFF_RUNTIME17)
	set(SKSE_SUPPORT_PATCH_SAFETY OFF CACHE BOOL "" FORCE)  # SFF doesn't patch code; avoids a git download
	set(COMMONLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/clib17" CACHE PATH "CommonLibSSE-NG checkout")
else()
	set(COMMONLIB_DIR "C:/dev/FSR4_Skyrim/extern/CommonLibSSE-NG" CACHE PATH "CommonLibSSE-NG checkout")
endif()
if((SFF_RUNTIME17 OR SFF_VR) AND NOT EXISTS "${COMMONLIB_DIR}/CMakeLists.txt")
	message(FATAL_ERROR "The configured CommonLib checkout is missing: ${COMMONLIB_DIR}")
endif()
if(EXISTS "${COMMONLIB_DIR}/CMakeLists.txt")
	add_subdirectory("${COMMONLIB_DIR}" CommonLibSSE EXCLUDE_FROM_ALL)
else()
	include(FetchContent)
	FetchContent_Declare(
		CommonLibSSE
		GIT_REPOSITORY https://github.com/CharmedBaryon/CommonLibSSE-NG.git
		GIT_TAG b93280e832f263dbef44e44cbe2936622a02f91a)
	FetchContent_MakeAvailable(CommonLibSSE)
endif()

find_package(spdlog CONFIG REQUIRED)

file(GLOB SFF_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
# UIExt.cpp was removed in 0.10.0; skip it if an old copy is still lying around.
list(FILTER SFF_SOURCES EXCLUDE REGEX "UIExt(Menus)?\\.cpp$")

add_library(SFF SHARED ${SFF_SOURCES})
target_include_directories(SFF PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_precompile_headers(SFF PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include/PCH.h")
target_link_libraries(SFF PRIVATE CommonLibSSE::CommonLibSSE spdlog::spdlog)
target_compile_definitions(SFF PRIVATE SKYRIM UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
	SFF_VERSION_MAJOR=${PROJECT_VERSION_MAJOR} SFF_VERSION_MINOR=${PROJECT_VERSION_MINOR} SFF_VERSION_PATCH=${PROJECT_VERSION_PATCH}
	SFF_VERSION_STRING="${PROJECT_VERSION}")
if(SFF_RUNTIME17)
	target_compile_definitions(SFF PRIVATE SFF_RUNTIME17=1)
endif()
if(SFF_VR)
	target_compile_definitions(SFF PRIVATE SFF_VR=1)
endif()
target_compile_options(SFF PRIVATE /MP /W4 /permissive- /Zc:preprocessor /Zc:__cplusplus /utf-8 /wd4200)
