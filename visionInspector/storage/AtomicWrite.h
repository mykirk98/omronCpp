#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace files
{
/**
 * @brief Write a file under a temporary name first, so that the file before stays whole until the new one is complete.
 * @param target Full path of the file, whose folder is created when it does not exist.
 * @param write Writes to the path that it gets, in the same folder and with the same extension, and returns or throws the cause as a `std::exception` when not everything is in the file.
 * @return Nothing, or the cause for the log with the path that it is about; the file before is then still there and no temporary file is.
 */
[[nodiscard]] std::expected<void, std::string> WriteAtomically(const std::filesystem::path& target, const std::function<std::expected<void, std::string>(const std::filesystem::path& temporary)>& write);

/**
 * @brief Write a text to a file, which stays as it was before when this fails.
 * @param target Full path of the file, whose folder is created when it does not exist.
 * @param text All that the file holds afterwards.
 * @return Nothing, or the cause for the log with the path that it is about.
 */
[[nodiscard]] std::expected<void, std::string> WriteTextAtomically(const std::filesystem::path& target, std::string_view text);
} // namespace files
