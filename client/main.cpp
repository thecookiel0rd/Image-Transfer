#include "client/send_file.h"
#include "common/protocol.h"

#include <sockpp/socket.h>

#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

namespace fs = std::filesystem;

bool read_line(std::string& out)
{
    if (!std::getline(std::cin, out)) {
        return false;
    }
    if (!out.empty() && out.back() == '\r') {
        out.pop_back();
    }
    return true;
}

std::string trim(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

std::string clean_path_input(std::string_view raw)
{
    auto text = trim(raw);
    if (text.size() >= 2 &&
        ((text.front() == '"' && text.back() == '"') ||
         (text.front() == '\'' && text.back() == '\''))) {
        text = trim(std::string_view(text).substr(1, text.size() - 2));
    }
    return text;
}

std::string describe_size(std::uintmax_t size)
{
    const double kib = size / 1024.0;
    std::ostringstream text;
    text << std::fixed << std::setprecision(1);
    if (size < 1024) {
        text << size << " B";
    } else if (kib < 1024) {
        text << kib << " KiB";
    } else {
        text << kib / 1024 << " MiB";
    }
    return text.str();
}

bool validate_file(std::string_view raw_path, fs::path& selected_path,
                   std::string& file_description, std::string& message)
{
    const auto cleaned = clean_path_input(raw_path);
    if (cleaned.empty()) {
        message = "File path is empty.";
        return false;
    }

    const fs::path candidate(cleaned);
    std::error_code error;
    if (!fs::exists(candidate, error) || error) {
        message = "File not found.";
        return false;
    }
    if (!fs::is_regular_file(candidate, error) || error) {
        message = "Path is not a regular file.";
        return false;
    }

    const auto size = fs::file_size(candidate, error);
    if (error) {
        message = "Failed to read file size.";
        return false;
    }

    selected_path = candidate;
    file_description = candidate.filename().string() + " (" + describe_size(size) + ")";
    message = "Ready to send.";
    return true;
}

std::string transfer_file(const std::string& host, std::uint16_t port, const fs::path& path)
{
    std::cout << "Connecting to " << host << ":" << port << "...\n" << std::flush;
    return send_file(host, port, path);
}

int run_cli(int argc, char** argv)
{
    const std::string_view first_arg(argv[1]);
    if (first_arg == "-h" || first_arg == "--help") {
        std::cout << "Usage:\n"
                  << "  client                      Interactive mode\n"
                  << "  client <file> [host [port]] Send a file directly\n";
        return 0;
    }
    if (argc > 4) {
        std::cerr << "Too many arguments. Use --help for usage.\n";
        return 1;
    }

    std::string host(protocol::default_host);
    std::uint16_t port = protocol::default_port;
    if (argc >= 3) {
        host = trim(argv[2]);
        if (host.empty()) {
            std::cerr << "Enter a valid host.\n";
            return 1;
        }
    }
    if (argc >= 4 && !protocol::parse_port(trim(argv[3]), port)) {
        std::cerr << "Enter a port between 1 and 65535.\n";
        return 1;
    }

    fs::path path;
    std::string file_description;
    std::string message;
    if (!validate_file(first_arg, path, file_description, message)) {
        std::cerr << message << '\n';
        return 1;
    }

    std::cout << "File: " << file_description << '\n';
    const auto result = transfer_file(host, port, path);
    std::cout << result << '\n';
    return result == "File saved on server." ? 0 : 1;
}

void print_menu(const std::string& host, std::uint16_t port,
                const std::string& file_description, const std::string& status)
{
    std::cout << "\n========================================\n"
              << "TCP Image Transfer\n"
              << "Server: " << host << ":" << port << '\n'
              << "File:   " << (file_description.empty() ? "not selected" : file_description) << '\n'
              << "Status: " << status << '\n'
              << "----------------------------------------\n"
              << "1. Select file\n"
              << "2. Change host\n"
              << "3. Change port\n"
              << "4. Send file\n"
              << "0. Exit\n"
              << "Choose action: " << std::flush;
}

int run_interactive()
{
    std::string host(protocol::default_host);
    std::uint16_t port = protocol::default_port;
    fs::path path;
    std::string file_description;
    std::string status = "Select a file to send.";

    for (;;) {
        print_menu(host, port, file_description, status);
        std::string choice;
        if (!read_line(choice)) {
            std::cout << '\n';
            return 0;
        }
        choice = trim(choice);

        if (choice == "0" || choice == "q" || choice == "exit") {
            return 0;
        }
        if (choice == "1") {
            std::cout << "File path: " << std::flush;
            std::string input;
            if (!read_line(input)) {
                std::cout << '\n';
                return 0;
            }
            if (trim(input).empty()) {
                status = "File selection cancelled.";
                continue;
            }
            fs::path new_path;
            std::string new_description;
            std::string message;
            if (validate_file(input, new_path, new_description, message)) {
                path = std::move(new_path);
                file_description = std::move(new_description);
            }
            status = std::move(message);
        } else if (choice == "2") {
            std::cout << "Host [" << host << "]: " << std::flush;
            std::string input;
            if (!read_line(input)) {
                std::cout << '\n';
                return 0;
            }
            input = trim(input);
            if (!input.empty()) {
                host = std::move(input);
                status = "Host updated.";
            } else {
                status = "Host unchanged.";
            }
        } else if (choice == "3") {
            std::cout << "Port [" << port << "]: " << std::flush;
            std::string input;
            if (!read_line(input)) {
                std::cout << '\n';
                return 0;
            }
            input = trim(input);
            if (input.empty()) {
                status = "Port unchanged.";
            } else {
                std::uint16_t parsed = 0;
                if (protocol::parse_port(input, parsed)) {
                    port = parsed;
                    status = "Port updated.";
                } else {
                    status = "Enter a port between 1 and 65535.";
                }
            }
        } else if (choice == "4") {
            if (path.empty()) {
                status = "Select a file first.";
                continue;
            }
            try {
                status = transfer_file(host, port, path);
            } catch (const std::exception&) {
                status = "Failed to complete transfer.";
            }
        } else {
            status = "Unknown command.";
        }
    }
}

}

int main(int argc, char** argv)
{
    sockpp::initialize();
    if (argc > 1) {
        return run_cli(argc, argv);
    }
    return run_interactive();
}
