#pragma once

#include <map>
#include <mutex>
#include <string>

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <opencv2/core.hpp>

#include "IFrameObserver.h"

/**
 * @brief The newest image of each camera, handed from the threads of the cameras to the items that draw them. It keeps no older image and copies no pixels.
 */
class CFrameRouter final : public QObject, public IFrameObserver
{
    Q_OBJECT
    QML_NAMED_ELEMENT(FrameRouter)
    QML_UNCREATABLE("FrameRouter is made in C++")

public:
    /** @brief Keep the image in place of the one before it; however many arrive while the window is busy, it gets one `FrameArrived` per camera. */
    void OnFrame(const std::string& sSerialNumber, const cv::Mat& image) override;

    /**
     * @brief Get the newest image of a camera, on any thread.
     * @param sSerialNumber Serial number of the camera.
     * @return The image with the pixels that the camera gave, or an empty matrix when none arrived since the start or the last `Forget`.
     */
    [[nodiscard]] cv::Mat GetLatest(const std::string& sSerialNumber) const;

    /**
     * @brief Let go of the image of a camera that the window no longer shows, until the camera sends another one, which is kept like any other.
     * @param sSerialNumber Serial number of the camera.
     */
    void Forget(const std::string& sSerialNumber);

signals:
    /**
     * @brief Tell, on the thread of this object, that `GetLatest` gives a newer image.
     * @param serialNumber Serial number of the camera.
     */
    void FrameArrived(const QString& serialNumber);

private:
    /** @brief What is kept of one camera. */
    struct Frame
    {
        cv::Mat image;         ///< The newest one
        bool bWaiting = false; ///< Whether the window has yet to be told about it
    };

    /** @brief Tell the window about the newest image of a camera, unless there is none any more or it was told already. */
    void Announce(const std::string& sSerialNumber);

    mutable std::mutex m_mutex;
    std::map<std::string, Frame> m_frames; ///< By the serial number; only cameras with an image
};
