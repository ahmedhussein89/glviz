#pragma once

#include <string_view>

namespace glviz::detail {

/// True when no Window exists, or when the caller is on the thread that created the live Window.
/// Used by debug asserts (Texture::upload etc.).
[[nodiscard]] bool onWindowThread() noexcept;

/// Identifies the live GL context: 0 when no Window exists, otherwise a number that is new for every Window.
/// A Texture remembers the value it was created under; if it differs, its GL name is gone and must not be used.
[[nodiscard]] unsigned long long contextGeneration() noexcept;

/// Reports through WindowOptions::log of the live Window (stderr when none was given).
void logMessage(std::string_view message);

}  // namespace glviz::detail
