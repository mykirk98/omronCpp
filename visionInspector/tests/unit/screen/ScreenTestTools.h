#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include <QQmlComponent>
#include <QUrl>

class CJobThread;
class QQmlEngine;

/**
 * @brief Make a QML component that knows the types of the program.
 * @param engine Engine of the component, which must outlive it.
 * @param sBody QML text that follows the imports.
 * @return Component that can be created, or that tells why it cannot be.
 */
[[nodiscard]] std::unique_ptr<QQmlComponent> MakeComponent(QQmlEngine& engine, const std::string& sBody);

/**
 * @brief Write a folder the way the window for choosing one gives it.
 * @param folder Full path of the folder.
 * @return Address of the folder.
 */
[[nodiscard]] QUrl GetUrl(const std::filesystem::path& folder);

/**
 * @brief Wait until all jobs posted before have ended, but leave what they reported waiting for the thread that calls this.
 * @param jobThread Thread that runs the jobs.
 */
void WaitForJobs(CJobThread& jobThread);
