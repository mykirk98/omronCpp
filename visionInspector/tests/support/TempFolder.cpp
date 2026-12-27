#include "TempFolder.h"

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <ios>
#include <iterator>
#include <system_error>

#include <gtest/gtest.h>
#include <unistd.h>

static std::filesystem::path MakeFolder()
{
    // ctest runs tests at the same time, so each gets a folder of its own.
    std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-test-XXXXXX";
    if (mkdtemp(sFolder.data()) == nullptr)
    {
        throw std::system_error{errno, std::generic_category(), "cannot create " + sFolder};
    }

    return sFolder;
}

CTempFolder::CTempFolder()
    : m_path{MakeFolder()}
{
}

CTempFolder::~CTempFolder()
{
    std::error_code error;
    std::filesystem::remove_all(m_path, error);
    EXPECT_FALSE(error) << "cannot remove " << m_path << ": " << error.message();
}

const std::filesystem::path& CTempFolder::GetPath() const noexcept
{
    return m_path;
}

std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    return std::string(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
}

std::vector<std::string> ListNames(const std::filesystem::path& folder)
{
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{folder})
    {
        names.push_back(entry.path().filename().string());
    }

    return names;
}
