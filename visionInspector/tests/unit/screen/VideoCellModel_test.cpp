#include "VideoCellModel.h"

#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QAbstractItemModel>
#include <QByteArray>
#include <QCoreApplication>
#include <QList>
#include <QMetaObject>
#include <QModelIndex>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraRow.h"
#include "CameraStatus.h"
#include "FrameRouter.h"
#include "ScreenTestTools.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::UnorderedElementsAre;

static const std::string LOST_TEXT = "연결 끊김\n다시 연결하는 중";
static const std::string INSPECTING_TEXT = "검사 작업 공간이 쓰는 중\n검사가 멈추면 영상이 다시 나옵니다";

/** @brief Make the line of a camera, which is named `Camera <number>` and has the serial number `SERIAL<number>`. */
static CameraRow MakeRow(int iNumber, CameraStatus status, bool bChecked = true)
{
    const CameraDescriptor camera{.sSerialNumber = std::format("SERIAL{}", iNumber), .sModelName = "MODEL", .sTableName = std::format("Camera {}", iNumber)};
    return {.camera = camera, .iPortNumber = 1, .status = status, .bChecked = bChecked, .format = std::nullopt};
}

/** @brief Tell how well the images of the camera from `MakeRow` arrive. */
static CameraStats MakeStats(int iNumber, double receivedPerSecond, uint64_t lostCount = 0)
{
    return {.sSerialNumber = std::format("SERIAL{}", iNumber), .receivedPerSecond = receivedPerSecond, .lostCount = lostCount};
}

/**
 * @brief Collect what a model tells its views from now on: where cells came or went, and which roles of which cells changed.
 * @param model Model to listen to.
 * @param changes Gets the changes, and must outlive the model.
 */
static void RecordChanges(const CVideoCellModel& model, std::vector<std::string>& changes)
{
    QObject::connect(&model, &QAbstractItemModel::modelReset, [&changes] { changes.push_back("reset"); });
    QObject::connect(&model, &QAbstractItemModel::rowsInserted, [&changes](const QModelIndex&, int iFirst, int iLast) { changes.push_back(std::format("inserted {}-{}", iFirst, iLast)); });
    QObject::connect(&model, &QAbstractItemModel::rowsRemoved, [&changes](const QModelIndex&, int iFirst, int iLast) { changes.push_back(std::format("removed {}-{}", iFirst, iLast)); });
    QObject::connect(&model, &QAbstractItemModel::dataChanged, [&model, &changes](const QModelIndex& first, const QModelIndex& last, const QList<int>& roles) {
        std::string sChange = std::format("changed {}-{}:", first.row(), last.row());
        for (const int iRole : roles)
        {
            sChange += " " + model.roleNames().value(iRole).toStdString();
        }
        changes.push_back(sChange);
    });
}

/** @brief The cells of a window that hears of the camera workspace. */
class CVideoCellModelTest : public testing::Test
{
protected:
    /** @brief Change the list of cameras and let the cells follow. */
    void ShowRows(const std::vector<CameraRow>& rows)
    {
        m_events.OnRosterChanged(rows, std::nullopt);
        QCoreApplication::processEvents();
    }

    /** @brief Tell how well the images arrive and let the cells follow. */
    void ShowStats(const std::vector<CameraStats>& cameras)
    {
        m_events.OnStats(cameras, {});
        QCoreApplication::processEvents();
    }

    /** @brief Let an image of the camera from `MakeRow` arrive. */
    void SendImage(int iNumber)
    {
        m_router.OnFrame(std::format("SERIAL{}", iNumber), cv::Mat(2, 4, CV_8UC1, cv::Scalar::all(90)));
    }

    /** @brief Tell whether the router has an image of the camera from `MakeRow`. */
    [[nodiscard]] bool HasImage(int iNumber) const
    {
        return !m_router.GetLatest(std::format("SERIAL{}", iNumber)).empty();
    }

    /** @brief Read the value that QML gets for a cell under the name of a role. */
    [[nodiscard]] QVariant GetValue(int iCell, const char* pszRole) const
    {
        return m_model.data(m_model.index(iCell), m_model.roleNames().key(pszRole, -1));
    }

    /** @brief Read a text of a cell. */
    [[nodiscard]] std::string GetText(int iCell, const char* pszRole) const
    {
        return GetValue(iCell, pszRole).toString().toStdString();
    }

    /** @brief Read a text of every cell. */
    [[nodiscard]] std::vector<std::string> GetTexts(const char* pszRole) const
    {
        std::vector<std::string> texts;
        for (int iCell = 0; iCell < m_model.rowCount(); ++iCell)
        {
            texts.push_back(GetText(iCell, pszRole));
        }
        return texts;
    }

    CCameraEvents m_events;
    CFrameRouter m_router;
    CVideoCellModel m_model{m_events, m_router};
};

TEST_F(CVideoCellModelTest, shouldGiveTheRolesOfTheDesignWithTheirTypes)
{
    ShowRows({MakeRow(1, CameraStatus::Connected)});

    std::vector<std::string> roles;
    for (const QByteArray& name : m_model.roleNames())
    {
        roles.push_back(std::format("{}: {}", name.toStdString(), GetValue(0, name.constData()).typeName()));
    }

    EXPECT_THAT(roles, UnorderedElementsAre("serial: QString", "name: QString", "rateText: QString", "lostText: QString", "overlayText: QString", "overlayKind: QString"));
}

TEST_F(CVideoCellModelTest, shouldGiveNothingForACellOrARoleItDoesNotHave)
{
    ShowRows({MakeRow(1, CameraStatus::Connected)});

    EXPECT_FALSE(GetValue(1, "name").isValid());
    EXPECT_FALSE(GetValue(0, "unknown").isValid());
    EXPECT_EQ(m_model.rowCount(m_model.index(0)), 0);
}

TEST_F(CVideoCellModelTest, shouldHaveACellForEveryCheckedCameraWithAVideoInTheOrderOfTheList)
{
    EXPECT_EQ(m_model.rowCount(), 0);

    ShowRows({MakeRow(1, CameraStatus::Found, false),
              MakeRow(2, CameraStatus::Inspecting),
              MakeRow(3, CameraStatus::Connecting),
              MakeRow(4, CameraStatus::Connected),
              MakeRow(5, CameraStatus::InUse, false),
              MakeRow(6, CameraStatus::Lost),
              MakeRow(7, CameraStatus::Inspecting, false),
              MakeRow(8, CameraStatus::Connected)});

    EXPECT_THAT(GetTexts("serial"), ElementsAre("SERIAL2", "SERIAL4", "SERIAL6", "SERIAL8"));
    EXPECT_THAT(GetTexts("name"), ElementsAre("Camera 2", "Camera 4", "Camera 6", "Camera 8"));
}

TEST_F(CVideoCellModelTest, shouldNameACameraThatIsNotInTheTableLikeTheList)
{
    CameraRow row = MakeRow(1, CameraStatus::Connected);
    row.camera.sTableName.clear();

    ShowRows({row});

    EXPECT_THAT(GetTexts("name"), ElementsAre("MODEL (SERIAL1)"));
}

TEST_F(CVideoCellModelTest, shouldAddAndRemoveOnlyTheCellsThatDiffer)
{
    ShowRows({MakeRow(2, CameraStatus::Connected), MakeRow(4, CameraStatus::Connected)});
    std::vector<std::string> changes;
    RecordChanges(m_model, changes);

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected), MakeRow(4, CameraStatus::Connected), MakeRow(5, CameraStatus::Connected)});
    EXPECT_THAT(GetTexts("serial"), ElementsAre("SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5"));
    EXPECT_THAT(changes, ElementsAre("inserted 0-0", "inserted 2-2", "inserted 4-4"));

    changes.clear();
    ShowRows({MakeRow(1, CameraStatus::Found, false), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected), MakeRow(4, CameraStatus::Found, false), MakeRow(5, CameraStatus::Connected)});
    EXPECT_THAT(GetTexts("serial"), ElementsAre("SERIAL2", "SERIAL3", "SERIAL5"));
    EXPECT_THAT(changes, ElementsAre("removed 3-3", "removed 0-0"));
}

TEST_F(CVideoCellModelTest, shouldCoverTheVideoThatStoppedWithTheReason)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected)});
    EXPECT_THAT(GetTexts("overlayText"), ElementsAre("", "", ""));
    EXPECT_THAT(GetTexts("overlayKind"), ElementsAre("", "", ""));
    std::vector<std::string> changes;
    RecordChanges(m_model, changes);

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Lost), MakeRow(3, CameraStatus::Inspecting)});
    EXPECT_THAT(GetTexts("overlayText"), ElementsAre("", LOST_TEXT, INSPECTING_TEXT));
    EXPECT_THAT(GetTexts("overlayKind"), ElementsAre("", "lost", "inspecting"));
    EXPECT_THAT(changes, ElementsAre("changed 1-1: overlayText overlayKind", "changed 2-2: overlayText overlayKind"));

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected)});
    EXPECT_THAT(GetTexts("overlayText"), ElementsAre("", "", ""));
    EXPECT_THAT(GetTexts("overlayKind"), ElementsAre("", "", ""));
}

TEST_F(CVideoCellModelTest, shouldShowTheImagesPerSecondWithOneDecimal)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected), MakeRow(4, CameraStatus::Connected)});
    // Nothing was counted yet, which is not the same as no images.
    EXPECT_THAT(GetTexts("rateText"), ElementsAre("", "", "", ""));

    ShowStats({MakeStats(1, 0.0), MakeStats(2, 3.0), MakeStats(3, 11.96), MakeStats(4, 1000.5)});

    EXPECT_THAT(GetTexts("rateText"), ElementsAre("0.0장/초", "3.0장/초", "12.0장/초", "1000.5장/초"));
}

TEST_F(CVideoCellModelTest, shouldCountTheImagesThatDidNotArriveOnlyWhenThereAreAny)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});

    ShowStats({MakeStats(1, 3.0, 0), MakeStats(2, 3.0, 12345)});
    EXPECT_THAT(GetTexts("lostText"), ElementsAre("", "받지 못함 12345장"));

    ShowStats({MakeStats(1, 3.0, 1), MakeStats(2, 3.0, 0)});
    EXPECT_THAT(GetTexts("lostText"), ElementsAre("받지 못함 1장", ""));
}

TEST_F(CVideoCellModelTest, shouldChangeOnlyTheTextsThatDiffer)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected)});
    ShowStats({MakeStats(1, 3.0), MakeStats(2, 3.0), MakeStats(3, 3.0)});
    std::vector<std::string> changes;
    RecordChanges(m_model, changes);

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected), MakeRow(3, CameraStatus::Connected)});
    ShowStats({MakeStats(1, 3.04), MakeStats(2, 3.0), MakeStats(3, 3.0)});
    EXPECT_THAT(changes, IsEmpty());

    ShowStats({MakeStats(1, 3.0), MakeStats(2, 3.0, 5), MakeStats(3, 2.5)});
    EXPECT_THAT(changes, ElementsAre("changed 1-1: lostText", "changed 2-2: rateText"));

    changes.clear();
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Lost), MakeRow(3, CameraStatus::Connected)});
    EXPECT_THAT(changes, ElementsAre("changed 1-1: rateText lostText overlayText overlayKind"));
}

TEST_F(CVideoCellModelTest, shouldCountNothingWhileTheVideoIsCovered)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});
    ShowStats({MakeStats(1, 3.0, 5), MakeStats(2, 3.0, 5)});

    ShowRows({MakeRow(1, CameraStatus::Lost), MakeRow(2, CameraStatus::Inspecting)});
    EXPECT_THAT(GetTexts("rateText"), ElementsAre("", ""));
    EXPECT_THAT(GetTexts("lostText"), ElementsAre("", ""));

    // Another thread may have counted before the list changed, and tells it afterwards. The third camera has lost its cell meanwhile.
    ShowStats({MakeStats(1, 3.0, 5), MakeStats(2, 3.0, 5), MakeStats(3, 3.0, 5)});
    EXPECT_THAT(GetTexts("rateText"), ElementsAre("", ""));
    EXPECT_THAT(GetTexts("lostText"), ElementsAre("", ""));

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});
    EXPECT_THAT(GetTexts("rateText"), ElementsAre("", ""));
    ShowStats({MakeStats(1, 1.0), MakeStats(2, 2.0, 5)});
    EXPECT_THAT(GetTexts("rateText"), ElementsAre("1.0장/초", "2.0장/초"));
    EXPECT_THAT(GetTexts("lostText"), ElementsAre("", "받지 못함 5장"));
}

TEST_F(CVideoCellModelTest, shouldForgetTheImageOfACellThatGoesAway)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});
    SendImage(1);
    SendImage(2);

    ShowRows({MakeRow(1, CameraStatus::Found, false), MakeRow(2, CameraStatus::Connected)});

    EXPECT_FALSE(HasImage(1));
    EXPECT_TRUE(HasImage(2));
}

TEST_F(CVideoCellModelTest, shouldKeepTheLastImageWhileTheVideoIsCovered)
{
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});
    SendImage(1);
    SendImage(2);

    ShowRows({MakeRow(1, CameraStatus::Lost), MakeRow(2, CameraStatus::Inspecting)});
    EXPECT_TRUE(HasImage(1));
    EXPECT_TRUE(HasImage(2));

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});
    EXPECT_TRUE(HasImage(1));
    EXPECT_TRUE(HasImage(2));
}

TEST_F(CVideoCellModelTest, shouldNotShowAnImageFromTheConnectionBefore)
{
    ShowRows({MakeRow(1, CameraStatus::Connected)});
    ShowRows({MakeRow(1, CameraStatus::Found, false)});
    // The camera disconnects only after its cell went away.
    SendImage(1);

    ShowRows({MakeRow(1, CameraStatus::Connecting)});
    EXPECT_FALSE(HasImage(1));

    ShowRows({MakeRow(1, CameraStatus::Connected)});
    EXPECT_FALSE(HasImage(1));
}

TEST_F(CVideoCellModelTest, shouldKeepTheFirstImageThatArrivesBeforeTheCell)
{
    ShowRows({MakeRow(1, CameraStatus::Connecting), MakeRow(2, CameraStatus::Found, false)});
    // The camera shoots before the list calls it connected. Its next image can take a second.
    SendImage(1);

    ShowRows({MakeRow(1, CameraStatus::Connecting), MakeRow(2, CameraStatus::Connecting)});
    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connecting)});

    EXPECT_TRUE(HasImage(1));
}

TEST_F(CVideoCellModelTest, shouldChangeTheTextsInQmlWithoutMakingACellAgain)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(Instantiator {
        required property VideoCellModel cells
        property int made: 0
        model: cells
        delegate: QtObject {
            required property string serial
            required property string name
            required property string rateText
            required property string lostText
            required property string overlayText
            required property string overlayKind
            readonly property string line: [serial, name, rateText, lostText, overlayText.replace("\n", " / "), overlayKind].join(" | ")
        }
        onObjectAdded: made++
        function show(): string { return [`${made} made`].concat(Array.from({ length: count }, (_, i) => objectAt(i).line)).join("\n") }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"cells", QVariant::fromValue(&m_model)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto show = [&pObject] {
        QString shown;
        EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "show", qReturnArg(shown)));
        return shown.toStdString();
    };

    ShowRows({MakeRow(1, CameraStatus::Connected), MakeRow(2, CameraStatus::Connected)});
    ShowStats({MakeStats(1, 3.0), MakeStats(2, 12.0, 37)});
    EXPECT_EQ(show(), "2 made\n"
                      "SERIAL1 | Camera 1 | 3.0장/초 |  |  | \n"
                      "SERIAL2 | Camera 2 | 12.0장/초 | 받지 못함 37장 |  | ");

    ShowRows({MakeRow(1, CameraStatus::Inspecting), MakeRow(2, CameraStatus::Connected)});
    ShowStats({MakeStats(2, 11.5, 40)});
    EXPECT_EQ(show(), "2 made\n"
                      "SERIAL1 | Camera 1 |  |  | 검사 작업 공간이 쓰는 중 / 검사가 멈추면 영상이 다시 나옵니다 | inspecting\n"
                      "SERIAL2 | Camera 2 | 11.5장/초 | 받지 못함 40장 |  | ");
}

TEST(VideoCellModelTest, shouldBeMadeOnlyInCpp)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "VideoCellModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
