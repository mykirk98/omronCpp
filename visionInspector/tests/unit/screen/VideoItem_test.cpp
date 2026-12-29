#include "VideoItem.h"

#include <memory>
#include <string>

#include <QColor>
#include <QCoreApplication>
#include <QImage>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSizeF>
#include <QString>
#include <QVariant>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "FrameRouter.h"
#include "ScreenTestTools.h"

static const std::string SERIAL = "SERIAL1";
static const std::string OTHER_SERIAL = "SERIAL2";

// Colors of an image as a camera gives them (blue, green, red), and as `ReadColor` tells them.
static const cv::Scalar RED_PIXEL{0, 0, 255};
static const cv::Scalar BLUE_PIXEL{255, 0, 0};
static const std::string RED = "#ff0000";
static const std::string BLUE = "#0000ff";
static const std::string NOTHING = "#ffffff"; ///< The window itself

/** @brief Make an image of one color. */
static cv::Mat MakeImage(const cv::Scalar& color)
{
    return cv::Mat{10, 10, CV_8UC3, color};
}

/** @brief An item that counts how often it is drawn. */
class CCountingVideoItem final : public CVideoItem
{
public:
    /** @brief Get how often the item was drawn. */
    [[nodiscard]] int GetDrawCount() const noexcept
    {
        return m_iDrawCount;
    }

protected:
    QSGNode* updatePaintNode(QSGNode* pOldNode, UpdatePaintNodeData* pData) override
    {
        ++m_iDrawCount;
        return CVideoItem::updatePaintNode(pOldNode, pData);
    }

private:
    int m_iDrawCount = 0;
};

/** @brief A window that nobody sees, with an item that fills it. */
class CVideoItemTest : public testing::Test
{
protected:
    CVideoItemTest()
    {
        m_window.resize(100, 100);
        m_item.setParentItem(m_window.contentItem());
        m_item.setSize(QSizeF{100, 100});
        m_item.SetRouter(&m_router);
        m_item.SetCamera(QString::fromStdString(SERIAL));
    }

    /** @brief Give an image to the router, as a camera does, and let the window hear of it. */
    void Send(const std::string& sSerialNumber, const cv::Mat& image)
    {
        m_router.OnFrame(sSerialNumber, image);
        QCoreApplication::processEvents();
    }

    /** @brief Draw the window and read the color of one of its pixels as `#<red><green><blue>`. */
    [[nodiscard]] std::string ReadColor(int iX, int iY)
    {
        return m_window.grabWindow().pixelColor(iX, iY).name().toStdString();
    }

    CFrameRouter m_router;
    QQuickWindow m_window;
    CCountingVideoItem m_item;
};

TEST_F(CVideoItemTest, shouldDrawAnImageInItsColor)
{
    Send(SERIAL, MakeImage(RED_PIXEL));

    EXPECT_EQ(ReadColor(50, 50), RED);
}

TEST_F(CVideoItemTest, shouldDrawAGreyImage)
{
    Send(SERIAL, cv::Mat{10, 10, CV_8UC1, cv::Scalar{90}});

    EXPECT_EQ(ReadColor(50, 50), "#5a5a5a");
}

TEST_F(CVideoItemTest, shouldKeepThePlaceOfEachPixel)
{
    // The rows of this width end at an odd address, where Qt itself would leave a gap before the next one.
    cv::Mat image{25, 25, CV_8UC3, RED_PIXEL};
    image.colRange(15, 25).setTo(BLUE_PIXEL);

    Send(SERIAL, image);

    EXPECT_EQ(ReadColor(50, 2), RED);
    EXPECT_EQ(ReadColor(70, 2), BLUE);
    EXPECT_EQ(ReadColor(50, 97), RED);
    EXPECT_EQ(ReadColor(70, 97), BLUE);
}

TEST_F(CVideoItemTest, shouldFitAWideImageBetweenTheSides)
{
    Send(SERIAL, cv::Mat{200, 400, CV_8UC3, RED_PIXEL});

    EXPECT_EQ(ReadColor(50, 23), NOTHING);
    EXPECT_EQ(ReadColor(50, 26), RED);
    EXPECT_EQ(ReadColor(50, 73), RED);
    EXPECT_EQ(ReadColor(50, 76), NOTHING);
    EXPECT_EQ(ReadColor(1, 50), RED);
    EXPECT_EQ(ReadColor(98, 50), RED);
}

TEST_F(CVideoItemTest, shouldFitATallImageBetweenTopAndBottom)
{
    Send(SERIAL, cv::Mat{20, 10, CV_8UC3, RED_PIXEL});

    EXPECT_EQ(ReadColor(23, 50), NOTHING);
    EXPECT_EQ(ReadColor(26, 50), RED);
    EXPECT_EQ(ReadColor(73, 50), RED);
    EXPECT_EQ(ReadColor(76, 50), NOTHING);
    EXPECT_EQ(ReadColor(50, 1), RED);
    EXPECT_EQ(ReadColor(50, 98), RED);
}

TEST_F(CVideoItemTest, shouldFitTheImageAgainAfterTheItemChangedItsSize)
{
    Send(SERIAL, cv::Mat{100, 100, CV_8UC3, RED_PIXEL});
    EXPECT_EQ(ReadColor(2, 50), RED);

    m_item.setSize(QSizeF{100, 50});

    EXPECT_EQ(ReadColor(23, 25), NOTHING);
    EXPECT_EQ(ReadColor(26, 25), RED);
    EXPECT_EQ(ReadColor(50, 48), RED);
}

TEST_F(CVideoItemTest, shouldDrawNothingBeforeTheFirstImage)
{
    EXPECT_EQ(ReadColor(50, 50), NOTHING);
}

TEST_F(CVideoItemTest, shouldDrawTheNewestImageWheneverOneArrives)
{
    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);

    Send(SERIAL, MakeImage(BLUE_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), BLUE);

    // While the window is busy, all but the last one are left out.
    m_router.OnFrame(SERIAL, MakeImage(BLUE_PIXEL));
    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);
}

TEST_F(CVideoItemTest, shouldNotDrawAgainForAnotherCamera)
{
    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);
    const int iDrawCount = m_item.GetDrawCount();

    Send(OTHER_SERIAL, MakeImage(BLUE_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);
    EXPECT_EQ(m_item.GetDrawCount(), iDrawCount);

    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);
    EXPECT_EQ(m_item.GetDrawCount(), iDrawCount + 1);
}

TEST_F(CVideoItemTest, shouldDrawWhatArrivedWhileItWasHidden)
{
    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);

    m_item.setVisible(false);
    Send(SERIAL, MakeImage(BLUE_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), NOTHING);

    m_item.setVisible(true);
    EXPECT_EQ(ReadColor(50, 50), BLUE);
}

TEST_F(CVideoItemTest, shouldDrawTheImageOfTheCameraThatItGetsLater)
{
    Send(SERIAL, MakeImage(RED_PIXEL));
    Send(OTHER_SERIAL, MakeImage(BLUE_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);

    m_item.SetCamera(QString::fromStdString(OTHER_SERIAL));
    EXPECT_EQ(ReadColor(50, 50), BLUE);

    // This one has not sent an image yet, and that of the camera before it must not pass for its own.
    m_item.SetCamera("SERIAL3");
    EXPECT_EQ(ReadColor(50, 50), NOTHING);
}

TEST_F(CVideoItemTest, shouldDrawOnlyTheImagesOfTheRouterThatItHas)
{
    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), RED);
    CFrameRouter other;
    other.OnFrame(SERIAL, MakeImage(BLUE_PIXEL));
    QCoreApplication::processEvents();

    m_item.SetRouter(&other);
    EXPECT_EQ(ReadColor(50, 50), BLUE);

    const int iDrawCount = m_item.GetDrawCount();
    Send(SERIAL, MakeImage(RED_PIXEL));
    EXPECT_EQ(ReadColor(50, 50), BLUE);
    EXPECT_EQ(m_item.GetDrawCount(), iDrawCount);

    m_item.SetRouter(nullptr);
    EXPECT_EQ(ReadColor(50, 50), NOTHING);
}

TEST_F(CVideoItemTest, shouldOutliveTheRouter)
{
    std::unique_ptr<CFrameRouter> pRouter = std::make_unique<CFrameRouter>();
    pRouter->OnFrame(SERIAL, MakeImage(RED_PIXEL));
    m_item.SetRouter(pRouter.get());
    EXPECT_EQ(ReadColor(50, 50), RED);

    pRouter.reset();

    EXPECT_EQ(ReadColor(50, 50), NOTHING);
}

TEST_F(CVideoItemTest, shouldTellWhenItGetsAnotherRouterOrCamera)
{
    int iChangeCount = 0;
    QObject::connect(&m_item, &CVideoItem::Changed, [&] { ++iChangeCount; });

    m_item.SetRouter(&m_router);
    m_item.SetCamera(QString::fromStdString(SERIAL));
    EXPECT_EQ(iChangeCount, 0);

    m_item.SetCamera(QString::fromStdString(OTHER_SERIAL));
    EXPECT_EQ(iChangeCount, 1);

    m_item.SetRouter(nullptr);
    EXPECT_EQ(iChangeCount, 2);
}

TEST_F(CVideoItemTest, shouldBeMadeInQml)
{
    Send(SERIAL, MakeImage(RED_PIXEL));
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "VideoItem { width: 100; height: 100 }");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"camera", QString::fromStdString(SERIAL)}, {"router", QVariant::fromValue(&m_router)}})};

    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    QQuickItem* const pItem = qobject_cast<QQuickItem*>(pObject.get());
    ASSERT_NE(pItem, nullptr);
    m_item.setVisible(false);
    pItem->setParentItem(m_window.contentItem());
    EXPECT_EQ(ReadColor(50, 50), RED);
}
