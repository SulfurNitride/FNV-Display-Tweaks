#include "fnvdt/Geometry.hpp"
#include "fnvdt/Resolution.hpp"

using FNVDT::Geometry::AspectRatiosMatch;
using FNVDT::Geometry::Height;
using FNVDT::Geometry::Rectangle;
using FNVDT::Geometry::RectanglesNearlyEqual;
using FNVDT::Geometry::Width;
using FNVDT::Resolution::CanApply;
using FNVDT::Resolution::Decide;
using FNVDT::Resolution::Decision;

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
static_assert(Decide(true, 1920, 1080, 1920, 1080) == Decision::Consistent);
static_assert(Decide(true, 2560, 1440, 1920, 1080) == Decision::Corrected);
static_assert(Decide(false, 1920, 1080, 1920, 1080) == Decision::Failed);
static_assert(CanApply(Decision::Consistent));
static_assert(CanApply(Decision::Corrected));
static_assert(!CanApply(Decision::Failed));
