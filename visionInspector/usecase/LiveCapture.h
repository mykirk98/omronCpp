#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>

#include "Notice.h"

class CCurrentBasis;
class CInspectionSession;
class ICameraGateway;
class ICaptureObserver;
class ICaptureStore;
class IClock;
class ILight;
class ILogger;
struct CameraDescriptor;

/**
 * @brief What `CLiveCapture` uses outside the program.
 */
struct LiveCapturePorts
{
    ICameraGateway& camera; ///< Connects to the camera
    ILight& light;          ///< Shines on the part while an image is captured
    ICaptureStore& store;   ///< Keeps the images
    const IClock& clock;    ///< Tells when the capture starts and when each image is asked for
    ILogger& logger;        ///< Gets a line when `Run` begins and when it ends, however it ends, four for each image and one for each problem
};

/**
 * @brief What came of a capture.
 */
struct CaptureOutcome
{
    size_t capturedCount = 0;     ///< Number of images that the list got
    std::optional<Notice> notice; ///< Last problem when one ended the capture, or nothing when a stop did
};

/**
 * @brief The capture of images with one camera, one after another. Each image is saved and inspected before the next one is captured.
 */
class CLiveCapture final
{
public:
    static constexpr std::chrono::seconds CONNECT_TIMEOUT{30};         ///< Longest time that connecting to the camera may take
    static constexpr std::chrono::seconds IMAGE_TIMEOUT{5};            ///< Longest time that an image may take to arrive
    static constexpr uint64_t MINIMUM_FREE_BYTES = 100'000'000'000ULL; ///< Space on the disk below which no image is captured

    /**
     * @param liveSession List of the live mode; must outlive this object.
     * @param basis What the images are judged with; must outlive this object.
     * @param ports What the capture uses outside the program; what it refers to must outlive this object.
     */
    CLiveCapture(CInspectionSession& liveSession, const CCurrentBasis& basis, const LiveCapturePorts& ports);

    /**
     * @brief Fill the list anew with images from a camera until a stop or a problem, then leave the camera disconnected and the light off, unless it does not respond.
     * @param camera Camera to capture with.
     * @param observer Told once when the folder for the images exists, and each time that the light was turned on or off.
     * @param stopToken A stop ends the connecting, or the capture after the image in progress; one before the camera is connected leaves the list as it is.
     * @return How many images the list got, and the last problem if one ended the capture.
     */
    [[nodiscard]] CaptureOutcome Run(const CameraDescriptor& camera, ICaptureObserver& observer, std::stop_token stopToken);

private:
    CInspectionSession& m_session;
    const CCurrentBasis& m_basis;
    const LiveCapturePorts m_ports;
};
