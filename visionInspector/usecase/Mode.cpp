#include "Mode.h"

#include <string_view>

// The names are those of docs/inspection/data-model.md, section 2.
std::string_view GetModeName(Mode mode) noexcept
{
    return mode == Mode::Live ? "live" : "dataset";
}
