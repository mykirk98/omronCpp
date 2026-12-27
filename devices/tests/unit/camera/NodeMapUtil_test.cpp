#include "NodeMapUtil.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

#include <StApi_TL.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include "FakeCamera.h"
#include "config.h"

/**
 * @brief Fixture with a simulated camera whose settings go into a temporary file.
 */
class CNodeMapUtilTest : public testing::Test
{
protected:
    void TearDown() override
    {
        std::filesystem::remove_all(m_file);
    }

    const std::filesystem::path m_file{std::filesystem::path{testing::TempDir()} / ("omron-settings-" + std::to_string(getpid()) + ".cfg")}; // ctest runs tests at the same time
    CFakeCamera m_camera{GetKnownCamera().sSerialNumber, GetKnownCamera().sHostAddress};
    const CIStDevicePtr m_pDevice{m_camera.GetInterface()->CreateIStDevice(size_t{0})};
};

TEST_F(CNodeMapUtilTest, shouldRestoreSavedSettings)
{
    INodeMap* const pNodeMap = m_pDevice->GetRemoteIStPort()->GetINodeMap();
    CNodeMapUtil::SetEnumeration(pNodeMap, TRIGGER_MODE, TRIGGER_MODE_ON);
    CNodeMapUtil::Save(m_pDevice, m_file.string());
    CNodeMapUtil::SetEnumeration(pNodeMap, TRIGGER_MODE, TRIGGER_MODE_OFF);

    CNodeMapUtil::Load(m_pDevice, m_file.string());

    EXPECT_EQ(m_camera.GetSetting(TRIGGER_MODE), TRIGGER_MODE_ON);
}

TEST_F(CNodeMapUtilTest, shouldFailToSaveWhereFolderIsInTheWay)
{
    std::filesystem::create_directories(m_file);

    EXPECT_THROW(CNodeMapUtil::Save(m_pDevice, m_file.string()), GenICam::GenericException);
}

TEST_F(CNodeMapUtilTest, shouldFailToLoadMissingFile)
{
    EXPECT_THROW(CNodeMapUtil::Load(m_pDevice, m_file.string()), GenICam::GenericException);
}

TEST_F(CNodeMapUtilTest, shouldFailToLoadSettingThatCameraRejects)
{
    CNodeMapUtil::Save(m_pDevice, m_file.string());
    std::ofstream{m_file, std::ios::app} << TRIGGER_MODE << "\tSometimes\n";

    EXPECT_THROW(CNodeMapUtil::Load(m_pDevice, m_file.string()), GenICam::GenericException);
}
