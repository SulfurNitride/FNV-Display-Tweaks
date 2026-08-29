#include "fnvdt/Geometry.hpp"

using FNVDT::Geometry::AspectRatiosMatch;
using FNVDT::Geometry::Height;
using FNVDT::Geometry::Rectangle;
using FNVDT::Geometry::RectanglesNearlyEqual;
using FNVDT::Geometry::Width;

constexpr Rectangle kPrimary{ 0, 0, 3840, 2160 };
constexpr Rectangle kWineInset{ 1, 1, 3839, 2159 };
constexpr Rectangle kOutsideTolerance{ 2, 0, 3840, 2160 };
constexpr Rectangle kLeftMonitor{ -1920, 0, 0, 1080 };

static_assert(Width(kPrimary) == 3840);
static_assert(Height(kPrimary) == 2160);
static_assert(Width(kLeftMonitor) == 1920);
static_assert(Height(kLeftMonitor) == 1080);
static_assert(RectanglesNearlyEqual(kPrimary, kWineInset, 1));
static_assert(!RectanglesNearlyEqual(kPrimary, kOutsideTolerance, 1));
static_assert(AspectRatiosMatch(1920, 1080, 3840, 2160));
static_assert(AspectRatiosMatch(1366, 768, 1920, 1080));
static_assert(!AspectRatiosMatch(1920, 1200, 3840, 2160));
static_assert(!AspectRatiosMatch(0, 1080, 3840, 2160));
