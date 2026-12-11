# ===========================================================
# Basic Setup
# ===========================================================
# Require a modern CMake version
cmake_minimum_required(VERSION 3.20)

# Set the project name and details (name, version, description, languages)
project("Client_L3"
    VERSION 1.0.0
    DESCRIPTION "A client-side application"
    LANGUAGES CXX
)

# Set default build type if not specified (e.g., Release or Debug)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build" FORCE)
endif()

# Set RPATH to $ORIGIN (the directory of the executable)
set(CMAKE_BUILD_RPATH "$ORIGIN")
set(CMAKE_INSTALL_RPATH "$ORIGIN")
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)

# Prevent CMake from automatically clearing RPATH for the install target
set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_SKIP_INSTALL_RPATH FALSE)

# Print build configuration information
message(STATUS "Build Type: ${CMAKE_BUILD_TYPE}")

# ===========================================================
# Conan Dependency Management
# ===========================================================
# Use Conan for dependency management by appending Conan's paths to CMake
list(APPEND CMAKE_MODULE_PATH ${CMAKE_BINARY_DIR})
list(APPEND CMAKE_PREFIX_PATH ${CMAKE_BINARY_DIR})

# Include the Conan toolchain if it exists
if(EXISTS "${CMAKE_SOURCE_DIR}/build/dep/${CMAKE_BUILD_TYPE}_${architecture}/conan_toolchain.cmake")
    include("${CMAKE_SOURCE_DIR}/build/dep/${CMAKE_BUILD_TYPE}_${architecture}/conan_toolchain.cmake")
endif()

# ===========================================================
# C++ Standard and Compiler Flags
# ===========================================================
# Require C++14 or later for the project
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set compiler flags based on the compiler and build type (Debug/Release)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU|AppleClang")
    # GCC/Clang specific flags for Debug and Release builds
    set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -Wall -Wextra -Wpedantic" CACHE STRING "Debug compiler flags" FORCE)
    set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -march=native" CACHE STRING "Release compiler flags" FORCE)
elseif(MSVC)
    # MSVC specific flags for Debug and Release builds
    set(CMAKE_CXX_FLAGS_DEBUG "/Zi /Od /RTC1 /MDd /DEBUG" CACHE STRING "Debug compiler flags" FORCE)
    set(CMAKE_CXX_FLAGS_RELEASE "/O2 /Ob2 /DNDEBUG /MD" CACHE STRING "Release compiler flags" FORCE)
endif()

# Global compile definitions that will be passed to the compiler
add_compile_definitions(
    ASIO_STANDALONE
    _WEBSOCKETPP_CPP11_RANDOM_DEVICE_
    _WEBSOCKETPP_CPP11_TYPE_TRAITS_
    $<$<CONFIG:Debug>:DEBUG_MODE>
    $<$<CONFIG:Release>:RELEASE_MODE>
)

# ===========================================================
# Platform-Specific Configurations
# ===========================================================
# Configuration specific to MSVC (Microsoft Visual C++) compiler
if(MSVC)
    # Enable standards-compliant __cplusplus macro reporting
    add_compile_options("/Zc:__cplusplus")
    
    # Enable multi-processor compilation
    add_compile_options("/MP")
    
    # Disable specific warnings (e.g., deprecation warnings)
    add_compile_options("/wd4996")

    # Read sources as UTF-8 (the popups' Arabic text), not the system code page
    add_compile_options("/utf-8")
endif()

# Windows-specific configurations (libraries for linking)
if (WIN32)
    set(WIN_LIBRARIES
        mf.lib
        mfplat.lib
        mfuuid.lib
        iphlpapi.lib
        wininet.lib
        wtsapi32.lib
        # Camera allowlist: DirectShow device listing (COM)
        ole32.lib
        oleaut32.lib
        strmiids.lib
        uuid.lib
    )
endif()

# ===========================================================
# Find Required Packages
# ===========================================================
# Use Conan to find the required external packages
find_package(asio CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(websocketpp CONFIG REQUIRED)
find_package(OpenCV CONFIG REQUIRED)

# ===========================================================
# Source and Include Directories
# ===========================================================
# Set the path for source files and list them
set(SRC_PATH "${CMAKE_CURRENT_SOURCE_DIR}/src/")
set(__SRC
    ${SRC_PATH}/main.cpp
    ${SRC_PATH}/Normal_Client.cpp
    ${SRC_PATH}/Normal_Client_StateMachine.cpp
    ${SRC_PATH}/CameraManager.cpp
    ${SRC_PATH}/CameraAllowlist.cpp
    ${SRC_PATH}/WSClientEndpoint.cpp
    ${SRC_PATH}/ActionManager.cpp
    ${SRC_PATH}/WarningPopup.cpp
)

# Set the library path for includes
set(__LIBs "${CMAKE_BINARY_DIR}/lib")

# ===========================================================
# File Copying Function (for Dependencies)
# ===========================================================
# Function to copy necessary directories (e.g., include or lib directories) from dependencies
function(copy_deepness  pkg_path dir_name)
    # Get the directory path of the package
    get_filename_component(DIR_PATH ${pkg_path} DIRECTORY)
    if(EXISTS "${DIR_PATH}/${dir_name}")
        if(IS_DIRECTORY "${DIR_PATH}/${dir_name}")
            file(COPY  "${DIR_PATH}/${dir_name}" DESTINATION ${__LIBs})
        endif()
    endif()
endfunction()

# Copy necessary files from dependencies (asio, nlohmann_json, websocketpp, OpenCV)
list(GET OpenCV_INCLUDE_DIR 0 OpenCV_FIRST_INCLUDE_DIR)
copy_deepness(${asio_INCLUDE_DIR} "include")
copy_deepness(${nlohmann_json_INCLUDE_DIR} "include")
copy_deepness(${websocketpp_INCLUDE_DIR} "include")
copy_deepness(${OpenCV_FIRST_INCLUDE_DIR} "include")
copy_deepness(${OpenCV_FIRST_INCLUDE_DIR} "lib")

# ===========================================================
# Executable Creation and Linking
# ===========================================================
# Create the executable from the listed source files
add_executable(${PROJECT_NAME}  ${__SRC})

# Specify the include directories
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/include)
target_include_directories(${PROJECT_NAME} PRIVATE ${__LIBs}/include)

# Link the necessary libraries to the executable
target_link_libraries(${PROJECT_NAME} PUBLIC ${OpenCV_LIBRARIES})
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    target_link_libraries(${PROJECT_NAME} PUBLIC ${WIN_LIBRARIES})
endif()

# Mock server (tools/mock_server): stands in for the real server to test the client.
# Uses only the header-only WebSocket and JSON libraries the client already has.
option(BUILD_MOCK_SERVER "Build Mock_Server, a mock of the face recognition server" ON)
if(BUILD_MOCK_SERVER)
    add_executable(Mock_Server ${CMAKE_CURRENT_SOURCE_DIR}/tools/mock_server/MockServer.cpp)
    target_include_directories(Mock_Server PRIVATE ${CMAKE_SOURCE_DIR}/include)
    target_include_directories(Mock_Server PRIVATE ${__LIBs}/include)
    if(WIN32)
        target_link_libraries(Mock_Server PRIVATE ws2_32.lib mswsock.lib)
    else()
        find_package(Threads REQUIRED)
        target_link_libraries(Mock_Server PRIVATE Threads::Threads)
    endif()
endif()

# ===========================================================
# Build Configuration for Debug/Release
# ===========================================================
# Configure settings specific to Debug or Release builds
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(STATUS "Configuring Debug Build")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _DEBUG
        DEBUG_ENABLED
    )
    set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_DEBUG}" CACHE STRING "Global CXX Flags" FORCE)
    set(CMAKE_CXX_FLAGS_RELEASE  ""  CACHE STRING "Remove Release Flags" FORCE)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    message(STATUS "Configuring Release Build")
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        NDEBUG
        RELEASE_ENABLED
    )
    set(CMAKE_CXX_FLAGS  "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE}" CACHE STRING "Global CXX Flags" FORCE)
    set(CMAKE_CXX_FLAGS_DEBUG  ""  CACHE STRING "Remove Debug Flags" FORCE)
endif()

# ===========================================================
# OpenCV Library Components and DLL Copying
# ===========================================================
# Define the components of OpenCV to be linked depending on the build type (e.g., Debug/Release)
set(OPENCV_components
    "core"
    "imgcodecs"
    "imgproc"
    "videoio"
    "gapi"
)

# Include additional OpenCV components in Debug builds
if(${CMAKE_BUILD_TYPE} STREQUAL "Debug")
    list(APPEND OPENCV_components "highgui")
endif()

# Determine the location of DLLs based on the platform (Windows or Linux)
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    file(GLOB Libs_bin "${__LIBs}/bin/*.dll")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    file(GLOB Libs_bin "${__LIBs}/lib/*.so")
endif()

# Copy DLLs (or shared libraries) to the output directory after the build
foreach(component ${OPENCV_components})
    foreach(lib ${Libs_bin})
        string(FIND "${lib}" "${component}" FOUND)
        if(FOUND GREATER -1)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${lib}"
                "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
                VERBATIM)
            break()
        endif()
    endforeach()
endforeach()

# ===========================================================
# Informational Output
# ===========================================================
# Provide helpful information about the build
message(STATUS "Executable will be placed in: ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}")
message(STATUS "CMAKE_CXX_COMPILER: ${CMAKE_CXX_COMPILER}")
message(STATUS "CMAKE_CXX_COMPILER_VERSION: ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "CMAKE_CXX_FLAGS: ${CMAKE_CXX_FLAGS}")
message(STATUS "CMAKE_CXX_FLAGS_${CMAKE_BUILD_TYPE}: ${CMAKE_CXX_FLAGS_${CMAKE_BUILD_TYPE}}")
