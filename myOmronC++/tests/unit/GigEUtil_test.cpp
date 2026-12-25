#include "GigEUtil.h"

#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "FakeCamera.h"
#include "Logger.h"
#include "config.h"

/**
 * @brief Update the address of a camera and collect the log.
 * @param camera Camera to update
 * @param sName Receives the name of the camera
 * @return Everything that was logged
 */
static std::string UpdateAddress(CFakeCamera& camera, std::string& sName)
{
    std::ostringstream log;
    std::streambuf* const pConsole = std::cout.rdbuf(log.rdbuf());
    const std::shared_ptr<CLogger> pLogger = std::make_shared<CLogger>();
    pLogger->Start();
    CGigEUtil::UpdateDeviceIPAddress(camera.GetInterface(), 2, sName, pLogger);
    pLogger->Stop();
    std::cout.rdbuf(pConsole);
    return log.str();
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

    EXPECT_EQ(UpdateAddress(camera, sName), "Interface IP Address : " + known.sHostAddress + "\n" +
                                                "Interface Subnet Mask : 255.255.255.0\n\n" +
                                                "Old Device IP Address : 169.254.1.1\n" +
                                                "Old Device Subnet Mask : 255.255.0.0\n\n" +
                                                "New Device IP Address : " + known.sAddress + "\n" +
                                                "New Device Subnet Mask : 255.255.255.0\n\n");
}

TEST(GigEUtilTest, shouldNotForceAddressOutsideSubnetOfHost)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, "10.0.0.1"};
    std::string sName;

    const std::string sLog = UpdateAddress(camera, sName);

    EXPECT_FALSE(camera.IsExecuted(GEV_DEVICE_FORCE_IP));
    EXPECT_TRUE(sLog.ends_with("New IP address is not valid for camera : " + known.sName + "\n"));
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

    const std::string sLog = UpdateAddress(camera, sName);

    EXPECT_EQ(sName, "");
    EXPECT_FALSE(camera.IsExecuted(GEV_DEVICE_FORCE_IP));
    EXPECT_NE(sLog.find("Unknown serial number : NoSuchSerial\n"), std::string::npos);
}
