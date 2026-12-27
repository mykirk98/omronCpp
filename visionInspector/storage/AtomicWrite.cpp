#include "AtomicWrite.h"

#include <cerrno>
#include <exception>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>

/** @brief Write the temporary file, where an exception is one more way to tell the cause. */
static std::expected<void, std::string> TryWrite(const std::filesystem::path& temporary, const std::function<std::expected<void, std::string>(const std::filesystem::path& temporary)>& write)
{
    try
    {
        return write(temporary);
    }
    catch (const std::exception& error)
    {
        return std::unexpected{error.what()};
    }
}

/** @brief Give the temporary file the name of the target, which replaces the file before in one step. */
static std::expected<void, std::string> PutInPlace(const std::filesystem::path& temporary, const std::filesystem::path& target)
{
    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    if (error)
    {
        return std::unexpected{"cannot rename the temporary file: " + error.message()};
    }

    return {};
}

static std::expected<void, std::string> WriteText(const std::filesystem::path& file, std::string_view text)
{
    std::ofstream stream{file, std::ios::binary};
    if (!stream.is_open())
    {
        // A stream does not tell why it failed, but the system call below it does.
        return std::unexpected{"cannot open the temporary file: " + std::generic_category().message(errno)};
    }

    stream << text;
    // Closing writes what is still in memory, so a full disk may not show before.
    stream.close();
    if (stream.fail())
    {
        return std::unexpected{"not everything was written: " + std::generic_category().message(errno)};
    }

    return {};
}

std::expected<void, std::string> files::WriteAtomically(const std::filesystem::path& target, const std::function<std::expected<void, std::string>(const std::filesystem::path& temporary)>& write)
{
    const std::filesystem::path folder = target.parent_path();
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error)
    {
        return std::unexpected{"cannot create " + folder.string() + ": " + error.message()};
    }

    const std::filesystem::path temporary = folder / (".tmp-" + target.filename().string());
    const std::expected<void, std::string> written = TryWrite(temporary, write).and_then([&] { return PutInPlace(temporary, target); });
    if (!written)
    {
        std::filesystem::remove(temporary, error);
        return std::unexpected{"cannot write " + target.string() + ": " + written.error()};
    }

    return {};
}

std::expected<void, std::string> files::WriteTextAtomically(const std::filesystem::path& target, std::string_view text)
{
    return WriteAtomically(target, [text](const std::filesystem::path& temporary) { return WriteText(temporary, text); });
}
