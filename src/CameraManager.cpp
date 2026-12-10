/**
 * @file CameraManager.cpp
 * @brief Implementation of the CAMERA_MANAGER class for camera operations
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 * 
 * This file contains the implementation of all CAMERA_MANAGER methods that handle
 * camera initialization, image capture, video streaming, and image encoding operations.
 * It provides cross-platform camera management with OpenCV integration and supports
 * various camera backends and configurations.
 */

#ifdef _WIN32
#include <mfapi.h>
#include <mfobjects.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <dshow.h>
#endif

#include "CamerManager.hpp"
#include "CameraPolicy.hpp"
#include <opencv2/highgui.hpp>
#ifdef DEBUG_MODE
#include <iostream>
#endif
#include <opencv2/videoio/registry.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>

// Constants for default camera settings
constexpr double DEFAULT_FPS = 30.0;
constexpr double DEFAULT_BRIGHTNESS = 50.0;
constexpr double DEFAULT_CONTRAST = 50.0;
constexpr double DEFAULT_SATURATION = 50.0;
constexpr image_resolution_t DEFAULT_RESOLUTION = SD;
constexpr  uint8_t 	Max_Camera_indexs=10;
// Resolution dimensions (width and height for various resolutions)
constexpr uint8_t WIDTH = 0;
constexpr uint8_t HIGHT = 1;
// Indexed by image_resolution_t, whose first value is NULL_RES: keep a row for it so SD,
// HD and FHD each get their own size (the table used to start at SD, one row off).
constexpr uint16_t RESOLUTION_TABLE[4][2] = {
	/*NULL_RES*/ {0, 0}, // never applied: Start_Camera skips NULL_RES
	/*SD*/ {640, 480},
	/*HD*/ {1280, 720},
	/*FHD*/ {1920, 1080}};

// JPEG quality of the frames sent to the server (OpenCV's default, used before, is 95).
// 80 makes a 720p frame about 60% smaller, and with it the upload each PC needs and the
// server's work per frame. On a real camera frame the server's face detection score did not
// change and the recognition embedding stayed 0.996 similar to the one at quality 95.
constexpr int JPEG_QUALITY = 80;

// Base64 encoding character set
constexpr char base64_chars[65] =
	"ABCDEFGHIJKLMNOPQRSTUVWXYZ"
	"abcdefghijklmnopqrstuvwxyz"
	"0123456789+/";

static std::string base64_encode(const std::vector<uint8_t> &binary_data);

/**
 * @brief Constructor to initialize the camera manager with default image properties.
 *
 * Initializes the camera index and assigns default values for image properties such as
 * FPS, brightness, contrast, and resolution.
 */
CAMERA_MANAGER::CAMERA_MANAGER(uint8_t camera_index)
	: att_camera_id(camera_index),
	  att_image_Properties({DEFAULT_FPS, DEFAULT_BRIGHTNESS, DEFAULT_CONTRAST, DEFAULT_SATURATION, DEFAULT_RESOLUTION}),
	  att_backend_video_API(cv::CAP_ANY),
	  att_camera_statuse(CAMERA_CLOSE)
{
}

CAMERA_MANAGER::CAMERA_MANAGER(const std::string Camera_Model_Name)
	: att_image_Properties({DEFAULT_FPS, DEFAULT_BRIGHTNESS, DEFAULT_CONTRAST, DEFAULT_SATURATION, DEFAULT_RESOLUTION}),
	  att_backend_video_API(cv::CAP_ANY),
	  att_camera_statuse(CAMERA_CLOSE)
{
	att_camera_id = FindCameraIndexByModelName(Camera_Model_Name);
}

/**
 * @brief Constructor to initialize the camera manager with specified properties.
 *
 * Allows the user to specify custom values for FPS, brightness, contrast, saturation,
 * and resolution.
 */
CAMERA_MANAGER::CAMERA_MANAGER(uint8_t camera_index, double image_fps, double image_Brightness, double image_Contrast, double image_Saturation, image_resolution_t image_Frame_Resolution)
	: att_camera_id(camera_index),
	  att_image_Properties({image_fps, image_Brightness, image_Contrast, image_Saturation, image_Frame_Resolution}),
	  att_backend_video_API(cv::CAP_ANY),
	  att_camera_statuse(CAMERA_CLOSE)
{
}

CAMERA_MANAGER::CAMERA_MANAGER(const std::string Camera_Model_Name, double image_fps, double image_Brightness, double image_Contrast, double image_Saturation, image_resolution_t image_Frame_Resolution)
	: att_image_Properties({image_fps, image_Brightness, image_Contrast, image_Saturation, image_Frame_Resolution}),
	  att_backend_video_API(cv::CAP_ANY),
	  att_camera_statuse(CAMERA_CLOSE)
{
	att_camera_id = FindCameraIndexByModelName(Camera_Model_Name);
}

/**
 * @brief Captures a single frame from the camera.
 *
 * This method reads a frame from the video capture object and stores it in the internal
 * `att_capture_image` member variable.
 *
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
fun_status_t CAMERA_MANAGER::Capture_image()
{
	fun_status_t local_Fun_Statuse;
	if (Get_CameraStatuse() == CAMERA_OPEN)
	{
		// Check if the camera is open before attempting to capture
		if (this->att_video_capture.read(this->att_capture_image))
		{
			local_Fun_Statuse = FUN_OK;
			att_camera_statuse = CAMERA_OPEN;
		}
		else
		{
			local_Fun_Statuse = FUN_ERROR;
			att_camera_statuse = CAMERA_CLOSE;
			att_capture_image = cv::Mat();
		}
	}
	else
	{
		local_Fun_Statuse = FUN_ERROR;
		att_camera_statuse = CAMERA_CLOSE;
		att_capture_image = cv::Mat();
	}

	return local_Fun_Statuse;
}

/**
 * @brief Retrieves the last captured image.
 *
 * Copies the internally stored image (`att_capture_image`) into the provided reference.
 *
 * @param Captured_image Reference to store the captured image.
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
fun_status_t CAMERA_MANAGER::Get_Captured_image(cv::Mat &Captured_image)
{
	fun_status_t local_Fun_Statuse = FUN_ERROR;

	// Ensure the captured image is valid before copying
	if (!this->att_capture_image.empty())
	{
		Captured_image = this->att_capture_image.clone();
		local_Fun_Statuse = FUN_OK;
	}
	return local_Fun_Statuse;
}

/**
 * @brief Displays the last captured image.
 *
 * Opens a window and displays the captured image. Waits for user input before closing.
 *
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
fun_status_t CAMERA_MANAGER::Show_image()
{
	fun_status_t local_Fun_Statuse = FUN_ERROR;

	// Check if there is a valid image to display
	if (!this->att_capture_image.empty())
	{
		cv::imshow("Current_Image", this->att_capture_image);
		if (cv::waitKey(0) > 0)
		{ // Wait for user key press
			local_Fun_Statuse = FUN_OK;
		}
	}
	return local_Fun_Statuse;
}

/**
 * @brief Displays a continuous video stream from the camera.
 *
 * Captures and displays frames from the camera in real time. The stream continues until
 * the user presses 'q'.
 *
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
fun_status_t CAMERA_MANAGER::Show_video()
{
	fun_status_t local_Fun_Statuse = FUN_OK;

	// Continuously capture and display frames
	while (true)
	{
		if (Capture_image() == FUN_OK)
		{
			cv::imshow("Video", this->att_capture_image);
			if (cv::waitKey(1) == 'q')
			{ // Exit loop on 'q' key press
				break;
			}
		}
		else
		{
			local_Fun_Statuse = FUN_ERROR;
			break;
		}
	}
	return local_Fun_Statuse;
}

/**
 * @brief Starts the camera by initializing the video capture object.
 *
 * Only cameras accepted by the runtime policy (see CameraPolicy.hpp) are opened.
 * The indices returned by Find_AllowedCameraIndices follow the same DirectShow
 * enumeration order that OpenCV uses with the CAP_DSHOW backend, so a rejected
 * camera (built-in, virtual, USB capture card, ...) can never be opened.
 *
 * Configures the camera with the specified properties such as FPS, brightness, contrast,
 * and resolution.
 *
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
fun_status_t CAMERA_MANAGER::Start_Camera()
{
	fun_status_t local_Fun_Statuse = FUN_ERROR;
#ifdef DEBUG_MODE
	std::cout << "****************************" << std::endl;
	std::cout << "Available backends: " << std::endl;

	for (auto &i : cv::videoio_registry::getBackends())
	{
		std::cout << ">> " << "{" << i << "}" << cv::videoio_registry::getBackendName(i) << std::endl;
	}
	std::cout << "****************************" << std::endl;
#endif

#ifdef _WIN32
	att_backend_video_API = cv::CAP_DSHOW;
#endif
#ifdef __linux__
	att_backend_video_API = cv::CAP_V4L2;
#endif

	// Only cameras accepted by the current policy may be opened
	uint32_t total_device_count = 0;
	const std::vector<uint8_t> allowed_camera_indices = Find_AllowedCameraIndices(&total_device_count);
	att_camera_rejected_by_policy = allowed_camera_indices.empty() && total_device_count > 0;
	if (allowed_camera_indices.empty())
	{
#ifdef DEBUG_MODE
		std::cout << "No allowed camera found (" << total_device_count
				  << " camera device(s) present; see camera policy file)." << std::endl;
#endif
		// Make sure no previously opened camera stays held while no allowed device is present
		Stop_Camera();
		return FUN_ERROR;
	}

	// Resume the scan at the current index when it is allowed, otherwise start at the first one
	auto camera_it = std::find(allowed_camera_indices.begin(), allowed_camera_indices.end(), att_camera_id);
	if (camera_it == allowed_camera_indices.end())
	{
		camera_it = allowed_camera_indices.begin();
	}
	const uint8_t camera_index = *camera_it;

	// Attempt to open the camera
	if (this->att_video_capture.open(camera_index, att_backend_video_API))
	{
		this->att_camera_id = camera_index;
		att_camera_rejected_by_policy = false;

#ifdef DEBUG_MODE
		std::cout << "Found allowed camera at Index: " << static_cast<int>(att_camera_id) << std::endl;
#endif
		// ToDo: Make this In sperted  method
		//  Set camera properties
		if(att_image_Properties.Image_FPS !=0)
		{
			this->att_video_capture.set(cv::CAP_PROP_FPS, att_image_Properties.Image_FPS);
		}
		if(att_image_Properties.Image_Brightness !=0)
		{
			this->att_video_capture.set(cv::CAP_PROP_BRIGHTNESS, att_image_Properties.Image_Brightness);
		}
		if(att_image_Properties.Image_Contrast !=0)
		{
			this->att_video_capture.set(cv::CAP_PROP_CONTRAST, att_image_Properties.Image_Contrast);
		}
		if(att_image_Properties.Image_Saturation !=0)
		{
			this->att_video_capture.set(cv::CAP_PROP_SATURATION, att_image_Properties.Image_Saturation);
		}
		if(att_image_Properties.Image_Frame_Resolution !=NULL_RES)
		{
			this->att_video_capture.set(cv::CAP_PROP_FRAME_WIDTH, RESOLUTION_TABLE[att_image_Properties.Image_Frame_Resolution][WIDTH]);
			this->att_video_capture.set(cv::CAP_PROP_FRAME_HEIGHT, RESOLUTION_TABLE[att_image_Properties.Image_Frame_Resolution][HIGHT]);
		}
		local_Fun_Statuse = FUN_OK;
		att_camera_statuse = CAMERA_OPEN;
	}
	else
	{
#ifdef DEBUG_MODE
		std::cout << att_video_capture.get(cv::CAP_PROP_BACKEND) << std::endl;
		std::cout <<"Not Found Camera at Index: "<< static_cast<int>(camera_index) << std::endl;
#endif
		// Try the next allowed camera next time; after the last one start over, so a
		// camera that was unplugged or busy for a moment is found again
		++camera_it;
		if (camera_it == allowed_camera_indices.end())
		{
			camera_it = allowed_camera_indices.begin();
		}
		this->att_camera_id = *camera_it;
		att_camera_statuse = CAMERA_CLOSE;
		local_Fun_Statuse = FUN_ERROR;
	}
	return local_Fun_Statuse;
}

/**
 * @brief Stops the camera by releasing the video capture object.
 *
 * Ensures that the camera is properly closed and its resources are released.
 *
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
fun_status_t CAMERA_MANAGER::Stop_Camera()
{
	fun_status_t local_Fun_Statuse = FUN_OK;

	// Release the camera if it is open. Ask the capture, not att_camera_statuse: a failed
	// read sets the status to CAMERA_CLOSE without releasing, which would keep the camera held.
	if (this->att_video_capture.isOpened())
	{
		this->att_video_capture.release();
	}
	att_camera_statuse = CAMERA_CLOSE;

	return local_Fun_Statuse;
}

/**
 * @brief Encodes the last captured image into a Base64 string.
 *
 * Converts the image data into a Base64-encoded JPEG format for transmission or storage.
 *
 * @param encoding_image Reference to store the Base64-encoded string.
 * @return Status of the function execution (`FUN_OK` or `FUN_ERROR`).
 */
// Function to encode binary data to Base64
std::string base64_encode(const std::vector<uint8_t> &binary_data)
{
	std::string encoded;
	int val = 0, valb = -6;

	for (uint8_t c : binary_data)
	{
		val = (val << 8) + c;
		valb += 8;
		while (valb >= 0)
		{
			encoded.push_back(base64_chars[(val >> valb) & 0x3F]);
			valb -= 6;
		}
	}
	if (valb > -6)
		encoded.push_back(base64_chars[((val << 8) >> (valb + 8)) & 0x3F]);
	while (encoded.size() % 4)
	{
		encoded.push_back('='); // Ensure correct padding
	}
	return encoded;
}

// Function to encode an OpenCV image to Base64
fun_status_t CAMERA_MANAGER::Get_ImageBase64Encoding(std::string &encoding_image)
{
	fun_status_t local_Fun_Statuse = FUN_OK;
	std::vector<uint8_t> binary_image;
	if (!att_capture_image.empty())
	{
		// Compress the image to JPEG format
		if (!cv::imencode(".jpg", att_capture_image.clone(), binary_image, std::vector<int>{cv::IMWRITE_JPEG_QUALITY, JPEG_QUALITY}))
		{
#ifdef DEBUG_MODE
			std::cerr << "Failed to encode image!" << std::endl;
#endif
			return FUN_ERROR;
		}
		// Check if the last two bytes are correct (JPEG End Marker)
		if (binary_image.size() >= 2)
		{
#ifdef DEBUG_MODE
			std::cerr << "Last two bytes before Base64 encoding:" << binary_image[binary_image.size() - 2] << " " << binary_image[binary_image.size() - 1] << std::endl;
#endif
		}
		// Convert to Base64 using the fixed function
		encoding_image = base64_encode(binary_image);
	}
	else
	{
		local_Fun_Statuse = FUN_ERROR;
	}
	return local_Fun_Statuse;
}

std::string CAMERA_MANAGER::DevicePathToString(const std::wstring &wide_path)
{
#ifdef _WIN32
	if (wide_path.empty())
	{
		return std::string();
	}
	const int utf8_length = WideCharToMultiByte(CP_UTF8, 0, wide_path.c_str(),
												static_cast<int>(wide_path.size()),
												nullptr, 0, nullptr, nullptr);
	if (utf8_length <= 0)
	{
		return std::string();
	}
	std::string utf8_path(static_cast<size_t>(utf8_length), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide_path.c_str(), static_cast<int>(wide_path.size()),
						&utf8_path[0], utf8_length, nullptr, nullptr);
	return utf8_path;
#else
	return std::string(wide_path.begin(), wide_path.end());
#endif
}

/**
 * @brief Lists the OpenCV device indices accepted by the current camera policy.
 *
 * On Windows the DirectShow video input category is enumerated, because OpenCV's
 * CAP_DSHOW backend opens cameras by their raw position in that same enumeration
 * (`videoInput::getDevice` counts every moniker). Each moniker's DevicePath is
 * checked against the current policy snapshot.
 */
std::vector<uint8_t> CAMERA_MANAGER::Find_AllowedCameraIndices(uint32_t *total_device_count)
{
	std::vector<uint8_t> allowed_camera_indices;
	if (total_device_count != nullptr)
	{
		*total_device_count = 0;
	}
	uint32_t device_count = 0;
	const CAMERA_POLICY_SNAPSHOT policy = CAMERA_POLICY::Instance().Snapshot();
#ifdef _WIN32
	// VideoInput commonly initializes COM itself; own the initialization here so the
	// enumeration also works on threads where OpenCV has not run yet.
	const HRESULT com_result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool com_initialized = SUCCEEDED(com_result);

	ICreateDevEnum *device_enumerator = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
								  IID_PPV_ARGS(&device_enumerator));
	if (SUCCEEDED(hr) && device_enumerator != nullptr)
	{
		IEnumMoniker *moniker_enumerator = nullptr;
		// S_FALSE means the category exists but has no devices; there is nothing to walk
		if (device_enumerator->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &moniker_enumerator, 0) == S_OK &&
			moniker_enumerator != nullptr)
		{
			IMoniker *moniker = nullptr;
			uint8_t camera_index = 0;
			while (moniker_enumerator->Next(1, &moniker, nullptr) == S_OK)
			{
				std::string device_path;
				IPropertyBag *properties = nullptr;
				if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_IPropertyBag,
													 reinterpret_cast<void **>(&properties))) &&
					properties != nullptr)
				{
					VARIANT value;
					VariantInit(&value);
					if (SUCCEEDED(properties->Read(L"DevicePath", &value, nullptr)) &&
						value.vt == VT_BSTR && value.bstrVal != nullptr)
					{
						device_path = DevicePathToString(value.bstrVal);
					}
					VariantClear(&value);
					properties->Release();
				}
				moniker->Release();

				if (CAMERA_POLICY::IsDevicePathAllowed(device_path, policy))
				{
					allowed_camera_indices.push_back(camera_index);
				}
				// OpenCV counts every moniker, whether a property could be read or not
				++camera_index;
				++device_count;
			}
			moniker_enumerator->Release();
		}
		device_enumerator->Release();
	}

	if (com_initialized)
	{
		CoUninitialize();
	}
#elif __linux__
	// Linux: OpenCV's V4L2 index is the /dev/videoN number. With allow_any every node is
	// a candidate; otherwise udev's USB IDs must match one of the policy entries.
	for (uint8_t i = 0; i < Max_Camera_indexs; ++i)
	{
		if (policy.allow_any)
		{
			allowed_camera_indices.push_back(i);
			++device_count;
			continue;
		}
		const std::string video_device = "/dev/video" + std::to_string(i);
		const std::string command = "udevadm info --query=property --name=" + video_device;
		FILE *pipe = popen(command.c_str(), "r");
		if (!pipe)
		{
			break;
		}
		std::string info;
		char buffer[256];
		while (fgets(buffer, sizeof(buffer), pipe) != nullptr)
		{
			info += buffer;
		}
		const int status = pclose(pipe);
		if (status != 0)
		{
			continue;
		}
		++device_count;
		for (const ALLOWED_CAMERA &camera : policy.allowed)
		{
			char vendor[32] = {0};
			char product[32] = {0};
			std::snprintf(vendor, sizeof(vendor), "ID_VENDOR_ID=%04x", camera.vendor_id);
			std::snprintf(product, sizeof(product), "ID_MODEL_ID=%04x", camera.product_id);
			if (info.find(vendor) != std::string::npos &&
				info.find(product) != std::string::npos)
			{
				allowed_camera_indices.push_back(i);
				break;
			}
		}
	}
#endif
	if (total_device_count != nullptr)
	{
		*total_device_count = device_count;
	}
	return allowed_camera_indices;
}

int32_t CAMERA_MANAGER::FindCameraIndexByModelName(const std::string &targetModel)
{
#ifdef _WIN32
	// Initialize Media Foundation
	HRESULT hr = MFStartup(MF_VERSION);
	int32_t cameraIndex = -1;
	if (FAILED(hr))
	{
#ifdef DEBUG_MODE
		std::cerr << "Failed to initialize Media Foundation!" << std::endl;
#endif
		return cameraIndex;
	}

	IMFAttributes *attributes = nullptr;
	IMFActivate **devices = nullptr;
	UINT32 deviceCount = 0;

	// Create an attribute store for enumeration
	hr = MFCreateAttributes(&attributes, 1);
	if (FAILED(hr))
	{
#ifdef DEBUG_MODE
		std::cerr << "Failed to create Media Foundation attributes!" << std::endl;
#endif
		return cameraIndex;
	}

	// Specify that we want to enumerate video capture devices
	hr = attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
	if (FAILED(hr))
	{
#ifdef DEBUG_MODE
		std::cerr << "Failed to set GUID for enumeration!" << std::endl;
#endif
		attributes->Release();
		return cameraIndex;
	}

	// Enumerate devices
	hr = MFEnumDeviceSources(attributes, &devices, &deviceCount);
	if (FAILED(hr))
	{
#ifdef DEBUG_MODE
		std::cerr << "Failed to enumerate devices!" << std::endl;
#endif
		attributes->Release();
		return cameraIndex;
	}
	// Search for the target camera by model name
	for (UINT32 i = 0; i < deviceCount; ++i)
	{
		WCHAR *name = nullptr;
		UINT32 nameLength = 0;

		hr = devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, &nameLength);
		if (SUCCEEDED(hr))
		{
			const std::string deviceName = DevicePathToString(name);
			if (deviceName.find(targetModel) != std::string::npos)
			{
				cameraIndex = i;
			}
			CoTaskMemFree(name);
		}
		devices[i]->Release();
		if (cameraIndex != -1)
			break; // Stop searching once found
	}

	attributes->Release();
	if (devices)
		CoTaskMemFree(devices);
	MFShutdown();
	return cameraIndex; // Camera not found
#elif __linux__
	std::string command_result = "";
	std::string videoDevice = "";
	std::string command = "";
	FILE *pipe = nullptr;
	char buffer[128];
	int32_t status = 0;
	for (int32_t i = 0; i < 5; ++i)
	{ // Adjust range if needed
		status = 0;
		memset(buffer, 0, sizeof(buffer));
		command_result = "";
		videoDevice = "/dev/video" + std::to_string(i);
		command = "udevadm info --query=all --name=" + videoDevice + " | grep ID_MODEL=";
		// Open a pipe to read the command's output
		pipe = popen(command.c_str(), "r");
		if (!pipe)
		{
			std::cerr << "Failed to open pipe." << std::endl;
			return -1;
		}
		// Read the output line by line
		while (fgets(buffer, sizeof(buffer), pipe) != nullptr)
		{
			command_result += buffer; // Print the command's output
		}
		status = pclose(pipe);
		if (status != 0)
		{
			break;
		}
		// Check if the output contains the target model
		if (command_result.find(targetModel) != std::string::npos)
		{
			return i; // Found the camera
		}
	}
	return -1; // Camera not found
#else
#error "Unsupported platform"
#endif
}

camera_status_t CAMERA_MANAGER::Get_CameraStatuse()
{
	if (att_video_capture.isOpened())
	{
		att_camera_statuse = CAMERA_OPEN;
	}
	else
	{
		att_camera_statuse = CAMERA_CLOSE;
		att_capture_image.release();
	}
	return att_camera_statuse;
}

void CAMERA_MANAGER::Set_Image(cv::Mat &image)
{
	if (!image.empty())
	{
		att_capture_image = image.clone();
	}
}
