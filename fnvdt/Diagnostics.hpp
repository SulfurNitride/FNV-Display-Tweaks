#pragma once

#include <cstdint>

namespace FNVDT::Diagnostics {
	void Initialize(const char* iniPath);
	void WriteEvent(const char* message);
	void HandleNVSEMessage(uint32_t messageType);
}
