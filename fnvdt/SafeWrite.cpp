#include "SafeWrite.hpp"

#include <Windows.h>

#include <cstring>
#include <limits>

namespace FNVDT::Memory {
	namespace {
		bool WriteMemory(
			std::uintptr_t address, const void* data, std::size_t length) {
			if (!address || !data || !length)
				return false;

			DWORD oldProtection = 0;
			if (!VirtualProtect(
					reinterpret_cast<void*>(address), length,
					PAGE_EXECUTE_READWRITE, &oldProtection)) {
				return false;
			}

			std::memcpy(reinterpret_cast<void*>(address), data, length);
			FlushInstructionCache(
				GetCurrentProcess(), reinterpret_cast<void*>(address), length);

			DWORD ignoredProtection = 0;
			return VirtualProtect(
				reinterpret_cast<void*>(address), length,
				oldProtection, &ignoredProtection) != FALSE;
		}
	}

	bool Write8(std::uintptr_t address, std::uint8_t value) {
		return WriteMemory(address, &value, sizeof(value));
	}

	bool Write32(std::uintptr_t address, std::uint32_t value) {
		return WriteMemory(address, &value, sizeof(value));
	}

	bool WriteBuffer(
		std::uintptr_t address, const void* data, std::size_t length) {
		return WriteMemory(address, data, length);
	}

	bool WriteRelativeJump(std::uintptr_t source, std::uintptr_t target) {
		const std::intptr_t displacement = static_cast<std::intptr_t>(target) -
			static_cast<std::intptr_t>(source) - 5;
		if (displacement < (std::numeric_limits<std::int32_t>::min)() ||
			displacement > (std::numeric_limits<std::int32_t>::max)()) {
			return false;
		}

		std::uint8_t patch[5] = { 0xE9, 0, 0, 0, 0 };
		const std::int32_t relative = static_cast<std::int32_t>(displacement);
		std::memcpy(patch + 1, &relative, sizeof(relative));
		return WriteMemory(source, patch, sizeof(patch));
	}
}
