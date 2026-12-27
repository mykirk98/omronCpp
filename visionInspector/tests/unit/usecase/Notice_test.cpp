#include "Notice.h"

#include <string_view>
#include <variant>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeLogger.h"
#include "Mode.h"

using testing::ElementsAre;

TEST(NoticeTest, shouldBeAnErrorWhenWorkStoppedOrFailed)
{
    EXPECT_TRUE(IsErrorNotice(CameraNotFound{}));
    EXPECT_TRUE(IsErrorNotice(CameraNotConnected{}));
    EXPECT_TRUE(IsErrorNotice(ImageNotArrived{}));
    EXPECT_TRUE(IsErrorNotice(LightNotResponding{}));
    EXPECT_TRUE(IsErrorNotice(ImageNotSaved{}));
    EXPECT_TRUE(IsErrorNotice(DiskSpaceLow{}));
    EXPECT_TRUE(IsErrorNotice(ResultNotSaved{}));
    EXPECT_TRUE(IsErrorNotice(UnexpectedError{}));
}

TEST(NoticeTest, shouldNotBeAnErrorWhenTheProgramWentOn)
{
    EXPECT_FALSE(IsErrorNotice(ImagesUnreadable{}));
    EXPECT_FALSE(IsErrorNotice(FolderHasNoImages{}));
    EXPECT_FALSE(IsErrorNotice(LastFolderMissing{}));
    EXPECT_FALSE(IsErrorNotice(ReferenceUnreadable{}));
    EXPECT_FALSE(IsErrorNotice(SettingsUnreadable{}));
}

TEST(NoticeTest, shouldLogOneLineForEveryNotice)
{
    // The two tests above and the lines below name every notice. A new one belongs there too.
    static_assert(std::variant_size_v<Notice> == 13);
    CFakeLogger logger;

    LogNotice(logger, CameraNotFound{}, "timeout");
    LogNotice(logger, CameraNotConnected{.sCameraName = "12MP_2"}, "in_use");
    LogNotice(logger, ImageNotArrived{.capturedCount = 7}, "timeout");
    LogNotice(logger, LightNotResponding{}, "port_closed");
    LogNotice(logger, ImageNotSaved{.folder = "/captures/12MP_2"}, "disk_full");
    LogNotice(logger, DiskSpaceLow{.availableBytes = 99'999'999'999}, "below_limit");
    LogNotice(logger, ResultNotSaved{.folder = "/results"}, "read_only");
    LogNotice(logger, ImagesUnreadable{.unreadableCount = 2, .inspectedCount = 113}, "not_images");
    LogNotice(logger, FolderHasNoImages{}, "no_match");
    LogNotice(logger, LastFolderMissing{.folder = "/images/metal_nut"}, "not_found");
    LogNotice(logger, ReferenceUnreadable{.mode = Mode::Dataset}, "not_gzip");
    LogNotice(logger, SettingsUnreadable{}, "not_json");
    LogNotice(logger, UnexpectedError{.logFile = "/logs/2026-12-27-01.log"}, "bad_alloc");

    EXPECT_THAT(logger.GetLines(),
                ElementsAre("[error] camera_not_found cause=timeout",
                            "[error] camera_not_connected camera=12MP_2 cause=in_use",
                            "[error] image_not_arrived captured_count=7 cause=timeout",
                            "[error] light_not_responding cause=port_closed",
                            "[error] image_not_saved folder=/captures/12MP_2 cause=disk_full",
                            "[error] disk_space_low available_bytes=99999999999 cause=below_limit",
                            "[error] result_not_saved folder=/results cause=read_only",
                            "[warning] images_unreadable unreadable_count=2 inspected_count=113 cause=not_images",
                            "[warning] folder_has_no_images cause=no_match",
                            "[warning] last_folder_missing folder=/images/metal_nut cause=not_found",
                            "[warning] reference_unreadable mode=dataset cause=not_gzip",
                            "[warning] settings_unreadable cause=not_json",
                            "[error] unexpected_error log_file=/logs/2026-12-27-01.log cause=bad_alloc"));
}

TEST(NoticeTest, shouldLogTheModeOfTheUnreadableReference)
{
    CFakeLogger logger;

    LogNotice(logger, ReferenceUnreadable{.mode = Mode::Live}, "not_gzip");

    EXPECT_THAT(logger.GetLines(), ElementsAre("[warning] reference_unreadable mode=live cause=not_gzip"));
}

TEST(NoticeTest, shouldLogTheCauseAsItIs)
{
    CFakeLogger logger;

    LogNotice(logger, ImageNotArrived{.capturedCount = 0}, "5초 동안 이미지가 오지 않음");
    // Only the first part of the text is the cause.
    LogNotice(logger, CameraNotFound{}, std::string_view{"timeout, more"}.substr(0, 7));

    EXPECT_THAT(logger.GetLines(),
                ElementsAre(R"([error] image_not_arrived captured_count=0 cause="5초 동안 이미지가 오지 않음")",
                            "[error] camera_not_found cause=timeout"));
}

TEST(NoticeTest, shouldLogAFolderWithBlanksAsOneValue)
{
    CFakeLogger logger;

    LogNotice(logger, LastFolderMissing{.folder = "/images/금속 너트"}, "not_found");

    EXPECT_THAT(logger.GetLines(), ElementsAre(R"([warning] last_folder_missing folder="/images/금속 너트" cause=not_found)"));
}
