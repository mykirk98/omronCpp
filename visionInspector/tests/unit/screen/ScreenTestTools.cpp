#include "ScreenTestTools.h"

#include <latch>
#include <stop_token>

#include <QByteArray>
#include <QQmlEngine>
#include <QString>

#include "JobThread.h"

std::unique_ptr<QQmlComponent> MakeComponent(QQmlEngine& engine, const std::string& sBody)
{
    std::unique_ptr<QQmlComponent> pComponent = std::make_unique<QQmlComponent>(&engine);
    pComponent->setData(QByteArray::fromStdString("import QtQml\nimport VisionInspector\n" + sBody), QUrl{});
    return pComponent;
}

QUrl GetUrl(const std::filesystem::path& folder)
{
    return QUrl::fromLocalFile(QString::fromStdString(folder.string()));
}

void WaitForJobs(CJobThread& jobThread)
{
    const std::shared_ptr<std::latch> pEnded = std::make_shared<std::latch>(1);
    jobThread.Post([pEnded](std::stop_token) { pEnded->count_down(); }, [] {});
    pEnded->wait();
}
