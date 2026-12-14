#pragma once

#include "edgecross/core/link_config.hpp"

namespace edgecross::app {

// `--link <file> --fake-input`: runs either side of a link without a real
// keyboard, mouse or desktop, so scripts can test two engines on one machine
// (docs/testing.md). Runs until standard input ends. Returns an exit code.
int run_with_fake_input(const core::LinkConfig& config);

}  // namespace edgecross::app
