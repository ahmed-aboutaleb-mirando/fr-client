/**
 * @file Logger.hpp
 * @brief Simple debug logging utility for the Face Recognition system
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 * 
 * This file provides a lightweight logging mechanism that can be enabled or disabled
 * at compile time using the DEBUG_MODE preprocessor definition. When enabled,
 * debug messages are printed to standard output.
 */

#ifndef LOGGER_HPP
#define LOGGER_HPP

#include <iostream>

/**
 * @brief Checks if debug logging is enabled
 * @return true if DEBUG_MODE is defined at compile time, false otherwise
 * @details This function allows runtime checking of debug status based on compile-time flags
 */
inline bool isDebugEnabled() {
#ifdef DEBUG_MODE
    return true;
#else
    return false;
#endif
}

/**
 * @brief Debug logging macro
 * @param msg The message to log (can be any type that supports stream output)
 * @details This macro conditionally outputs debug messages to std::cout when debug mode is enabled.
 * Messages are automatically followed by a newline character.
 * 
 * Usage example:
 * @code
 * DEBUG_LOG("Connection established successfully");
 * DEBUG_LOG("Processing frame " << frameNumber);
 * @endcode
 */
#define DEBUG_LOG(msg) \
    do { if (isDebugEnabled()) std::cout << msg << std::endl; } while (0)

#endif // LOGGER_HPP