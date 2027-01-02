#include "SetListModel.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QAbstractItemModel>
#include <QByteArray>
#include <QCoreApplication>
#include <QList>
#include <QMetaObject>
#include <QMetaType>
#include <QModelIndex>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "ImageProvider.h"
#include "LocalTime.h"
#include "ScreenTestTools.h"
#include "SyncSet.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::UnorderedElementsAre;

static const std::filesystem::path FOLDER = "/images/2026-12-29_14-03-11";
static constexpr LocalTime REQUESTED_AT{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540, .iMillisecond = 412};

// A time of the size that cameras write.
static constexpr int64_t NOW_NS = 1'798'866'206'412'345'601;

/** @brief Make the camera that is named `Camera <number>` and has the serial number `SERIAL<number>`. */
static CameraDescriptor MakeCamera(int iNumber)
{
    return {.sSerialNumber = std::format("SERIAL{}", iNumber), .sModelName = "MODEL", .sTableName = std::format("Camera {}", iNumber)};
}

/** @brief Name the image file of the camera from `MakeCamera` in the set with the number 3. */
static std::filesystem::path GetFile(int iNumber)
{
    return FOLDER / std::format("Camera {}", iNumber) / std::format("SERIAL{}-3.bmp", iNumber);
}

/**
 * @brief Make the shot of a camera whose image was saved.
 * @param iNumber Number of the camera, each of which has an exposure time of its own.
 * @param lateNs Time from when the first camera started to expose to when this one did, in ns.
 * @param clockNumber Clock that the camera followed, or nothing for none.
 */
static SetShot MakeShot(int iNumber, int64_t lateNs = 0, std::optional<int> clockNumber = 1)
{
    const int64_t exposureNs = int64_t{10'000'000} * iNumber;
    return {.camera = MakeCamera(iNumber),
            .image = GetFile(iNumber),
            .missing = std::nullopt,
            .clockNumber = clockNumber,
            .cameraTimeNs = clockNumber ? std::optional{NOW_NS + lateNs + exposureNs} : std::nullopt,
            .exposureMs = 10.0 * iNumber,
            .gainDb = 0.0};
}

/** @brief Make the shot of a camera without an image. */
static SetShot MakeMissing(int iNumber, MissingReason reason = MissingReason::NotConnected)
{
    return {.camera = MakeCamera(iNumber), .image = {}, .missing = reason, .clockNumber = std::nullopt, .cameraTimeNs = std::nullopt, .exposureMs = std::nullopt, .gainDb = std::nullopt};
}

/** @brief Make the shot of a camera whose image arrived but could not be saved. */
static SetShot MakeUnsaved(int iNumber, int64_t lateNs = 0, int iClockNumber = 1)
{
    SetShot shot = MakeShot(iNumber, lateNs, iClockNumber);
    shot.image.clear();
    shot.missing = MissingReason::NotSaved;
    return shot;
}

/** @brief The sets of a window that hears of the camera workspace. */
class CSetListModelTest : public testing::Test
{
protected:
    CSetListModelTest()
    {
        // What the window reads when it hears of a change has to fit that change already.
        QObject::connect(&m_model, &CSetListModel::HeadChanged, [this] { m_heads.push_back(m_model.GetHeadText().toStdString()); });
        QObject::connect(&m_model, &CSetListModel::ViewedChanged, [this] { m_views.push_back(std::format("{} with {} images", m_model.GetViewedIndex(), m_model.GetViewedImages().size())); });
    }

    /** @brief Add a set while its capture goes on. */
    void AddSet(size_t number, std::vector<SetShot> shots)
    {
        m_events.OnSetAdded({.number = number, .requestedAt = REQUESTED_AT, .shots = std::move(shots)});
        QCoreApplication::processEvents();
    }

    /** @brief Tell which set is being captured, or that the capture is over. */
    void ChangeCapture(std::optional<size_t> capturingSetNumber)
    {
        m_events.OnCaptureChanged(capturingSetNumber);
        QCoreApplication::processEvents();
    }

    /** @brief Begin a new folder. */
    void ClearSets()
    {
        m_events.OnSetsCleared(FOLDER);
        QCoreApplication::processEvents();
    }

    /** @brief Read the value that QML gets for a set under the name of a role. */
    [[nodiscard]] QVariant GetValue(int iRow, const char* pszRole) const
    {
        return m_model.data(m_model.index(iRow), m_model.roleNames().key(pszRole, -1));
    }

    /** @brief Read a text of every set. */
    [[nodiscard]] std::vector<std::string> GetTexts(const char* pszRole) const
    {
        std::vector<std::string> texts;
        for (int iRow = 0; iRow < m_model.rowCount(); ++iRow)
        {
            texts.push_back(GetValue(iRow, pszRole).toString().toStdString());
        }
        return texts;
    }

    /** @brief Read a value of every image that is shown. */
    [[nodiscard]] std::vector<std::string> GetImageTexts(const char* pszName) const
    {
        std::vector<std::string> texts;
        for (const QVariant& image : m_model.GetViewedImages())
        {
            texts.push_back(image.toMap().value(pszName).toString().toStdString());
        }
        return texts;
    }

    CCameraEvents m_events;
    CSetListModel m_model{m_events};
    std::vector<std::string> m_heads; ///< Count of the sets each time that the head changed
    std::vector<std::string> m_views; ///< What was shown each time that it changed
};

TEST_F(CSetListModelTest, shouldGiveTheRolesOfTheDesignWithTheirTypes)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});

    std::vector<std::string> roles;
    for (const QByteArray& name : m_model.roleNames())
    {
        roles.push_back(std::format("{}: {}", name.toStdString(), GetValue(0, name.constData()).typeName()));
    }

    EXPECT_THAT(roles, UnorderedElementsAre("numberText: QString", "missingFlags: QList<bool>", "badgeText: QString", "badgeKind: QString"));
}

TEST_F(CSetListModelTest, shouldGiveNothingForASetOrARoleItDoesNotHave)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});

    EXPECT_FALSE(GetValue(1, "numberText").isValid());
    EXPECT_FALSE(GetValue(0, "unknown").isValid());
    EXPECT_EQ(m_model.rowCount(m_model.index(0)), 0);
}

TEST_F(CSetListModelTest, shouldAddEachNewSetAtTheEndWithoutTouchingTheOthers)
{
    std::vector<std::string> changes;
    QObject::connect(&m_model, &QAbstractItemModel::modelReset, [&changes] { changes.push_back("reset"); });
    QObject::connect(&m_model, &QAbstractItemModel::rowsInserted, [&changes](const QModelIndex&, int iFirst, int iLast) { changes.push_back(std::format("inserted {}-{}", iFirst, iLast)); });

    AddSet(1, {MakeShot(1), MakeShot(2)});
    AddSet(2, {MakeShot(1), MakeShot(2)});

    EXPECT_THAT(GetTexts("numberText"), ElementsAre("001", "002"));
    EXPECT_THAT(changes, ElementsAre("inserted 0-0", "inserted 1-1"));
}

TEST_F(CSetListModelTest, shouldNumberTheSetsWithAtLeastThreeDigits)
{
    for (const size_t number : {9, 99, 999, 1000})
    {
        AddSet(number, {MakeShot(1), MakeShot(2)});
    }

    EXPECT_THAT(GetTexts("numberText"), ElementsAre("009", "099", "999", "1000"));
}

TEST_F(CSetListModelTest, shouldTellForEachCameraWhetherItIsMissing)
{
    AddSet(1, {MakeMissing(1), MakeShot(2), MakeMissing(3, MissingReason::Inspecting), MakeShot(4), MakeMissing(5, MissingReason::NoImage), MakeUnsaved(6)});

    EXPECT_EQ(GetValue(0, "missingFlags").value<QList<bool>>(), (QList<bool>{true, false, true, false, true, true}));
}

TEST_F(CSetListModelTest, shouldShowTheSpreadInHundredthsOfAMillisecond)
{
    AddSet(1, {MakeShot(1, 0), MakeShot(2, 336'000), MakeShot(3, 120'000), MakeShot(4, 50'000)});
    // Exactly together is not the same as not measured.
    AddSet(2, {MakeShot(1, 0), MakeShot(2, 0)});

    EXPECT_THAT(GetTexts("badgeText"), ElementsAre("0.34ms", "0.00ms"));
    EXPECT_THAT(GetTexts("badgeKind"), ElementsAre("ok", "ok"));
}

TEST_F(CSetListModelTest, shouldMarkASpreadAboveTheTarget)
{
    AddSet(1, {MakeShot(1, 0), MakeShot(2, 1'000'000)});
    AddSet(2, {MakeShot(1, 0), MakeShot(2, 1'010'000)});
    // Above it only before the text rounds it.
    AddSet(3, {MakeShot(1, 0), MakeShot(2, 1'004'000)});

    EXPECT_THAT(GetTexts("badgeText"), ElementsAre("1.00ms", "1.01ms", "1.00ms"));
    EXPECT_THAT(GetTexts("badgeKind"), ElementsAre("ok", "ng", "ng"));
}

TEST_F(CSetListModelTest, shouldShowADashForASpreadThatCannotBeMeasured)
{
    AddSet(1, {MakeShot(1), MakeShot(2), MakeShot(3, 0, std::nullopt)});

    EXPECT_THAT(GetTexts("badgeText"), ElementsAre("—"));
    EXPECT_THAT(GetTexts("badgeKind"), ElementsAre("none"));
}

TEST_F(CSetListModelTest, shouldCountTheSavedImagesInPlaceOfTheSpreadWhenACameraIsMissing)
{
    AddSet(1, {MakeShot(1), MakeShot(2, 120'000), MakeMissing(3), MakeShot(4)});
    AddSet(2, {MakeShot(1), MakeUnsaved(2), MakeMissing(3, MissingReason::NoImage)});
    // A single image has no spread that could be measured either.
    AddSet(3, {MakeShot(1), MakeMissing(2)});

    EXPECT_THAT(GetTexts("badgeText"), ElementsAre("3대만", "1대만", "1대만"));
    EXPECT_THAT(GetTexts("badgeKind"), ElementsAre("ng", "ng", "ng"));
}

TEST_F(CSetListModelTest, shouldCountTheSetsInTheHead)
{
    EXPECT_EQ(m_model.GetHeadText().toStdString(), "동시 촬영 묶음 0개");
    EXPECT_EQ(m_model.GetWorstText().toStdString(), "");
    EXPECT_EQ(m_model.GetSplitText().toStdString(), "");

    AddSet(1, {MakeShot(1), MakeShot(2)});
    AddSet(2, {MakeShot(1), MakeMissing(2)});

    EXPECT_THAT(m_heads, ElementsAre("동시 촬영 묶음 1개", "동시 촬영 묶음 2개"));
}

TEST_F(CSetListModelTest, shouldTellTheLargestSpreadOfTheSetsWithoutAMissingCamera)
{
    AddSet(1, {MakeShot(1), MakeShot(2, 120'000)});
    AddSet(2, {MakeShot(1), MakeShot(2, 480'000)});
    AddSet(3, {MakeShot(1), MakeShot(2, 340'000)});
    AddSet(4, {MakeShot(1), MakeShot(2, 0, std::nullopt)});
    AddSet(5, {MakeShot(1), MakeShot(2, 900'000), MakeMissing(3)});
    AddSet(6, {MakeShot(1), MakeUnsaved(2, 900'000)});

    EXPECT_EQ(m_model.GetWorstText().toStdString(), "촬영 시각의 차이 가장 큰 값 <b>0.48ms</b> · 목표 1ms 이하");
}

TEST_F(CSetListModelTest, shouldShowADashInTheHeadAsLongAsNoSpreadCouldBeMeasured)
{
    AddSet(1, {MakeShot(1), MakeShot(2, 0, std::nullopt)});
    AddSet(2, {MakeShot(1), MakeShot(2, 120'000), MakeMissing(3)});
    EXPECT_EQ(m_model.GetWorstText().toStdString(), "촬영 시각의 차이 가장 큰 값 <b>—</b> · 목표 1ms 이하");

    AddSet(3, {MakeShot(1), MakeShot(2)});
    EXPECT_EQ(m_model.GetWorstText().toStdString(), "촬영 시각의 차이 가장 큰 값 <b>0.00ms</b> · 목표 1ms 이하");
}

TEST_F(CSetListModelTest, shouldTellThatCamerasWithDifferentClocksAreNotComparedOnlyForSetsWithoutAMissingCamera)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});
    AddSet(2, {MakeShot(1, 0, 1), MakeShot(2, 0, 2), MakeMissing(3)});
    AddSet(3, {MakeShot(1, 0, 1), MakeUnsaved(2, 0, 2)});
    EXPECT_EQ(m_model.GetSplitText().toStdString(), "");

    AddSet(4, {MakeShot(1, 0, 1), MakeShot(2, 0, 2)});
    AddSet(5, {MakeShot(1), MakeShot(2)});
    EXPECT_EQ(m_model.GetSplitText().toStdString(), "시계가 다른 카메라 사이는 재지 못함");
}

TEST_F(CSetListModelTest, shouldShowTheSavedImagesOfASetInTheOrderOfTheCameras)
{
    SetShot unnamed = MakeShot(4);
    unnamed.camera.sTableName.clear();
    AddSet(1, {MakeShot(8), MakeShot(9)});
    AddSet(3, {MakeShot(2), MakeMissing(5), MakeShot(1), MakeUnsaved(3), unnamed});

    EXPECT_EQ(m_model.GetViewedIndex(), -1);
    EXPECT_THAT(m_model.GetViewedImages(), IsEmpty());
    m_model.View(1);

    EXPECT_EQ(m_model.GetViewedIndex(), 1);
    EXPECT_THAT(GetImageTexts("source"), ElementsAre(MakeImageUrl(GetFile(2)).toString().toStdString(), MakeImageUrl(GetFile(1)).toString().toStdString(), MakeImageUrl(GetFile(4)).toString().toStdString()));
    EXPECT_EQ(m_model.GetViewedImages().front().toMap().value("source").typeId(), QMetaType::QUrl);
    EXPECT_THAT(GetImageTexts("name"), ElementsAre("Camera 2", "Camera 1", "MODEL (SERIAL4)"));
    EXPECT_THAT(GetImageTexts("caption"), ElementsAre("묶음 003 · 14:03:26.412", "묶음 003 · 14:03:26.412", "묶음 003 · 14:03:26.412"));
}

TEST_F(CSetListModelTest, shouldWriteEveryPartOfTheTimeOfASetWithAllItsDigits)
{
    m_events.OnSetAdded({.number = 12, .requestedAt = {.iYear = 2027, .iMonth = 1, .iDay = 2, .iHour = 9, .iMinute = 5, .iSecond = 7, .iUtcOffsetMinutes = 540, .iMillisecond = 8}, .shots = {MakeShot(1)}});
    QCoreApplication::processEvents();

    m_model.View(0);

    EXPECT_THAT(GetImageTexts("caption"), ElementsAre("묶음 012 · 09:05:07.008"));
}

TEST_F(CSetListModelTest, shouldTellWhichSetIsShownAndHowManyImagesItHas)
{
    AddSet(1, {MakeShot(1), MakeShot(2), MakeShot(3), MakeShot(4)});
    AddSet(3, {MakeShot(1), MakeMissing(2), MakeShot(3), MakeUnsaved(4)});
    EXPECT_EQ(m_model.GetViewedText().toStdString(), "");

    m_model.View(0);
    EXPECT_EQ(m_model.GetViewedText().toStdString(), "묶음 001의 이미지 4장");

    m_model.View(1);
    EXPECT_EQ(m_model.GetViewedText().toStdString(), "묶음 003의 이미지 2장");

    m_model.ShowLive();
    EXPECT_EQ(m_model.GetViewedText().toStdString(), "");
}

TEST_F(CSetListModelTest, shouldTellOnceWhenAnotherSetOrTheLiveVideosAreShown)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});
    AddSet(2, {MakeShot(1), MakeShot(2), MakeShot(3)});

    m_model.ShowLive();
    EXPECT_THAT(m_views, IsEmpty());

    m_model.View(1);
    m_model.View(1);
    m_model.View(0);
    m_model.ShowLive();
    m_model.ShowLive();

    EXPECT_THAT(m_views, ElementsAre("1 with 3 images", "0 with 2 images", "-1 with 0 images"));
}

TEST_F(CSetListModelTest, shouldKeepWhatIsShownWhenThereIsNoSetAtAPosition)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});
    m_model.View(0);

    m_model.View(-1);
    m_model.View(1);

    EXPECT_EQ(m_model.GetViewedIndex(), 0);
    EXPECT_THAT(m_views, ElementsAre("0 with 2 images"));
}

TEST_F(CSetListModelTest, shouldGoBackToTheLiveVideosOnlyWhenTheCaptureIsOver)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});
    m_model.View(0);

    ChangeCapture(2);
    AddSet(2, {MakeShot(1), MakeShot(2)});
    EXPECT_EQ(m_model.GetViewedIndex(), 0);

    ChangeCapture(std::nullopt);
    EXPECT_EQ(m_model.GetViewedIndex(), -1);
}

TEST_F(CSetListModelTest, shouldGoBackToTheLiveVideosAlsoWhenTheCaptureGaveNoSet)
{
    AddSet(1, {MakeShot(1), MakeShot(2)});
    m_model.View(0);

    ChangeCapture(2);
    ChangeCapture(std::nullopt);

    EXPECT_EQ(m_model.GetViewedIndex(), -1);
    EXPECT_THAT(GetTexts("numberText"), ElementsAre("001"));
}

TEST_F(CSetListModelTest, shouldBeginAnewWithANewFolder)
{
    AddSet(1, {MakeShot(1, 0, 1), MakeShot(2, 0, 2), MakeShot(3, 480'000, 2)});
    AddSet(2, {MakeShot(1), MakeShot(2)});
    m_model.View(1);
    m_views.clear();
    m_heads.clear();
    // A view that hears of the empty list must not find a set in it that is shown.
    std::vector<int> viewedIndexes;
    QObject::connect(&m_model, &QAbstractItemModel::modelReset, [this, &viewedIndexes] { viewedIndexes.push_back(m_model.GetViewedIndex()); });

    ClearSets();
    EXPECT_EQ(m_model.rowCount(), 0);
    EXPECT_THAT(viewedIndexes, ElementsAre(-1));
    EXPECT_THAT(m_views, ElementsAre("-1 with 0 images"));
    EXPECT_THAT(m_heads, ElementsAre("동시 촬영 묶음 0개"));
    EXPECT_EQ(m_model.GetWorstText().toStdString(), "");
    EXPECT_EQ(m_model.GetSplitText().toStdString(), "");

    AddSet(1, {MakeShot(1), MakeShot(2, 120'000)});
    EXPECT_THAT(GetTexts("numberText"), ElementsAre("001"));
    EXPECT_EQ(m_model.GetWorstText().toStdString(), "촬영 시각의 차이 가장 큰 값 <b>0.12ms</b> · 목표 1ms 이하");
}

TEST_F(CSetListModelTest, shouldShowTheSetsAndTheImagesInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(Instantiator {
        required property SetListModel sets
        readonly property string head: [sets.headText, sets.worstText, sets.splitText].join(" | ")
        readonly property string images: `${sets.viewedIndex}: ${sets.viewedText}: ` + sets.viewedImages.map(image => `${image.name} (${image.caption})`).join(", ")
        model: sets
        delegate: QtObject {
            required property string numberText
            required property list<bool> missingFlags
            required property string badgeText
            required property string badgeKind
            readonly property string line: [numberText, missingFlags.map(missing => missing ? "-" : "+").join(""), badgeText, badgeKind].join(" | ")
        }
        function show(): string { return [head, images].concat(Array.from({ length: count }, (_, i) => objectAt(i).line)).join("\n") }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"sets", QVariant::fromValue(&m_model)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto show = [&pObject] {
        QString shown;
        EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "show", qReturnArg(shown)));
        return shown.toStdString();
    };

    AddSet(1, {MakeShot(1, 0, 1), MakeShot(2, 0, 2), MakeShot(3, 340'000, 2)});
    AddSet(2, {MakeShot(1), MakeMissing(2), MakeShot(3)});
    EXPECT_EQ(show(), "동시 촬영 묶음 2개 | 촬영 시각의 차이 가장 큰 값 <b>0.34ms</b> · 목표 1ms 이하 | 시계가 다른 카메라 사이는 재지 못함\n"
                      "-1: : \n"
                      "001 | +++ | 0.34ms | ok\n"
                      "002 | +-+ | 2대만 | ng");

    ASSERT_TRUE(QMetaObject::invokeMethod(&m_model, "View", 1));
    EXPECT_THAT(show(), HasSubstr("\n1: 묶음 002의 이미지 2장: Camera 1 (묶음 002 · 14:03:26.412), Camera 3 (묶음 002 · 14:03:26.412)\n"));

    ASSERT_TRUE(QMetaObject::invokeMethod(&m_model, "ShowLive"));
    EXPECT_THAT(show(), HasSubstr("\n-1: : \n"));
}

TEST(SetListModelTest, shouldBeMadeOnlyInCpp)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "SetListModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
