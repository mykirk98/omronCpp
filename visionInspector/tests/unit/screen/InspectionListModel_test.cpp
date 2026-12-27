#include "InspectionListModel.h"

#include <cstddef>
#include <format>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <QAbstractItemModel>
#include <QByteArray>
#include <QCoreApplication>
#include <QEventLoop>
#include <QMetaObject>
#include <QModelIndex>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <Qt>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "Summary.h"

using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::SizeIs;
using testing::UnorderedElementsAre;

static const cv::Size IMAGE_SIZE{700, 700};
static const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
static const CInspectionResult NG = CInspectionResult::Ng(IMAGE_SIZE, {DefectRegion{.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = 12}});
static const CInspectionResult NO_REFERENCE = CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE);
static const CInspectionResult SIZE_DIFFERS = CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, IMAGE_SIZE);
static const CInspectionResult PART_NOT_FOUND = CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE);
static const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

static InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth = std::nullopt, std::optional<CInspectionResult> result = std::nullopt)
{
    return InspectionItem{.file = "/images/" + sName, .sName = sName, .truth = truth, .capturedAt = std::nullopt, .result = std::move(result)};
}

/** @brief Read the value that QML gets for a line under the name of a role. */
static QVariant GetValue(const CInspectionListModel& model, int iRow, const char* pszRole)
{
    return model.data(model.index(iRow), model.roleNames().key(pszRole, -1));
}

static std::string GetText(const CInspectionListModel& model, int iRow, const char* pszRole)
{
    return GetValue(model, iRow, pszRole).toString().toStdString();
}

/** @brief Write what a line shows of its verdict: inspected, unreadable, badge text, badge kind and mismatch. */
static std::string GetVerdictText(const CInspectionListModel& model, int iRow)
{
    return std::format("{} | {} | {} | {} | {}", GetText(model, iRow, "inspected"), GetText(model, iRow, "unreadable"),
                       GetText(model, iRow, "badgeText"), GetText(model, iRow, "badgeKind"), GetText(model, iRow, "mismatchText"));
}

/** @brief Fill a model with lines and let them appear. */
static void Fill(CInspectionListModel& model, const std::vector<InspectionItem>& items)
{
    model.OnListReplaced(items, Summarize(items));
    QCoreApplication::processEvents();
}

/** @brief Show one image in a list and write what the line shows of its verdict. */
static std::string ShowVerdict(std::optional<Truth> truth, std::optional<CInspectionResult> result)
{
    CInspectionListModel model;
    Fill(model, {MakeItem("000.png", truth, std::move(result))});
    return GetVerdictText(model, 0);
}

/** @brief Show one image in a list and tell how its verdict is wrong. */
static std::string ShowMismatch(std::optional<Truth> truth, const CInspectionResult& result)
{
    CInspectionListModel model;
    Fill(model, {MakeItem("000.png", truth, result)});
    return GetText(model, 0, "mismatchText");
}

/**
 * @brief Collect what a model tells from now on, each with the counts that the model has at that moment.
 * @param model Model to listen to.
 * @param changes Gets the changes, and must outlive the model.
 */
static void RecordChanges(const CInspectionListModel& model, std::vector<std::string>& changes)
{
    const auto record = [&model, &changes](const std::string& sChange) {
        changes.push_back(std::format("{}, {} of {} inspected", sChange, model.GetSummary().inspectedCount, model.GetItems().size()));
    };
    QObject::connect(&model, &QAbstractItemModel::modelReset, [record] { record("reset"); });
    QObject::connect(&model, &QAbstractItemModel::rowsInserted, [record](const QModelIndex&, int iFirst, int iLast) { record(std::format("inserted {}-{}", iFirst, iLast)); });
    QObject::connect(&model, &QAbstractItemModel::dataChanged, [record](const QModelIndex& first, const QModelIndex& last) { record(std::format("changed {}-{}", first.row(), last.row())); });
    QObject::connect(&model, &CInspectionListModel::ListReplaced, [record] { record("ListReplaced"); });
    QObject::connect(&model, &CInspectionListModel::ItemAppended, [record](int iIndex) { record(std::format("ItemAppended {}", iIndex)); });
    QObject::connect(&model, &CInspectionListModel::ItemJudged, [record](int iIndex) { record(std::format("ItemJudged {}", iIndex)); });
}

/** @brief Make a QML component that knows the types of the program. */
static std::unique_ptr<QQmlComponent> MakeComponent(QQmlEngine& engine, const std::string& sBody)
{
    std::unique_ptr<QQmlComponent> pComponent = std::make_unique<QQmlComponent>(&engine);
    pComponent->setData(QByteArray::fromStdString("import QtQml\nimport VisionInspector\n" + sBody), QUrl{});
    return pComponent;
}

/** @brief Call the function `show` of a QML object. */
static std::string CallShow(QObject& object)
{
    QString shown;
    EXPECT_TRUE(QMetaObject::invokeMethod(&object, "show", qReturnArg(shown)));
    return shown.toStdString();
}

TEST(InspectionListModelTest, shouldBeEmptyAtFirst)
{
    const CInspectionListModel model;

    EXPECT_EQ(model.rowCount(), 0);
    EXPECT_THAT(model.GetItems(), IsEmpty());
    EXPECT_EQ(model.GetSummary().imageCount, 0);
}

TEST(InspectionListModelTest, shouldGiveTheRolesOfTheDesignWithTheirTypes)
{
    CInspectionListModel model;
    Fill(model, {MakeItem("000.png")});

    std::vector<std::string> roles;
    for (const QByteArray& name : model.roleNames())
    {
        roles.push_back(std::format("{}: {}", name.toStdString(), GetValue(model, 0, name.constData()).typeName()));
    }

    EXPECT_THAT(roles, UnorderedElementsAre("number: int", "name: QString", "thumbnail: QUrl", "inspected: bool", "unreadable: bool",
                                            "badgeText: QString", "badgeKind: QString", "mismatchText: QString"));
}

TEST(InspectionListModelTest, shouldShowTheNumberTheNameAndTheImageOfEveryLine)
{
    CInspectionListModel model;
    Fill(model, {MakeItem("bent/000.png"), MakeItem("긁힘/너트 1.png")});

    ASSERT_EQ(model.rowCount(), 2);
    EXPECT_EQ(GetValue(model, 0, "number"), QVariant{1});
    EXPECT_EQ(GetValue(model, 1, "number"), QVariant{2});
    EXPECT_EQ(GetText(model, 0, "name"), "bent/000.png");
    EXPECT_EQ(GetText(model, 1, "name"), "긁힘/너트 1.png");
    EXPECT_EQ(GetValue(model, 0, "thumbnail").toUrl(), MakeImageUrl("/images/bent/000.png"));
    EXPECT_EQ(GetValue(model, 1, "thumbnail").toUrl(), MakeImageUrl("/images/긁힘/너트 1.png"));
}

TEST(InspectionListModelTest, shouldShowEveryVerdictAsTheDesignSays)
{
    EXPECT_EQ(ShowVerdict(std::nullopt, std::nullopt), "false | false |  |  | ");
    EXPECT_EQ(ShowVerdict(std::nullopt, OK), "true | false | OK | ok | ");
    EXPECT_EQ(ShowVerdict(std::nullopt, NG), "true | false | NG | ng | ");
    EXPECT_EQ(ShowVerdict(std::nullopt, NO_REFERENCE), "true | false | – | none | ");
    EXPECT_EQ(ShowVerdict(std::nullopt, SIZE_DIFFERS), "true | false | – | none | ");
    EXPECT_EQ(ShowVerdict(std::nullopt, PART_NOT_FOUND), "true | false | – | none | ");
    EXPECT_EQ(ShowVerdict(std::nullopt, UNREADABLE), "true | true |  |  | ");
}

TEST(InspectionListModelTest, shouldMarkOnlyTheWrongVerdicts)
{
    EXPECT_EQ(ShowMismatch(Truth::Defect, OK), "놓침");
    EXPECT_EQ(ShowMismatch(Truth::Defect, NO_REFERENCE), "놓침");
    EXPECT_EQ(ShowMismatch(Truth::Defect, SIZE_DIFFERS), "놓침");
    EXPECT_EQ(ShowMismatch(Truth::Defect, PART_NOT_FOUND), "놓침");
    EXPECT_EQ(ShowMismatch(Truth::Good, NG), "잘못 봄");

    EXPECT_EQ(ShowMismatch(Truth::Defect, NG), "");
    EXPECT_EQ(ShowMismatch(Truth::Defect, UNREADABLE), "");
    EXPECT_EQ(ShowMismatch(Truth::Good, OK), "");
    EXPECT_EQ(ShowMismatch(Truth::Good, PART_NOT_FOUND), "");
    EXPECT_EQ(ShowMismatch(Truth::Good, UNREADABLE), "");
}

TEST(InspectionListModelTest, shouldGiveNothingForALineOrARoleItDoesNotHave)
{
    CInspectionListModel model;
    Fill(model, {MakeItem("a.png"), MakeItem("b.png")});
    const int iNameRole = model.roleNames().key("name", -1);
    const QModelIndex first = model.index(0);
    const QModelIndex second = model.index(1);

    EXPECT_TRUE(model.data(second, iNameRole).isValid());
    EXPECT_FALSE(model.data(second, Qt::DisplayRole).isValid());
    EXPECT_FALSE(model.data(QModelIndex{}, iNameRole).isValid());
    // The lines have no lines of their own.
    EXPECT_EQ(model.rowCount(first), 0);

    // An index from before the list got shorter.
    Fill(model, {MakeItem("a.png")});
    EXPECT_TRUE(model.data(first, iNameRole).isValid());
    EXPECT_FALSE(model.data(second, iNameRole).isValid());
}

TEST(InspectionListModelTest, shouldTellThatTheWholeListChanged)
{
    std::vector<std::string> changes;
    CInspectionListModel model;
    RecordChanges(model, changes);

    Fill(model, {MakeItem("a.png"), MakeItem("b.png")});
    // As many lines as before, like after a new inspection of the same images.
    Fill(model, {MakeItem("a.png", std::nullopt, OK), MakeItem("b.png", std::nullopt, NG)});
    Fill(model, {});

    EXPECT_THAT(changes, ElementsAre("reset, 0 of 2 inspected", "ListReplaced, 0 of 2 inspected",
                                     "reset, 2 of 2 inspected", "ListReplaced, 2 of 2 inspected",
                                     "reset, 0 of 0 inspected", "ListReplaced, 0 of 0 inspected"));
}

TEST(InspectionListModelTest, shouldTellThatALineWasAdded)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("a.png")});
    QCoreApplication::processEvents();
    std::vector<std::string> changes;
    RecordChanges(model, changes);

    session.Append(MakeItem("b.png", std::nullopt, NG));
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("inserted 1-1, 1 of 2 inspected", "ItemAppended 1, 1 of 2 inspected"));
    EXPECT_EQ(GetText(model, 0, "name"), "a.png");
    EXPECT_EQ(GetText(model, 1, "name"), "b.png");
    EXPECT_EQ(GetText(model, 1, "badgeText"), "NG");
}

TEST(InspectionListModelTest, shouldTellThatOnlyTheJudgedLineChanged)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("a.png", Truth::Defect), MakeItem("b.png", Truth::Defect), MakeItem("c.png", Truth::Defect)});
    QCoreApplication::processEvents();
    std::vector<std::string> changes;
    RecordChanges(model, changes);

    session.SetResult(1, OK);
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("changed 1-1, 1 of 3 inspected", "ItemJudged 1, 1 of 3 inspected"));
    EXPECT_EQ(GetVerdictText(model, 0), "false | false |  |  | ");
    EXPECT_EQ(GetVerdictText(model, 1), "true | false | OK | ok | 놓침");
    EXPECT_EQ(GetVerdictText(model, 2), "false | false |  |  | ");
}

TEST(InspectionListModelTest, shouldShowTheChangesOfAnotherThreadHereInTheirOrder)
{
    std::vector<std::string> changes;
    std::vector<std::thread::id> threads;
    CInspectionListModel model;
    RecordChanges(model, changes);
    const auto recordThread = [&threads] { threads.push_back(std::this_thread::get_id()); };
    QObject::connect(&model, &CInspectionListModel::ListReplaced, recordThread);
    QObject::connect(&model, &CInspectionListModel::ItemAppended, recordThread);
    QObject::connect(&model, &CInspectionListModel::ItemJudged, recordThread);

    {
        const std::jthread worker{[&model] {
            CInspectionSession session{model};
            session.Replace({MakeItem("a.png"), MakeItem("b.png")});
            session.SetResult(1, NG);
            session.Append(MakeItem("c.png", std::nullopt, OK));
            session.SetResult(0, UNREADABLE);
            session.Replace({MakeItem("d.png")});
            session.SetResult(0, OK);
        }};
    }

    // The worker and its session are gone, and nothing changes before this thread gets to it.
    EXPECT_THAT(changes, IsEmpty());
    EXPECT_EQ(model.rowCount(), 0);
    EXPECT_EQ(model.GetSummary().imageCount, 0);

    QCoreApplication::processEvents();
    EXPECT_THAT(changes, ElementsAre("reset, 0 of 2 inspected", "ListReplaced, 0 of 2 inspected",
                                     "changed 1-1, 1 of 2 inspected", "ItemJudged 1, 1 of 2 inspected",
                                     "inserted 2-2, 2 of 3 inspected", "ItemAppended 2, 2 of 3 inspected",
                                     "changed 0-0, 3 of 3 inspected", "ItemJudged 0, 3 of 3 inspected",
                                     "reset, 0 of 1 inspected", "ListReplaced, 0 of 1 inspected",
                                     "changed 0-0, 1 of 1 inspected", "ItemJudged 0, 1 of 1 inspected"));
    EXPECT_THAT(threads, SizeIs(6));
    EXPECT_THAT(threads, Each(std::this_thread::get_id()));
    EXPECT_EQ(GetText(model, 0, "name"), "d.png");
}

TEST(InspectionListModelTest, shouldFollowAListThatAnotherThreadChangesMeanwhile)
{
    constexpr size_t IMAGE_COUNT = 1000;
    std::vector<size_t> judged;
    CInspectionListModel model;
    QObject::connect(&model, &CInspectionListModel::ItemJudged, [&model, &judged](int iIndex) {
        judged.push_back(static_cast<size_t>(iIndex));
        // The other thread may be far ahead, but its next images do not show yet.
        EXPECT_THAT(model.GetItems(), SizeIs(judged.size()));
        EXPECT_EQ(model.GetItems().back().sName, std::format("{}.png", iIndex));
        EXPECT_EQ(model.GetSummary().inspectedCount, judged.size());
    });

    const std::jthread worker{[&model] {
        CInspectionSession session{model};
        for (size_t index = 0; index < IMAGE_COUNT; ++index)
        {
            session.Append(MakeItem(std::format("{}.png", index)));
            session.SetResult(index, OK);
        }
    }};
    while (judged.size() < IMAGE_COUNT)
    {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    std::vector<size_t> expected(IMAGE_COUNT);
    std::iota(expected.begin(), expected.end(), 0);
    EXPECT_EQ(judged, expected);
}

TEST(InspectionListModelTest, shouldDropTheWaitingChangesWhenItIsDestroyed)
{
    std::vector<std::string> changes;
    {
        CInspectionListModel model;
        RecordChanges(model, changes);
        CInspectionSession session{model};
        session.Replace({MakeItem("a.png")});
        session.SetResult(0, OK);
        session.Append(MakeItem("b.png"));
    }

    QCoreApplication::processEvents();

    EXPECT_THAT(changes, IsEmpty());
}

TEST(InspectionListModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("a.png", Truth::Defect)});
    QCoreApplication::processEvents();
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(Instantiator {
        required property InspectionListModel list
        model: list
        delegate: QtObject {
            required property int number
            required property string name
            required property url thumbnail
            required property bool inspected
            required property bool unreadable
            required property string badgeText
            required property string badgeKind
            required property string mismatchText
            readonly property string line: [number, name, thumbnail != "", inspected, unreadable, badgeText, badgeKind, mismatchText].join(" | ")
        }
        function show(): string { return Array.from({ length: count }, (_, i) => objectAt(i).line).join("\n") }
    })");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"list", QVariant::fromValue(&model)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    EXPECT_EQ(CallShow(*pObject), "1 | a.png | true | false | false |  |  | ");

    session.SetResult(0, OK);
    session.Append(MakeItem("b.png", Truth::Good, UNREADABLE));
    QCoreApplication::processEvents();
    EXPECT_EQ(CallShow(*pObject), "1 | a.png | true | true | false | OK | ok | 놓침\n"
                                  "2 | b.png | true | true | true |  |  | ");

    session.Replace({MakeItem("c.png", Truth::Good, NG)});
    QCoreApplication::processEvents();
    EXPECT_EQ(CallShow(*pObject), "1 | c.png | true | true | false | NG | ng | 잘못 봄");
}

TEST(InspectionListModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "InspectionListModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
