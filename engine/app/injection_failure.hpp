#pragma once

#include <string>

#include "edgecross/platform/portal_injector.hpp"

namespace edgecross::app {

// Tells the user why input injection does not work and what to do next.
// Returns the exit code for it.
int report_injection_error(const platform::InjectionError& error);

}  // namespace edgecross::app
