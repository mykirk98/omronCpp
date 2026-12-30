#include "CameraNoticeBoard.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <latch>
#include <optional>
#include <semaphore>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraNotice.h"
#include "CameraSettings.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeLogger.h"
#include "ICameraNoticeObserver.h"
#include "Notice.h"

using testing::AllOf;
using testing::ElementsAre;
using testing::Eq;
using testing::Field;
using testing::IsEmpty;
using testing::Matcher;
using testing::Optional;
using testing::SizeIs;
using testing::VariantWith;

using VisibleNotice = std::optional<CameraNotice>;

static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL2", .sModelName = "MODEL-12", .sTableName = "12MP_2"};
static const CameraDescriptor OTHER_CAMERA{.sSerialNumber = "SERIAL5", .sModelName = "MODEL-5", .sTableName = "5MP_1"};

/** @brief Match a notice of a type that says nothing more, or whose values do not matter to the test. */
template <typename OneNotice>
static Matcher<VisibleNotice> Is()
{
    return Optional(VariantWith<OneNotice>(testing::_));
}

/** @brief Match a notice of a type about a camera. */
template <typename NoticeAboutCamera>
static Matcher<VisibleNotice> IsAbout(const CameraDescriptor& camera)
{
    return Optional(VariantWith<NoticeAboutCamera>(Field(&NoticeAboutCamera::camera, camera)));
}

/** @brief Match the notice about the images that did not arrive from a camera. */
static Matcher<VisibleNotice> IsNotReceived(const CameraDescriptor& camera, uint64_t lostCount)
{
    return Optional(VariantWith<ImagesNotReceived>(AllOf(Field(&ImagesNotReceived::camera, camera),
                                                         Field(&ImagesNotReceived::lostCount, lostCount))));
}

static Matcher<VisibleNotice> IsNoNotice()
{
    return Eq(std::nullopt);
}

/**
 * @brief Observer that is slow with its first call, so that a later change can overtake it unless the board prevents that.
 */
class CSlowObserver final : public ICameraNoticeObserver
{
public:
    /** @param target Gets every notice, the first one late. */
    explicit CSlowObserver(ICameraNoticeObserver& target)
        : m_target(target)
    {
    }

    void WaitForFirstCall()
    {
        m_firstCall.acquire();
    }

    void OnNoticeChanged(const std::optional<CameraNotice>& notice) override
    {
        if (m_bFirst.exchange(false))
        {
            m_firstCall.release();
            // Nothing comes when the board keeps the order, so this ends with the time limit.
            static_cast<void>(m_laterCall.try_acquire_for(std::chrono::milliseconds{200}));
            m_target.OnNoticeChanged(notice);
            return;
        }

        m_target.OnNoticeChanged(notice);
        m_laterCall.release();
    }

private:
    ICameraNoticeObserver& m_target;
    std::atomic<bool> m_bFirst{true};
    std::binary_semaphore m_firstCall{0};
    std::binary_semaphore m_laterCall{0};
};

/** @brief Call a function in several threads at once, with a number from 0 for each thread, and wait until all are done. */
static void RunInThreads(int iCount, const std::function<void(int)>& run)
{
    std::latch allReady{iCount};
    std::vector<std::jthread> threads;
    for (int i = 0; i < iCount; ++i)
    {
        threads.emplace_back([&, i] {
            allReady.arrive_and_wait();
            run(i);
        });
    }
}

class CCameraNoticeBoardTest : public testing::Test
{
protected:
    CFakeCameraNoticeObserver m_observer;
    CFakeLogger m_logger;
    CCameraNoticeBoard m_board{m_observer, m_logger};
};

TEST_F(CCameraNoticeBoardTest, shouldReplaceTheLastNoticeByANewOne)
{
    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");
    m_board.ShowLogged(CameraNotFound{});
    m_board.Show(WhiteBalanceNotDone{.camera = OTHER_CAMERA}, "timeout");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsAbout<CameraLost>(CAMERA), Is<CameraNotFound>(), IsAbout<WhiteBalanceNotDone>(OTHER_CAMERA)));
}

TEST_F(CCameraNoticeBoardTest, shouldLogEveryShownNoticeOnceWithItsCause)
{
    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");
    m_board.Show(WhiteBalanceNotDone{.camera = CAMERA}, "timeout");

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[error] camera_lost camera=12MP_2 cause=no_image",
                                                 "[warning] white_balance_not_done camera=12MP_2 cause=timeout"));
}

TEST_F(CCameraNoticeBoardTest, shouldNotLogANoticeThatIsInTheLogAlready)
{
    m_board.ShowLogged(CameraNotFound{});
    m_board.ShowLogged(UnexpectedError{.logFile = "/logs/2026-12-29-01.log"});

    EXPECT_THAT(m_observer.GetVisible(), Is<UnexpectedError>());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CCameraNoticeBoardTest, shouldRemoveTheNoticeWhenItsButtonIsPressed)
{
    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");

    m_board.Dismiss();

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsAbout<CameraLost>(CAMERA), IsNoNotice()));
}

TEST_F(CCameraNoticeBoardTest, shouldTellNothingWhenThereIsNoNoticeToRemove)
{
    m_board.Dismiss();
    m_board.ResolveCameraNotFound();
    m_board.ResolveCameraLost(CAMERA.sSerialNumber);
    m_board.ResolveImagesNotReceived(CAMERA.sSerialNumber);

    EXPECT_THAT(m_observer.GetCalls(), IsEmpty());
}

TEST_F(CCameraNoticeBoardTest, shouldRemoveTheNoticeAboutNoCameraWhenThereAreCameras)
{
    m_board.ShowLogged(CameraNotFound{});

    m_board.ResolveCameraNotFound();

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(Is<CameraNotFound>(), IsNoNotice()));
}

TEST_F(CCameraNoticeBoardTest, shouldKeepAnotherNoticeWhenThereAreCameras)
{
    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");

    m_board.ResolveCameraNotFound();

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsAbout<CameraLost>(CAMERA)));
}

TEST_F(CCameraNoticeBoardTest, shouldRemoveTheNoticeAboutALostCameraWhenThatCameraIsBack)
{
    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");

    m_board.ResolveCameraLost(OTHER_CAMERA.sSerialNumber);
    EXPECT_THAT(m_observer.GetVisible(), IsAbout<CameraLost>(CAMERA));

    m_board.ResolveCameraLost(CAMERA.sSerialNumber);
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsAbout<CameraLost>(CAMERA), IsNoNotice()));
}

TEST_F(CCameraNoticeBoardTest, shouldRemoveTheNoticeAboutMissingImagesWhenThatCameraCountsFromZero)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");

    m_board.ResolveImagesNotReceived(OTHER_CAMERA.sSerialNumber);
    EXPECT_THAT(m_observer.GetVisible(), IsNotReceived(CAMERA, 37));

    m_board.ResolveImagesNotReceived(CAMERA.sSerialNumber);
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsNotReceived(CAMERA, 37), IsNoNotice()));
}

TEST_F(CCameraNoticeBoardTest, shouldKeepANoticeOfTheSameCameraAboutAnotherProblem)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");
    m_board.ResolveCameraLost(CAMERA.sSerialNumber);
    EXPECT_THAT(m_observer.GetVisible(), IsNotReceived(CAMERA, 37));

    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");
    m_board.ResolveImagesNotReceived(CAMERA.sSerialNumber);
    EXPECT_THAT(m_observer.GetVisible(), IsAbout<CameraLost>(CAMERA));
}

TEST_F(CCameraNoticeBoardTest, shouldOnlyRaiseTheNumberWhenTheSameCameraMissesMoreImages)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 41}, "count_rose");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsNotReceived(CAMERA, 37), IsNotReceived(CAMERA, 41)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] images_not_received camera=12MP_2 lost_count=37 cause=count_rose"));
}

TEST_F(CCameraNoticeBoardTest, shouldChangeTheNumberOfAVisibleNoticeWithoutLoggingIt)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");

    m_board.UpdateImagesNotReceived({.camera = OTHER_CAMERA, .lostCount = 1});
    m_board.UpdateImagesNotReceived({.camera = CAMERA, .lostCount = 38});

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsNotReceived(CAMERA, 37), IsNotReceived(CAMERA, 38)));
    EXPECT_THAT(m_logger.GetLines(), SizeIs(1));
}

TEST_F(CCameraNoticeBoardTest, shouldNotShowANumberWithoutItsNotice)
{
    m_board.UpdateImagesNotReceived({.camera = CAMERA, .lostCount = 1});
    EXPECT_THAT(m_observer.GetCalls(), IsEmpty());

    m_board.Show(CameraValueNotChanged{.camera = CAMERA, .setting = CameraSetting::Gain, .usedValue = 6.0}, "refused");
    m_board.UpdateImagesNotReceived({.camera = CAMERA, .lostCount = 2});

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(Is<CameraValueNotChanged>()));
    EXPECT_THAT(m_logger.GetLines(), SizeIs(1));
}

TEST_F(CCameraNoticeBoardTest, shouldLogMissingImagesAgainAfterTheirNoticeWasGone)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 1}, "count_rose");
    m_board.Dismiss();
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 2}, "count_rose");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsNotReceived(CAMERA, 1), IsNoNotice(), IsNotReceived(CAMERA, 2)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] images_not_received camera=12MP_2 lost_count=1 cause=count_rose",
                                                 "[warning] images_not_received camera=12MP_2 lost_count=2 cause=count_rose"));
}

TEST_F(CCameraNoticeBoardTest, shouldKeepAnErrorAndLogOnceWhenACameraMissesImages)
{
    m_board.Show(CameraLost{.camera = CAMERA}, "no_image");
    m_board.Show(ImagesNotReceived{.camera = OTHER_CAMERA, .lostCount = 5}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = OTHER_CAMERA, .lostCount = 9}, "count_rose");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsAbout<CameraLost>(CAMERA)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[error] camera_lost camera=12MP_2 cause=no_image",
                                                 "[warning] images_not_received camera=5MP_1 lost_count=5 cause=count_rose"));
}

TEST_F(CCameraNoticeBoardTest, shouldKeepTheFirstNoticeAndLogOncePerCameraWhenTwoMissImagesInTurn)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = OTHER_CAMERA, .lostCount = 5}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 41}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = OTHER_CAMERA, .lostCount = 9}, "count_rose");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsNotReceived(CAMERA, 37), IsNotReceived(CAMERA, 41)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] images_not_received camera=12MP_2 lost_count=37 cause=count_rose",
                                                 "[warning] images_not_received camera=5MP_1 lost_count=5 cause=count_rose"));
}

TEST_F(CCameraNoticeBoardTest, shouldShowAndLogTheMissingImagesOfAnotherCameraOnceTheFirstNoticeIsGone)
{
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 37}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = OTHER_CAMERA, .lostCount = 5}, "count_rose");
    m_board.ResolveImagesNotReceived(CAMERA.sSerialNumber);
    m_board.Show(ImagesNotReceived{.camera = OTHER_CAMERA, .lostCount = 9}, "count_rose");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsNotReceived(CAMERA, 37), IsNoNotice(), IsNotReceived(OTHER_CAMERA, 9)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] images_not_received camera=12MP_2 lost_count=37 cause=count_rose",
                                                 "[warning] images_not_received camera=5MP_1 lost_count=5 cause=count_rose",
                                                 "[warning] images_not_received camera=5MP_1 lost_count=9 cause=count_rose"));
}

TEST_F(CCameraNoticeBoardTest, shouldLogHiddenMissingImagesAgainAfterAnotherNoticeWasShown)
{
    m_board.ShowLogged(CameraNotFound{});
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 1}, "count_rose");
    m_board.ShowLogged(UnexpectedError{.logFile = "/logs/2026-12-29-01.log"});
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 2}, "count_rose");
    m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 3}, "count_rose");

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(Is<CameraNotFound>(), Is<UnexpectedError>()));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] images_not_received camera=12MP_2 lost_count=1 cause=count_rose",
                                                 "[warning] images_not_received camera=12MP_2 lost_count=2 cause=count_rose"));
}

TEST_F(CCameraNoticeBoardTest, shouldTellTheNoticesOfTwoThreadsInTheOrderOfTheChanges)
{
    CSlowObserver slowObserver{m_observer};
    CCameraNoticeBoard board{slowObserver, m_logger};
    {
        const std::jthread firstThread{[&] { board.Show(CameraLost{.camera = CAMERA}, "no_image"); }};
        slowObserver.WaitForFirstCall();
        board.Show(CameraLost{.camera = OTHER_CAMERA}, "no_image");
    }

    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(IsAbout<CameraLost>(CAMERA), IsAbout<CameraLost>(OTHER_CAMERA)));
}

TEST_F(CCameraNoticeBoardTest, shouldLogMissingImagesOnceWhenSeveralThreadsTellAboutThem)
{
    constexpr int ROUNDS = 500;
    constexpr int THREADS = 4;

    for (int iRound = 0; iRound < ROUNDS; ++iRound)
    {
        RunInThreads(THREADS, [&](int iThread) {
            m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = static_cast<uint64_t>(iThread) + 1}, "count_rose");
        });
        m_board.Dismiss();
    }

    EXPECT_THAT(m_logger.GetLines(), SizeIs(ROUNDS));
    EXPECT_THAT(m_observer.GetCalls(), SizeIs(ROUNDS * (THREADS + 1)));
}

TEST_F(CCameraNoticeBoardTest, shouldRemoveEachNoticeOnceWhenSeveralThreadsUseTheBoard)
{
    constexpr int THREADS = 4;
    constexpr int ROUNDS = 500;

    RunInThreads(THREADS, [&](int /*iThread*/) {
        for (int iRound = 0; iRound < ROUNDS; ++iRound)
        {
            m_board.Show(ImagesNotReceived{.camera = CAMERA, .lostCount = 1}, "count_rose");
            m_board.ResolveImagesNotReceived(CAMERA.sSerialNumber);
            m_board.Show(CameraLost{.camera = CAMERA}, "no_image");
            m_board.ResolveCameraLost(CAMERA.sSerialNumber);
            m_board.ShowLogged(CameraNotFound{});
            m_board.ResolveCameraNotFound();
            m_board.Show(WhiteBalanceNotDone{.camera = CAMERA}, "timeout");
            m_board.Dismiss();
        }
    });

    const std::vector<VisibleNotice> calls = m_observer.GetCalls();
    const auto removedTwice = std::ranges::adjacent_find(calls, [](const VisibleNotice& earlier, const VisibleNotice& later) { return !earlier && !later; });
    EXPECT_TRUE(removedTwice == calls.end());
    EXPECT_THAT(m_observer.GetVisible(), IsNoNotice());
}
