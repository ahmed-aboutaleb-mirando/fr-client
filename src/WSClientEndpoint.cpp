/**
 * @file WSClientEndpoint.cpp
 * @brief Implementation of the WSClientEndpoint class for WebSocket client operations
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 * 
 * This file contains the implementation of the WSClientEndpoint class that manages
 * WebSocket connections, message sending/receiving, and connection event handling.
 * It provides a robust WebSocket client interface using the WebSocket++ library
 * with support for different message strategies and asynchronous operations.
 */

#include <thread>
#include <chrono>
#ifdef DEBUG_MODE
#include <iostream>
#endif
#include "WSClientEndpoint.hpp"

#define SLEEP_INTERVAL 2

/**
 * @brief Constructs a WebSocket client endpoint with a specified server URL.
 * @param url The server URL to connect to.
 *
 * Initializes the WebSocket client, disables logging, and starts a perpetual thread for handling events.
 */
WSClientEndpoint::WSClientEndpoint(std::string url)
    : att_connection_statuse(NOT_CONNECTED),
      att_server_url(url),
      att_received_message(""),
      att_received_flag(MESSAGE_NOT_RECEIVE),
      att_connection(nullptr),
      att_SendMessageStrategy(nullptr),
      att_receive_message_handler(nullptr)
{
    // Disable all access logs for a cleaner output
    att_client_endpoint.clear_access_channels(websocketpp::log::alevel::all);
    // Disable all error logs
    att_client_endpoint.clear_error_channels(websocketpp::log::elevel::all);
    // Initialize the ASIO transport for the WebSocket client
    att_client_endpoint.init_asio();
    // Enable perpetual mode to keep the event loop running
    att_client_endpoint.start_perpetual();
    // Start a separate thread for the WebSocket event loop
    att_client_thread.reset(new websocketpp::lib::thread(&client::run, &att_client_endpoint));
}

/**
 * @brief Constructs a WebSocket client endpoint with a server URL and a message strategy.
 * @param url The server URL to connect to.
 * @param SendMessageStrategy Pointer to the strategy for sending messages.
 *
 * This constructor allows messages to be sent in a specific format using the provided strategy.
 */
WSClientEndpoint::WSClientEndpoint(std::string url, ISendMessageStrategy *SendMessageStrategy)
    : att_connection_statuse(NOT_CONNECTED),
      att_server_url(url),
      att_received_message(""),
      att_received_flag(MESSAGE_NOT_RECEIVE),
      att_connection(nullptr),
      att_SendMessageStrategy(SendMessageStrategy),
      att_receive_message_handler(nullptr)
{
    // Same initialization process as the default constructor
    att_client_endpoint.clear_access_channels(websocketpp::log::alevel::all);
    att_client_endpoint.clear_error_channels(websocketpp::log::elevel::all);
    att_client_endpoint.init_asio();
    att_client_endpoint.start_perpetual();
    att_client_thread.reset(new websocketpp::lib::thread(&client::run, &att_client_endpoint));
}

/**
 * @brief Constructs a WebSocket client endpoint with a server URL, a message strategy, and a message handler.
 * @param url The server URL to connect to.
 * @param SendMessageStrategy Pointer to the strategy for sending messages.
 * @param ReceivemessageHandler Callback for handling incoming messages.
 */
WSClientEndpoint::WSClientEndpoint(std::string url, ISendMessageStrategy *SendMessageStrategy, std::function<void(std::string)> ReceivemessageHandler)
    : att_connection_statuse(NOT_CONNECTED),
      att_server_url(url),
      att_received_message(""),
      att_received_flag(MESSAGE_NOT_RECEIVE),
      att_connection(nullptr),
      att_SendMessageStrategy(SendMessageStrategy),
      att_receive_message_handler(ReceivemessageHandler)
{
    // Same initialization process as the default constructor
    att_client_endpoint.clear_access_channels(websocketpp::log::alevel::all);
    att_client_endpoint.clear_error_channels(websocketpp::log::elevel::all);
    att_client_endpoint.init_asio();
    att_client_endpoint.start_perpetual();
    att_client_thread.reset(new websocketpp::lib::thread(&client::run, &att_client_endpoint));
}

/**
 * @brief Destructor to clean up resources.
 *
 * Joins the client thread to ensure proper termination of the WebSocket client.
 */
WSClientEndpoint::~WSClientEndpoint()
{
    // Stop the perpetual event loop
    att_client_endpoint.stop_perpetual();
    // Wait for the WebSocket event loop thread to finish
    att_client_thread->join();
}

/*----------------------------------------------------------------------------------------------*/

/**
 * @brief Called when the WebSocket connection is successfully opened.
 * @param ws_client Pointer to the WebSocket client instance.
 * @param ws_hdl Connection handle for the WebSocket connection.
 */
void WSClientEndpoint::on_open(client *ws_client, websocketpp::connection_hdl ws_hdl)
{
    if (!IsCurrentConnection(ws_hdl))
    {
        // A replaced connection opened late: close it instead of leaving it open on its own
        websocketpp::lib::error_code err_code;
        att_client_endpoint.close(ws_hdl, websocketpp::close::status::normal, "Superseded", err_code);
        return;
    }
    // Update connection status to "open"
    att_connection_statuse = CONNECTION_OPEN;
#ifdef DEBUG_MODE
    // Print a message indicating the connection is open
    std::cout << "connection is open" << std::endl;
#endif
}

/**
 * @brief Called when the WebSocket connection is closed.
 * @param ws_client Pointer to the WebSocket client instance.
 * @param ws_hdl Connection handle for the WebSocket connection.
 *
 * Close the connection and updates the connection status.
 */
void WSClientEndpoint::on_close(client *ws_client, websocketpp::connection_hdl ws_hdl)
{
    // A replaced connection closing late must not close or mark the current one
    if (!IsCurrentConnection(ws_hdl))
        return;
    {
        // Wake Disconnect_Server_And_Wait: the close handshake is over
        std::lock_guard<std::mutex> lock(att_close_mutex);
        att_close_done = true;
    }
    att_close_cv.notify_all();
    // Create an error code object for capturing potential errors
    websocketpp::lib::error_code err_code;
    // Close the connection gracefully
    att_client_endpoint.close(ws_hdl, websocketpp::close::status::normal, "Closing connection", err_code);
#ifdef DEBUG_MODE
    // Update connection status to "close"
    std::cout << "connection is close" << std::endl;
#endif
    att_connection_statuse = CONNECTION_CLOSE;
}

/**
 * @brief Called when the WebSocket connection fails.
 * @param ws_client Pointer to the WebSocket client instance.
 * @param ws_hdl Connection handle for the WebSocket connection.
 */
void WSClientEndpoint::on_fail(client *ws_client, websocketpp::connection_hdl ws_hdl)
{
    if (!IsCurrentConnection(ws_hdl))
        return; // a replaced connection: not the current status
    {
        std::lock_guard<std::mutex> lock(att_close_mutex);
        att_close_done = true;
    }
    att_close_cv.notify_all();
    // Update connection status to "fail"
    att_connection_statuse = CONNECTION_FAIL;
#ifdef DEBUG_MODE
    // Print a message indicating the connection failed
    std::cout << "connection is fail" << std::endl;
#endif
}

void WSClientEndpoint::on_pong_timeout(websocketpp::connection_hdl ws_hdl, std::string payload)
{
    if (!IsCurrentConnection(ws_hdl))
        return;
#ifdef DEBUG_MODE
    std::cout << "pong timeout: connection is dead" << std::endl;
#endif
    // Drop the dead connection (and its queued frames) and let the state machine reconnect
    websocketpp::lib::error_code err_code;
    att_client_endpoint.close(ws_hdl, websocketpp::close::status::going_away, "Pong timeout", err_code);
    att_connection_statuse = CONNECTION_FAIL;
}

bool WSClientEndpoint::IsCurrentConnection(websocketpp::connection_hdl ws_hdl)
{
    std::lock_guard<std::mutex> lock(att_connection_mutex);
    // connection_hdl is a weak_ptr: two handles are the same connection when neither owner orders before the other
    return !ws_hdl.owner_before(att_connection_hdl) && !att_connection_hdl.owner_before(ws_hdl);
}

/**
 * @brief Handles incoming messages from the WebSocket server.
 * @param ws_hdl Connection handle for the WebSocket connection.
 * @param messagePtr Pointer to the received message.
 *
 * Invokes the user-defined message handler callback if provided.
 */
void WSClientEndpoint::on_receive_message(websocketpp::connection_hdl ws_hdl, client::message_ptr messagePtr)
{
    // Extract the payload from the received message
    std::string receive_message = messagePtr->get_payload();
    // If a message handler is defined, pass the received message to it
    if (att_receive_message_handler != nullptr)
    {
        att_receive_message_handler(receive_message);
    }
    else
    {
        att_received_message = receive_message;
        att_received_flag = MESSAGE_RECEIVE;
    }
}

/*----------------------------------------------------------------------------------------------*/

/**
 * @brief Connects to the WebSocket server using the specified URL.
 *
 * Sets up handlers for connection events and initiates the connection process.
 */
void WSClientEndpoint::Connect_Server()
{
    if (Get_ConnectionStatuse() != CONNECTION_OPEN)
    {
        // Create an error code object for capturing potential errors
        websocketpp::lib::error_code err_code;

        // Get a connection instance for the given URL
        att_connection = att_client_endpoint.get_connection(att_server_url, err_code);

        if (!err_code && att_connection)
        {
            {
                std::lock_guard<std::mutex> lock(att_connection_mutex);
                // Store the connection handle for future operations
                att_connection_hdl = att_connection->get_handle();
                // New attempt: a CLOSE/FAIL left by the previous connection (e.g. Disconnect_Server
                // on a session lock) must not make SERVER_CONNECTING treat this one as failed.
                att_connection_statuse = NOT_CONNECTED;
            }
            // Bind the open event handler
            att_connection->set_open_handler(websocketpp::lib::bind(&WSClientEndpoint::on_open, this, &att_client_endpoint, websocketpp::lib::placeholders::_1));
            // Bind the close event handler
            att_connection->set_close_handler(websocketpp::lib::bind(&WSClientEndpoint::on_close, this, &att_client_endpoint, websocketpp::lib::placeholders::_1));
            // Bind the fail event handler
            att_connection->set_fail_handler(websocketpp::lib::bind(&WSClientEndpoint::on_fail, this, &att_client_endpoint, websocketpp::lib::placeholders::_1));
            // Bind the message handler
            att_connection->set_message_handler(websocketpp::lib::bind(&WSClientEndpoint::on_receive_message, this, websocketpp::lib::placeholders::_1, websocketpp::lib::placeholders::_2));
            // Detect a stalled link: send() pings, and an unanswered ping marks the connection failed
            att_connection->set_pong_timeout(PONG_TIMEOUT_MS);
            att_connection->set_pong_timeout_handler(websocketpp::lib::bind(&WSClientEndpoint::on_pong_timeout, this, websocketpp::lib::placeholders::_1, websocketpp::lib::placeholders::_2));
            att_last_ping = std::chrono::steady_clock::now();
            // Establish the connection
            att_client_endpoint.connect(att_connection);
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }
}

void WSClientEndpoint::Disconnect_Server(uint16_t code, const std::string &reason)
{
    // Create an error code object for capturing potential errors
    websocketpp::lib::error_code err_code;
    att_client_endpoint.close(att_connection_hdl, code, reason, err_code);
    // Whether close() succeeded or the connection was already gone, it is closed now.
    att_connection_statuse = CONNECTION_CLOSE;
}

bool WSClientEndpoint::Disconnect_Server_And_Wait(uint16_t code, const std::string &reason, std::chrono::milliseconds max_wait)
{
    // Nothing open to close, or called from the WebSocket thread, which has to write the
    // close frame itself and so cannot wait for it
    const bool on_ws_thread = att_client_thread && att_client_thread->get_id() == std::this_thread::get_id();
    if (att_connection_statuse != CONNECTION_OPEN || on_ws_thread)
    {
        Disconnect_Server(code, reason);
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(att_close_mutex);
        att_close_done = false;
    }
    Disconnect_Server(code, reason);
    // on_close runs once the server has answered our close frame, so it has the reason
    std::unique_lock<std::mutex> lock(att_close_mutex);
    return att_close_cv.wait_for(lock, max_wait, [this]
                                 { return att_close_done; });
}

/**
 * @brief Sets the message sending strategy for the WebSocket client.
 * @param SendMessageStrategy Pointer to the strategy to be used for sending messages.
 */
void WSClientEndpoint::set_sendMessageStrategy(ISendMessageStrategy *SendMessageStrategy)
{
    // Set the strategy for sending messages if the provided pointer is valid
    if (SendMessageStrategy != nullptr)
    {
        att_SendMessageStrategy = SendMessageStrategy;
    }
}
/**
 * @brief Sends a message through the WebSocket.
 * @param message The message to send as a string.
 *
 * Waits for the connection to open before sending the message.
 */
void WSClientEndpoint::send(std::string message)
{
    // Create an error code object for capturing potential errors
    websocketpp::lib::error_code err_code;

    // Wait until the connection status is "open"
    if (att_connection_statuse == CONNECTION_CLOSE)
    {
#ifdef DEBUG_MODE
        // Print a waiting message and sleep for a predefined interval
        std::cout << ">> Waiting for the connection is open ....  " << std::endl;
#endif
        std::this_thread::sleep_for(std::chrono::seconds(SLEEP_INTERVAL));
    }
    else if (att_connection_statuse == CONNECTION_OPEN)
    {
        websocketpp::connection_hdl hdl;
        {
            std::lock_guard<std::mutex> lock(att_connection_mutex);
            hdl = att_connection_hdl;
        }
        client::connection_ptr con = att_client_endpoint.get_con_from_hdl(hdl, err_code);
        if (err_code || !con)
            return;

        // Ping now and then; on_pong_timeout fires if the server stops answering
        const auto now = std::chrono::steady_clock::now();
        if (now - att_last_ping >= std::chrono::milliseconds(PING_INTERVAL_MS))
        {
            att_last_ping = now;
            websocketpp::lib::error_code ping_err;
            att_client_endpoint.ping(hdl, "", ping_err);
        }

        // The previous frame is still waiting: the server or link is slower than the frame
        // rate, so drop this frame instead of queuing it (the next frame replaces it anyway).
        // get_buffered_amount() counts only messages not yet handed to the socket, so at most
        // one frame waits while another is being written. This keeps websocketpp's unbounded
        // queue from growing on a stalled link, and keeps a ping behind at most two frames:
        // behind the old 1 MB backlog a slow upload (0.5 Mbit/s in testing) delayed the pong
        // past PONG_TIMEOUT_MS and dropped a healthy connection every ~30 s.
        if (con->get_buffered_amount() > 0)
        {
#ifdef DEBUG_MODE
            std::cout << "> Previous frame not sent yet (" << con->get_buffered_amount() << " bytes waiting): frame dropped" << std::endl;
#endif
            return;
        }

        // Send the message over the WebSocket connection
        att_client_endpoint.send(hdl, message.c_str(), websocketpp::frame::opcode::text, err_code);
        if (err_code)
        {
#ifdef DEBUG_MODE
            // If an error occurs, print the error message
            std::cout << "> Error sending message: " << err_code.message() << std::endl;
#endif
            return;
        }
    }
    else
    {
    }
}

/**
 * @brief Sets the message receiving handler callback.
 * @param receive_message_handler Pointer to the callback function.
 */
void WSClientEndpoint::set_receiveMessageHandler(std::function<void(std::string)> receive_message_handler)
{
    // Set the message handler if the provided pointer is valid
    if (receive_message_handler != nullptr)
    {
        att_receive_message_handler = std::move(receive_message_handler);
    }
}

/**
 * @brief Gets the current connection status.
 * @return The connection status as a string.
 */
connection_status_t WSClientEndpoint::Get_ConnectionStatuse()
{
    // Return the current connection status
    return att_connection_statuse;
}

void WSClientEndpoint::get_syncReceiveMessage(std::string &receive_message)
{

    while (att_received_flag == MESSAGE_NOT_RECEIVE)
    {
    }
    receive_message = att_received_message;
    att_received_flag = MESSAGE_NOT_RECEIVE;
}
