#include "ImageList.h"

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeImageFolder.h"
#include "IImageFolder.h"
#include "InspectionItem.h"

using testing::ElementsAre;
using testing::IsEmpty;

static const std::filesystem::path FOLDER = "/datasets/metal_nut";

/** @brief One line of the list as far as the folder decides it. */
struct NameWithTruth
{
    std::string sName;          ///< Name in the list
    std::optional<Truth> truth; ///< What the part really is
    bool operator==(const NameWithTruth&) const = default;
};

/** @brief Find the images among files; nothing when that fails. */
static std::optional<std::vector<std::filesystem::path>> FindAmong(const std::vector<std::filesystem::path>& files)
{
    CFakeImageFolder lister;
    lister.SetFiles(FOLDER, files);
    const std::expected<std::vector<std::filesystem::path>, ListFailure> found = images::Find(lister, FOLDER, {});
    return found ? std::optional{*found} : std::nullopt;
}

/** @brief Make the list of files and read what the truth of each is. */
static std::vector<NameWithTruth> ReadTruths(const std::vector<std::filesystem::path>& files)
{
    CFakeImageFolder lister;
    lister.SetFiles(FOLDER, files);
    const std::expected<std::vector<InspectionItem>, ListFailure> items = images::MakeDatasetItems(lister, FOLDER, {});
    std::vector<NameWithTruth> truths;
    for (const InspectionItem& item : items.value())
    {
        truths.push_back({.sName = item.sName, .truth = item.truth});
    }

    return truths;
}

TEST(ImageListTest, shouldFindImagesByTheirExtension)
{
    EXPECT_THAT(FindAmong({"1.png", "2.jpg", "3.jpeg", "4.bmp", "5.tif", "6.tiff"}),
                testing::Optional(ElementsAre("1.png", "2.jpg", "3.jpeg", "4.bmp", "5.tif", "6.tiff")));
}

TEST(ImageListTest, shouldFindImagesWhateverTheCaseOfTheExtension)
{
    EXPECT_THAT(FindAmong({"1.PNG", "2.Jpg", "3.JPEG", "4.bMP", "5.TIF", "6.tifF"}),
                testing::Optional(ElementsAre("1.PNG", "2.Jpg", "3.JPEG", "4.bMP", "5.TIF", "6.tifF")));
}

TEST(ImageListTest, shouldLeaveOutOtherFiles)
{
    EXPECT_THAT(FindAmong({"a.txt", "b.gif", "c.png.bak", "d.jp", "e.pngx", "f.jpeg2", "png", "g.", "tif/h", "i.png/j.csv", "k.webp"}),
                testing::Optional(IsEmpty()));
}

TEST(ImageListTest, shouldLookOnlyAtTheLastExtension)
{
    EXPECT_THAT(FindAmong({"nut.v2.png", "nut.png.png", "2026.12.28/nut.bmp"}),
                testing::Optional(ElementsAre("2026.12.28/nut.bmp", "nut.png.png", "nut.v2.png")));
}

TEST(ImageListTest, shouldSortThePathsFromTheFolderByName)
{
    EXPECT_THAT(FindAmong({"scratch/1.png", "bent/10.png", "10.png", "Color/01.png", "bent/2.png", "2.png", "Color/1.png", "bent/deep/3.png"}),
                testing::Optional(ElementsAre("2.png", "10.png", "bent/2.png", "bent/10.png", "bent/deep/3.png", "Color/1.png", "Color/01.png", "scratch/1.png")));
}

TEST(ImageListTest, shouldKeepImagesWhoseNamesDifferOnlyInCaseOrZeros)
{
    const std::optional<std::vector<std::filesystem::path>> found = FindAmong({"nut1.png", "NUT1.png", "nut01.png", "nut1.PNG"});

    EXPECT_THAT(found, testing::Optional(testing::UnorderedElementsAre("nut1.png", "NUT1.png", "nut01.png", "nut1.PNG")));
}

TEST(ImageListTest, shouldFailWhenTheFolderIsUnreadable)
{
    const CFakeImageFolder lister;

    EXPECT_EQ(images::Find(lister, FOLDER, {}), std::unexpected{ListFailure::Unreadable});
    const std::expected<std::vector<InspectionItem>, ListFailure> items = images::MakeDatasetItems(lister, FOLDER, {});
    ASSERT_FALSE(items.has_value());
    EXPECT_EQ(items.error(), ListFailure::Unreadable);
}

TEST(ImageListTest, shouldStopWhileTheFolderIsListed)
{
    CFakeImageFolder lister;
    lister.SetFiles(FOLDER, {"1.png"});
    std::stop_source stopSource;
    lister.SetOnList([&stopSource] { stopSource.request_stop(); });

    EXPECT_EQ(images::Find(lister, FOLDER, stopSource.get_token()), std::unexpected{ListFailure::Stopped});
    const std::expected<std::vector<InspectionItem>, ListFailure> items = images::MakeDatasetItems(lister, FOLDER, stopSource.get_token());
    ASSERT_FALSE(items.has_value());
    EXPECT_EQ(items.error(), ListFailure::Stopped);
}

TEST(ImageListTest, shouldStopWithinASecondWhileSortingManyFiles)
{
    // Sorting this many takes well over a second, and a stop after a third of a second falls into it.
    constexpr size_t FILE_COUNT = 2'000'000;
    std::vector<std::filesystem::path> files;
    files.reserve(FILE_COUNT);
    for (size_t i = 0; i < FILE_COUNT; ++i)
    {
        // Steps of a prime number visit every number once, far from their order.
        files.emplace_back("part_number_" + std::to_string(i * 7'919 % FILE_COUNT) + ".png");
    }
    CFakeImageFolder lister;
    lister.SetFiles(FOLDER, std::move(files));
    std::stop_source stopSource;
    std::chrono::steady_clock::time_point stoppedAt;
    std::jthread stopper;
    lister.SetOnList([&stopSource, &stoppedAt, &stopper] {
        stopper = std::jthread{[&stopSource, &stoppedAt] {
            std::this_thread::sleep_for(std::chrono::milliseconds{300});
            stoppedAt = std::chrono::steady_clock::now();
            stopSource.request_stop();
        }};
    });

    const std::expected<std::vector<std::filesystem::path>, ListFailure> found = images::Find(lister, FOLDER, stopSource.get_token());
    const std::chrono::steady_clock::time_point returnedAt = std::chrono::steady_clock::now();
    stopper.join();

    ASSERT_FALSE(found.has_value());
    EXPECT_EQ(found.error(), ListFailure::Stopped);
    EXPECT_LT(returnedAt - stoppedAt, std::chrono::seconds{1});
}

TEST(ImageListTest, shouldMakeAListThatIsNotInspected)
{
    CFakeImageFolder lister;
    lister.SetFiles(FOLDER, {"bent/10.png", "notes.txt", "bent/2.PNG"});

    const std::expected<std::vector<InspectionItem>, ListFailure> items = images::MakeDatasetItems(lister, FOLDER, {});

    ASSERT_TRUE(items.has_value());
    ASSERT_EQ(items->size(), 2U);
    EXPECT_EQ(items->front().file, "/datasets/metal_nut/bent/2.PNG");
    EXPECT_EQ(items->front().sName, "bent/2.PNG");
    EXPECT_EQ(items->back().file, "/datasets/metal_nut/bent/10.png");
    EXPECT_EQ(items->back().sName, "bent/10.png");
    for (const InspectionItem& item : *items)
    {
        EXPECT_FALSE(item.capturedAt.has_value());
        EXPECT_FALSE(item.result.has_value());
    }
}

TEST(ImageListTest, shouldMakeAnEmptyListWithoutImages)
{
    EXPECT_THAT(ReadTruths({"notes.txt"}), IsEmpty());
}

TEST(ImageListTest, shouldKnowTheTruthFromTheFolderGood)
{
    EXPECT_THAT(ReadTruths({"bent/1.png", "bent/good/2.png", "good/1.png", "good/bent/2.png", "scratch/1.png"}),
                ElementsAre(NameWithTruth{"bent/1.png", Truth::Defect},
                            NameWithTruth{"bent/good/2.png", Truth::Defect},
                            NameWithTruth{"good/1.png", Truth::Good},
                            NameWithTruth{"good/bent/2.png", Truth::Good},
                            NameWithTruth{"scratch/1.png", Truth::Defect}));
}

TEST(ImageListTest, shouldNotKnowTheTruthOfAnImageRightInTheFolder)
{
    EXPECT_THAT(ReadTruths({"1.png", "good.png", "good/1.png"}),
                ElementsAre(NameWithTruth{"1.png", std::nullopt},
                            NameWithTruth{"good.png", std::nullopt},
                            NameWithTruth{"good/1.png", Truth::Good}));
}

TEST(ImageListTest, shouldNotKnowTheTruthWithoutTheFolderGood)
{
    EXPECT_THAT(ReadTruths({"1.png", "bent/1.png", "goods/1.png", "train/good/1.png"}),
                ElementsAre(NameWithTruth{"1.png", std::nullopt},
                            NameWithTruth{"bent/1.png", std::nullopt},
                            NameWithTruth{"goods/1.png", std::nullopt},
                            NameWithTruth{"train/good/1.png", std::nullopt}));
}

TEST(ImageListTest, shouldNotKnowTheTruthWhenTheFolderGoodHasNoImages)
{
    EXPECT_THAT(ReadTruths({"bent/1.png", "good/notes.txt"}), ElementsAre(NameWithTruth{"bent/1.png", std::nullopt}));
}
