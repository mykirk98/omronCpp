#include "ImageFolder.h"

#include <algorithm>
#include <string>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <gtest/gtest.h>
#include <unistd.h>

CImageFolder::CImageFolder()
    : m_path(std::filesystem::path{testing::TempDir()} / ("omron-images-" + std::to_string(getpid()))) // ctest runs tests at the same time
{
}

CImageFolder::~CImageFolder()
{
    std::filesystem::remove_all(m_path);
}

const std::filesystem::path& CImageFolder::GetPath() const noexcept
{
    return m_path;
}

std::vector<std::filesystem::path> CImageFolder::GetCaptures() const
{
    std::vector<std::filesystem::path> captures;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{m_path})
    {
        captures.push_back(entry.path());
    }
    std::ranges::sort(captures);
    return captures;
}

std::filesystem::path GetImageFile(const std::filesystem::path& folder, const KnownCamera& camera, uint64_t frameID)
{
    return folder / camera.sName / (camera.sSerialNumber + "-" + std::to_string(frameID) + ".bmp");
}

std::vector<uint8_t> LoadPixels(const std::filesystem::path& file)
{
    const StApi::CIStImageBufferPtr pImage(StApi::CreateIStImageBuffer());
    const StApi::CIStStillImageFilerPtr pFiler(StApi::CreateIStFiler(StApi::StFilerType_StillImage));
    pFiler->Load(pImage, file.c_str());
    return GetPixels(*pImage->GetIStImage());
}
