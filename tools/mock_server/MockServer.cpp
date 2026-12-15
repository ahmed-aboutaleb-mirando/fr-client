/**
 * @file MockServer.cpp
 * @brief Mock face recognition server for testing the client without the real server
 * @author Mirando Team
 * @version 1.0
 * @date 2026
 *
 * Speaks the client's protocol over WebSocket:
 *  - client -> server: {"image":"<base64 JPEG>","user_name":"..."} about once a second
 *  - server -> client: {"action":N,"reason":M}
 *  - the client closes with its action and reason, e.g. code 4000 {"action":4,"reason":14}
 *    for an unauthorized camera
 *
 * By default it answers every frame with NO_ACTION / REASON_EMPTY (the right user is in
 * front of the camera), saves the latest frame of each client as a JPEG so you can see
 * which camera it came from, and logs every connection, close code and close reason with
 * the action and reason names. Commands typed in the console send actions to the clients
 * (type "help").
 *
 * The default port is the one in the client's SERVER_ADDRESS (Config.hpp). At start it
 * checks whether this PC has that address, so you know whether clients built with the
 * current Config.hpp will reach it.
 *
 * Usage: Mock_Server [--port <port>] [--frames frames] [--log mock_server.log] [--no-auto-reply]
 *
 * The mock follows the client's SERVER_ADDRESS (Config.hpp), never the other way round:
 * if that host (e.g. 192.168.1.24) is not an address of this PC, the mock adds it to an
 * active local adapter (needs Administrator), listens on it and removes it on quit.
 */

#include <websocketpp/config/asio_no_tls.hpp>
#include <websocketpp/server.hpp>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "Datatypes.hpp"
#include "Config.hpp" // SERVER_ADDRESS: the address the client connects to

#ifdef _WIN32
#include <iphlpapi.h>
#include <ws2tcpip.h>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#endif

#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

typedef websocketpp::server<websocketpp::config::asio> server_t;
using websocketpp::connection_hdl;

namespace
{
/* ---------------------------------------------------------------- logging */

std::mutex g_log_mutex;
std::ofstream g_log_file;

std::string Timestamp()
{
    using namespace std::chrono;
    const system_clock::time_point now = system_clock::now();
    const std::time_t seconds = system_clock::to_time_t(now);
    const long long millis = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
    char with_millis[40];
    std::snprintf(with_millis, sizeof(with_millis), "%s.%03lld", text, millis);
    return with_millis;
}

void Log(const std::string &line)
{
    std::lock_guard<std::mutex> lock(g_log_mutex);
    const std::string stamped = "[" + Timestamp() + "] " + line;
    std::cout << stamped << std::endl;
    if (g_log_file.is_open())
        g_log_file << stamped << std::endl;
}

/* ------------------------------------------------------- protocol names */

const char *ActionName(int action)
{
    switch (action)
    {
    case NO_ACTION: return "NO_ACTION";
    case ACTION_LOCK_SCREEN: return "LOCK_SCREEN";
    case ACTION_SIGN_OUT: return "SIGN_OUT";
    case ACTION_WARNING: return "WARNING";
    case ACTION_ERROR: return "ERROR";
    default: return "UNKNOWN";
    }
}

const char *ReasonName(int reason)
{
    switch (reason)
    {
    case REASON_EMPTY: return "EMPTY";
    case REASON_PHONE_DETECTION: return "PHONE_DETECTION";
    case REASON_CABLE_REMOVE: return "CABLE_REMOVE";
    case REASON_CAMERA_NOT_ATTACH: return "CAMERA_NOT_ATTACH";
    case REASON_CONNECT_TO_INTERNET: return "CONNECT_TO_INTERNET";
    case REASON_SPOOF_IMAGE: return "SPOOF_IMAGE";
    case REASON_WRONG_USER: return "WRONG_USER";
    case REASON_NO_FACE: return "NO_FACE";
    case REASON_BLOCKED_CLIENT: return "BLOCKED_CLIENT";
    case REASON_PAUSED_CLIENT: return "PAUSED_CLIENT";
    case REASON_RESUME_CLIENT: return "RESUME_CLIENT";
    case REASON_CLIENT_NOT_AVAILABLE: return "CLIENT_NOT_AVAILABLE";
    case REASON_CANNOT_CONNECT_TO_SERVER: return "CANNOT_CONNECT_TO_SERVER";
    case REASON_CANNOT_START_CAMERA: return "CANNOT_START_CAMERA";
    case REASON_UNAUTHORIZED_CAMERA: return "UNAUTHORIZED_CAMERA";
    default: return "UNKNOWN";
    }
}

std::string DescribeActionReason(int action, int reason)
{
    std::ostringstream text;
    text << "action " << action << " (" << ActionName(action) << "), reason " << reason << " (" << ReasonName(reason) << ")";
    return text.str();
}

std::string ActionMessage(int action, int reason)
{
    nlohmann::json message;
    message["action"] = action;
    message["reason"] = reason;
    return message.dump();
}

/* ------------------------------------------------------------- frames */

bool Base64Decode(const std::string &in, std::string &out)
{
    static int table[256];
    static bool table_ready = false;
    if (!table_ready)
    {
        for (int &v : table)
            v = -1;
        const char *alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i)
            table[static_cast<unsigned char>(alphabet[i])] = i;
        table_ready = true;
    }
    out.clear();
    out.reserve(in.size() * 3 / 4);
    int value = 0;
    int bits = -8;
    for (unsigned char c : in)
    {
        if (c == '=')
            break;
        if (c == '\r' || c == '\n' || c == ' ')
            continue;
        if (table[c] < 0)
            return false;
        value = (value << 6) + table[c];
        bits += 6;
        if (bits >= 0)
        {
            out.push_back(static_cast<char>((value >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return true;
}

/// ASCII file name for a user name. Names with other characters (Arabic, path characters)
/// keep their ASCII letters and get a hash of the full name, so two users never share a file.
std::string SafeFileName(const std::string &user)
{
    std::string name;
    bool changed = false;
    for (unsigned char c : user)
    {
        if (c < 0x80 && (std::isalnum(c) || c == '-' || c == '_'))
            name.push_back(static_cast<char>(c));
        else
            changed = true;
    }
    if (!changed && !name.empty())
        return name;
    unsigned long hash = 2166136261u; // FNV-1a
    for (unsigned char c : user)
        hash = ((hash ^ c) * 16777619u) & 0xFFFFFFFFu;
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), "%08lx", hash);
    return (name.empty() ? std::string("user") : name) + "_" + suffix;
}

void MakeDirectory(const std::string &path)
{
#ifdef _WIN32
    _mkdir(path.c_str());
#else
    mkdir(path.c_str(), 0755);
#endif
}

/* ------------------------------------------------------------- server */

struct ClientInfo
{
    std::string remote;
    std::string user;
    unsigned long long frames = 0;      ///< Since the connection opened
    unsigned long long window_frames = 0; ///< Since the last status line
    std::size_t last_jpeg_bytes = 0;
    std::chrono::steady_clock::time_point opened;
    std::chrono::steady_clock::time_point last_frame;
    bool silence_reported = false;
};

class MockServer
{
public:
    MockServer(uint16_t port, std::string frames_dir, bool auto_reply)
        : att_port(port), att_frames_dir(std::move(frames_dir)), att_auto_reply(auto_reply)
    {
        att_server.clear_access_channels(websocketpp::log::alevel::all);
        att_server.clear_error_channels(websocketpp::log::elevel::all);
        att_server.init_asio();
        att_server.set_reuse_addr(true);
        att_server.set_open_handler([this](connection_hdl hdl) { OnOpen(hdl); });
        att_server.set_close_handler([this](connection_hdl hdl) { OnClose(hdl); });
        att_server.set_fail_handler([this](connection_hdl hdl) { OnFail(hdl); });
        att_server.set_message_handler([this](connection_hdl hdl, server_t::message_ptr msg) { OnMessage(hdl, msg); });
        // The client pings every 15 s and drops the connection after 10 s without a pong;
        // websocketpp answers pings by itself, this only counts them
        att_server.set_ping_handler([this](connection_hdl, std::string) { att_pings++; return true; });
    }

    /// Listens and runs the event loop on this thread until Stop()
    void Run()
    {
        att_server.listen(att_port);
        att_server.start_accept();
        ScheduleStatus();
        att_server.run();
    }

    /// Runs fn on the server's thread, where every connection is handled
    template <typename Fn>
    void Post(Fn fn)
    {
        websocketpp::lib::asio::post(att_server.get_io_service(), fn);
    }

    void SendToAll(int action, int reason)
    {
        Post([this, action, reason]() {
            if (att_clients.empty())
            {
                Log("No client connected: nothing sent");
                return;
            }
            for (auto &entry : att_clients)
                Send(entry.first, action, reason);
        });
    }

    void SetAutoReply(bool on)
    {
        Post([this, on]() {
            att_auto_reply = on;
            Log(std::string("Auto reply ") + (on ? "on: every frame is answered with NO_ACTION / EMPTY" : "off: frames are not answered"));
        });
    }

    void ListClients()
    {
        Post([this]() {
            if (att_clients.empty())
            {
                Log("No client connected");
                return;
            }
            const auto now = std::chrono::steady_clock::now();
            for (const auto &entry : att_clients)
            {
                const ClientInfo &info = entry.second;
                std::ostringstream line;
                line << info.remote << " user \"" << info.user << "\": " << info.frames << " frames in "
                     << std::chrono::duration_cast<std::chrono::seconds>(now - info.opened).count() << " s";
                if (info.frames > 0)
                    line << ", last " << std::chrono::duration_cast<std::chrono::seconds>(now - info.last_frame).count() << " s ago";
                Log(line.str());
            }
        });
    }

    void Kick()
    {
        Post([this]() {
            for (const auto &entry : att_clients)
            {
                websocketpp::lib::error_code ec;
                att_server.close(entry.first, websocketpp::close::status::normal, "Closed by mock server", ec);
            }
        });
    }

    void Stop()
    {
        Post([this]() {
            websocketpp::lib::error_code ec;
            att_server.stop_listening(ec);
            for (const auto &entry : att_clients)
                att_server.close(entry.first, websocketpp::close::status::going_away, "Mock server shutting down", ec);
            att_stopping = true;
            // Give the close frames a moment to go out, then end the event loop
            att_server.set_timer(500, [this](const websocketpp::lib::error_code &) { att_server.stop(); });
        });
    }

private:
    typedef std::map<connection_hdl, ClientInfo, std::owner_less<connection_hdl>> client_map;

    void Send(connection_hdl hdl, int action, int reason)
    {
        websocketpp::lib::error_code ec;
        att_server.send(hdl, ActionMessage(action, reason), websocketpp::frame::opcode::text, ec);
        auto it = att_clients.find(hdl);
        const std::string who = it != att_clients.end() ? it->second.remote : "?";
        if (ec)
            Log("Send to " + who + " failed: " + ec.message());
        else
            Log("Sent to " + who + ": " + DescribeActionReason(action, reason));
    }

    void OnOpen(connection_hdl hdl)
    {
        server_t::connection_ptr con = att_server.get_con_from_hdl(hdl);
        ClientInfo info;
        info.remote = con->get_remote_endpoint();
        info.opened = std::chrono::steady_clock::now();
        att_clients[hdl] = info;
        Log("Client connected: " + info.remote + " resource " + con->get_resource());
    }

    void OnClose(connection_hdl hdl)
    {
        server_t::connection_ptr con = att_server.get_con_from_hdl(hdl);
        const auto remote_code = con->get_remote_close_code();
        const std::string remote_reason = con->get_remote_close_reason();
        std::string who = con->get_remote_endpoint();
        unsigned long long frames = 0;
        auto it = att_clients.find(hdl);
        if (it != att_clients.end())
        {
            who = it->second.remote + " user \"" + it->second.user + "\"";
            frames = it->second.frames;
            att_clients.erase(it);
        }

        std::ostringstream line;
        line << "Client closed: " << who << " after " << frames << " frames, code " << remote_code;
        if (remote_code == websocketpp::close::status::abnormal_close)
            line << " (no close frame: process killed, session ended or link lost)";
        line << ", reason: " << (remote_reason.empty() ? "(none)" : remote_reason);

        // The client's reasons are {"action":N,"reason":M}
        int reason = -1;
        try
        {
            const nlohmann::json parsed = nlohmann::json::parse(remote_reason);
            const int action = parsed.at("action").get<int>();
            reason = parsed.at("reason").get<int>();
            line << "  => " << DescribeActionReason(action, reason);
        }
        catch (const std::exception &)
        {
        }
        Log(line.str());

        if (reason == REASON_UNAUTHORIZED_CAMERA)
        {
            Log("************************************************************");
            Log("*  UNAUTHORIZED CAMERA: the client found a camera other     *");
            Log("*  than the allowed one and stopped sending frames.         *");
            Log("*  Its sign-out countdown runs on the client now.           *");
            Log("************************************************************");
        }
    }

    void OnFail(connection_hdl hdl)
    {
        if (att_stopping)
            return; // the pending accept is cancelled on shutdown
        server_t::connection_ptr con = att_server.get_con_from_hdl(hdl);
        Log("Connection failed from " + con->get_remote_endpoint() + ": " + con->get_ec().message());
    }

    void OnMessage(connection_hdl hdl, server_t::message_ptr msg)
    {
        auto it = att_clients.find(hdl);
        if (it == att_clients.end())
            return;
        ClientInfo &info = it->second;

        nlohmann::json frame;
        try
        {
            frame = nlohmann::json::parse(msg->get_payload());
        }
        catch (const std::exception &e)
        {
            Log("From " + info.remote + ": not JSON (" + std::string(e.what()) + "), " + std::to_string(msg->get_payload().size()) + " bytes");
            return;
        }

        if (frame.contains("user_name") && frame["user_name"].is_string())
        {
            const std::string user = frame["user_name"].get<std::string>();
            if (user != info.user)
            {
                info.user = user;
                Log("Client " + info.remote + " is user \"" + user + "\"");
            }
        }

        if (frame.contains("image") && frame["image"].is_string())
        {
            std::string jpeg;
            if (!Base64Decode(frame["image"].get_ref<const std::string &>(), jpeg))
            {
                Log("From " + info.remote + ": image is not valid base64");
            }
            else
            {
                info.frames++;
                info.window_frames++;
                info.last_jpeg_bytes = jpeg.size();
                info.last_frame = std::chrono::steady_clock::now();
                if (info.silence_reported)
                {
                    Log("Frames from " + info.remote + " started again");
                    info.silence_reported = false;
                }
                const bool is_jpeg = jpeg.size() > 2 && static_cast<unsigned char>(jpeg[0]) == 0xFF && static_cast<unsigned char>(jpeg[1]) == 0xD8;
                if (!is_jpeg)
                    Log("From " + info.remote + ": image is not a JPEG");
                if (info.frames == 1)
                    Log("First frame from " + info.remote + ": " + std::to_string(jpeg.size() / 1024) + " KB, saved to " + FramePath(info));
                SaveFrame(info, jpeg);
            }
        }
        else
        {
            Log("From " + info.remote + ": " + msg->get_payload().substr(0, 200));
        }

        if (att_auto_reply)
        {
            websocketpp::lib::error_code ec;
            att_server.send(hdl, ActionMessage(NO_ACTION, REASON_EMPTY), websocketpp::frame::opcode::text, ec);
        }
    }

    std::string FramePath(const ClientInfo &info) const
    {
        return att_frames_dir + "/" + SafeFileName(info.user) + "_latest.jpg";
    }

    void SaveFrame(const ClientInfo &info, const std::string &jpeg)
    {
        // Write then rename, so an image viewer never opens a half-written file
        const std::string path = FramePath(info);
        const std::string temp = path + ".tmp";
        {
            std::ofstream file(temp.c_str(), std::ios::binary | std::ios::trunc);
            if (!file)
                return;
            file.write(jpeg.data(), static_cast<std::streamsize>(jpeg.size()));
        }
        std::remove(path.c_str());
        std::rename(temp.c_str(), path.c_str());
    }

    /// Every 5 s: one line per client with the frames it sent, or a note when it went silent
    void ScheduleStatus()
    {
        att_server.set_timer(5000, [this](const websocketpp::lib::error_code &ec) {
            if (ec || att_stopping)
                return;
            const auto now = std::chrono::steady_clock::now();
            for (auto &entry : att_clients)
            {
                ClientInfo &info = entry.second;
                if (info.window_frames > 0)
                {
                    Log(info.remote + " \"" + info.user + "\": " + std::to_string(info.window_frames) + " frames in 5 s, last " +
                        std::to_string(info.last_jpeg_bytes / 1024) + " KB (" + std::to_string(info.frames) + " total)");
                }
                else if (!info.silence_reported)
                {
                    const auto since = info.frames > 0 ? info.last_frame : info.opened;
                    Log(info.remote + " \"" + info.user + "\": connected but no frames for " +
                        std::to_string(std::chrono::duration_cast<std::chrono::seconds>(now - since).count()) +
                        " s (paused, session locked, or camera stopped)");
                    info.silence_reported = true;
                }
                info.window_frames = 0;
            }
            ScheduleStatus();
        });
    }

    server_t att_server;
    uint16_t att_port;
    std::string att_frames_dir;
    bool att_auto_reply;
    bool att_stopping = false;
    unsigned long long att_pings = 0;
    client_map att_clients;
};

void PrintHelp()
{
    std::cout <<
        "Commands (sent to every connected client):\n"
        "  pause        WARNING / PAUSED_CLIENT   the client stops sending frames\n"
        "  resume       WARNING / RESUME_CLIENT   the client sends frames again\n"
        "  noface       LOCK_SCREEN / NO_FACE     counts toward the no-face lock\n"
        "  wronguser    LOCK_SCREEN / WRONG_USER  counts toward the wrong-user lock\n"
        "  spoof        SIGN_OUT / SPOOF_IMAGE    counts toward the spoof sign out\n"
        "  phone        SIGN_OUT / PHONE_DETECTION\n"
        "  empty        NO_ACTION / EMPTY         resets the client's counters\n"
        "  send A R     any action number A and reason number R\n"
        "  auto on|off  answer every frame with NO_ACTION / EMPTY (default on)\n"
        "  list         connected clients and their frame counts\n"
        "  kick         close every client connection (code 1000)\n"
        "  help         this list\n"
        "  quit         stop the server\n"
        << std::flush;
}

void PrintAddresses(uint16_t port)
{
    bool printed = false;
    try
    {
        websocketpp::lib::asio::io_service io;
        websocketpp::lib::asio::ip::tcp::resolver resolver(io);
        const std::string host = websocketpp::lib::asio::ip::host_name();
        const auto results = resolver.resolve(host, "");
        for (const auto &result : results)
        {
            const auto address = result.endpoint().address();
            if (address.is_v4() && !address.is_loopback())
            {
                Log("  " + address.to_string() + ":" + std::to_string(port));
                printed = true;
            }
        }
    }
    catch (const std::exception &)
    {
    }
    if (!printed)
        Log("  <this PC's IP address>:" + std::to_string(port) + "   (see ipconfig)");
}

/// SERVER_ADDRESS ("host:port") from the client's Config.hpp
struct ClientTarget
{
    std::string host;
    uint16_t port = 8000;
};

ClientTarget ParseServerAddress(const std::string &address)
{
    ClientTarget t;
    const size_t colon = address.rfind(':');
    t.host = address.substr(0, colon);
    if (colon != std::string::npos)
    {
        try
        {
            t.port = static_cast<uint16_t>(std::stoi(address.substr(colon + 1)));
        }
        catch (const std::exception &)
        {
        }
    }
    return t;
}

/// true if `host` is an address of this PC: binding a socket to it only works then
bool IsThisPc(const std::string &host)
{
    try
    {
        websocketpp::lib::asio::io_service io;
        websocketpp::lib::asio::ip::tcp::resolver resolver(io);
        for (const auto &result : resolver.resolve(host, ""))
        {
            websocketpp::lib::asio::ip::tcp::socket socket(io);
            websocketpp::lib::asio::error_code ec;
            const auto address = result.endpoint().address();
            socket.open(address.is_v4() ? websocketpp::lib::asio::ip::tcp::v4() : websocketpp::lib::asio::ip::tcp::v6(), ec);
            if (ec)
                continue;
            socket.bind(websocketpp::lib::asio::ip::tcp::endpoint(address, 0), ec);
            if (!ec)
                return true;
        }
    }
    catch (const std::exception &)
    {
    }
    return false;
}

#ifdef _WIN32
/* ------------------------------------------- borrowing SERVER_ADDRESS's IP */

/// The address this mock added to the PC (removed on quit), and on which adapter
MIB_UNICASTIPADDRESS_ROW g_added_row;
bool g_added = false;

void RemoveBorrowedAddress()
{
    if (!g_added)
        return;
    g_added = false;
    if (DeleteUnicastIpAddressEntry(&g_added_row) == NO_ERROR)
        Log("Removed the borrowed address from this PC");
}

BOOL WINAPI ConsoleCtrl(DWORD)
{
    RemoveBorrowedAddress(); // window closed or Ctrl+C: do not leave the address behind
    return FALSE;
}

/// Adds `ip` (/32) to an active adapter so this mock can be reached at it.
/// Picks an adapter that is up, not loopback or tunnel, preferring one without a gateway
/// (e.g. VMware host-only), so normal traffic is not affected.
bool BorrowAddress(const std::string &ip)
{
    IN_ADDR addr;
    if (inet_pton(AF_INET, ip.c_str(), &addr) != 1)
    {
        Log("SERVER_ADDRESS host \"" + ip + "\" is not an IPv4 address: cannot add it to this PC");
        return false;
    }

    ULONG size = 0;
    GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, nullptr, &size);
    std::vector<unsigned char> buf(size ? size : 1);
    auto *list = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data());
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, list, &size) != NO_ERROR)
        return false;

    IP_ADAPTER_ADDRESSES *chosen = nullptr;
    for (IP_ADAPTER_ADDRESSES *a = list; a; a = a->Next)
    {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK || a->IfType == IF_TYPE_TUNNEL)
            continue;
        if (!chosen || (chosen->FirstGatewayAddress && !a->FirstGatewayAddress))
            chosen = a;
    }
    if (!chosen)
    {
        Log("No active network adapter to add " + ip + " to. Enable one (a VMware or loopback adapter works with Wi-Fi off).");
        return false;
    }

    InitializeUnicastIpAddressEntry(&g_added_row);
    g_added_row.Address.si_family = AF_INET;
    g_added_row.Address.Ipv4.sin_addr = addr;
    g_added_row.InterfaceLuid = chosen->Luid;
    g_added_row.OnLinkPrefixLength = 32;
    g_added_row.SkipAsSource = TRUE;   // never used for this PC's other traffic
    g_added_row.DadState = IpDadStatePreferred;
    g_added_row.ValidLifetime = 12 * 3600; // safety net if the mock is killed: gone after 12 h
    g_added_row.PreferredLifetime = 12 * 3600;

    char adapter[256] = {};
    WideCharToMultiByte(CP_UTF8, 0, chosen->FriendlyName, -1, adapter, sizeof(adapter), nullptr, nullptr);
    const DWORD rc = CreateUnicastIpAddressEntry(&g_added_row);
    if (rc == ERROR_ACCESS_DENIED)
    {
        Log("Cannot add " + ip + " to this PC: run Mock_Server as Administrator.");
        return false;
    }
    if (rc != NO_ERROR && rc != ERROR_OBJECT_ALREADY_EXISTS)
    {
        Log("Cannot add " + ip + " to adapter \"" + adapter + "\": error " + std::to_string(rc));
        return false;
    }
    if (rc == NO_ERROR)
    {
        g_added = true;
        SetConsoleCtrlHandler(ConsoleCtrl, TRUE);
    }
    Log("Added " + ip + " to adapter \"" + adapter + "\" (removed when the mock quits)");
    Sleep(1500); // let the address become usable
    return true;
}
#endif

/// Makes this mock reachable at the client's SERVER_ADDRESS, or says why it is not
void FollowClientTarget(const ClientTarget &target, uint16_t port)
{
    const std::string wanted = target.host + ":" + std::to_string(target.port);
    bool here = IsThisPc(target.host);
#ifdef _WIN32
    if (!here)
        here = BorrowAddress(target.host) && IsThisPc(target.host);
#endif
    if (here && port == target.port)
    {
        Log("OK: clients connect to " + wanted + " (SERVER_ADDRESS in Config.hpp), and this mock is there.");
        return;
    }
    Log("**********************************************************************");
    if (!here)
        Log("WARNING: clients connect to " + wanted + " (SERVER_ADDRESS in Config.hpp), which this mock cannot serve on this PC.");
    if (port != target.port)
        Log("WARNING: listening on port " + std::to_string(port) + " but clients use port " + std::to_string(target.port) + ".");
    Log("**********************************************************************");
}

void Usage()
{
    std::cout << "Usage: Mock_Server [--port <port, default from SERVER_ADDRESS>] [--frames frames] [--log mock_server.log] [--no-auto-reply]\n";
}
} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
    // User names may be Arabic: print UTF-8
    SetConsoleOutputCP(CP_UTF8);
#endif
    const ClientTarget target = ParseServerAddress(SERVER_ADDRESS);
    uint16_t port = target.port; // same port the client uses
    std::string frames_dir = "frames";
    std::string log_path = "mock_server.log";
    bool auto_reply = true;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc)
            port = static_cast<uint16_t>(std::stoi(argv[++i]));
        else if (arg == "--frames" && i + 1 < argc)
            frames_dir = argv[++i];
        else if (arg == "--log" && i + 1 < argc)
            log_path = argv[++i];
        else if (arg == "--no-auto-reply")
            auto_reply = false;
        else
        {
            Usage();
            return arg == "--help" || arg == "-h" ? 0 : 1;
        }
    }

    MakeDirectory(frames_dir);
    if (!log_path.empty())
        g_log_file.open(log_path.c_str(), std::ios::app);

    // Follow the client: be reachable at SERVER_ADDRESS (listening is on every address)
    FollowClientTarget(target, port);

    MockServer server(port, frames_dir, auto_reply);
    std::thread server_thread([&server, port]() {
        try
        {
            server.Run();
        }
        catch (const std::exception &e)
        {
            Log("Server stopped: " + std::string(e.what()) + " (is port " + std::to_string(port) + " already in use?)");
        }
    });

    Log("Mock server listening on port " + std::to_string(port) + " on every address of this PC");
    Log(std::string("Auto reply ") + (auto_reply ? "on" : "off") + ", latest frames saved in \"" + frames_dir + "\", log in \"" + log_path + "\"");
    PrintHelp();

    std::string line;
    while (std::getline(std::cin, line))
    {
        std::istringstream words(line);
        std::string command;
        words >> command;
        if (command.empty())
            continue;
        if (command == "quit" || command == "exit")
            break;
        else if (command == "help")
            PrintHelp();
        else if (command == "pause")
            server.SendToAll(ACTION_WARNING, REASON_PAUSED_CLIENT);
        else if (command == "resume")
            server.SendToAll(ACTION_WARNING, REASON_RESUME_CLIENT);
        else if (command == "noface")
            server.SendToAll(ACTION_LOCK_SCREEN, REASON_NO_FACE);
        else if (command == "wronguser")
            server.SendToAll(ACTION_LOCK_SCREEN, REASON_WRONG_USER);
        else if (command == "spoof")
            server.SendToAll(ACTION_SIGN_OUT, REASON_SPOOF_IMAGE);
        else if (command == "phone")
            server.SendToAll(ACTION_SIGN_OUT, REASON_PHONE_DETECTION);
        else if (command == "empty")
            server.SendToAll(NO_ACTION, REASON_EMPTY);
        else if (command == "send")
        {
            int action = -1, reason = -1;
            if (words >> action >> reason)
                server.SendToAll(action, reason);
            else
                std::cout << "Usage: send <action> <reason>, e.g. send 3 9\n";
        }
        else if (command == "auto")
        {
            std::string value;
            words >> value;
            if (value == "on" || value == "off")
                server.SetAutoReply(value == "on");
            else
                std::cout << "Usage: auto on|off\n";
        }
        else if (command == "list")
            server.ListClients();
        else if (command == "kick")
            server.Kick();
        else
            std::cout << "Unknown command \"" << command << "\": type help\n";
    }

#ifdef _WIN32
    RemoveBorrowedAddress();
#endif
    server.Stop();
    server_thread.join();
    Log("Mock server stopped");
    return 0;
}
