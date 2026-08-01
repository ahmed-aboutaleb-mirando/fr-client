#ifndef GENERIC_SEND_MESSAGE_STRATEGY_HPP
#define GENERIC_SEND_MESSAGE_STRATEGY_HPP

#include "Datatypes.hpp"
#include "ISendMessageStrategy.hpp"

/**
 * @brief Template class to implement a generic strategy for converting messages to a string format.
 * 
 * This class provides a general implementation of the `ISendMessageStrategy` interface. 
 * It allows any type `T` to be converted into a string format using a specific method, 
 * which must be defined in derived classes.
 * 
 * @tparam T The type of the message to be converted.
 */
template <typename T>
class GenericSendMessageStrategy : public ISendMessageStrategy
{
public:
    /**
     * @brief Converts the given message into a string format.
     * 
     * This method attempts to cast the provided message pointer to the expected type `T` 
     * and then delegates the conversion to the `specific_convert_to_StringMessage` method.
     * 
     * @param message Pointer to the message to be converted.
     * @return A string representation of the message.
     */
    std::string convert_to_StringMessage(const void *message) override
    {
        std::string sending_string = "";
        
        // Check if the message is null
        if (message == nullptr)
        {
            std::cerr << "Error: message is null!" << std::endl;
            return "";
        }
        
        // Cast the message to the correct type
        const T *typed_message = static_cast<const T *>(message);
        
        // Ensure the type cast was successful
        if (typed_message == nullptr)
        {
            std::cerr << "Error: Invalid type cast!" << std::endl;
            return "";
        }

        // Delegate the conversion to the specific implementation
        return specific_convert_to_StringMessage(*typed_message);
    }

private:
    /**
     * @brief Converts the specific type of message to a string format.
     * 
     * This is a pure virtual function that must be implemented by derived classes 
     * to define how a particular type `T` should be converted into a string.
     * 
     * @param message The message of type `T` to be converted.
     * @return A string representation of the message.
     */
    virtual std::string specific_convert_to_StringMessage(const T &message) = 0;
};

#endif // GENERIC_SEND_MESSAGE_STRATEGY_HPP
