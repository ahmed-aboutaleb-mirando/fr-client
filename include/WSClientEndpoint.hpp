#ifndef WSCLIENTENDPOINT_HPP
#define WSCLIENTENDPOINT_HPP

#include "Datatypes.hpp"
#include <websocketpp/config/asio_no_tls_client.hpp>
#include <websocketpp/client.hpp>
#include <mutex>
#include <chrono>
#include <condition_variable>
#include "ISendMessageStrategy.hpp"

// Alias for the WebSocket++ client with ASIO non-TLS configuration
typedef websocketpp::client<websocketpp::config::asio_client> client;

/**
 * @class WSClientEndpoint
 * @brief A WebSocket client endpoint for managing WebSocket connections,
 *        sending messages, and handling received messages.
 */
class WSClientEndpoint
{
private:
    client att_client_endpoint; ///< WebSocket++ client instance
    websocketpp::lib::shared_ptr<websocketpp::lib::thread> att_client_thread; ///< Thread managing the WebSocket connection
    std::atomic<connection_status_t> att_connection_statuse; ///< Current connection status (written by the ASIO thread, read by the state machine)
    std::string att_server_url; ///< Server URL for the WebSocket connection
    std::string att_received_message;
    std::atomic<receive_status_t> att_received_flag;
    client::connection_ptr att_connection; ///< Connection pointer for the WebSocket
    websocketpp::connection_hdl att_connection_hdl; ///< Connection handle for WebSocket operations
    std::mutex att_connection_mutex; ///< Guards att_connection_hdl between Connect_Server and the ASIO thread's handlers
    ISendMessageStrategy *att_SendMessageStrategy; ///< Strategy for sending messages in a specific format
    std::function<void(std::string)> att_receive_message_handler; ///< Callback for handling received messages
    std::chrono::steady_clock::time_point att_last_ping; ///< When send() last pinged the server (state-machine thread only)
    std::mutex att_close_mutex;              ///< Guards att_close_done
    std::condition_variable att_close_cv;    ///< Signalled when the current connection's on_close/on_fail runs
    bool att_close_done = false;             ///< The current connection has finished closing
private:
    /// How often send() pings the server, and how long a pong may take before the connection counts as dead.
    /// The interval must be longer than the timeout: websocketpp cancels the pending pong timer on every ping.
    static constexpr long PING_INTERVAL_MS = 15000;
    static constexpr long PONG_TIMEOUT_MS = 10000;

    /**
     * @brief Internal method to send a message through the WebSocket.
     * @param message The message to send as a string.
     */
    void send(std::string message);

protected:
    /**
     * @brief Handler for the `on_open` event when a connection is successfully opened.
     * @param ws_client Pointer to the WebSocket client instance.
     * @param ws_hdl Connection handle for the WebSocket connection.
     */
    virtual void on_open(client *ws_client, websocketpp::connection_hdl ws_hdl);

    /**
     * @brief Handler for the `on_close` event when a connection is closed.
     * @param ws_client Pointer to the WebSocket client instance.
     * @param ws_hdl Connection handle for the WebSocket connection.
     */
    virtual void on_close(client *ws_client, websocketpp::connection_hdl ws_hdl);

    /**
     * @brief Handler for the `on_fail` event when a connection fails.
     * @param ws_client Pointer to the WebSocket client instance.
     * @param ws_hdl Connection handle for the WebSocket connection.
     */
    virtual void on_fail(client *ws_client, websocketpp::connection_hdl ws_hdl);

    /**
     * @brief Handler for a ping the server did not answer in PONG_TIMEOUT_MS.
     * A stalled link is never reported as closed by TCP; this marks it failed so the
     * state machine reconnects instead of queuing frames in memory forever.
     */
    virtual void on_pong_timeout(websocketpp::connection_hdl ws_hdl, std::string payload);

    /**
     * @brief Whether ws_hdl is the connection made by the latest Connect_Server.
     * Events of a connection that was replaced arrive late and must not change the status.
     */
    bool IsCurrentConnection(websocketpp::connection_hdl ws_hdl);

    /**
     * @brief Handler for receiving a message from the WebSocket.
     * @param ws_hdl Connection handle for the WebSocket connection.
     * @param messagePtr Pointer to the received message.
     */
    virtual void on_receive_message(websocketpp::connection_hdl ws_hdl, client::message_ptr messagePtr);

public:
    /**
     * @brief Default constructor.
     */
    WSClientEndpoint() = default;

    /**
     * @brief Constructor to initialize with a server URL.
     * @param url The server URL to connect to.
     */
    WSClientEndpoint(std::string url);

    /**
     * @brief Constructor to initialize with a server URL and a message send strategy.
     * @param url The server URL to connect to.
     * @param SendMessageStrategy The message send strategy to use.
     */
    WSClientEndpoint(std::string url, ISendMessageStrategy *SendMessageStrategy);

    /**
     * @brief Constructor to initialize with a server URL, a message send strategy, and a message receive handler.
     * @param url The server URL to connect to.
     * @param SendMessageStrategy The message send strategy to use.
     * @param ReceivemessageHandler Callback for handling received messages.
     */
    WSClientEndpoint(std::string url, ISendMessageStrategy *SendMessageStrategy, std::function<void(std::string)> ReceivemessageHandler);

    /**
     * @brief Destructor to clean up resources.
     */
    ~WSClientEndpoint();

    /**
     * @brief Initiates the connection to the WebSocket server.
     */
    void Connect_Server();



    void Disconnect_Server(uint16_t code=1000, const std::string &reason="Client ShutDown");

    /**
     * @brief Closes the connection with this code and reason, and waits until the server
     * has answered the close (at most max_wait).
     *
     * Use it before the process or session may end at once (sign out, lock): without the
     * wait the close frame may never be written, and the server logs code 1006 with no reason.
     * On the WebSocket thread it cannot wait (that thread writes the frame) and only closes.
     * @return true if the close handshake finished within max_wait.
     */
    bool Disconnect_Server_And_Wait(uint16_t code, const std::string &reason, std::chrono::milliseconds max_wait);
    /**
     * @brief Sets the message send strategy.
     * @param SendMessageStrategy The message send strategy to use.
     */
    void set_sendMessageStrategy(ISendMessageStrategy *SendMessageStrategy);

    /**
     * @brief Sets the message receive handler callback.
     * @param receive_message_handler The callback for handling received messages.
     */
    void set_receiveMessageHandler(std::function<void(std::string)> ReceivemessageHandler);

    /**
     * @brief Gets the current connection status as a string.
     * @return The connection status.
     */
    connection_status_t Get_ConnectionStatuse();


    void get_syncReceiveMessage(std::string& receive_message);

    /**
     * @brief Sends a message of a generic type using the configured message strategy.
     * @tparam T The type of the message to send.
     * @param message The message to send.
     */
    template <typename message_type>
    void send_message(message_type message)
    {
        if (att_SendMessageStrategy != nullptr)
        {
            // Convert the message to a string using the configured strategy
            std::string message_str = att_SendMessageStrategy->convert_to_StringMessage(&message);
            send(message_str);
        }
    }
};

#endif // WSCLIENTENDPOINT_HPP
