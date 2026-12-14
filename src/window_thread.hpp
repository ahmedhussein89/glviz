#pragma once

namespace glviz::detail {

/// True when no Window exists, or when the caller is on the thread that created the live Window.
/// Used by debug asserts (Texture::upload etc.).
[[nodiscard]] bool onWindowThread() noexcept;

}  // namespace glviz::detail
