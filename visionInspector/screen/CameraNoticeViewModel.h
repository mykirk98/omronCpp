#pragma once

#include <optional>

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include "CameraNotice.h"

class CCameraEvents;

/**
 * @brief The one notice of the camera workspace on the screen, with its text and its button. It shows what `CCameraEvents` told last, until its button is pressed.
 */
class CCameraNoticeViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraNoticeViewModel)
    QML_UNCREATABLE("CameraNoticeViewModel is made in C++")
    Q_PROPERTY(bool visible READ IsVisible NOTIFY Changed)
    Q_PROPERTY(bool error READ IsError NOTIFY Changed)
    Q_PROPERTY(QString text READ GetText NOTIFY Changed)
    Q_PROPERTY(QString buttonText READ GetButtonText NOTIFY Changed)

public:
    /**
     * @param events Tells each time the notice changes.
     */
    explicit CCameraNoticeViewModel(const CCameraEvents& events);

    /**
     * @brief Hide the notice and tell that its button was pressed, if there is a notice.
     */
    Q_INVOKABLE void InvokeAction();

    /**
     * @brief Tell whether there is a notice.
     */
    [[nodiscard]] bool IsVisible() const noexcept;

    /**
     * @brief Tell whether the notice is about an error, not only information.
     */
    [[nodiscard]] bool IsError() const noexcept;

    /**
     * @brief Get what the notice tells a person.
     * @return Text of the notice, or an empty text without a notice.
     */
    [[nodiscard]] QString GetText() const;

    /**
     * @brief Get the name of the button of the notice.
     * @return Name of the button, or an empty text without a notice.
     */
    [[nodiscard]] QString GetButtonText() const;

signals:
    /**
     * @brief Tell that a notice was shown or hidden.
     */
    void Changed();

    /**
     * @brief Tell that the button of a notice was pressed, after that notice was hidden.
     * @param notice The notice whose button was pressed, which `CCameraNoticeBoard` still has unless another one came meanwhile.
     */
    void ActionRequested(const CameraNotice& notice);

private:
    std::optional<CameraNotice> m_notice;
};
