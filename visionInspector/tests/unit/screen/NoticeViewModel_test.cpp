#include "NoticeViewModel.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <QMetaObject>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <QVariantMap>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "Mode.h"
#include "Notice.h"
#include "ScreenTestTools.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;

/** @brief Write what the view model shows as a row of the table in section 6.2 of the specification: kind, text and button. */
static std::string GetRow(const CNoticeViewModel& viewModel)
{
    const std::string sKind = viewModel.IsError() ? "오류" : "알림";
    return sKind + " | " + viewModel.GetText().toStdString() + " | " + viewModel.GetButtonText().toStdString();
}

/** @brief Show a notice and write it as a row of the table. */
static std::string ShowAsRow(const Notice& notice)
{
    CNoticeViewModel viewModel;
    viewModel.Show(notice);
    return GetRow(viewModel);
}

/** @brief Show a notice, press its button, and collect what was asked for. */
static std::vector<NoticeAction> PressButtonOf(const Notice& notice)
{
    CNoticeViewModel viewModel;
    std::vector<NoticeAction> actions;
    QObject::connect(&viewModel, &CNoticeViewModel::ActionRequested, [&actions](NoticeAction action) { actions.push_back(action); });

    viewModel.Show(notice);
    viewModel.InvokeAction();
    return actions;
}

/** @brief Read what a QML object shows of a notice: visible, error, text and button. */
static std::vector<std::string> GetShown(const QObject& object)
{
    std::vector<std::string> shown;
    for (const char* pszName : {"shownVisible", "shownError", "shownText", "shownButton"})
    {
        shown.push_back(object.property(pszName).toString().toStdString());
    }
    return shown;
}

TEST(NoticeViewModelTest, shouldShowEveryErrorAsTheSpecificationSays)
{
    EXPECT_EQ(ShowAsRow(CameraNotFound{}),
              "오류 | 카메라를 찾지 못했습니다. 카메라의 전원과 케이블을 확인해 주세요. macOS의 시스템 설정 > 개인정보 보호 및 보안 > 로컬 네트워크에서 이 프로그램이 허용되어 있는지도 확인해 주세요. | 다시 찾기");
    EXPECT_EQ(ShowAsRow(CameraNotConnected{.sCameraName = "12MP_2"}),
              "오류 | 카메라 12MP_2에 연결하지 못했습니다. 다른 프로그램이 쓰고 있지 않은지 확인해 주세요. | 다시 시작");
    EXPECT_EQ(ShowAsRow(ImageNotArrived{.capturedCount = 1234}),
              "오류 | 카메라에서 이미지가 오지 않았습니다. 5초 동안 기다린 뒤 검사를 멈췄습니다. 그때까지 찍은 이미지 1234장은 남아 있습니다. | 다시 시작");
    EXPECT_EQ(ShowAsRow(LightNotResponding{}),
              "오류 | 조명이 응답하지 않아 검사를 멈췄습니다. | 다시 시작");
    EXPECT_EQ(ShowAsRow(ImageNotSaved{.folder = "/captures/금속 너트"}),
              "오류 | 이미지를 저장하지 못해 검사를 멈췄습니다. 디스크의 남은 공간과 /captures/금속 너트에 쓸 수 있는지 확인해 주세요. | 다시 시작");
    EXPECT_EQ(ShowAsRow(DiskSpaceLow{.availableBytes = 42'000'000'000}),
              "오류 | 디스크의 남은 공간이 100GB보다 적어 촬영할 수 없습니다. 공간을 비운 뒤 다시 시작해 주세요. 지금 남은 공간은 42GB입니다. | 다시 시작");
    EXPECT_EQ(ShowAsRow(ResultNotSaved{.folder = "/results"}),
              "오류 | 결과를 저장하지 못했습니다. 디스크의 남은 공간과 /results에 쓸 수 있는지 확인해 주세요. | 다시 저장");
    EXPECT_EQ(ShowAsRow(UnexpectedError{.logFile = "/logs/2026-12-27-01.log"}),
              "오류 | 예상하지 못한 오류로 하던 일을 멈췄습니다. 자세한 내용은 로그 파일에 있습니다: /logs/2026-12-27-01.log | 닫기");
}

TEST(NoticeViewModelTest, shouldShowEveryOtherNoticeAsTheSpecificationSays)
{
    EXPECT_EQ(ShowAsRow(ImagesUnreadable{.unreadableCount = 2, .inspectedCount = 113}),
              "알림 | 이미지 2장을 읽지 못해 건너뛰었습니다. 나머지 113장은 검사했습니다. | 목록에서 보기");
    EXPECT_EQ(ShowAsRow(FolderHasNoImages{}),
              "알림 | 고른 폴더에 이미지가 없습니다. png, jpg, bmp, tif 파일이 든 폴더를 골라 주세요. | 폴더 선택");
    EXPECT_EQ(ShowAsRow(LastFolderMissing{.folder = "/images/metal_nut"}),
              "알림 | 마지막에 쓴 이미지 폴더를 찾지 못했습니다: /images/metal_nut | 폴더 선택");
    EXPECT_EQ(ShowAsRow(ReferenceUnreadable{.mode = Mode::Dataset}),
              "알림 | 데이터셋 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요. | 검사 기준 만들기");
    EXPECT_EQ(ShowAsRow(ReferenceUnreadable{.mode = Mode::Live}),
              "알림 | 실시간 캡처 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요. | 검사 기준 만들기");
    EXPECT_EQ(ShowAsRow(SettingsUnreadable{}),
              "알림 | 저장된 설정을 읽지 못해 처음 상태로 시작했습니다. | 닫기");
}

TEST(NoticeViewModelTest, shouldRoundTheSpaceLeftOnTheDiskDown)
{
    const auto showSpace = [](uint64_t availableBytes) { return ShowAsRow(DiskSpaceLow{.availableBytes = availableBytes}); };

    EXPECT_THAT(showSpace(0), HasSubstr("지금 남은 공간은 0GB입니다."));
    EXPECT_THAT(showSpace(999'999'999), HasSubstr("지금 남은 공간은 0GB입니다."));
    EXPECT_THAT(showSpace(1'000'000'000), HasSubstr("지금 남은 공간은 1GB입니다."));
    EXPECT_THAT(showSpace(99'999'999'999), HasSubstr("지금 남은 공간은 99GB입니다."));
}

TEST(NoticeViewModelTest, shouldAskForWhatTheButtonSays)
{
    EXPECT_THAT(PressButtonOf(CameraNotFound{}), ElementsAre(NoticeAction::FindCameras));
    EXPECT_THAT(PressButtonOf(CameraNotConnected{}), ElementsAre(NoticeAction::Restart));
    EXPECT_THAT(PressButtonOf(ImageNotArrived{}), ElementsAre(NoticeAction::Restart));
    EXPECT_THAT(PressButtonOf(LightNotResponding{}), ElementsAre(NoticeAction::Restart));
    EXPECT_THAT(PressButtonOf(ImageNotSaved{}), ElementsAre(NoticeAction::Restart));
    EXPECT_THAT(PressButtonOf(DiskSpaceLow{}), ElementsAre(NoticeAction::Restart));
    EXPECT_THAT(PressButtonOf(ResultNotSaved{}), ElementsAre(NoticeAction::SaveAgain));
    EXPECT_THAT(PressButtonOf(ImagesUnreadable{}), ElementsAre(NoticeAction::ShowInList));
    EXPECT_THAT(PressButtonOf(FolderHasNoImages{}), ElementsAre(NoticeAction::SelectFolder));
    EXPECT_THAT(PressButtonOf(LastFolderMissing{}), ElementsAre(NoticeAction::SelectFolder));
    EXPECT_THAT(PressButtonOf(ReferenceUnreadable{}), ElementsAre(NoticeAction::CreateReference));
    EXPECT_THAT(PressButtonOf(SettingsUnreadable{}), ElementsAre(NoticeAction::Close));
    EXPECT_THAT(PressButtonOf(UnexpectedError{}), ElementsAre(NoticeAction::Close));
}

TEST(NoticeViewModelTest, shouldShowNothingAtFirst)
{
    const CNoticeViewModel viewModel;

    EXPECT_FALSE(viewModel.IsVisible());
    EXPECT_FALSE(viewModel.IsError());
    EXPECT_EQ(viewModel.GetText(), QString{});
    EXPECT_EQ(viewModel.GetButtonText(), QString{});
}

TEST(NoticeViewModelTest, shouldReplaceTheNoticeWithANewOne)
{
    CNoticeViewModel viewModel;
    std::vector<NoticeAction> actions;
    QObject::connect(&viewModel, &CNoticeViewModel::ActionRequested, [&actions](NoticeAction action) { actions.push_back(action); });

    viewModel.Show(LightNotResponding{});
    viewModel.Show(SettingsUnreadable{});

    EXPECT_TRUE(viewModel.IsVisible());
    EXPECT_EQ(GetRow(viewModel), "알림 | 저장된 설정을 읽지 못해 처음 상태로 시작했습니다. | 닫기");

    // The replaced notice does not come back.
    viewModel.InvokeAction();
    EXPECT_FALSE(viewModel.IsVisible());
    EXPECT_THAT(actions, ElementsAre(NoticeAction::Close));
}

TEST(NoticeViewModelTest, shouldRemoveTheNoticeWithoutAskingForAnything)
{
    CNoticeViewModel viewModel;
    std::vector<NoticeAction> actions;
    QObject::connect(&viewModel, &CNoticeViewModel::ActionRequested, [&actions](NoticeAction action) { actions.push_back(action); });

    viewModel.Show(LightNotResponding{});
    viewModel.Clear();

    EXPECT_FALSE(viewModel.IsVisible());
    EXPECT_FALSE(viewModel.IsError());
    EXPECT_EQ(viewModel.GetText(), QString{});
    EXPECT_EQ(viewModel.GetButtonText(), QString{});

    // There is no button to press now.
    viewModel.InvokeAction();
    EXPECT_THAT(actions, IsEmpty());
}

TEST(NoticeViewModelTest, shouldRemoveTheNoticeBeforeItAsksForTheAction)
{
    CNoticeViewModel viewModel;
    std::vector<bool> visibleAtRequest;
    QObject::connect(&viewModel, &CNoticeViewModel::ActionRequested, [&](NoticeAction) {
        visibleAtRequest.push_back(viewModel.IsVisible());
        // What was asked for can fail right away.
        viewModel.Show(ResultNotSaved{.folder = "/results"});
    });

    viewModel.Show(ResultNotSaved{.folder = "/results"});
    viewModel.InvokeAction();

    EXPECT_THAT(visibleAtRequest, ElementsAre(false));
    EXPECT_TRUE(viewModel.IsVisible());
}

TEST(NoticeViewModelTest, shouldTakeAwayOnlyThatNoCameraWasFound)
{
    CNoticeViewModel viewModel;

    viewModel.Show(CameraNotFound{});
    viewModel.ClearCameraNotFound();
    EXPECT_FALSE(viewModel.IsVisible());

    for (const Notice& other : std::vector<Notice>{CameraNotConnected{}, ResultNotSaved{}, ReferenceUnreadable{}, UnexpectedError{}})
    {
        viewModel.Show(other);
        viewModel.ClearCameraNotFound();
        EXPECT_TRUE(viewModel.IsVisible()) << GetRow(viewModel);
    }
}

TEST(NoticeViewModelTest, shouldTakeAwayOnlyThatTheResultsWereNotSaved)
{
    CNoticeViewModel viewModel;

    viewModel.Show(ResultNotSaved{.folder = "/results"});
    viewModel.ClearResultNotSaved();
    EXPECT_FALSE(viewModel.IsVisible());

    for (const Notice& other : std::vector<Notice>{ImageNotSaved{}, ReferenceUnreadable{}, SettingsUnreadable{}, UnexpectedError{}})
    {
        viewModel.Show(other);
        viewModel.ClearResultNotSaved();
        EXPECT_TRUE(viewModel.IsVisible()) << GetRow(viewModel);
    }
}

TEST(NoticeViewModelTest, shouldTakeAwayOnlyThatTheReferenceOfAModeIsUnreadable)
{
    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        CNoticeViewModel viewModel;
        const Mode otherMode = mode == Mode::Dataset ? Mode::Live : Mode::Dataset;

        viewModel.Show(ReferenceUnreadable{.mode = mode});
        viewModel.ClearReferenceUnreadable(otherMode);
        EXPECT_TRUE(viewModel.IsVisible()) << GetRow(viewModel);
        viewModel.ClearReferenceUnreadable(mode);
        EXPECT_FALSE(viewModel.IsVisible()) << GetRow(viewModel);

        for (const Notice& other : std::vector<Notice>{ResultNotSaved{}, SettingsUnreadable{}, UnexpectedError{}})
        {
            viewModel.Show(other);
            viewModel.ClearReferenceUnreadable(mode);
            EXPECT_TRUE(viewModel.IsVisible()) << GetRow(viewModel);
        }
    }
}

TEST(NoticeViewModelTest, shouldTellOnlyRealChanges)
{
    CNoticeViewModel viewModel;
    std::vector<bool> visibleAtChange;
    QObject::connect(&viewModel, &CNoticeViewModel::Changed, [&] { visibleAtChange.push_back(viewModel.IsVisible()); });

    viewModel.Clear();
    viewModel.ClearCameraNotFound();
    viewModel.ClearResultNotSaved();
    viewModel.ClearReferenceUnreadable(Mode::Dataset);
    EXPECT_THAT(visibleAtChange, IsEmpty());

    viewModel.Show(LightNotResponding{});
    viewModel.Show(SettingsUnreadable{});
    viewModel.Clear();
    viewModel.Clear();
    EXPECT_THAT(visibleAtChange, ElementsAre(true, true, false));

    viewModel.Show(ResultNotSaved{});
    viewModel.ClearResultNotSaved();
    EXPECT_THAT(visibleAtChange, ElementsAre(true, true, false, true, false));
}

TEST(NoticeViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    CNoticeViewModel viewModel;
    std::vector<NoticeAction> actions;
    QObject::connect(&viewModel, &CNoticeViewModel::ActionRequested, [&actions](NoticeAction action) { actions.push_back(action); });
    QQmlEngine engine;
    // Each property has its own binding, so each one must tell its changes itself.
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property NoticeViewModel notice
        readonly property bool shownVisible: notice.visible
        readonly property bool shownError: notice.error
        readonly property string shownText: notice.text
        readonly property string shownButton: notice.buttonText
        function press() { notice.InvokeAction() }
    })");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"notice", QVariant::fromValue(&viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    EXPECT_THAT(GetShown(*pObject), ElementsAre("false", "false", "", ""));

    viewModel.Show(LightNotResponding{});
    EXPECT_THAT(GetShown(*pObject), ElementsAre("true", "true", "조명이 응답하지 않아 검사를 멈췄습니다.", "다시 시작"));

    QMetaObject::invokeMethod(pObject.get(), "press");
    EXPECT_THAT(GetShown(*pObject), ElementsAre("false", "false", "", ""));
    EXPECT_THAT(actions, ElementsAre(NoticeAction::Restart));
}

TEST(NoticeViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "NoticeViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
