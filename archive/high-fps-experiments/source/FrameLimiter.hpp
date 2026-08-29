#pragma once

namespace FNVDT::FrameLimiter {
	void Initialize(const char* iniPath);
	void HandleNVSEMessage(void* receivedMessage);
	bool IsEnabled();
	void LimitMovieIteration(bool frameReady);
}
