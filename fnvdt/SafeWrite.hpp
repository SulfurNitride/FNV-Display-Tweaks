#pragma once

#include <cstddef>
#include <cstdint>

namespace FNVDT::Memory {
	[[nodiscard]] bool Write8(std::uintptr_t address, std::uint8_t value);
	[[nodiscard]] bool Write32(std::uintptr_t address, std::uint32_t value);
	[[nodiscard]] bool WriteBuffer(
		std::uintptr_t address, const void* data, std::size_t length);
	[[nodiscard]] bool WriteRelativeJump(
		std::uintptr_t source, std::uintptr_t target);

	template <typename T>
	[[nodiscard]] bool WriteRelativeJump(std::uintptr_t source, T target) {
		return WriteRelativeJump(
			source, reinterpret_cast<std::uintptr_t>(target));
	}
}
