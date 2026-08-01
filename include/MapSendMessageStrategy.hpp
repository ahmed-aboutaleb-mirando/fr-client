#ifndef MAP_SEND_MESSAGE_STRATEGY_HPP
#define MAP_SEND_MESSAGE_STRATEGY_HPP


#include "GenericSendMessageStrategy.hpp"

/**
 * @brief A strategy for converting a map into a string.
 * 
 * This class implements the `GenericSendMessageStrategy` for `std::map` types.
 * It converts a `std::map` object into a JSON string representation, using the 
 * `nlohmann::json` library to handle the conversion.
 * 
 * @tparam map_type The type of the keys and values in the map.
 */
template <typename map_type>
class MapSendMessageStrategy : public GenericSendMessageStrategy<std::map<map_type, map_type>>
{
    /**
     * @brief Converts a map to a JSON string.
     * 
     * This method overrides the pure virtual method in the base class to provide
     * a specific implementation for converting a `std::map` into a JSON string.
     * 
     * @param message The map to be converted into a string.
     * @return A string containing the JSON representation of the map.
     */
    std::string specific_convert_to_StringMessage(const std::map<map_type, map_type>& message) override
    {
        // Create a JSON object from the map
        nlohmann::json map2json = message;

        // Return the stringified JSON
        return map2json.dump();
    }
};

#endif // MAP_SEND_MESSAGE_STRATEGY_HPP
