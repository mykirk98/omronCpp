#include "Workspace.h"

#include <string_view>

// The names are those of docs/camera/data-model.md, section 2.
std::string_view GetWorkspaceName(Workspace workspace) noexcept
{
    return workspace == Workspace::Camera ? "camera" : "inspect";
}
