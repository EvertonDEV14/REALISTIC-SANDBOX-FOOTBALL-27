#pragma once
#include <filesystem>
#include <memory>

#include "app/App.hpp"

namespace rsf {

// Walks through the main screens and saves a PNG of each one
// (--screenshot-tour <folder>). Used to review the layout at any window size.
std::unique_ptr<AppDriver> makeScreenshotTour(const std::filesystem::path& folder);

}  // namespace rsf
