#include "client/send_file.h"
#include "common/protocol.h"

#include <sockpp/exception.h>
#include <sockpp/tcp_connector.h>

#include <algorithm>
#include <chrono>
#include <fstream>

namespace {

using protocol::Status;
using namespace std::chrono_literals;

bool write_exact(sockpp::tcp_connector& socket, const void* bytes, std::size_t size)
{
    const auto count = socket.write_n(bytes, size);
    return count >= 0 && static_cast<std::size_t>(count) == size;
}

std::string reply_message(sockpp::tcp_connector& socket)
{
    std::uint8_t reply = 0;
    if (socket.read_n(&reply, sizeof(reply)) != 1) {
        return "Server did not confirm file save.";
    }
    switch (static_cast<Status>(reply)) {
    case Status::ok: return "File saved on server.";
    case Status::invalid_header: return "Server rejected transfer header.";
    case Status::invalid_name: return "Server rejected file name.";
    case Status::file_too_large: return "File is too large. Server limit is 100 MiB.";
    case Status::storage_error: return "Server failed to save the file.";
    case Status::incomplete: return "Server received an incomplete file.";
    }
    return "Unknown server status (" + std::to_string(reply) + ").";
}

}

std::string send_file(const std::string& host, std::uint16_t port, const std::filesystem::path& path)
{
    const auto name = path.filename().u8string();
    if (name.empty() || name.size() > protocol::max_name_size) {
        return "File name must be 1 to 255 bytes.";
    }

    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto end = file.tellg();
    if (end < 0 || !file.seekg(0)) {
        return "Failed to open file.";
    }
    const auto size = static_cast<std::uint64_t>(end);
    if (size > protocol::max_file_size) {
        return "File is too large. Limit is 100 MiB.";
    }

    sockpp::tcp_connector connection;
    try {
        const sockpp::inet_address address(host, port);
        if (!connection.connect(address, 5s)) {
            return "Failed to connect. Check host and port.";
        }
    } catch (const sockpp::getaddrinfo_error&) {
        return "Host not found.";
    }
    if (!connection.read_timeout(15s) || !connection.write_timeout(15s)) {
        return "Failed to configure socket timeouts.";
    }

    const auto name_size = protocol::pack(static_cast<std::uint16_t>(name.size()));
    const auto file_size = protocol::pack(size);
    if (!write_exact(connection, protocol::magic.data(), protocol::magic.size()) ||
        !write_exact(connection, name_size.data(), name_size.size()) ||
        !write_exact(connection, name.data(), name.size()) ||
        !write_exact(connection, file_size.data(), file_size.size())) {
        return "Failed to send header.";
    }

    std::array<char, protocol::chunk_size> buffer{};
    std::uint64_t sent = 0;
    while (sent < size) {
        const auto count = std::min<std::uint64_t>(buffer.size(), size - sent);
        if (!file.read(buffer.data(), static_cast<std::streamsize>(count))) {
            return "Failed to read file. It may have changed during transfer.";
        }
        if (!write_exact(connection, buffer.data(), static_cast<std::size_t>(count))) {
            return "Connection lost during transfer.";
        }
        sent += count;
    }

    return reply_message(connection);
}
