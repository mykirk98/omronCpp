#include "FrameRouter.h"

#include <latch>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <QCoreApplication>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "ScreenTestTools.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::UnorderedElementsAre;

static const std::string SERIAL = "SERIAL1";
static const std::string OTHER_SERIAL = "SERIAL2";

/** @brief Make an image with pixels of its own. */
static cv::Mat MakeImage()
{
    return cv::Mat(2, 4, CV_8UC1, cv::Scalar::all(90));
}

/** @brief Tell whether something besides the test keeps the pixels of an image. */
static bool IsKept(const cv::Mat& image)
{
    return image.u->refcount > 1;
}

/** @brief Give images to the router on a thread of their own, as a camera does, and wait until it has them. */
static void Send(CFrameRouter& router, const std::string& sSerialNumber, const std::vector<cv::Mat>& images)
{
    const std::jthread camera{[&] {
        for (const cv::Mat& image : images)
        {
            router.OnFrame(sSerialNumber, image);
        }
    }};
}

/** @brief A window that hears of the images. */
class CFrameRouterTest : public testing::Test
{
protected:
    CFrameRouterTest()
    {
        // Without a receiver, the function runs on the thread that emits the signal.
        QObject::connect(&m_router, &CFrameRouter::FrameArrived, [this](const QString& serialNumber) {
            EXPECT_EQ(std::this_thread::get_id(), m_screenThread);
            m_arrived.push_back(serialNumber.toStdString());
        });
    }

    CFrameRouter m_router;
    std::vector<std::string> m_arrived; ///< Serial numbers in the order of the signals

private:
    const std::thread::id m_screenThread = std::this_thread::get_id();
};

TEST_F(CFrameRouterTest, shouldGiveTheNewestImageOfEachCamera)
{
    const cv::Mat older = MakeImage();
    const cv::Mat newer = MakeImage();
    const cv::Mat other = MakeImage();
    EXPECT_TRUE(m_router.GetLatest(SERIAL).empty());

    Send(m_router, SERIAL, {older});
    EXPECT_EQ(m_router.GetLatest(SERIAL).data, older.data);
    EXPECT_TRUE(m_router.GetLatest(OTHER_SERIAL).empty());

    Send(m_router, SERIAL, {newer});
    Send(m_router, OTHER_SERIAL, {other});
    // The same address means that the pixels were not copied.
    EXPECT_EQ(m_router.GetLatest(SERIAL).data, newer.data);
    EXPECT_EQ(m_router.GetLatest(OTHER_SERIAL).data, other.data);
    EXPECT_FALSE(IsKept(older));
}

TEST_F(CFrameRouterTest, shouldTellOnTheThreadOfTheWindowWhichCameraSentAnImage)
{
    Send(m_router, SERIAL, {MakeImage()});
    Send(m_router, OTHER_SERIAL, {MakeImage()});
    EXPECT_THAT(m_arrived, IsEmpty());

    QCoreApplication::processEvents();
    EXPECT_THAT(m_arrived, ElementsAre(SERIAL, OTHER_SERIAL));

    Send(m_router, SERIAL, {MakeImage()});
    QCoreApplication::processEvents();
    EXPECT_THAT(m_arrived, ElementsAre(SERIAL, OTHER_SERIAL, SERIAL));
}

TEST_F(CFrameRouterTest, shouldTellOncePerCameraAfterTheWindowWasBusy)
{
    Send(m_router, SERIAL, std::vector<cv::Mat>(100, MakeImage()));
    Send(m_router, OTHER_SERIAL, std::vector<cv::Mat>(100, MakeImage()));

    QCoreApplication::processEvents();

    EXPECT_THAT(m_arrived, UnorderedElementsAre(SERIAL, OTHER_SERIAL));
}

TEST_F(CFrameRouterTest, shouldLetGoOfTheImageOfAForgottenCamera)
{
    const cv::Mat image = MakeImage();
    const cv::Mat other = MakeImage();
    Send(m_router, SERIAL, {image});
    Send(m_router, OTHER_SERIAL, {other});

    m_router.Forget(SERIAL);

    EXPECT_FALSE(IsKept(image));
    EXPECT_TRUE(m_router.GetLatest(SERIAL).empty());
    EXPECT_EQ(m_router.GetLatest(OTHER_SERIAL).data, other.data);
    // There is nothing left to draw of the forgotten one.
    QCoreApplication::processEvents();
    EXPECT_THAT(m_arrived, ElementsAre(OTHER_SERIAL));
}

TEST_F(CFrameRouterTest, shouldKeepOnlyTheNewestImageThatArrivesAfterForgetting)
{
    const cv::Mat older = MakeImage();
    const cv::Mat newer = MakeImage();
    Send(m_router, SERIAL, {MakeImage()});

    m_router.Forget(SERIAL);
    Send(m_router, SERIAL, {older, newer});

    EXPECT_EQ(m_router.GetLatest(SERIAL).data, newer.data);
    EXPECT_FALSE(IsKept(older));
    QCoreApplication::processEvents();
    EXPECT_THAT(m_arrived, ElementsAre(SERIAL));
}

TEST(FrameRouterTest, shouldTellAboutTheLastImageWhileAllThreadsUseIt)
{
    constexpr int IMAGES = 10'000;
    const cv::Mat last = MakeImage();
    cv::Mat drawn;
    CFrameRouter router;
    QObject::connect(&router, &CFrameRouter::FrameArrived, [&](const QString& serialNumber) {
        if (serialNumber.toStdString() == SERIAL)
        {
            drawn = router.GetLatest(SERIAL);
        }
    });

    std::latch sent{2};
    const auto send = [&](const std::string& sSerialNumber) {
        for (int i = 0; i < IMAGES; ++i)
        {
            router.OnFrame(sSerialNumber, MakeImage());
        }
        router.OnFrame(sSerialNumber, last);
        sent.count_down();
    };
    const std::jthread camera{send, SERIAL};
    const std::jthread forgottenCamera{send, OTHER_SERIAL};
    const std::jthread drawing{[&](const std::stop_token& stopToken) {
        while (!stopToken.stop_requested())
        {
            EXPECT_LE(router.GetLatest(OTHER_SERIAL).rows, last.rows);
        }
    }};
    while (!sent.try_wait())
    {
        QCoreApplication::processEvents();
        router.Forget(OTHER_SERIAL);
    }
    QCoreApplication::processEvents();

    EXPECT_EQ(drawn.data, last.data);
}

TEST(FrameRouterTest, shouldBeATypeThatQmlReceives)
{
    CFrameRouter router;
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "QtObject { required property FrameRouter router }");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"router", QVariant::fromValue(&router)}})};

    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    EXPECT_EQ(pObject->property("router").value<CFrameRouter*>(), &router);
}

TEST(FrameRouterTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "FrameRouter {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
