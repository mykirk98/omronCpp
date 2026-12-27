#include "ImageFolder.h"

#include <string>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <gtest/gtest.h>
#include <unistd.h>

CImageFolder::CImageFolder(const KnownCamera& camera)
    : m_camera(camera),
      m_path(std::filesystem::path{testing::TempDir()} / ("omron-images-" + std::to_string(getpid()))) // ctest runs tests at the same time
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

std::filesystem::path CImageFolder::GetFile(uint64_t frameID) const
{
    return m_path / m_camera.sName / (m_camera.sSerialNumber + "-" + std::to_string(frameID) + ".bmp");
}

std::vector<uint8_t> CImageFolder::LoadPixels(uint64_t frameID) const
{
    const StApi::CIStImageBufferPtr pImage(StApi::CreateIStImageBuffer());
    const StApi::CIStStillImageFilerPtr pFiler(StApi::CreateIStFiler(StApi::StFilerType_StillImage));
    pFiler->Load(pImage, GetFile(frameID).c_str());
    return GetPixels(*pImage->GetIStImage());
}
