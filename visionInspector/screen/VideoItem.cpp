#include "VideoItem.h"

#include <memory>

#include <QImage>
#include <QObject>
#include <QPointF>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRectF>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QSizeF>
#include <QString>
#include <Qt>
#include <QtTypes>
#include <opencv2/core.hpp>

#include "FrameRouter.h"

/** @brief Give Qt an image without copying its pixels, which live until Qt has let go of them. */
static QImage Wrap(const cv::Mat& image)
{
    // Qt reads the pixels only when it draws the window, and the router may have a newer image by then.
    const QImageCleanupFunction fnLetGo = [](void* pInfo) { const std::unique_ptr<cv::Mat> pKept{static_cast<cv::Mat*>(pInfo)}; };
    const uchar* const pPixels = image.data; // Being constant, they are not written through the image of Qt.
    const QImage::Format format = image.channels() == 1 ? QImage::Format_Grayscale8 : QImage::Format_BGR888;
    return QImage{pPixels, image.cols, image.rows, static_cast<qsizetype>(image.step), format, fnLetGo, std::make_unique<cv::Mat>(image).release()};
}

/** @brief Find the largest place in the middle of an area that has the ratio of an image. */
static QRectF Fit(const cv::Mat& image, const QRectF& area)
{
    QRectF place{QPointF{}, QSizeF(image.cols, image.rows).scaled(area.size(), Qt::KeepAspectRatio)};
    place.moveCenter(area.center());
    return place;
}

CVideoItem::CVideoItem()
{
    setFlag(ItemHasContents);
}

CFrameRouter* CVideoItem::GetRouter() const noexcept
{
    return m_pRouter;
}

void CVideoItem::SetRouter(CFrameRouter* pRouter)
{
    if (pRouter == m_pRouter)
    {
        return;
    }

    if (m_pRouter)
    {
        disconnect(m_pRouter, nullptr, this, nullptr);
    }

    m_pRouter = pRouter;
    if (pRouter != nullptr)
    {
        connect(pRouter, &CFrameRouter::FrameArrived, this, [this](const QString& serialNumber) {
            if (serialNumber == m_camera)
            {
                update();
            }
        });
        connect(pRouter, &QObject::destroyed, this, &QQuickItem::update);
    }

    update();
    emit Changed();
}

QString CVideoItem::GetCamera() const
{
    return m_camera;
}

void CVideoItem::SetCamera(const QString& camera)
{
    if (camera == m_camera)
    {
        return;
    }

    m_camera = camera;
    update();
    emit Changed();
}

QSGNode* CVideoItem::updatePaintNode(QSGNode* pOldNode, UpdatePaintNodeData* /*pData*/)
{
    // Qt hands over the node of the last time, and takes over the one that it gets.
    std::unique_ptr<QSGSimpleTextureNode> pNode{static_cast<QSGSimpleTextureNode*>(pOldNode)};
    const cv::Mat image = m_pRouter ? m_pRouter->GetLatest(m_camera.toStdString()) : cv::Mat{};
    if (image.empty())
    {
        return nullptr;
    }

    if (!pNode)
    {
        pNode = std::make_unique<QSGSimpleTextureNode>();
        pNode->setOwnsTexture(true);
        pNode->setFiltering(QSGTexture::Linear);
    }

    pNode->setTexture(window()->createTextureFromImage(Wrap(image), QQuickWindow::TextureIsOpaque));
    pNode->setRect(Fit(image, boundingRect()));
    return pNode.release();
}
