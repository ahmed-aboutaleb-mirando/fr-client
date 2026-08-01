#ifndef STRING_SEND_MESSAGE_STRATEGY_HPP
#define STRING_SEND_MESSAGE_STRATEGY_HPP

#include "GenericSendMessageStrategy.hpp"

/**
 * @brief A strategy for handling string messages.
 * 
 * This class implements the `GenericSendMessageStrategy` specifically for `std::string`.
 * It simply returns the string as-is, making it suitable for scenarios where the message
 * is already in string format and does not require conversion.
 */
class StringSendMessageStrategy : public GenericSendMessageStrategy<std::string>
{
    /**
     * @brief Converts a string to a string (no conversion).
     * 
     * This method overrides the pure virtual method in the base class to provide
     * a specific implementation for handling string messages.
     * 
     * @param message The string message to be returned as-is.
     * @return The original string message.
     */
    std::string specific_convert_to_StringMessage(const std::string &message) override
    {
        // Return the message as is
        return message;
    }
};

#endif // STRING_SEND_MESSAGE_STRATEGY_HPP
