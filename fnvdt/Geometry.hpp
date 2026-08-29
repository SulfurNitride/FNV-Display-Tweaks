#pragma once

#include <cstdint>

namespace FNVDT::Geometry {
	struct Rectangle {
		std::int32_t left;
		std::int32_t top;
		std::int32_t right;
		std::int32_t bottom;
	};

	constexpr std::int32_t Width(const Rectangle& rectangle) {
		return rectangle.right - rectangle.left;
	}

	constexpr std::int32_t Height(const Rectangle& rectangle) {
		return rectangle.bottom - rectangle.top;
	}

	constexpr bool NearlyEqual(
		std::int32_t first, std::int32_t second, std::int32_t tolerance) {
		const std::int64_t difference = static_cast<std::int64_t>(first) - second;
		return difference >= -tolerance && difference <= tolerance;
	}

	constexpr bool RectanglesNearlyEqual(
		const Rectangle& left, const Rectangle& right,
		std::int32_t tolerance) {
		return NearlyEqual(left.left, right.left, tolerance) &&
			NearlyEqual(left.top, right.top, tolerance) &&
			NearlyEqual(left.right, right.right, tolerance) &&
			NearlyEqual(left.bottom, right.bottom, tolerance);
	}

	constexpr bool AspectRatiosMatch(
		std::uint32_t firstWidth, std::uint32_t firstHeight,
		std::uint32_t secondWidth, std::uint32_t secondHeight,
		std::uint32_t toleranceDenominator = 200) {
		if (!firstWidth || !firstHeight || !secondWidth || !secondHeight ||
			!toleranceDenominator)
			return false;
		const std::uint64_t left =
			static_cast<std::uint64_t>(firstWidth) * secondHeight;
		const std::uint64_t right =
			static_cast<std::uint64_t>(firstHeight) * secondWidth;
		const std::uint64_t difference = left > right ? left - right : right - left;
		const std::uint64_t scale = left > right ? left : right;
		return difference * toleranceDenominator <= scale;
	}
}
