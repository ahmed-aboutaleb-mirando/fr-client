#ifndef ISEND_MESSAGE_STRATEGY_HPP
#define ISEND_MESSAGE_STRATEGY_HPP

#include "Datatypes.hpp"
/**
 * @brief Interface for message send strategies.
 * 
 * This interface defines the common behavior for strategies that convert messages 
 * into a string format for transmission or further processing.
 * Classes implementing this interface will provide the specific implementation 
 * for converting different types of messages into strings.
 */
class ISendMessageStrategy
{
public:
    /**
     * @brief Converts the given message into a string format.
     * 
     * This method is intended to be overridden in derived classes to define how
     * the message should be converted to a string.
     * 
     * @param message A pointer to the message to be converted.
     * @return A string representation of the message.
     */
    virtual std::string convert_to_StringMessage(const void* message) = 0;

    /**
     * @brief Virtual destructor for safe polymorphic deletion.
     * 
     * The destructor is virtual to ensure that derived classes can properly 
     * clean up any resources when they are destroyed through a pointer to 
     * the base class `ISendMessageStrategy`.
     */
    virtual ~ISendMessageStrategy() = default;
};

#endif // ISEND_MESSAGE_STRATEGY_HPP
