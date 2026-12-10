# FaceRecognition_ObjectDetection_NormalClient

A comprehensive face recognition and object detection client system with camera management and WebSocket communication capabilities.

## Features

- Real-time camera feed processing
- WebSocket-based server communication
- Automated system security actions (lock screen, sign out, warnings)
- Network connectivity monitoring
- Multi-threaded operation for improved performance
- Windows platform support with Media Foundation integration

## System Dependencies

### Required Libraries

- **OpenCV**: Computer vision library for camera operations and image processing
- **WebSocket++**: Header-only WebSocket library for client-server communication
- **nlohmann/json**: Modern C++ JSON library for message parsing
- **CMake**: Build system (version 3.15 or higher)
- **Conan**: Package manager for C++ dependencies
- **Windows Media Foundation**: Advanced camera enumeration and management (included with Windows SDK)

### Windows Requirements

- **Operating System**: Windows 10 or later
- **Visual Studio**: 2019 or later with C++ development tools
- **Windows SDK**: Latest version (for Media Foundation APIs)
- **CMake**: 3.15 or higher (https://cmake.org/download/)
- **Python 3.x**: Required for Conan package manager
- **Git**: For cloning repositories and version control

### Installation Steps

```cmd
# Install Python (if not already installed)
# Download from https://www.python.org/downloads/

# Install Conan
pip install conan

# Verify installations
cmake --version
conan --version
```

## Building the Project

### Prerequisites

Ensure you have Visual Studio 2019 or later installed with C++ development tools, CMake, and Conan.

### 1. Clone the Repository

```cmd
git clone <repository-url>
cd FaceRecognition_ObjectDetection_NormalClient
```

### 2. Install Conan Dependencies

```cmd
# Create default profile
conan profile detect --force

# Install dependencies
conan install . --output-folder=build --build=missing
```

### 3. Configure with CMake

```cmd
# Configure the build
cmake --preset conan-release
# or for debug build
cmake --preset conan-debug
```

### 4. Build

```cmd
# Build the project
cmake --build --preset conan-release
# or for debug build
cmake --build --preset conan-debug
```

### Alternative Build Method - Visual Studio IDE

1. Open Visual Studio
2. Select "Open a local folder"
3. Navigate to and select the project folder
4. CMake integration will automatically configure the project
5. Build using Ctrl+Shift+B or through the Build menu
6. The executable will be generated in the build output directory

## Configuration

The project uses configuration constants defined in `include/Config.hpp` for:

- **Camera settings**: FPS, brightness, contrast, saturation, resolution
- **Camera allow-list**: a runtime JSON policy (`camera_policy.json`) that can be changed without rebuilding. It is read from `%ProgramData%\Mirando\camera_policy.json`, then from the executable's folder, or from the path in `MIRANDO_CAMERA_POLICY`. Set `"allow_any_camera": true` to disable filtering. If the file is missing or invalid, any camera is allowed. See `camera_policy.example.json`.
- **Server connection parameters**: WebSocket URL and DNS settings
- **Detection thresholds**: Face recognition, spoof detection, and error handling
- **System behavior parameters**: Action triggers and timeout values

### Camera policy file

Copy `camera_policy.example.json` to one of these locations and name it
`camera_policy.json`:

1. `C:\ProgramData\Mirando\camera_policy.json` (recommended for managed PCs)
2. the folder containing `Client_L3.exe`
3. any path set in the `MIRANDO_CAMERA_POLICY` environment variable (takes priority)

The file is re-read at most every 2 seconds, so edits apply without restarting the client.
A camera entry can use the Device Manager hardware ID or the USB vendor/product IDs:

```json
{
  // true: every camera is allowed; false: only the listed cameras
  "allow_any_camera": false,
  "allowed_cameras": [
    { "name": "Webcam UC300", "hardware_id": "USB\\VID_2E03&PID_2205&MI_00" },
    { "name": "Spare camera", "vendor_id": "1234", "product_id": "5678" }
  ]
}
```

`vendor_id` and `product_id` strings are hexadecimal (`"2E03"`); integers are decimal.
JSON comments and a UTF-8 BOM are accepted.

If the file is missing, unreadable, or has no usable entries, the client allows any
camera (fail-open). When at least one camera is attached but none is accepted by a
valid policy, the client shows a 5-second warning popup (Arabic: “the camera in use is
not allowed” with a sign-out countdown) and then forces a sign-out in Release builds.
Write policy files atomically and protect them with an admin-only ACL: anyone who can
modify or delete the file can bypass the restriction.

## Documentation

Comprehensive API documentation is available in the `docs/` directory. The documentation includes:

- **Classes**: Detailed documentation for all classes including `NORMAL_CLIENT`, `CAMERA_MANAGER`, `WSClientEndpoint`, and `ActionManager`
- **Files**: Source code documentation with syntax highlighting
- **Data Structures**: Documentation for enums, structs, and typedefs
- **Functions**: Detailed function documentation with parameters and return values
- **Dependencies**: Class inheritance and collaboration diagrams

Open [Doxygen Documentation](docs/index.html) in your web browser to view the complete API documentation.

## Usage

After building, run the executable from the build directory:

```cmd
# Navigate to build output directory
cd build\Release
# or cd build\Debug for debug builds

# Run the application
FaceRecognition_ObjectDetection_NormalClient.exe
```

The application will automatically:

1. Initialize the camera system using Windows Media Foundation
2. Connect to the configured WebSocket server
3. Start monitoring for face recognition events
4. Execute appropriate security actions based on detection results

### System Actions

The application can perform the following Windows-specific actions:

- **Lock Screen**: Locks the current user session
- **Sign Out**: Signs out the current user
"# Client" 
