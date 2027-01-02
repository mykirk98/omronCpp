#include "CameraNoticeViewModel.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QMetaObject>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <QVariantMap>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraNotice.h"
#include "CameraSettings.h"
#include "Notice.h"
#include "ScreenTestTools.h"

using testing::AllOf;
using testing::ElementsAre;
using testing::Field;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::VariantWith;

static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL1", .sModelName = "MODEL1", .sTableName = "12MP_1"};
static const CameraDescriptor CAMERA_WITHOUT_NAME{.sSerialNumber = "SERIAL2", .sModelName = "MODEL2", .sTableName = ""};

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

/** @brief A window that shows the notice of the camera workspace. */
class CCameraNoticeViewModelTest : public testing::Test
{
protected:
    CCameraNoticeViewModelTest()
    {
        QObject::connect(&m_viewModel, &CCameraNoticeViewModel::ActionRequested, [this](const CameraNotice& notice) { m_requests.push_back(notice); });
    }

    /** @brief Change the notice the way the camera workspace does, and wait until the window knows. */
    void Show(const std::optional<CameraNotice>& notice)
    {
        m_events.OnNoticeChanged(notice);
        QCoreApplication::processEvents();
    }

    /** @brief Write what the view model shows as a row of the table in section 8.2 of the specification: kind, text and button. */
    [[nodiscard]] std::string GetRow() const
    {
        const std::string sKind = m_viewModel.IsError() ? "오류" : "알림";
        return sKind + " | " + m_viewModel.GetText().toStdString() + " | " + m_viewModel.GetButtonText().toStdString();
    }

    /** @brief Show a notice and write it as a row of the table. */
    std::string ShowAsRow(const CameraNotice& notice)
    {
        Show(notice);
        return GetRow();
    }

    /** @brief Show a notice and read its text. */
    std::string ShowAsText(const CameraNotice& notice)
    {
        Show(notice);
        return m_viewModel.GetText().toStdString();
    }

    CCameraEvents m_events;
    CCameraNoticeViewModel m_viewModel{m_events};
    std::vector<CameraNotice> m_requests;
};

TEST_F(CCameraNoticeViewModelTest, shouldShowEveryErrorAsTheSpecificationSays)
{
    EXPECT_EQ(ShowAsRow(CameraNotFound{}),
              "오류 | 카메라를 찾지 못했습니다. 카메라의 전원과 케이블을 확인해 주세요. macOS의 시스템 설정 > 개인정보 보호 및 보안 > 로컬 네트워크에서 이 프로그램이 허용되어 있는지도 확인해 주세요. | 다시 찾기");
    EXPECT_EQ(ShowAsRow(CameraNotConnected{.sCameraName = "12MP_1"}),
              "오류 | 카메라 12MP_1에 연결하지 못했습니다. 다른 프로그램이 쓰고 있지 않은지 확인해 주세요. | 닫기");
    EXPECT_EQ(ShowAsRow(PixelFormatNotSupported{.camera = CAMERA, .sPixelFormat = "BayerRG12"}),
              "오류 | 카메라 12MP_1의 픽셀 형식(BayerRG12)은 볼 수 없습니다. 8비트 흑백이나 8비트 베이어 형식으로 바꾼 뒤 다시 연결해 주세요. | 닫기");
    EXPECT_EQ(ShowAsRow(CameraLost{.camera = CAMERA}),
              "오류 | 카메라 12MP_1의 연결이 끊겼습니다. 케이블을 확인해 주세요. 다시 연결되면 영상이 이어집니다. | 닫기");
    EXPECT_EQ(ShowAsRow(CameraValueNotChanged{.camera = CAMERA, .setting = CameraSetting::Exposure, .usedValue = 9.5}),
              "오류 | 카메라 12MP_1의 노출 시간을 바꾸지 못했습니다. 카메라가 쓰는 값은 9.5 ms입니다. | 닫기");
    EXPECT_EQ(ShowAsRow(SetImageNotArrived{.setNumber = 3, .cameraNames = {"12MP_1", "12MP_2"}, .savedCount = 2}),
              "오류 | 묶음 003에서 카메라 12MP_1, 12MP_2의 이미지가 오지 않았습니다. 온 이미지 2장은 저장했습니다. | 닫기");
    EXPECT_EQ(ShowAsRow(SetNotSaved{.setNumber = 3, .folder = "/captures/금속 너트"}),
              "오류 | 묶음 003의 이미지를 저장하지 못했습니다. 디스크의 남은 공간과 /captures/금속 너트에 쓸 수 있는지 확인해 주세요. | 닫기");
    EXPECT_EQ(ShowAsRow(SetNotCaptured{}),
              "오류 | 카메라에서 이미지가 한 장도 오지 않아 묶음을 만들지 못했습니다. | 닫기");
    EXPECT_EQ(ShowAsRow(DiskSpaceLow{.availableBytes = 42'000'000'000}),
              "오류 | 디스크의 남은 공간이 100GB보다 적어 촬영할 수 없습니다. 공간을 비운 뒤 다시 눌러 주세요. 지금 남은 공간은 42GB입니다. | 닫기");
    EXPECT_EQ(ShowAsRow(UnexpectedError{.logFile = "/logs/2026-12-30-01.log"}),
              "오류 | 예상하지 못한 오류로 하던 일을 멈췄습니다. 자세한 내용은 로그 파일에 있습니다: /logs/2026-12-30-01.log | 닫기");
}

TEST_F(CCameraNoticeViewModelTest, shouldShowEveryOtherNoticeAsTheSpecificationSays)
{
    EXPECT_EQ(ShowAsRow(ImagesNotReceived{.camera = CAMERA, .lostCount = 1234}),
              "알림 | 카메라 12MP_1의 이미지 1234장을 받지 못했습니다. 초당 장수를 낮춰 주세요. | 초당 장수 반으로 낮추기");
    EXPECT_EQ(ShowAsRow(WhiteBalanceNotDone{.camera = CAMERA}),
              "알림 | 카메라 12MP_1의 화이트 밸런스를 2분 안에 맞추지 못했습니다. 초당 장수를 올린 뒤 다시 해 주세요. | 닫기");
    EXPECT_EQ(ShowAsRow(PresetValueOutOfRange{.sPresetName = "어두운 부품", .setting = CameraSetting::Gain, .camera = CAMERA}),
              "알림 | 설정 어두운 부품의 게인은 카메라 12MP_1의 범위를 벗어나 보내지 않았습니다. | 닫기");
    EXPECT_EQ(ShowAsRow(PresetsUnreadable{}),
              "알림 | 저장한 카메라 설정을 읽지 못했습니다. 설정을 다시 저장해 주세요. | 닫기");
}

TEST_F(CCameraNoticeViewModelTest, shouldWriteEverySettingThatDidNotChangeWithItsParticleAndItsUnit)
{
    const auto showValue = [this](CameraSetting setting, double usedValue) { return ShowAsText(CameraValueNotChanged{.camera = CAMERA, .setting = setting, .usedValue = usedValue}); };

    EXPECT_EQ(showValue(CameraSetting::Exposure, 45.345), "카메라 12MP_1의 노출 시간을 바꾸지 못했습니다. 카메라가 쓰는 값은 45.3 ms입니다.");
    EXPECT_EQ(showValue(CameraSetting::Gain, 6.0), "카메라 12MP_1의 게인을 바꾸지 못했습니다. 카메라가 쓰는 값은 6.0 dB입니다.");
    EXPECT_EQ(showValue(CameraSetting::FrameRate, 2.99994), "카메라 12MP_1의 초당 장수를 바꾸지 못했습니다. 카메라가 쓰는 값은 3장입니다.");
    EXPECT_EQ(showValue(CameraSetting::BalanceRed, 24.0), "카메라 12MP_1의 화이트 밸런스의 빨강을 바꾸지 못했습니다. 카메라가 쓰는 값은 24입니다.");
    EXPECT_EQ(showValue(CameraSetting::BalanceBlue, 94.0), "카메라 12MP_1의 화이트 밸런스의 파랑을 바꾸지 못했습니다. 카메라가 쓰는 값은 94입니다.");
}

TEST_F(CCameraNoticeViewModelTest, shouldWriteEverySettingOutOfRangeWithItsParticle)
{
    const auto showSetting = [this](CameraSetting setting) { return ShowAsText(PresetValueOutOfRange{.sPresetName = "부품", .setting = setting, .camera = CAMERA}); };

    EXPECT_THAT(showSetting(CameraSetting::Exposure), HasSubstr("설정 부품의 노출 시간은 카메라"));
    EXPECT_THAT(showSetting(CameraSetting::Gain), HasSubstr("설정 부품의 게인은 카메라"));
    EXPECT_THAT(showSetting(CameraSetting::FrameRate), HasSubstr("설정 부품의 초당 장수는 카메라"));
    EXPECT_THAT(showSetting(CameraSetting::BalanceRed), HasSubstr("설정 부품의 화이트 밸런스의 빨강은 카메라"));
    EXPECT_THAT(showSetting(CameraSetting::BalanceBlue), HasSubstr("설정 부품의 화이트 밸런스의 파랑은 카메라"));
}

TEST_F(CCameraNoticeViewModelTest, shouldNameACameraThatIsNotInTheCameraTable)
{
    EXPECT_THAT(ShowAsText(CameraLost{.camera = CAMERA_WITHOUT_NAME}), HasSubstr("카메라 MODEL2 (SERIAL2)의 연결이 끊겼습니다."));
}

// A person types the name of a preset, and a text of Qt has its values put in the places %1, %2 and so on.
TEST_F(CCameraNoticeViewModelTest, shouldShowTheNameOfAPresetAsItWasTyped)
{
    EXPECT_EQ(ShowAsText(PresetValueOutOfRange{.sPresetName = "밝기 %2 %3", .setting = CameraSetting::Gain, .camera = CAMERA}),
              "설정 밝기 %2 %3의 게인은 카메라 12MP_1의 범위를 벗어나 보내지 않았습니다.");
}

TEST_F(CCameraNoticeViewModelTest, shouldRoundTheSpaceLeftOnTheDiskDown)
{
    const auto showSpace = [this](uint64_t availableBytes) { return ShowAsText(DiskSpaceLow{.availableBytes = availableBytes}); };

    EXPECT_THAT(showSpace(999'999'999), HasSubstr("지금 남은 공간은 0GB입니다."));
    EXPECT_THAT(showSpace(1'000'000'000), HasSubstr("지금 남은 공간은 1GB입니다."));
    EXPECT_THAT(showSpace(99'999'999'999), HasSubstr("지금 남은 공간은 99GB입니다."));
}

TEST_F(CCameraNoticeViewModelTest, shouldShowNothingWithoutANotice)
{
    const auto expectNothing = [this] {
        EXPECT_FALSE(m_viewModel.IsVisible());
        EXPECT_FALSE(m_viewModel.IsError());
        EXPECT_EQ(m_viewModel.GetText(), QString{});
        EXPECT_EQ(m_viewModel.GetButtonText(), QString{});
    };

    expectNothing();

    Show(CameraNotFound{});
    EXPECT_TRUE(m_viewModel.IsVisible());

    Show(std::nullopt);
    expectNothing();
}

TEST_F(CCameraNoticeViewModelTest, shouldTellWhichNoticeHadItsButtonPressed)
{
    Show(CameraNotFound{});
    m_viewModel.InvokeAction();
    Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 7});
    m_viewModel.InvokeAction();

    EXPECT_THAT(m_requests, ElementsAre(VariantWith<CameraNotFound>(testing::_),
                                        VariantWith<ImagesNotReceived>(AllOf(Field(&ImagesNotReceived::camera, CAMERA), Field(&ImagesNotReceived::lostCount, 7)))));
}

TEST_F(CCameraNoticeViewModelTest, shouldHideTheNoticeBeforeItTellsThatTheButtonWasPressed)
{
    std::vector<bool> visibleAtRequest;
    QObject::connect(&m_viewModel, &CCameraNoticeViewModel::ActionRequested, [&] { visibleAtRequest.push_back(m_viewModel.IsVisible()); });

    Show(WhiteBalanceNotDone{.camera = CAMERA});
    m_viewModel.InvokeAction();

    EXPECT_THAT(visibleAtRequest, ElementsAre(false));
}

TEST_F(CCameraNoticeViewModelTest, shouldTellOnlyOnceThatAButtonWasPressedTwice)
{
    Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 7});

    // The camera workspace has had no time yet to tell that the notice is gone.
    m_viewModel.InvokeAction();
    m_viewModel.InvokeAction();

    EXPECT_THAT(m_requests, ElementsAre(VariantWith<ImagesNotReceived>(testing::_)));
}

TEST_F(CCameraNoticeViewModelTest, shouldShowTheNextNoticeAfterTheButtonWasPressed)
{
    Show(CameraNotFound{});
    m_viewModel.InvokeAction();

    Show(std::nullopt);
    EXPECT_FALSE(m_viewModel.IsVisible());

    Show(CameraNotFound{});
    EXPECT_TRUE(m_viewModel.IsVisible());
}

TEST_F(CCameraNoticeViewModelTest, shouldAskForNothingWithoutANotice)
{
    Show(CameraNotFound{});
    Show(std::nullopt);

    m_viewModel.InvokeAction();

    EXPECT_THAT(m_requests, IsEmpty());
}

TEST_F(CCameraNoticeViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    QQmlEngine engine;
    // Each property has its own binding, so each one must tell its changes itself.
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property CameraNoticeViewModel notice
        readonly property bool shownVisible: notice.visible
        readonly property bool shownError: notice.error
        readonly property string shownText: notice.text
        readonly property string shownButton: notice.buttonText
        function press() { notice.InvokeAction() }
    })");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"notice", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    EXPECT_THAT(GetShown(*pObject), ElementsAre("false", "false", "", ""));

    Show(SetNotCaptured{});
    EXPECT_THAT(GetShown(*pObject), ElementsAre("true", "true", "카메라에서 이미지가 한 장도 오지 않아 묶음을 만들지 못했습니다.", "닫기"));

    QMetaObject::invokeMethod(pObject.get(), "press");
    EXPECT_THAT(GetShown(*pObject), ElementsAre("false", "false", "", ""));
    EXPECT_THAT(m_requests, ElementsAre(VariantWith<SetNotCaptured>(testing::_)));

    // The same notice with another number is a change as well.
    Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 7});
    Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 8});
    EXPECT_THAT(GetShown(*pObject), ElementsAre("true", "false", "카메라 12MP_1의 이미지 8장을 받지 못했습니다. 초당 장수를 낮춰 주세요.", "초당 장수 반으로 낮추기"));

    Show(std::nullopt);
    EXPECT_THAT(GetShown(*pObject), ElementsAre("false", "false", "", ""));
}

TEST_F(CCameraNoticeViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "CameraNoticeViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
