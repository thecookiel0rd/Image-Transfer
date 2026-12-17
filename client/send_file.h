#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

std::string send_file(const std::string& host, std::uint16_t port, const std::filesystem::path& path);
