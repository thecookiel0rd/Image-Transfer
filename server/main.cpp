#include "common/protocol.h"

#include <sockpp/tcp_acceptor.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace {

namespace fs = std::filesystem;
using protocol::Status;
using namespace std::chrono_literals;

void log(const std::string& message)
{
    static std::mutex mutex;
    const std::lock_guard<std::mutex> lock(mutex);
    const auto now = std::time(nullptr);
    std::cout << std::put_time(std::localtime(&now), "%Y-%m-%d %H:%M:%S")
              << ' ' << message << std::endl;
}

std::string safe_filename(std::string name)
{
    if (std::any_of(name.begin(), name.end(), [](unsigned char ch) {
            return ch < 0x20 || ch == 0x7F;
        })) {
        return {};
    }
    const auto separator = name.find_last_of("/\\");
    if (separator != std::string::npos) {
        name.erase(0, separator + 1);
    }
    if (name.empty() || name == "." || name == "..") {
        return {};
    }
    return name;
}

struct Header {
    std::string name;
    std::uint64_t size = 0;
};

bool read_exact(sockpp::tcp_socket& socket, void* bytes, std::size_t size)
{
    const auto count = socket.read_n(bytes, size);
    return count >= 0 && static_cast<std::size_t>(count) == size;
}

Status read_header(sockpp::tcp_socket& socket, Header& header)
{
    std::array<std::uint8_t, protocol::magic.size()> received_magic{};
    protocol::NameSize name_size_bytes{};
    if (!read_exact(socket, received_magic.data(), received_magic.size()) ||
        received_magic != protocol::magic ||
        !read_exact(socket, name_size_bytes.data(), name_size_bytes.size())) {
        return Status::invalid_header;
    }
    const auto name_size = protocol::unpack<std::uint16_t>(name_size_bytes);
    if (name_size == 0 || name_size > protocol::max_name_size) {
        return Status::invalid_name;
    }

    std::string name(name_size, '\0');
    protocol::FileSize file_size_bytes{};
    if (!read_exact(socket, name.data(), name.size()) ||
        !read_exact(socket, file_size_bytes.data(), file_size_bytes.size())) {
        return Status::invalid_header;
    }
    header.name = safe_filename(std::move(name));
    if (header.name.empty()) {
        return Status::invalid_name;
    }
    header.size = protocol::unpack<std::uint64_t>(file_size_bytes);
    return header.size > protocol::max_file_size ? Status::file_too_large : Status::ok;
}

class PendingFile {
public:
    PendingFile(const fs::path& directory, const std::string& name)
    {
        static std::atomic<std::uint64_t> next_id{0};
        const auto timestamp = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const auto prefix = std::to_string(timestamp) + "_" + std::to_string(next_id++) + "_";
        const auto available = protocol::max_name_size - prefix.size();
        const auto start = name.size() > available ? name.size() - available : 0;

        temporary_path = directory / (".tmp_" + prefix + "payload");
        final_path = directory / (prefix + name.substr(start));
    }

    ~PendingFile()
    {
        std::error_code ignored;
        fs::remove(temporary_path, ignored);
    }

    PendingFile(const PendingFile&) = delete;
    PendingFile& operator=(const PendingFile&) = delete;

    fs::path temporary_path;
    fs::path final_path;
};

Status save_file(sockpp::tcp_socket& socket, const fs::path& directory,
                 const Header& header, std::string& saved_name)
{
    PendingFile pending(directory, header.name);
    std::ofstream output(pending.temporary_path, std::ios::binary);
    if (!output) {
        return Status::storage_error;
    }

    std::array<char, protocol::chunk_size> buffer{};
    auto remaining = header.size;
    while (remaining > 0) {
        const auto requested = std::min<std::uint64_t>(remaining, buffer.size());
        const auto count = socket.read(buffer.data(), static_cast<std::size_t>(requested));
        if (count <= 0) {
            return Status::incomplete;
        }
        if (!output.write(buffer.data(), count)) {
            return Status::storage_error;
        }
        remaining -= static_cast<std::uint64_t>(count);
    }

    output.close();
    if (!output) {
        return Status::storage_error;
    }
    std::error_code error;
    fs::rename(pending.temporary_path, pending.final_path, error);
    if (error) {
        return Status::storage_error;
    }
    saved_name = pending.final_path.filename().string();
    return Status::ok;
}

void receive_client(sockpp::tcp_socket socket, const fs::path& directory)
{
    const auto peer = socket.peer_address().to_string();
    Header header;
    std::string saved_name;
    auto status = Status::storage_error;

    if (!socket.read_timeout(30s) || !socket.write_timeout(10s)) {
        log(peer + " error: " + socket.last_error_str());
    } else {
        status = read_header(socket, header);
        if (status == Status::ok) {
            status = save_file(socket, directory, header, saved_name);
        }
    }

    const auto reply = static_cast<std::uint8_t>(status);
    const bool acknowledged = socket.write_n(&reply, sizeof(reply)) == 1;
    const auto file_info = header.name.empty()
        ? std::string{}
        : " \"" + header.name + "\" (" + std::to_string(header.size) + " bytes)";
    if (status == Status::ok) {
        log(peer + " saved" + file_info + " as \"" + saved_name + "\"" +
            (acknowledged ? "" : " (confirmation could not be sent)"));
    } else {
        log(peer + " rejected" + file_info + " (status " + std::to_string(reply) + ")");
    }
}

}

int main(int argc, char** argv)
{
    if (argc > 3) {
        std::cerr << "Usage: server [port] [output-directory]\n";
        return 1;
    }

    try {
        auto port = protocol::default_port;
        const auto* env_port = std::getenv("PORT");
        if (argc > 1 || env_port) {
            const auto text = argc > 1 ? std::string_view(argv[1]) : std::string_view(env_port);
            if (!protocol::parse_port(text, port)) {
                std::cerr << "Invalid port. Enter a number from 1 to 65535.\n";
                return 1;
            }
        }

        const auto directory =
            fs::absolute(argc > 2 ? fs::path(argv[2]) : fs::current_path()).lexically_normal();
        fs::create_directories(directory);

        sockpp::initialize();
        sockpp::tcp_acceptor acceptor;
        if (!acceptor.open(port)) {
            throw std::runtime_error("Cannot listen on port " + std::to_string(port) +
                                     ": " + acceptor.last_error_str());
        }
        log("Listening on 0.0.0.0:" + std::to_string(port) + " -> " + directory.string());

        for (;;) {
            auto socket = acceptor.accept();
            if (!socket) {
                log("Accept failed: " + acceptor.last_error_str());
                std::this_thread::sleep_for(100ms);
                continue;
            }
            try {
                std::thread(receive_client, std::move(socket), directory).detach();
            } catch (const std::system_error& error) {
                log(std::string("Cannot start client thread: ") + error.what());
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
