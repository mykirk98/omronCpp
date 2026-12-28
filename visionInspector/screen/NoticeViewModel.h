#pragma once

#include <optional>

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include "Mode.h"
#include "Notice.h"

/**
 * @brief What a person asks for with the button of a notice.
 */
enum class NoticeAction
{
    FindCameras,     ///< Search for cameras again
    Restart,         ///< Start the inspection again
    SaveAgain,       ///< Save the results again
    ShowInList,      ///< Show the images that could not be read in the list
    SelectFolder,    ///< Select an image folder
    CreateReference, ///< Create a reference
    Close            ///< Only remove the notice
};

/**
 * @brief The one notice on the screen, with its text and its button. It is empty until a notice is shown.
 */
class CNoticeViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(NoticeViewModel)
    QML_UNCREATABLE("NoticeViewModel is made in C++")
    Q_PROPERTY(bool visible READ IsVisible NOTIFY Changed)
    Q_PROPERTY(bool error READ IsError NOTIFY Changed)
    Q_PROPERTY(QString text READ GetText NOTIFY Changed)
    Q_PROPERTY(QString buttonText READ GetButtonText NOTIFY Changed)

public:
    /**
     * @brief Show a notice in place of the one before it.
     * @param notice Problem to tell a person about.
     */
    void Show(const Notice& notice);

    /**
     * @brief Remove the notice, if there is one.
     */
    void Clear();

    /**
     * @brief Remove the notice that no camera was found, and leave any other one.
     */
    void ClearCameraNotFound();

    /**
     * @brief Remove the notice that the results were not saved, and leave any other one.
     */
    void ClearResultNotSaved();

    /**
     * @brief Remove the notice that the reference of a mode could not be read, and leave any other one.
     * @param mode Mode that has a reference again.
     */
    void ClearReferenceUnreadable(Mode mode);

    /**
     * @brief Remove the notice and ask for what its button says, if there is a notice.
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
     * @brief Tell that a notice was shown or removed.
     */
    void Changed();

    /**
     * @brief Tell that the button of a notice was pressed, after that notice was removed.
     * @param action What the button asks for.
     */
    void ActionRequested(NoticeAction action);

private:
    std::optional<Notice> m_notice;
};
