#include "GigEUtil.h"

#include <string>
#include <vector>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CapturedLog.h"
#include "FakeCamera.h"
#include "config.h"

using testing::Contains;
using testing::ElementsAre;

/**
 * @brief Update the address of a camera and collect the log.
 * @param camera Camera to update
 * @param sName Receives the name of the camera
 * @return Every line that was logged
 */
static std::vector<std::string> UpdateAddress(CFakeCamera& camera, std::string& sName)
{
    const CCapturedLog log;
    CGigEUtil::UpdateDeviceIPAddress(camera.GetInterface(), 2, sName, log.GetLogger());
    return log.GetLines();
}

TEST(GigEUtilTest, shouldForceAddressThatTableAssigns)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress};
    std::string sName;

    UpdateAddress(camera, sName);

    EXPECT_EQ(sName, known.sName);
    EXPECT_EQ(camera.GetSetting(DEVICE_SELECTOR), "2");
    EXPECT_EQ(camera.GetSetting(GEV_DEVICE_FORCE_IP_ADDRESS), known.sAddress);
    EXPECT_EQ(camera.GetSetting(GEV_DEVICE_FORCE_SUBNET_MASK), "255.255.255.0");
    EXPECT_TRUE(camera.IsExecuted(GEV_DEVICE_FORCE_IP));
}

TEST(GigEUtilTest, shouldLogOldAndNewAddress)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress};
    std::string sName;

    EXPECT_THAT(UpdateAddress(camera, sName), ElementsAre("[info] Interface IP Address : " + known.sHostAddress,
                                                          "[info] Interface Subnet Mask : 255.255.255.0",
                                                          "[info] Old Device IP Address : 169.254.1.1",
                                                          "[info] Old Device Subnet Mask : 255.255.0.0",
                                                          "[info] New Device IP Address : " + known.sAddress,
                                                          "[info] New Device Subnet Mask : 255.255.255.0"));
}

TEST(GigEUtilTest, shouldNotForceAddressOutsideSubnetOfHost)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, "10.0.0.1"};
    std::string sName;

    const std::vector<std::string> lines = UpdateAddress(camera, sName);

    EXPECT_FALSE(camera.IsExecuted(GEV_DEVICE_FORCE_IP));
    EXPECT_EQ(lines.back(), "[info] New IP address is not valid for camera : " + known.sName);
}

TEST(GigEUtilTest, shouldNotForceAddressOfHost)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sAddress};
    std::string sName;

    UpdateAddress(camera, sName);

    EXPECT_FALSE(camera.IsExecuted(GEV_DEVICE_FORCE_IP));
}

TEST(GigEUtilTest, shouldLeaveUnknownCameraAlone)
{
    CFakeCamera camera{"NoSuchSerial", GetKnownCamera().sHostAddress};
    std::string sName;

    const std::vector<std::string> lines = UpdateAddress(camera, sName);

    EXPECT_EQ(sName, "");
    EXPECT_FALSE(camera.IsExecuted(GEV_DEVICE_FORCE_IP));
    EXPECT_THAT(lines, Contains("[info] Unknown serial number : NoSuchSerial"));
}

TEST(GigEUtilTest, shouldChangeHeartbeatTimeout)
{
    CFakeCamera camera{GetKnownCamera().sSerialNumber, GetKnownCamera().sHostAddress};
    const StApi::CIStDevicePtr pDevice{camera.GetInterface()->CreateIStDevice(size_t{0})};

    CGigEUtil::UpdateHeartbeatTimeout(pDevice->GetRemoteIStPort()->GetINodeMap(), "5000");

    EXPECT_EQ(camera.GetSetting(GEV_HEARTBEAT_TIMEOUT), "5000");
}

TEST(GigEUtilTest, shouldRejectHeartbeatTimeoutThatIsNoNumber)
{
    CFakeCamera camera{GetKnownCamera().sSerialNumber, GetKnownCamera().sHostAddress};
    const StApi::CIStDevicePtr pDevice{camera.GetInterface()->CreateIStDevice(size_t{0})};

    EXPECT_THROW(CGigEUtil::UpdateHeartbeatTimeout(pDevice->GetRemoteIStPort()->GetINodeMap(), "soon"), GenICam::GenericException);
}

TEST(GigEUtilTest, shouldFailWithoutHeartbeatSetting)
{
    CFakeCamera camera{GetKnownCamera().sSerialNumber, GetKnownCamera().sHostAddress};

    EXPECT_THROW(CGigEUtil::UpdateHeartbeatTimeout(camera.GetInterface()->GetIStPort()->GetINodeMap(), "5000"), GenICam::GenericException);
}
