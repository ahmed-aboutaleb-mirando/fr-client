/**
 * @file main.cpp
 * @brief Main entry point for the Face Recognition Object Detection Normal Client application
 * @author FaceRecognition_ObjectDetection_NormalClient
 * @version 1.0
 * @date 2025
 * 
 * This file contains the main function that initializes and starts the Normal Client application.
 * The application handles camera operations, WebSocket connections, and face recognition processing
 * in a multi-threaded environment.
 */

#include "Config.hpp"
#include "Normal_Client.hpp"
#include "ClientResilience.hpp"

/**
 * @brief Main entry point of the application
 * 
 * Initializes the NORMAL_CLIENT with configuration parameters and starts two main threads:
 * - Thread 1: Monitors connection flags (camera, ethernet, internet status)
 * - Thread 2: Handles camera operations and server communication
 * 
 * The application uses default configuration values defined in Config.hpp for camera settings,
 * WebSocket connection parameters, and various thresholds for face recognition processing.
 * 
 * @return int Exit status (0 for success)
 * 
 * @see NORMAL_CLIENT
 * @see Config.hpp
 */
int main(int argc, char **argv)
{
    // Single instance, tray icon, restart watch with ClientL3Guard.exe
    if (!client_resilience::Start(argc, argv))
        return 0;

    std::string webSocket_IP = "ws://" + std::string(SERVER_ADDRESS) + "/ws";
    NORMAL_CLIENT Normal_Client(CAMERA_INDEX,
                                CAMERA_FPS,
                                CAMERA_BRIGHTNESS,
                                CAMERA_CONTRAST,
                                CAMERA_SATURATION,
                                CAMERA_RESOLUTION,
                                webSocket_IP,
                                DEFAULT_SERVER_DNS,
                                WRONG_USER_THRESHOLD,
                                NO_FACE_THRESHOLD,
                                SPOOF_IMAGE_THRESHOLD,
                                CABLE_REMOVED_THRESHOLD);

    // Create two threads that run different methods
    std::thread t1([&Normal_Client]()
                   { Normal_Client.Task_CheckAndSetConnectionFlags(); });
    std::thread t2([&Normal_Client]()
                   { Normal_Client.Task_HandleCameraAndServerConnection(); });

    // Wait for threads to finish
    t2.join();
    t1.join();

    return 0;
}
