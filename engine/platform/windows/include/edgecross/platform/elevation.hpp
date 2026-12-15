#pragma once

namespace edgecross::platform {

// Whether the window in front belongs to an app with more rights than
// EdgeCross, such as one running as administrator. Windows then keeps the
// keyboard and mouse hooks from seeing the input (User Interface Privilege
// Isolation), so the capture is blocked until another window is in front.
[[nodiscard]] bool elevated_app_in_front();

}  // namespace edgecross::platform
