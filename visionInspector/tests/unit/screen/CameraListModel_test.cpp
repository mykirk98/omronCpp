#include "CameraListModel.h"

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QAbstractItemModel>
#include <QByteArray>
#include <QCoreApplication>
#include <QMetaObject>
#include <QModelIndex>
#include <QObject>
#include <QPersistentModelIndex>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <Qt>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraFormat.h"
#include "CameraRow.h"
#include "CameraStatus.h"
#include "ScreenTestTools.h"

using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::UnorderedElementsAre;

static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL1", .sModelName = "MODEL1", .sTableName = "A"};
static const CameraDescriptor OTHER_CAMERA{.sSerialNumber = "SERIAL2", .sModelName = "MODEL2", .sTableName = "B"};
static const CameraDescriptor THIRD_CAMERA{.sSerialNumber = "SERIAL4", .sModelName = "MODEL1", .sTableName = "C"};
static const CameraDescriptor UNNAMED_CAMERA{.sSerialNumber = "SERIAL3", .sModelName = "MODEL3", .sTableName = ""};
static const CameraFormat GREY_FORMAT{.iWidth = 1624, .iHeight = 1240, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 2'013'760};
static const CameraFormat COLOR_FORMAT{.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Bayer8, .sPixelFormat = "BayerRG8", .bytesPerFrame = 5'013'504};

/** @brief Call the function `show` of a QML object. */
static std::string CallShow(QObject& object)
{
    QString shown;
    EXPECT_TRUE(QMetaObject::invokeMethod(&object, "show", qReturnArg(shown)));
    return shown.toStdString();
}

/** @brief The list of a window that hears of the camera workspace. */
class CCameraListModelTest : public testing::Test
{
protected:
    CCameraListModelTest()
    {
        QObject::connect(&m_model, &QAbstractItemModel::modelReset, [this] { Record("reset"); });
        QObject::connect(&m_model, &QAbstractItemModel::rowsRemoved, [this](const QModelIndex&, int iFirst, int iLast) { Record(std::format("removed {}-{}", iFirst, iLast)); });
        QObject::connect(&m_model, &QAbstractItemModel::rowsInserted, [this](const QModelIndex&, int iFirst, int iLast) { Record(std::format("inserted {}-{}", iFirst, iLast)); });
        QObject::connect(&m_model, &QAbstractItemModel::dataChanged, [this](const QModelIndex& first, const QModelIndex& last) { Record(std::format("changed {}-{}", first.row(), last.row())); });
    }

    /** @brief Change the list of cameras, and let the window show it. */
    void Show(const std::vector<CameraRow>& rows)
    {
        m_events.OnRosterChanged(rows, std::nullopt);
        QCoreApplication::processEvents();
    }

    /** @brief Read the value that QML gets for a line under the name of a role. */
    [[nodiscard]] QVariant GetValue(int iRow, const char* pszRole) const
    {
        return m_model.data(m_model.index(iRow), m_model.roleNames().key(pszRole, -1));
    }

    [[nodiscard]] std::string GetText(int iRow, const char* pszRole) const
    {
        return GetValue(iRow, pszRole).toString().toStdString();
    }

    /** @brief Read a role of every line, in the order of the lines. */
    [[nodiscard]] std::vector<std::string> GetTexts(const char* pszRole) const
    {
        std::vector<std::string> texts;
        for (int iRow = 0; iRow < m_model.rowCount(); ++iRow)
        {
            texts.push_back(GetText(iRow, pszRole));
        }
        return texts;
    }

    /** @brief Show one camera, and write what its line shows of its status: text, kind and check. */
    [[nodiscard]] std::string ShowStatus(CameraStatus status, bool bChecked)
    {
        Show({{.camera = CAMERA, .iPortNumber = 1, .status = status, .bChecked = bChecked}});
        return std::format("{} | {} | {}", GetText(0, "statusText"), GetText(0, "statusKind"), GetText(0, "checked"));
    }

    CCameraEvents m_events;
    CCameraListModel m_model{m_events};
    std::vector<std::string> m_changes; ///< What the model told the views, each with the names that it had at that moment

private:
    void Record(const std::string& sChange)
    {
        std::string sNames;
        for (const std::string& sName : GetTexts("name"))
        {
            sNames += std::format(" {}", sName);
        }
        m_changes.push_back(std::format("{}:{}", sChange, sNames));
    }
};

TEST_F(CCameraListModelTest, shouldGiveTheRolesOfTheDesignWithTheirTypes)
{
    Show({{.camera = CAMERA, .iPortNumber = 1}});

    std::vector<std::string> roles;
    for (const QByteArray& name : m_model.roleNames())
    {
        roles.push_back(std::format("{}: {}", name.toStdString(), GetValue(0, name.constData()).typeName()));
    }

    EXPECT_THAT(roles, UnorderedElementsAre("serial: QString", "name: QString", "detailText: QString", "statusText: QString",
                                            "statusKind: QString", "checked: bool", "checkable: bool"));
}

TEST_F(CCameraListModelTest, shouldShowTheCamerasInTheOrderInWhichTheyCome)
{
    EXPECT_EQ(m_model.rowCount(), 0);

    Show({{.camera = OTHER_CAMERA, .iPortNumber = 1}, {.camera = CAMERA, .iPortNumber = 1}, {.camera = UNNAMED_CAMERA, .iPortNumber = 2}});

    EXPECT_THAT(GetTexts("serial"), ElementsAre("SERIAL2", "SERIAL1", "SERIAL3"));
    EXPECT_THAT(GetTexts("name"), ElementsAre("B", "A", "MODEL3 (SERIAL3)"));
}

TEST_F(CCameraListModelTest, shouldShowTheSizeAndTheColorOnlyOfACameraThatWasConnected)
{
    Show({{.camera = CAMERA, .iPortNumber = 1},
          {.camera = OTHER_CAMERA, .iPortNumber = 1, .status = CameraStatus::Connected, .bChecked = true, .format = GREY_FORMAT},
          {.camera = UNNAMED_CAMERA, .iPortNumber = 2, .status = CameraStatus::Lost, .bChecked = true, .format = COLOR_FORMAT}});

    EXPECT_THAT(GetTexts("detailText"), ElementsAre("MODEL1 · 포트 1", "MODEL2 · 포트 1 · 1624×1240 · 흑백", "MODEL3 · 포트 2 · 2448×2048 · 컬러"));
}

TEST_F(CCameraListModelTest, shouldShowEveryStatusAndItsCheckAsTheSpecificationSays)
{
    EXPECT_EQ(ShowStatus(CameraStatus::Found, false), "찾음 | found | false");
    EXPECT_EQ(ShowStatus(CameraStatus::Connecting, true), "연결하는 중 | connecting | true");
    EXPECT_EQ(ShowStatus(CameraStatus::Connected, true), "연결됨 | connected | true");
    EXPECT_EQ(ShowStatus(CameraStatus::Lost, true), "연결 끊김 | lost | true");
    EXPECT_EQ(ShowStatus(CameraStatus::InUse, false), "사용 중 | inUse | false");
    // The inspection uses a camera that a person checked, or one that nobody checked.
    EXPECT_EQ(ShowStatus(CameraStatus::Inspecting, true), "검사 중 | inspecting | true");
    EXPECT_EQ(ShowStatus(CameraStatus::Inspecting, false), "검사 중 | inspecting | false");
}

TEST_F(CCameraListModelTest, shouldGiveNothingForALineOrARoleItDoesNotHave)
{
    Show({{.camera = CAMERA, .iPortNumber = 1}});
    const int iNameRole = m_model.roleNames().key("name", -1);
    const QModelIndex line = m_model.index(0);

    EXPECT_TRUE(m_model.data(line, iNameRole).isValid());
    EXPECT_FALSE(m_model.data(line, Qt::DisplayRole).isValid());
    EXPECT_FALSE(m_model.data(QModelIndex{}, iNameRole).isValid());
    // The lines have no lines of their own.
    EXPECT_EQ(m_model.rowCount(line), 0);
}

TEST_F(CCameraListModelTest, shouldLetAPersonChangeTheCheckOnlyWithoutASearchAndWhenNothingElseUsesTheCamera)
{
    const std::vector<CameraRow> rows{{.camera = {.sSerialNumber = "1"}, .iPortNumber = 1, .status = CameraStatus::Found},
                                      {.camera = {.sSerialNumber = "2"}, .iPortNumber = 1, .status = CameraStatus::Connecting},
                                      {.camera = {.sSerialNumber = "3"}, .iPortNumber = 1, .status = CameraStatus::Connected},
                                      {.camera = {.sSerialNumber = "4"}, .iPortNumber = 1, .status = CameraStatus::Lost},
                                      {.camera = {.sSerialNumber = "5"}, .iPortNumber = 1, .status = CameraStatus::InUse},
                                      {.camera = {.sSerialNumber = "6"}, .iPortNumber = 1, .status = CameraStatus::Inspecting}};
    Show(rows);
    EXPECT_THAT(GetTexts("checkable"), ElementsAre("true", "true", "true", "true", "false", "false"));

    m_model.SetSearching(true);
    EXPECT_THAT(GetTexts("checkable"), Each("false"));

    m_model.SetSearching(false);
    EXPECT_THAT(GetTexts("checkable"), ElementsAre("true", "true", "true", "true", "false", "false"));
}

TEST_F(CCameraListModelTest, shouldTellWhenASearchBeginsAndEnds)
{
    // There is no line that could change before the first search has ended.
    m_model.SetSearching(true);
    EXPECT_THAT(m_changes, IsEmpty());

    Show({{.camera = CAMERA, .iPortNumber = 1}, {.camera = OTHER_CAMERA, .iPortNumber = 1}});
    EXPECT_THAT(GetTexts("checkable"), Each("false"));

    m_changes.clear();
    m_model.SetSearching(false);
    m_model.SetSearching(false);
    EXPECT_THAT(m_changes, ElementsAre("changed 0-1: A B"));
}

TEST_F(CCameraListModelTest, shouldTellOnlyTheLinesThatChanged)
{
    std::vector<CameraRow> rows{{.camera = CAMERA, .iPortNumber = 1}, {.camera = OTHER_CAMERA, .iPortNumber = 1}, {.camera = THIRD_CAMERA, .iPortNumber = 1}};
    Show(rows);
    m_changes.clear();

    rows[1].status = CameraStatus::Connecting;
    rows[1].bChecked = true;
    Show(rows);
    EXPECT_THAT(m_changes, ElementsAre("changed 1-1: A B C"));
    EXPECT_THAT(GetTexts("statusText"), ElementsAre("찾음", "연결하는 중", "찾음"));

    // Only another camera was selected.
    m_changes.clear();
    Show(rows);
    EXPECT_THAT(m_changes, IsEmpty());
}

TEST_F(CCameraListModelTest, shouldKeepTheLinesOfTheCamerasThatStay)
{
    Show({{.camera = CAMERA, .iPortNumber = 1}, {.camera = THIRD_CAMERA, .iPortNumber = 1}, {.camera = UNNAMED_CAMERA, .iPortNumber = 1}});
    const QPersistentModelIndex line = m_model.index(1);
    m_changes.clear();

    // The search found a camera that comes before the line, no longer found the ones around it, and found another port.
    Show({{.camera = OTHER_CAMERA, .iPortNumber = 1}, {.camera = THIRD_CAMERA, .iPortNumber = 2}});
    EXPECT_THAT(m_changes, ElementsAre("removed 2-2: A C", "removed 0-0: C", "inserted 0-0: B C", "changed 1-1: B C"));
    EXPECT_EQ(line.row(), 1);
    EXPECT_THAT(GetTexts("detailText"), ElementsAre("MODEL2 · 포트 1", "MODEL1 · 포트 2"));

    m_changes.clear();
    Show({});
    EXPECT_THAT(m_changes, ElementsAre("removed 1-1: B", "removed 0-0:"));
    EXPECT_FALSE(line.isValid());
}

TEST_F(CCameraListModelTest, shouldBeATypeThatQmlReceivesAndFollowsWithoutMakingALineAgain)
{
    CameraRow row{.camera = CAMERA, .iPortNumber = 1};
    const CameraRow otherRow{.camera = OTHER_CAMERA, .iPortNumber = 1, .status = CameraStatus::InUse};
    Show({row});
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(Instantiator {
        id: lines
        required property CameraListModel list
        property int madeCount: 0
        model: list
        delegate: QtObject {
            required property string serial
            required property string name
            required property string detailText
            required property string statusText
            required property string statusKind
            required property bool checked
            required property bool checkable
            readonly property string line: [serial, name, detailText, statusText, statusKind, checked, checkable].join(" | ")
        }
        onObjectAdded: ++madeCount
        function show(): string { return Array.from({ length: count }, (_, i) => objectAt(i).line).join("\n") }
    })");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"list", QVariant::fromValue(&m_model)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    EXPECT_EQ(CallShow(*pObject), "SERIAL1 | A | MODEL1 · 포트 1 | 찾음 | found | false | true");

    row.status = CameraStatus::Connected;
    row.bChecked = true;
    row.format = GREY_FORMAT;
    Show({row});
    EXPECT_EQ(CallShow(*pObject), "SERIAL1 | A | MODEL1 · 포트 1 · 1624×1240 · 흑백 | 연결됨 | connected | true | true");
    m_model.SetSearching(true);
    EXPECT_EQ(CallShow(*pObject), "SERIAL1 | A | MODEL1 · 포트 1 · 1624×1240 · 흑백 | 연결됨 | connected | true | false");
    EXPECT_EQ(pObject->property("madeCount"), 1);

    Show({row, otherRow});
    EXPECT_EQ(CallShow(*pObject), "SERIAL1 | A | MODEL1 · 포트 1 · 1624×1240 · 흑백 | 연결됨 | connected | true | false\n"
                                  "SERIAL2 | B | MODEL2 · 포트 1 | 사용 중 | inUse | false | false");
    EXPECT_EQ(pObject->property("madeCount"), 2);
}

TEST_F(CCameraListModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "CameraListModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
