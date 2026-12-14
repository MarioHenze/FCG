cmake_minimum_required(VERSION 3.31)

# Refuse in-source builds: they pollute the source tree and break later configurations.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
	message(FATAL_ERROR
		"In-source builds are not allowed. Configure into a separate directory, "
		"for example with the provided presets: cmake --preset debug")
endif()

# Setup CMake project
project(FCG)

# Pre-configuration
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Include CPM for dependency fetching
include(cmake/CPM.cmake)

# Fetch FCG-Framework
CPMFindPackage(
	NAME              FCG-Framework
	GITHUB_REPOSITORY brussig-tud/FCG-Framework
	GIT_TAG           a7bb8494bca77ebcc342104f6ffd4ad1247320fa
	OPTIONS
		"BUILD_SHARED_LIBS OFF" # <- makes it easier to redistribute executables
		"FCG_BUILD_APPS    OFF" # <- we don't need the example apps
		"FCG_BUILD_TESTS   OFF" # <- we don't need test executables
		"FCG_IMAGE_OPENEXR ON"  # <- enable EXR image loading through OpenEXR
		"SDLIMAGE_AVIF     ON"  # <- enable AVIF decoding in the SDL_image backend
		"SDLIMAGE_STRICT   ON"  # <- fail configuration if our selected decoders can not be enabled
)

# Make sure we will definitely have access to cpp-embedlib
if(NOT COMMAND cpp_embedlib_add)
	message("FCG-Framework did not expose cpp-embedlib, fetching from github")
	CPMAddPackage(
		NAME              cpp-embedlib
		GITHUB_REPOSITORY yhirose/cpp-embedlib
		GIT_TAG           main
	)
endif()

# Make sure subprojects know where the assets are
cmake_path(SET EXERCISE_ASSET_ROOT NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/assets")

# Add individual exercise targets
add_subdirectory(0intro)
add_subdirectory(1barycentric)
add_subdirectory(2accelds)
add_subdirectory(3meshes)
