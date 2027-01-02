#include "SetRecordFile.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <string_view>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "FullDisk.h"
#include "LocalTime.h"
#include "StorageFailure.h"
#include "SyncSet.h"
#include "TempFolder.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::StartsWith;

static constexpr LocalTime REQUESTED_AT{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540, .iMillisecond = 412};

// The byte order mark and the names of the columns, as every file starts.
static const std::string START = "\xEF\xBB\xBFset,camera,serial,image,missing,requested_at,clock,camera_time,exposure_ms,gain_db\n";

/** @brief Make the shot of a camera whose image was saved, with a value in every column that such a camera has. */
static SetShot MakeShot()
{
    return SetShot{.camera = {.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = "12MP_1"}, .image = "/sets/12MP_1/SERIAL1-1.bmp", .missing = std::nullopt, .clockNumber = 1, .cameraTimeNs = 5'000'000, .exposureMs = 9.5, .gainDb = 0.0};
}

/** @brief Make a set of one camera. */
static SyncSet MakeSet(size_t number, const SetShot& shot)
{
    return SyncSet{.number = number, .requestedAt = REQUESTED_AT, .shots = {shot}};
}

class CSetRecordFileTest : public testing::Test
{
protected:
    const CTempFolder m_tempFolder;
    const std::filesystem::path m_folder = m_tempFolder.GetPath();
    const std::filesystem::path m_file = m_folder / "sets.csv";
    CSetRecordFile m_record;
};

TEST_F(CSetRecordFileTest, shouldStartWithTheColumnNamesAndHaveALineForEachCameraInTheirOrder)
{
    SetShot second = MakeShot();
    second.camera = {.sSerialNumber = "SERIAL2", .sModelName = "MODEL-5", .sTableName = ""};
    second.image = "/sets/MODEL-5 (SERIAL2)/SERIAL2-1.bmp";
    second.clockNumber = 2;
    second.cameraTimeNs = 7'000'000;
    second.exposureMs = 20.0;
    second.gainDb = 3.0;

    ASSERT_TRUE(m_record.Append(m_folder, SyncSet{.number = 1, .requestedAt = REQUESTED_AT, .shots = {second, MakeShot()}}));

    EXPECT_THAT(ListNames(m_folder), ElementsAre("sets.csv"));
    EXPECT_EQ(ReadText(m_file), START + "1,MODEL-5 (SERIAL2),SERIAL2,/sets/MODEL-5 (SERIAL2)/SERIAL2-1.bmp,,2026-12-29T14:03:26.412+09:00,2,7000000,20.000,3.0\n"
                                        "1,12MP_1,SERIAL1,/sets/12MP_1/SERIAL1-1.bmp,,2026-12-29T14:03:26.412+09:00,1,5000000,9.500,0.0\n");
}

TEST_F(CSetRecordFileTest, shouldAddEachSetToTheEndWithoutTheColumnNames)
{
    SetShot next = MakeShot();
    next.image = "/sets/12MP_1/SERIAL1-2.bmp";

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1, MakeShot())));
    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(2, next)));

    EXPECT_EQ(ReadText(m_file), START + "1,12MP_1,SERIAL1,/sets/12MP_1/SERIAL1-1.bmp,,2026-12-29T14:03:26.412+09:00,1,5000000,9.500,0.0\n"
                                        "2,12MP_1,SERIAL1,/sets/12MP_1/SERIAL1-2.bmp,,2026-12-29T14:03:26.412+09:00,1,5000000,9.500,0.0\n");
}

TEST_F(CSetRecordFileTest, shouldNotChangeAByteOfWhatAPersonHasEdited)
{
    static constexpr std::string_view EDITED{"set,camera,note\r\n1,12MP_1,\"the light was off\"\r\n"};
    std::ofstream{m_file, std::ios::binary} << EDITED;

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(2, MakeShot())));

    EXPECT_EQ(ReadText(m_file), std::string{EDITED} + "2,12MP_1,SERIAL1,/sets/12MP_1/SERIAL1-1.bmp,,2026-12-29T14:03:26.412+09:00,1,5000000,9.500,0.0\n");
}

TEST_F(CSetRecordFileTest, shouldStartARecordInEveryFolder)
{
    const std::filesystem::path nextFolder = m_folder / "next";
    std::filesystem::create_directory(nextFolder);

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1, MakeShot())));
    ASSERT_TRUE(m_record.Append(nextFolder, MakeSet(1, MakeShot())));

    EXPECT_THAT(ReadText(m_file), StartsWith(START));
    EXPECT_EQ(ReadText(nextFolder / "sets.csv"), ReadText(m_file));
}

TEST_F(CSetRecordFileTest, shouldWriteTheValuesToTheDigitsThatTheyHave)
{
    SetShot shot = MakeShot();
    // More digits than a `double` can hold.
    shot.cameraTimeNs = 1'798'520'606'412'345'679;
    shot.exposureMs = 33.33367;
    shot.gainDb = 12.04;

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1234, shot)));

    EXPECT_EQ(ReadText(m_file), START + "1234,12MP_1,SERIAL1,/sets/12MP_1/SERIAL1-1.bmp,,2026-12-29T14:03:26.412+09:00,1,1798520606412345679,33.334,12.0\n");
}

TEST_F(CSetRecordFileTest, shouldLeaveOutTheTimeOfACameraThatFollowedNoClock)
{
    SetShot shot = MakeShot();
    shot.clockNumber = std::nullopt;
    shot.cameraTimeNs = std::nullopt;

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1, shot)));

    EXPECT_EQ(ReadText(m_file), START + "1,12MP_1,SERIAL1,/sets/12MP_1/SERIAL1-1.bmp,,2026-12-29T14:03:26.412+09:00,,,9.500,0.0\n");
}

TEST_F(CSetRecordFileTest, shouldTellWhyEachCameraWithoutAnImageIsMissing)
{
    const CameraDescriptor camera = MakeShot().camera;
    const SyncSet set{.number = 1,
                      .requestedAt = REQUESTED_AT,
                      .shots = {
                          SetShot{.camera = camera, .missing = MissingReason::NotConnected},
                          SetShot{.camera = camera, .missing = MissingReason::Inspecting},
                          SetShot{.camera = camera, .missing = MissingReason::NoImage}}};

    ASSERT_TRUE(m_record.Append(m_folder, set));

    EXPECT_EQ(ReadText(m_file), START + "1,12MP_1,SERIAL1,,NOT_CONNECTED,2026-12-29T14:03:26.412+09:00,,,,\n"
                                        "1,12MP_1,SERIAL1,,INSPECTING,2026-12-29T14:03:26.412+09:00,,,,\n"
                                        "1,12MP_1,SERIAL1,,NO_IMAGE,2026-12-29T14:03:26.412+09:00,,,,\n");
}

TEST_F(CSetRecordFileTest, shouldLeaveOutOnlyTheImageThatArrivedButCouldNotBeSaved)
{
    SetShot shot = MakeShot();
    shot.image.clear();
    shot.missing = MissingReason::NotSaved;

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1, shot)));

    EXPECT_EQ(ReadText(m_file), START + "1,12MP_1,SERIAL1,,NOT_SAVED,2026-12-29T14:03:26.412+09:00,1,5000000,9.500,0.0\n");
}

TEST_F(CSetRecordFileTest, shouldKeepEachTextInOneCell)
{
    SetShot shot = MakeShot();
    shot.camera = {.sSerialNumber = "SERIAL,1", .sModelName = "MODEL-12", .sTableName = "위, \"왼쪽\""};
    shot.image = "/사진/위, \"왼쪽\"/SERIAL,1-1.bmp";

    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1, shot)));

    EXPECT_EQ(ReadText(m_file), START + "1,\"위, \"\"왼쪽\"\"\",\"SERIAL,1\",\"/사진/위, \"\"왼쪽\"\"/SERIAL,1-1.bmp\",,2026-12-29T14:03:26.412+09:00,1,5000000,9.500,0.0\n");
}

TEST_F(CSetRecordFileTest, shouldTellThatTheFolderIsGoneInsteadOfCreatingIt)
{
    const std::filesystem::path gone = m_folder / "gone";

    const std::expected<void, StorageFailure> added = m_record.Append(gone, MakeSet(1, MakeShot()));

    ASSERT_FALSE(added.has_value());
    EXPECT_EQ(added.error().folder, gone);
    EXPECT_EQ(added.error().sCause, "cannot open " + (gone / "sets.csv").string() + ": No such file or directory");
    EXPECT_THAT(ListNames(m_folder), IsEmpty());
}

TEST_F(CSetRecordFileTest, shouldTellThatNotEverythingWasWritten)
{
    ASSERT_TRUE(m_record.Append(m_folder, MakeSet(1, MakeShot())));
    const std::string sBefore = ReadText(m_file);
    std::expected<void, StorageFailure> added;

    {
        const CFullDisk fullDisk{sBefore.size() + 10};
        added = m_record.Append(m_folder, MakeSet(2, MakeShot()));
    }

    ASSERT_FALSE(added.has_value());
    EXPECT_EQ(added.error().folder, m_folder);
    EXPECT_EQ(added.error().sCause, "cannot write " + m_file.string() + ": not everything was written: File too large");
    EXPECT_THAT(ReadText(m_file), StartsWith(sBefore));
}
