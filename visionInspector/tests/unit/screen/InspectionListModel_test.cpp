#include "InspectionListModel.h"

#include <cstddef>
#include <format>
#include <memory>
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

#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "SampleItems.h"
#include "SampleResults.h"
#include "ScreenTestTools.h"
#include "Summary.h"

using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::SizeIs;
using testing::UnorderedElementsAre;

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
    QObject::connect(&model, &CInspectionListModel::ItemsAppended, [record](int iFirst, int iLast) { record(std::format("ItemsAppended {}-{}", iFirst, iLast)); });
    QObject::connect(&model, &CInspectionListModel::ItemsJudged, [record](int iFirst, int iLast) { record(std::format("ItemsJudged {}-{}", iFirst, iLast)); });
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

    EXPECT_THAT(changes, ElementsAre("inserted 1-1, 1 of 2 inspected", "ItemsAppended 1-1, 1 of 2 inspected"));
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

    EXPECT_THAT(changes, ElementsAre("changed 1-1, 1 of 3 inspected", "ItemsJudged 1-1, 1 of 3 inspected"));
    EXPECT_EQ(GetVerdictText(model, 0), "false | false |  |  | ");
    EXPECT_EQ(GetVerdictText(model, 1), "true | false | OK | ok | 놓침");
    EXPECT_EQ(GetVerdictText(model, 2), "false | false |  |  | ");
}

TEST(InspectionListModelTest, shouldShowTheChangesOfAnotherThreadHere)
{
    std::vector<std::string> changes;
    std::vector<std::thread::id> threads;
    CInspectionListModel model;
    RecordChanges(model, changes);
    const auto recordThread = [&threads] { threads.push_back(std::this_thread::get_id()); };
    QObject::connect(&model, &CInspectionListModel::ListReplaced, recordThread);
    QObject::connect(&model, &CInspectionListModel::ItemsAppended, recordThread);
    QObject::connect(&model, &CInspectionListModel::ItemsJudged, recordThread);

    {
        const std::jthread worker{[&model] {
            CInspectionSession session{model};
            session.Replace({MakeItem("a.png"), MakeItem("b.png")});
            session.Append(MakeItem("c.png"));
            session.SetResult(2, NG);
        }};
    }

    // The worker and its session are gone, and nothing changes before this thread gets to it.
    EXPECT_THAT(changes, IsEmpty());
    EXPECT_EQ(model.rowCount(), 0);
    EXPECT_EQ(model.GetSummary().imageCount, 0);

    QCoreApplication::processEvents();
    EXPECT_THAT(GetNames(model.GetItems()), ElementsAre("a.png", "b.png", "c.png"));
    EXPECT_THAT(GetResults(model.GetItems()), ElementsAre(std::nullopt, std::nullopt, NG));
    EXPECT_EQ(model.GetSummary().ngCount, 1);
    EXPECT_THAT(threads, SizeIs(3));
    EXPECT_THAT(threads, Each(std::this_thread::get_id()));
}

TEST(InspectionListModelTest, shouldShowAllWaitingResultsAtOnce)
{
    constexpr size_t IMAGE_COUNT = 5000;
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace(std::vector<InspectionItem>(IMAGE_COUNT, MakeItem("a.png")));
    QCoreApplication::processEvents();
    std::vector<std::string> changes;
    RecordChanges(model, changes);

    std::vector<std::optional<CInspectionResult>> expected;
    for (size_t index = 0; index < IMAGE_COUNT; ++index)
    {
        expected.emplace_back(WithoutReference(index));
        session.SetResult(index, WithoutReference(index));
    }
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("changed 0-4999, 5000 of 5000 inspected", "ItemsJudged 0-4999, 5000 of 5000 inspected"));
    EXPECT_EQ(GetResults(model.GetItems()), expected);
}

TEST(InspectionListModelTest, shouldShowAllWaitingLinesAtOnce)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("a.png")});
    QCoreApplication::processEvents();
    std::vector<std::string> changes;
    RecordChanges(model, changes);

    session.Append(MakeItem("b.png"));
    session.Append(MakeItem("c.png", std::nullopt, OK));
    session.Append(MakeItem("d.png"));
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("inserted 1-3, 1 of 4 inspected", "ItemsAppended 1-3, 1 of 4 inspected"));
    EXPECT_THAT(GetNames(model.GetItems()), ElementsAre("a.png", "b.png", "c.png", "d.png"));
    EXPECT_THAT(GetResults(model.GetItems()), ElementsAre(std::nullopt, std::nullopt, OK, std::nullopt));
}

TEST(InspectionListModelTest, shouldLetOtherWorkOfTheScreenRunBetweenTheChanges)
{
    std::vector<std::string> steps;
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace(std::vector<InspectionItem>(4, MakeItem("a.png")));
    QCoreApplication::processEvents();
    QObject::connect(&model, &CInspectionListModel::ItemsJudged, [&session, &steps](int iFirst, int iLast) {
        steps.push_back(std::format("judged {}-{}", iFirst, iLast));
        // The inspection goes on while the screen shows what it did before.
        if (iLast == 2)
        {
            session.SetResult(3, OK);
        }
    });

    session.SetResult(0, OK);
    QMetaObject::invokeMethod(&model, [&steps] { steps.emplace_back("stop pressed"); }, Qt::QueuedConnection);
    session.SetResult(1, OK);
    session.SetResult(2, OK);
    while (steps.size() < 3)
    {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    EXPECT_THAT(steps, ElementsAre("judged 0-2", "stop pressed", "judged 3-3"));
}

TEST(InspectionListModelTest, shouldShowEveryChangeBeforeWorkThatWasQueuedAfterIt)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    std::vector<size_t> inspectedCounts;
    const auto queueWork = [&model, &inspectedCounts] {
        QMetaObject::invokeMethod(&model, [&model, &inspectedCounts] { inspectedCounts.push_back(model.GetSummary().inspectedCount); }, Qt::QueuedConnection);
    };

    session.Replace({MakeItem("a.png"), MakeItem("b.png")});
    session.SetResult(0, OK);
    queueWork();
    QCoreApplication::processEvents();
    session.SetResult(1, OK);
    queueWork();
    QCoreApplication::processEvents();

    EXPECT_THAT(inspectedCounts, ElementsAre(1, 2));
}

TEST(InspectionListModelTest, shouldForgetWhatHappenedBeforeTheWholeListChanged)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("old.png")});
    QCoreApplication::processEvents();
    std::vector<std::string> changes;
    RecordChanges(model, changes);

    session.Append(MakeItem("older.png"));
    session.SetResult(1, NG);
    session.Replace({MakeItem("oldest.png")});
    session.Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    session.SetResult(2, OK);
    QCoreApplication::processEvents();

    // The counts are already those of the end while the views learn one thing after the other.
    EXPECT_THAT(changes, ElementsAre("reset, 1 of 3 inspected", "changed 2-2, 1 of 3 inspected",
                                     "ListReplaced, 1 of 3 inspected", "ItemsJudged 2-2, 1 of 3 inspected"));
    EXPECT_THAT(GetNames(model.GetItems()), ElementsAre("a.png", "b.png", "c.png"));
    EXPECT_THAT(GetResults(model.GetItems()), ElementsAre(std::nullopt, std::nullopt, OK));
}

TEST(InspectionListModelTest, shouldShowOnlyTheLastResultOfALine)
{
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("a.png"), MakeItem("b.png")});
    QCoreApplication::processEvents();
    std::vector<std::string> changes;
    RecordChanges(model, changes);

    session.SetResult(1, OK);
    session.SetResult(1, UNREADABLE);
    session.SetResult(1, NG);
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("changed 1-1, 1 of 2 inspected", "ItemsJudged 1-1, 1 of 2 inspected"));
    EXPECT_THAT(GetResults(model.GetItems()), ElementsAre(std::nullopt, NG));
}

/** @brief Judge lines of a list of nine at once, and collect the ranges that the model tells. */
static std::vector<std::string> JudgeAtOnce(const std::vector<size_t>& indices)
{
    std::vector<std::string> ranges;
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace(std::vector<InspectionItem>(9, MakeItem("a.png")));
    QCoreApplication::processEvents();
    QObject::connect(&model, &CInspectionListModel::ItemsJudged, [&ranges](int iFirst, int iLast) { ranges.push_back(std::format("{}-{}", iFirst, iLast)); });

    for (const size_t index : indices)
    {
        session.SetResult(index, OK);
    }
    QCoreApplication::processEvents();

    return ranges;
}

TEST(InspectionListModelTest, shouldTellOnlyTheJudgedLinesAndTheNewestOneLast)
{
    EXPECT_THAT(JudgeAtOnce({0, 1, 2, 4, 5, 8}), ElementsAre("0-2", "4-5", "8-8"));

    // The newest line ends the last range, wherever it is in the list.
    EXPECT_THAT(JudgeAtOnce({5, 6, 8, 0, 1}), ElementsAre("5-6", "8-8", "0-1"));
    EXPECT_THAT(JudgeAtOnce({3, 4, 5, 6, 4}), ElementsAre("5-6", "3-4"));
    EXPECT_THAT(JudgeAtOnce({1, 0}), ElementsAre("1-1", "0-0"));
}

TEST(InspectionListModelTest, shouldTellTheNewestResultLastAmongNewAndOldLines)
{
    std::vector<std::string> changes;
    CInspectionListModel model;
    CInspectionSession session{model};
    session.Replace({MakeItem("a.png")});
    QCoreApplication::processEvents();
    QObject::connect(&model, &CInspectionListModel::ItemsAppended, [&changes](int iFirst, int iLast) { changes.push_back(std::format("appended {}-{}", iFirst, iLast)); });
    QObject::connect(&model, &CInspectionListModel::ItemsJudged, [&changes](int iFirst, int iLast) { changes.push_back(std::format("judged {}-{}", iFirst, iLast)); });

    session.Append(MakeItem("b.png", std::nullopt, OK));
    session.SetResult(0, OK);
    // A line without a result is not the newest result.
    session.Append(MakeItem("c.png"));
    QCoreApplication::processEvents();
    session.SetResult(0, NG);
    session.Append(MakeItem("d.png", std::nullopt, NG));
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("appended 1-2", "judged 0-0", "appended 3-3", "judged 0-0", "judged 3-3"));
}

TEST(InspectionListModelTest, shouldFollowAListThatAnotherThreadChangesMeanwhile)
{
    constexpr size_t IMAGE_COUNT = 1000;
    size_t judgedCount = 0;
    CInspectionListModel model;
    QObject::connect(&model, &CInspectionListModel::ItemsJudged, [&model, &judgedCount](int iFirst, int iLast) {
        // The other thread may be far ahead, but its next images do not show yet, and none is left out.
        EXPECT_EQ(static_cast<size_t>(iFirst), judgedCount);
        judgedCount = static_cast<size_t>(iLast) + 1;
        EXPECT_EQ(model.GetSummary().inspectedCount, judgedCount);
        EXPECT_EQ(model.GetItems()[judgedCount - 1].sName, std::format("{}.png", iLast));
    });

    const std::jthread worker{[&model] {
        CInspectionSession session{model};
        for (size_t index = 0; index < IMAGE_COUNT; ++index)
        {
            session.Append(MakeItem(std::format("{}.png", index)));
            session.SetResult(index, WithoutReference(index));
        }
    }};
    while (judgedCount < IMAGE_COUNT)
    {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    std::vector<std::optional<CInspectionResult>> expected;
    for (size_t index = 0; index < IMAGE_COUNT; ++index)
    {
        expected.emplace_back(WithoutReference(index));
    }
    EXPECT_EQ(GetResults(model.GetItems()), expected);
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
