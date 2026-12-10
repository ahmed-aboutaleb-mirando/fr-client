#ifndef CLIENT_CAMERA_MANAGER_HPP
#define CLIENT_CAMERA_MANAGER_HPP


#include "Datatypes.hpp"
#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>
#include <string>
#include <vector>

/**
 * @class CAMERA_MANAGER
 * @brief A class to manage camera operations such as capturing images, displaying video, 
 *        and retrieving captured images in various formats.
 */
class CAMERA_MANAGER
{
private:
    uint8_t att_camera_id;                         ///< ID/index of the camera to be managed.
    image_properties_t att_image_Properties;      ///< Properties of the captured image (e.g., resolution, brightness).
    cv::Mat att_capture_image;                    ///< Matrix to store the captured image.
    cv::VideoCapture att_video_capture;           ///< OpenCV VideoCapture object for camera operations.
    uint32_t  att_backend_video_API;
    camera_status_t att_camera_statuse;
    bool att_camera_rejected_by_policy = false; ///< Last Start_Camera found cameras but none allowed

private:
    int32_t FindCameraIndexByModelName(const std::string &targetModel);

protected:
    /**
     * @brief Converts a Windows wide device interface path to UTF-8.
     * @param wide_path Device path returned by Media Foundation / DirectShow.
     * @return UTF-8 path (device paths are ASCII in practice).
     */
    static std::string DevicePathToString(const std::wstring &wide_path);

    /**
     * @brief Lists the OpenCV device indices accepted by the current camera policy.
     * @param total_device_count Optional output: number of video devices enumerated,
     *        whether allowed or not. Lets the caller distinguish "no camera attached"
     *        from "cameras attached, but none allowed".
     * @return Indices (in OpenCV's DirectShow enumeration order) that pass the policy.
     */
    std::vector<uint8_t> Find_AllowedCameraIndices(uint32_t *total_device_count = nullptr);

    /**
     * @brief True when the last Start_Camera found at least one camera but no camera
     *        accepted by the policy.
     */
    bool Was_CameraRejectedByPolicy() const { return att_camera_rejected_by_policy; }

public:
    /**
     * @brief Constructor to initialize the camera manager with a specified camera index.
     * @param camera_index The index of the camera to be used (e.g., 0 for default camera).
     */
    CAMERA_MANAGER(uint8_t camera_index);



    CAMERA_MANAGER(const std::string Camera_Model_Name);

    /**
     * @brief Constructor to initialize the camera manager with additional camera settings.
     * @param camera_index The index of the camera to be used.
     * @param image_fps Desired frames per second for video capture.
     * @param image_Brightness Desired brightness level for the camera.
     * @param image_Contrast Desired contrast level for the camera.
     * @param image_Saturation Desired saturation level for the camera.
     * @param image_Frame_Resolution Desired resolution of the captured images (width and height).
     */
    CAMERA_MANAGER(uint8_t camera_index,
                   double image_fps,
                   double image_Brightness,
                   double image_Contrast,
                   double image_Saturation,
                   image_resolution_t image_Frame_Resolution);

    CAMERA_MANAGER(const std::string Camera_Model_Name,
                   double image_fps,
                   double image_Brightness,
                   double image_Contrast,
                   double image_Saturation,
                   image_resolution_t image_Frame_Resolution);

    /**
     * @brief Captures an image from the camera.
     * @return Status of the capture operation (success or failure).
     */
    fun_status_t Capture_image();
    /**
     * @brief Displays the most recently captured image in a window.
     * @return Status of the operation (success or failure).
     */
    fun_status_t Show_image();
    /**
     * @brief Continuously displays video from the camera in a window.
     * @return Status of the operation (success or failure).
     */
    fun_status_t Show_video();
    /**
     * @brief Starts the camera for capturing images or video.
     * @return Status of the operation (success or failure).
     */
    fun_status_t Start_Camera();
    /**
     * @brief Stops the camera and releases any associated resources.
     * @return Status of the operation (success or failure).
     */
    fun_status_t Stop_Camera();
    /**
     * @brief Retrieves the most recently captured image.
     * @param Captured_image Reference to a `cv::Mat` object to store the captured image.
     * @return Status of the operation (success or failure).
     */
    fun_status_t Get_Captured_image(cv::Mat& Captured_image);
    /**
     * @brief Encodes the most recently captured image in Base64 format.
     * @param encoding_image Reference to a string to store the encoded image.
     * @return Status of the operation (success or failure).
     */
    fun_status_t Get_ImageBase64Encoding(std::string& encoding_image);

    camera_status_t Get_CameraStatuse();


    void Set_Image(cv::Mat& image);

};

#endif // CLIENT_CAMERA_MANAGER_HPP
