#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include "FrameRouter.h"

class QSGNode;

/**
 * @brief The newest image of one camera in the window, as large as fits the item without being cut or stretched. Nothing is drawn beside it, nor without an image.
 */
class CVideoItem : public QQuickItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(VideoItem)
    Q_PROPERTY(CFrameRouter* router READ GetRouter WRITE SetRouter NOTIFY Changed)
    Q_PROPERTY(QString camera READ GetCamera WRITE SetCamera NOTIFY Changed)

public:
    CVideoItem();

    /**
     * @brief Get where the images come from.
     * @return Router of the images, or `nullptr` without one.
     */
    [[nodiscard]] CFrameRouter* GetRouter() const noexcept;

    /**
     * @brief Take the images from another router from now on.
     * @param pRouter Router of the images, which may end before this object, or `nullptr` to draw nothing.
     */
    void SetRouter(CFrameRouter* pRouter);

    /**
     * @brief Get the camera whose images are drawn.
     * @return Serial number of the camera.
     */
    [[nodiscard]] QString GetCamera() const;

    /**
     * @brief Draw the images of another camera from now on.
     * @param camera Serial number of the camera.
     */
    void SetCamera(const QString& camera);

signals:
    /**
     * @brief Tell that the images come from another router or camera.
     */
    void Changed();

protected:
    /** @brief Runs on the thread that draws, while the thread of the window waits for it. */
    QSGNode* updatePaintNode(QSGNode* pOldNode, UpdatePaintNodeData* pData) override;

private:
    QPointer<CFrameRouter> m_pRouter;
    QString m_camera;
};
