#include "CameraNotice.h"

#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraSettings.h"
#include "FakeLogger.h"
#include "Notice.h"

using testing::ElementsAre;

static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL2", .sModelName = "MODEL-12", .sTableName = "12MP_2"};

/** @brief Check that the camera workspace logs a notice and tells its kind as the inspection workspace does. */
template <typename SharedNotice>
static void ExpectSameInBothWorkspaces(const SharedNotice& notice)
{
    CFakeLogger inspectionLogger;
    CFakeLogger cameraLogger;

    // Both calls get the notice as it is, not wrapped in the variant of their workspace.
    LogNotice(inspectionLogger, notice, "timeout");
    LogCameraNotice(cameraLogger, notice, "timeout");

    EXPECT_EQ(cameraLogger.GetLines(), inspectionLogger.GetLines());
    EXPECT_EQ(IsErrorCameraNotice(notice), IsErrorNotice(notice));
}

TEST(CameraNoticeTest, shouldHaveOneTypeForEachLineOfTheTableInItsOrder)
{
    using Expected = std::variant<CameraNotFound, CameraNotConnected, PixelFormatNotSupported, CameraLost,
                                  ImagesNotReceived, CameraValueNotChanged, WhiteBalanceNotDone, PresetValueOutOfRange,
                                  SetImageNotArrived, SetNotSaved, SetNotCaptured, DiskSpaceLow,
                                  PresetsUnreadable, UnexpectedError>;

    static_assert(std::variant_size_v<CameraNotice> == 14);
    static_assert(std::is_same_v<CameraNotice, Expected>);
}

TEST(CameraNoticeTest, shouldBeAnErrorWhenSomethingDidNotWork)
{
    EXPECT_TRUE(IsErrorCameraNotice(CameraNotFound{}));
    EXPECT_TRUE(IsErrorCameraNotice(CameraNotConnected{}));
    EXPECT_TRUE(IsErrorCameraNotice(PixelFormatNotSupported{}));
    EXPECT_TRUE(IsErrorCameraNotice(CameraLost{}));
    EXPECT_TRUE(IsErrorCameraNotice(CameraValueNotChanged{}));
    EXPECT_TRUE(IsErrorCameraNotice(SetImageNotArrived{}));
    EXPECT_TRUE(IsErrorCameraNotice(SetNotSaved{}));
    EXPECT_TRUE(IsErrorCameraNotice(SetNotCaptured{}));
    EXPECT_TRUE(IsErrorCameraNotice(DiskSpaceLow{}));
    EXPECT_TRUE(IsErrorCameraNotice(UnexpectedError{}));
}

TEST(CameraNoticeTest, shouldNotBeAnErrorWhenItOnlyInforms)
{
    EXPECT_FALSE(IsErrorCameraNotice(ImagesNotReceived{}));
    EXPECT_FALSE(IsErrorCameraNotice(WhiteBalanceNotDone{}));
    EXPECT_FALSE(IsErrorCameraNotice(PresetValueOutOfRange{}));
    EXPECT_FALSE(IsErrorCameraNotice(PresetsUnreadable{}));
}

TEST(CameraNoticeTest, shouldLogOneLineForEveryNotice)
{
    CFakeLogger logger;

    LogCameraNotice(logger, CameraNotFound{}, "timeout");
    LogCameraNotice(logger, CameraNotConnected{.sCameraName = "12MP_2"}, "in_use");
    LogCameraNotice(logger, PixelFormatNotSupported{.camera = CAMERA, .sPixelFormat = "BayerRG12"}, "not_8_bits");
    LogCameraNotice(logger, CameraLost{.camera = CAMERA}, "no_image");
    LogCameraNotice(logger, ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");
    LogCameraNotice(logger, CameraValueNotChanged{.camera = CAMERA, .setting = CameraSetting::Gain, .usedValue = 12.5}, "timeout");
    LogCameraNotice(logger, WhiteBalanceNotDone{.camera = CAMERA}, "timeout");
    LogCameraNotice(logger, PresetValueOutOfRange{.sPresetName = "nut", .setting = CameraSetting::FrameRate, .camera = CAMERA}, "above_maximum");
    LogCameraNotice(logger, SetImageNotArrived{.setNumber = 3, .cameraNames = {"12MP_2"}, .savedCount = 5}, "timeout");
    LogCameraNotice(logger, SetNotSaved{.setNumber = 4, .folder = "/captures/2026-12-29"}, "disk_full");
    LogCameraNotice(logger, SetNotCaptured{}, "timeout");
    LogCameraNotice(logger, DiskSpaceLow{.availableBytes = 99'999'999'999}, "below_limit");
    LogCameraNotice(logger, PresetsUnreadable{}, "not_json");
    LogCameraNotice(logger, UnexpectedError{.logFile = "/logs/2026-12-29-01.log"}, "bad_alloc");

    EXPECT_THAT(logger.GetLines(),
                ElementsAre("[error] camera_not_found cause=timeout",
                            "[error] camera_not_connected camera=12MP_2 cause=in_use",
                            "[error] pixel_format_not_supported camera=12MP_2 pixel_format=BayerRG12 cause=not_8_bits",
                            "[error] camera_lost camera=12MP_2 cause=no_image",
                            "[warning] images_not_received camera=12MP_2 lost_count=37 cause=count_rose",
                            "[error] camera_value_not_changed camera=12MP_2 name=gain_db used_value=12.5 cause=timeout",
                            "[warning] white_balance_not_done camera=12MP_2 cause=timeout",
                            "[warning] preset_value_out_of_range preset=nut name=frames_per_second camera=12MP_2 cause=above_maximum",
                            "[error] set_image_not_arrived set=3 cameras=12MP_2 saved_count=5 cause=timeout",
                            "[error] set_not_saved set=4 folder=/captures/2026-12-29 cause=disk_full",
                            "[error] set_not_captured cause=timeout",
                            "[error] disk_space_low available_bytes=99999999999 cause=below_limit",
                            "[warning] presets_unreadable cause=not_json",
                            "[error] unexpected_error log_file=/logs/2026-12-29-01.log cause=bad_alloc"));
}

TEST(CameraNoticeTest, shouldTreatTheNoticesOfBothWorkspacesAlike)
{
    ExpectSameInBothWorkspaces(CameraNotFound{});
    ExpectSameInBothWorkspaces(CameraNotConnected{.sCameraName = "12MP_2"});
    ExpectSameInBothWorkspaces(DiskSpaceLow{.availableBytes = 5});
    ExpectSameInBothWorkspaces(UnexpectedError{.logFile = "/logs/2026-12-29-01.log"});
}

TEST(CameraNoticeTest, shouldLogEverySettingUnderTheNameOfItsValue)
{
    CFakeLogger logger;

    for (const CameraSetting setting : {CameraSetting::Exposure, CameraSetting::Gain, CameraSetting::FrameRate, CameraSetting::BalanceRed, CameraSetting::BalanceBlue})
    {
        LogCameraNotice(logger, CameraValueNotChanged{.camera = CAMERA, .setting = setting, .usedValue = 24.0}, "timeout");
    }

    EXPECT_THAT(logger.GetLines(),
                ElementsAre("[error] camera_value_not_changed camera=12MP_2 name=exposure_ms used_value=24 cause=timeout",
                            "[error] camera_value_not_changed camera=12MP_2 name=gain_db used_value=24 cause=timeout",
                            "[error] camera_value_not_changed camera=12MP_2 name=frames_per_second used_value=24 cause=timeout",
                            "[error] camera_value_not_changed camera=12MP_2 name=balance_red used_value=24 cause=timeout",
                            "[error] camera_value_not_changed camera=12MP_2 name=balance_blue used_value=24 cause=timeout"));
}

TEST(CameraNoticeTest, shouldLogEveryCameraWithoutAnImage)
{
    CFakeLogger logger;

    LogCameraNotice(logger, SetImageNotArrived{.setNumber = 12, .cameraNames = {"5MP_1", "MODEL-5 (SERIAL5)"}, .savedCount = 2}, "timeout");

    EXPECT_THAT(logger.GetLines(),
                ElementsAre(R"line([error] set_image_not_arrived set=12 cameras="5MP_1, MODEL-5 (SERIAL5)" saved_count=2 cause=timeout)line"));
}

TEST(CameraNoticeTest, shouldNameACameraThatIsNotInTheTableByItsModelAndSerialNumber)
{
    CFakeLogger logger;

    LogCameraNotice(logger, CameraLost{.camera = {.sSerialNumber = "SERIAL5", .sModelName = "MODEL-5", .sTableName = ""}}, "no image for 5 seconds");

    EXPECT_THAT(logger.GetLines(), ElementsAre(R"line([error] camera_lost camera="MODEL-5 (SERIAL5)" cause="no image for 5 seconds")line"));
}
