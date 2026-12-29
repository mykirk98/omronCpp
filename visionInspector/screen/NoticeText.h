#pragma once

#include <cstdint>

#include <QString>
#include <QStringView>

struct CameraNotConnected;
struct CameraNotFound;
struct UnexpectedError;

inline constexpr QStringView FIND_AGAIN_BUTTON = u"다시 찾기"; ///< Name of the button that searches for cameras again
inline constexpr QStringView CLOSE_BUTTON = u"닫기";           ///< Name of the button that only removes a notice

/**
 * @brief Write that no camera was found, the same way in both workspaces.
 * @param notice Notice to write.
 * @return Text of the notice.
 */
[[nodiscard]] QString GetNoticeText(const CameraNotFound& notice);

/**
 * @brief Write that the program could not connect to a camera, the same way in both workspaces.
 * @param notice Notice to write.
 * @return Text of the notice.
 */
[[nodiscard]] QString GetNoticeText(const CameraNotConnected& notice);

/**
 * @brief Write that the work stopped because of an error that nobody expected, the same way in both workspaces.
 * @param notice Notice to write.
 * @return Text of the notice.
 */
[[nodiscard]] QString GetNoticeText(const UnexpectedError& notice);

/**
 * @brief Write the space left on a disk for a person to read.
 * @param bytes Space in bytes.
 * @return Whole number of GB, rounded down and without the unit.
 */
[[nodiscard]] QString GetSpaceText(uint64_t bytes);
