#pragma once

#include <cstdint>

namespace FNVDT::Resolution {
	enum class Decision {
		Failed,
		Consistent,
		Corrected
	};

	constexpr Decision Decide(
		bool preferencesObserved,
		std::uint32_t requestedWidth, std::uint32_t requestedHeight,
		std::uint32_t internalWidth, std::uint32_t internalHeight) {
		if (!preferencesObserved)
			return Decision::Failed;
		return requestedWidth == internalWidth &&
				requestedHeight == internalHeight
			? Decision::Consistent
			: Decision::Corrected;
	}

	constexpr bool CanApply(Decision decision) {
		return decision != Decision::Failed;
	}
}
