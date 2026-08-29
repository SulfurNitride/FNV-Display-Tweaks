#include "Diagnostics.hpp"

#include "GameState.hpp"
#include "MenuState.hpp"

#include "nvse/PluginAPI.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace FNVDT::Diagnostics {
	namespace {
		constexpr size_t kMaximumPresentCallers = 8;

		struct PresentCaller {
			uintptr_t address = 0;
			uintptr_t moduleOffset = 0;
			uintptr_t stackOffsets[6] = {};
			uint32_t threadID = 0;
			uint32_t count = 0;
			uint32_t stackCount = 0;
			char moduleName[48] = {};
		};

		bool enabled = true;
		bool presentTiming = false;
		bool d3dDrawTiming = false;
		bool menuStateTiming = false;
		bool smokeExitPostPostLoad = false;
		uint32_t smokeExitMainLoopFrames = 0;
		uint32_t mainLoopFrames = 0;
		bool mainLoopLogged = false;
		HANDLE logHandle = INVALID_HANDLE_VALUE;
		SRWLOCK logLock = SRWLOCK_INIT;
		SRWLOCK timingLock = SRWLOCK_INIT;
		LARGE_INTEGER frequency = {};
		LARGE_INTEGER sampleStart = {};
		LARGE_INTEGER lastPresent = {};
		LARGE_INTEGER lastPresentEnd = {};
		uint32_t presentCount = 0;
		uint32_t presentIntervalCount = 0;
		uint32_t shortCount = 0;
		uint32_t ordinaryCount = 0;
		uint32_t doubleCount = 0;
		uint32_t longCount = 0;
		double intervalTotalMS = 0.0;
		double intervalSquaredTotalMS = 0.0;
		double blockTotalMS = 0.0;
		double blockSquaredTotalMS = 0.0;
		double workTotalMS = 0.0;
		double workSquaredTotalMS = 0.0;
		double intervalMinMS = DBL_MAX;
		double intervalMaxMS = 0.0;
		double blockMinMS = DBL_MAX;
		double blockMaxMS = 0.0;
		double workMinMS = DBL_MAX;
		double workMaxMS = 0.0;
		uint32_t timerLastTime = 0;
		uint32_t loopSamples = 0;
		uint32_t timerSamples = 0;
		uint32_t timerZeroCount = 0;
		uint32_t timerShortCount = 0;
		uint32_t timerOrdinaryCount = 0;
		uint32_t timerDoubleCount = 0;
		uint32_t timerLongCount = 0;
		double timerRealTotalS = 0.0;
		double timerGameTotalS = 0.0;
		double timerClampTotalMS = 0.0;
		bool mainLoopPhaseStarted = false;
		uint32_t presentsInCurrentLoop = 0;
		uint32_t completedLoopCount = 0;
		uint32_t completedLoopPresentTotal = 0;
		uint32_t loopPresentMin = UINT32_MAX;
		uint32_t loopPresentMax = 0;
		uint32_t loopPresentZeroCount = 0;
		uint32_t loopPresentOneCount = 0;
		uint32_t loopPresentTwoCount = 0;
		uint32_t loopPresentThreePlusCount = 0;
		PresentCaller presentCallers[kMaximumPresentCallers] = {};
		uint32_t otherPresentCallerCount = 0;
		alignas(8) volatile LONG64 d3dDrawTicks[
			static_cast<size_t>(D3DDrawCall::Count)] = {};
		volatile LONG d3dDrawCalls[
			static_cast<size_t>(D3DDrawCall::Count)] = {};
		MenuState::Snapshot lastMenuState = {};
		bool menuStateInitialized = false;

		constexpr uintptr_t kTimeGlobal = 0x011F6394;
		constexpr uintptr_t kTimerClampOffset = 0x04;
		constexpr uintptr_t kTimerGameDeltaOffset = 0x0C;
		constexpr uintptr_t kTimerRealDeltaOffset = 0x10;
		constexpr uintptr_t kTimerLastTimeOffset = 0x14;
		constexpr uintptr_t kLoadingRendererGlobal = 0x0126FAC4;
		constexpr uintptr_t kLoadingRendererIntervalOffset = 0x28;

		void WriteLine(const char* message);

		double CounterDeltaMS(
			const LARGE_INTEGER& first, const LARGE_INTEGER& second) {
			return static_cast<double>(second.QuadPart - first.QuadPart) *
				1000.0 / static_cast<double>(frequency.QuadPart);
		}

		float ReadLoadingRendererIntervalSeconds() {
			uintptr_t renderer = 0;
			SIZE_T bytesRead = 0;
			if (!ReadProcessMemory(GetCurrentProcess(),
				reinterpret_cast<const void*>(kLoadingRendererGlobal), &renderer,
				sizeof(renderer), &bytesRead) || bytesRead != sizeof(renderer) ||
				!renderer)
				return -1.0f;

			const uintptr_t address = renderer + kLoadingRendererIntervalOffset;
			float interval = -1.0f;
			bytesRead = 0;
			if (!ReadProcessMemory(GetCurrentProcess(),
				reinterpret_cast<const void*>(address), &interval,
				sizeof(interval), &bytesRead) || bytesRead != sizeof(interval))
				return -1.0f;

			return std::isfinite(interval) && interval >= 0.0f && interval <= 10.0f
				? interval : -1.0f;
		}

		void RecordCompletedLoop() {
			++completedLoopCount;
			completedLoopPresentTotal += presentsInCurrentLoop;
			loopPresentMin = (std::min)(loopPresentMin, presentsInCurrentLoop);
			loopPresentMax = (std::max)(loopPresentMax, presentsInCurrentLoop);
			switch (presentsInCurrentLoop) {
			case 0:
				++loopPresentZeroCount;
				break;
			case 1:
				++loopPresentOneCount;
				break;
			case 2:
				++loopPresentTwoCount;
				break;
			default:
				++loopPresentThreePlusCount;
				break;
			}
		}

		void RecordMainLoopTimerSnapshot() {
			if (!presentTiming || !frequency.QuadPart)
				return;

			AcquireSRWLockExclusive(&timingLock);
			if (mainLoopPhaseStarted)
				RecordCompletedLoop();
			else
				mainLoopPhaseStarted = true;
			presentsInCurrentLoop = 0;
			++loopSamples;

			const uint32_t updateTime = *reinterpret_cast<const uint32_t*>(
				kTimeGlobal + kTimerLastTimeOffset);
			if (!updateTime || updateTime == timerLastTime) {
				ReleaseSRWLockExclusive(&timingLock);
				return;
			}

			const float clampMS = *reinterpret_cast<const float*>(
				kTimeGlobal + kTimerClampOffset);
			const float gameDeltaS = *reinterpret_cast<const float*>(
				kTimeGlobal + kTimerGameDeltaOffset);
			const float realDeltaS = *reinterpret_cast<const float*>(
				kTimeGlobal + kTimerRealDeltaOffset);
			if (!std::isfinite(clampMS) || !std::isfinite(gameDeltaS) ||
				!std::isfinite(realDeltaS) || gameDeltaS < 0.0f ||
				realDeltaS < 0.0f || gameDeltaS > 1.0f || realDeltaS > 1.0f) {
				ReleaseSRWLockExclusive(&timingLock);
				return;
			}

			timerLastTime = updateTime;
			++timerSamples;
			timerClampTotalMS += clampMS;
			timerGameTotalS += gameDeltaS;
			timerRealTotalS += realDeltaS;

			const double gameDeltaMS = static_cast<double>(gameDeltaS) * 1000.0;
			if (gameDeltaMS <= 0.000001)
				++timerZeroCount;
			else if (gameDeltaMS < 2.0)
				++timerShortCount;
			else if (gameDeltaMS < 12.0)
				++timerOrdinaryCount;
			else if (gameDeltaMS < 25.0)
				++timerDoubleCount;
			else
				++timerLongCount;
			ReleaseSRWLockExclusive(&timingLock);
		}

		void RecordMenuState() {
			if (!menuStateTiming)
				return;

			const MenuState::Snapshot state = MenuState::Capture();
			if (menuStateInitialized && state == lastMenuState)
				return;
			lastMenuState = state;
			menuStateInitialized = true;

			char line[256] = {};
			sprintf_s(line,
				"event=menu-state primary=%s type=0x%03lX visible-count=%lu "
				"visible-mask=%08lX,%08lX,%08lX",
				MenuState::Name(state.primary),
				static_cast<unsigned long>(state.primary),
				static_cast<unsigned long>(state.count),
				static_cast<unsigned long>(state.visible[0]),
				static_cast<unsigned long>(state.visible[1]),
				static_cast<unsigned long>(state.visible[2]));
			WriteLine(line);
		}

		void ResolvePresentCaller(PresentCaller& bucket, uintptr_t caller) {
			bucket.address = caller;
			bucket.moduleOffset = caller;
			strcpy_s(bucket.moduleName, "unknown");

			MEMORY_BASIC_INFORMATION information = {};
			if (!caller || !VirtualQuery(
				reinterpret_cast<const void*>(caller), &information,
				sizeof(information)) || !information.AllocationBase)
				return;

			const HMODULE module = static_cast<HMODULE>(information.AllocationBase);
			char modulePath[MAX_PATH] = {};
			const DWORD length = GetModuleFileNameA(
				module, modulePath, _countof(modulePath));
			if (!length || length >= _countof(modulePath))
				return;

			const char* moduleName = strrchr(modulePath, '\\');
			moduleName = moduleName ? moduleName + 1 : modulePath;
			strncpy_s(bucket.moduleName, moduleName, _TRUNCATE);
			bucket.moduleOffset = caller - reinterpret_cast<uintptr_t>(module);
		}

		void ResolvePresentStack(PresentCaller& bucket) {
			void* frames[16] = {};
			const USHORT frameCount = CaptureStackBackTrace(
				0, static_cast<DWORD>(_countof(frames)), frames, nullptr);
			for (USHORT index = 0;
				index < frameCount && bucket.stackCount < _countof(bucket.stackOffsets);
				++index) {
				const uintptr_t address = reinterpret_cast<uintptr_t>(frames[index]);
				MEMORY_BASIC_INFORMATION information = {};
				if (!address || !VirtualQuery(
					reinterpret_cast<const void*>(address), &information,
					sizeof(information)) || !information.AllocationBase)
					continue;

				const HMODULE module = static_cast<HMODULE>(information.AllocationBase);
				char modulePath[MAX_PATH] = {};
				const DWORD length = GetModuleFileNameA(
					module, modulePath, _countof(modulePath));
				if (!length || length >= _countof(modulePath))
					continue;
				const char* moduleName = strrchr(modulePath, '\\');
				moduleName = moduleName ? moduleName + 1 : modulePath;
				if (_stricmp(moduleName, "FalloutNV.exe") != 0)
					continue;
				bucket.stackOffsets[bucket.stackCount++] =
					address - reinterpret_cast<uintptr_t>(module);
			}
		}

		void RecordPresentCaller(uintptr_t caller) {
			const uint32_t threadID = GetCurrentThreadId();
			for (PresentCaller& bucket : presentCallers) {
				if (bucket.address == caller && bucket.threadID == threadID && caller) {
					++bucket.count;
					return;
				}
			}
			for (PresentCaller& bucket : presentCallers) {
				if (!bucket.address) {
					ResolvePresentCaller(bucket, caller);
					bucket.threadID = threadID;
					ResolvePresentStack(bucket);
					++bucket.count;
					return;
				}
			}
			++otherPresentCallerCount;
		}

		void WriteLine(const char* message) {
			if (logHandle == INVALID_HANDLE_VALUE || !message)
				return;

			AcquireSRWLockExclusive(&logLock);
			DWORD written = 0;
			WriteFile(logHandle, message, static_cast<DWORD>(strlen(message)),
				&written, nullptr);
			WriteFile(logHandle, "\r\n", 2, &written, nullptr);
			ReleaseSRWLockExclusive(&logLock);
		}

		const char* MessageName(uint32_t type) {
			switch (type) {
			case NVSEMessagingInterface::kMessage_PostLoad:
				return "post-load";
			case NVSEMessagingInterface::kMessage_PostPostLoad:
				return "post-post-load";
			case NVSEMessagingInterface::kMessage_DeferredInit:
				return "deferred-init";
			case NVSEMessagingInterface::kMessage_MainGameLoop:
				return "main-game-loop";
			default:
				return nullptr;
			}
		}
	}

	void Initialize(const char* iniPath) {
		if (!iniPath)
			return;

		enabled = GetPrivateProfileIntA(
			"Diagnostics", "EnableLogging", 1, iniPath) != 0;
		presentTiming = GetPrivateProfileIntA(
			"Diagnostics", "LogPresentTiming", 0, iniPath) != 0;
		d3dDrawTiming = GetPrivateProfileIntA(
			"Diagnostics", "LogD3DDrawTiming", 0, iniPath) != 0;
		if (d3dDrawTiming)
			presentTiming = true;
		menuStateTiming = GetPrivateProfileIntA(
			"Diagnostics", "LogMenuState", 0, iniPath) != 0;

		char timingEnvironment[8] = {};
		if (GetEnvironmentVariableA(
				"FNVDT_PRESENT_TIMING", timingEnvironment,
				_countof(timingEnvironment)) &&
			strcmp(timingEnvironment, "1") == 0) {
			presentTiming = true;
		}

		char smokeEnvironment[8] = {};
		if (GetEnvironmentVariableA(
				"FNVDT_SMOKE_EXIT_POSTPOSTLOAD", smokeEnvironment,
				_countof(smokeEnvironment)) &&
			strcmp(smokeEnvironment, "1") == 0) {
			smokeExitPostPostLoad = true;
		}

		char frameEnvironment[16] = {};
		if (GetEnvironmentVariableA(
				"FNVDT_SMOKE_MAIN_LOOP_FRAMES", frameEnvironment,
				_countof(frameEnvironment))) {
			const unsigned long frames = strtoul(frameEnvironment, nullptr, 10);
			if (frames > 0 && frames <= 10000)
				smokeExitMainLoopFrames = static_cast<uint32_t>(frames);
		}

		if (!enabled && !presentTiming && !menuStateTiming && !smokeExitPostPostLoad &&
			!smokeExitMainLoopFrames)
			return;

		char path[MAX_PATH] = {};
		strcpy_s(path, iniPath);
		char* slash = strrchr(path, '\\');
		if (!slash)
			return;
		strcpy_s(slash + 1,
			MAX_PATH - static_cast<size_t>(slash + 1 - path),
			"FNVDisplayTweaks.log");

		logHandle = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
			CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		QueryPerformanceFrequency(&frequency);
		WriteLine("event=preload status=ready plugin=FNVDisplayTweaks");
	}

	void WriteEvent(const char* message) {
		WriteLine(message);
	}

	void HandleNVSEMessage(void* receivedMessage) {
		if (!receivedMessage)
			return;

		auto* message = static_cast<NVSEMessagingInterface::Message*>(
			receivedMessage);
		if (const char* name = MessageName(message->type);
			name && (message->type != NVSEMessagingInterface::kMessage_MainGameLoop ||
				!mainLoopLogged)) {
			char line[96] = {};
			sprintf_s(line, "event=nvse-message type=%s", name);
			WriteLine(line);
			if (message->type == NVSEMessagingInterface::kMessage_MainGameLoop)
				mainLoopLogged = true;
		}
		if (message->type == NVSEMessagingInterface::kMessage_MainGameLoop) {
			RecordMenuState();
			RecordMainLoopTimerSnapshot();
		}

		if (smokeExitPostPostLoad &&
			message->type == NVSEMessagingInterface::kMessage_PostPostLoad) {
			WriteLine("event=startup-smoke-test status=complete stage=post-post-load");
			ExitProcess(0);
		}

		if (message->type == NVSEMessagingInterface::kMessage_MainGameLoop &&
			smokeExitMainLoopFrames &&
			++mainLoopFrames >= smokeExitMainLoopFrames) {
			char line[128] = {};
			sprintf_s(line,
				"event=startup-smoke-test status=complete stage=main-loop frame=%lu",
				static_cast<unsigned long>(mainLoopFrames));
			WriteLine(line);
			ExitProcess(0);
		}
	}

	bool IsPresentTimingEnabled() {
		return presentTiming;
	}

	bool IsD3DDrawTimingEnabled() {
		return d3dDrawTiming;
	}

	int64_t RecordD3DDrawBegin() {
		if (!d3dDrawTiming || !frequency.QuadPart)
			return 0;
		LARGE_INTEGER now = {};
		QueryPerformanceCounter(&now);
		return now.QuadPart;
	}

	void RecordD3DDrawEnd(D3DDrawCall call, int64_t beginCounter) {
		const size_t index = static_cast<size_t>(call);
		if (!d3dDrawTiming || beginCounter <= 0 ||
			index >= static_cast<size_t>(D3DDrawCall::Count))
			return;

		LARGE_INTEGER now = {};
		QueryPerformanceCounter(&now);
		InterlockedIncrement(&d3dDrawCalls[index]);
		InterlockedExchangeAdd64(
			&d3dDrawTicks[index], now.QuadPart - beginCounter);
	}

	int64_t RecordPresentBegin(uintptr_t caller) {
		if (!presentTiming || !frequency.QuadPart)
			return 0;

		LARGE_INTEGER now = {};
		QueryPerformanceCounter(&now);
		AcquireSRWLockExclusive(&timingLock);
		if (!sampleStart.QuadPart)
			sampleStart = now;

		if (lastPresent.QuadPart) {
			const double intervalMS = CounterDeltaMS(lastPresent, now);
			intervalTotalMS += intervalMS;
			intervalSquaredTotalMS += intervalMS * intervalMS;
			intervalMinMS = (std::min)(intervalMinMS, intervalMS);
			intervalMaxMS = (std::max)(intervalMaxMS, intervalMS);
			++presentIntervalCount;
			if (intervalMS < 2.0)
				++shortCount;
			else if (intervalMS < 12.0)
				++ordinaryCount;
			else if (intervalMS < 25.0)
				++doubleCount;
			else
				++longCount;
		}
		if (lastPresentEnd.QuadPart) {
			const double workMS = CounterDeltaMS(lastPresentEnd, now);
			workTotalMS += workMS;
			workSquaredTotalMS += workMS * workMS;
			workMinMS = (std::min)(workMinMS, workMS);
			workMaxMS = (std::max)(workMaxMS, workMS);
		}
		lastPresent = now;
		++presentCount;
		if (mainLoopPhaseStarted)
			++presentsInCurrentLoop;
		RecordPresentCaller(caller);
		ReleaseSRWLockExclusive(&timingLock);
		return now.QuadPart;
	}

	void RecordPresentEnd(int64_t beginCounter) {
		if (!presentTiming || beginCounter <= 0 || !frequency.QuadPart)
			return;

		LARGE_INTEGER now = {};
		QueryPerformanceCounter(&now);
		LARGE_INTEGER begin = {};
		begin.QuadPart = beginCounter;
		AcquireSRWLockExclusive(&timingLock);
		const double blockMS = CounterDeltaMS(begin, now);
		blockTotalMS += blockMS;
		blockSquaredTotalMS += blockMS * blockMS;
		blockMinMS = (std::min)(blockMinMS, blockMS);
		blockMaxMS = (std::max)(blockMaxMS, blockMS);
		lastPresentEnd = now;

		const double elapsedSeconds =
			static_cast<double>(now.QuadPart - sampleStart.QuadPart) /
			static_cast<double>(frequency.QuadPart);
		if (elapsedSeconds < 1.0) {
			ReleaseSRWLockExclusive(&timingLock);
			return;
		}

		const double intervalAverageMS = presentIntervalCount
			? intervalTotalMS / static_cast<double>(presentIntervalCount) : 0.0;
		const double blockAverageMS = presentCount
			? blockTotalMS / static_cast<double>(presentCount) : 0.0;
		const double workAverageMS = presentIntervalCount
			? workTotalMS / static_cast<double>(presentIntervalCount) : 0.0;
		const double intervalStdDevMS = presentIntervalCount
			? std::sqrt((std::max)(0.0,
				intervalSquaredTotalMS / static_cast<double>(presentIntervalCount) -
				intervalAverageMS * intervalAverageMS)) : 0.0;
		const double blockStdDevMS = presentCount
			? std::sqrt((std::max)(0.0,
				blockSquaredTotalMS / static_cast<double>(presentCount) -
				blockAverageMS * blockAverageMS)) : 0.0;
		const double workStdDevMS = presentIntervalCount
			? std::sqrt((std::max)(0.0,
				workSquaredTotalMS / static_cast<double>(presentIntervalCount) -
				workAverageMS * workAverageMS)) : 0.0;
		const double timerAverageClampMS = timerSamples
			? timerClampTotalMS / static_cast<double>(timerSamples) : 0.0;
		const float loadingRendererInterval =
			ReadLoadingRendererIntervalSeconds();
		LONG drawCalls[static_cast<size_t>(D3DDrawCall::Count)] = {};
		LONG64 drawTicks[static_cast<size_t>(D3DDrawCall::Count)] = {};
		LONG totalDrawCalls = 0;
		LONG64 totalDrawTicks = 0;
		for (size_t index = 0;
			index < static_cast<size_t>(D3DDrawCall::Count); ++index) {
			drawCalls[index] = InterlockedExchange(&d3dDrawCalls[index], 0);
			drawTicks[index] = InterlockedExchange64(&d3dDrawTicks[index], 0);
			totalDrawCalls += drawCalls[index];
			totalDrawTicks += drawTicks[index];
		}
		const double drawCallsPerPresent = presentCount
			? static_cast<double>(totalDrawCalls) /
				static_cast<double>(presentCount) : 0.0;
		const double drawMSPerPresent = presentCount
			? static_cast<double>(totalDrawTicks) * 1000.0 /
				static_cast<double>(frequency.QuadPart) /
				static_cast<double>(presentCount) : 0.0;
		const double drawWallPercent = elapsedSeconds > 0.0
			? static_cast<double>(totalDrawTicks) * 100.0 /
				static_cast<double>(frequency.QuadPart) / elapsedSeconds : 0.0;
		char cadenceLine[1152] = {};
		sprintf_s(cadenceLine,
			"event=frame-cadence wall-s=%.6f present-hz=%.2f interval-ms=%.3f/%.3f/%.3f/%.3f block-ms=%.3f/%.3f/%.3f/%.3f work-ms=%.3f/%.3f/%.3f/%.3f present-bins=%lu,%lu,%lu,%lu loop-hz=%.2f timer-hz=%.2f timer-real-rate=%.6f timer-game-rate=%.6f timer-clamp-avg-ms=%.3f timer-game-bins=%lu,%lu,%lu,%lu,%lu loading-render-interval-s=%.6f d3d-draw-calls-per-present=%.3f d3d-draw-call-breakdown=%ld,%ld,%ld,%ld d3d-draw-ms-per-present=%.3f d3d-draw-wall-pct=%.3f",
			elapsedSeconds,
			static_cast<double>(presentCount) / elapsedSeconds,
			intervalAverageMS,
			intervalMinMS == DBL_MAX ? 0.0 : intervalMinMS,
			intervalMaxMS,
			intervalStdDevMS,
			blockAverageMS,
			blockMinMS == DBL_MAX ? 0.0 : blockMinMS,
			blockMaxMS,
			blockStdDevMS,
			workAverageMS,
			workMinMS == DBL_MAX ? 0.0 : workMinMS,
			workMaxMS,
			workStdDevMS,
			static_cast<unsigned long>(shortCount),
			static_cast<unsigned long>(ordinaryCount),
			static_cast<unsigned long>(doubleCount),
			static_cast<unsigned long>(longCount),
			static_cast<double>(loopSamples) / elapsedSeconds,
			static_cast<double>(timerSamples) / elapsedSeconds,
			timerRealTotalS / elapsedSeconds,
			timerGameTotalS / elapsedSeconds,
			timerAverageClampMS,
			static_cast<unsigned long>(timerZeroCount),
			static_cast<unsigned long>(timerShortCount),
			static_cast<unsigned long>(timerOrdinaryCount),
			static_cast<unsigned long>(timerDoubleCount),
			static_cast<unsigned long>(timerLongCount),
			static_cast<double>(loadingRendererInterval),
			drawCallsPerPresent,
			static_cast<long>(drawCalls[0]),
			static_cast<long>(drawCalls[1]),
			static_cast<long>(drawCalls[2]),
			static_cast<long>(drawCalls[3]),
			drawMSPerPresent,
			drawWallPercent);
		const double presentsPerLoopAverage = completedLoopCount
			? static_cast<double>(completedLoopPresentTotal) /
				static_cast<double>(completedLoopCount)
			: 0.0;
			char topologyLine[1536] = {};
		sprintf_s(topologyLine,
			"event=present-topology wall-s=%.6f completed-loops=%lu presents-per-loop=%.3f/%lu/%lu loop-present-bins=%lu,%lu,%lu,%lu callers=",
			elapsedSeconds,
			static_cast<unsigned long>(completedLoopCount),
			presentsPerLoopAverage,
			static_cast<unsigned long>(
				loopPresentMin == UINT32_MAX ? 0 : loopPresentMin),
			static_cast<unsigned long>(loopPresentMax),
			static_cast<unsigned long>(loopPresentZeroCount),
			static_cast<unsigned long>(loopPresentOneCount),
			static_cast<unsigned long>(loopPresentTwoCount),
			static_cast<unsigned long>(loopPresentThreePlusCount));
		bool firstCaller = true;
		for (const PresentCaller& bucket : presentCallers) {
			if (!bucket.address)
				continue;
			const size_t used = strnlen_s(topologyLine, _countof(topologyLine));
			if (used >= _countof(topologyLine) - 1)
				break;
			sprintf_s(
				topologyLine + used, _countof(topologyLine) - used,
				"%s%s+%08lX:tid=%lu:main=%d:count=%lu:stack=",
				firstCaller ? "" : ",",
				bucket.moduleName,
				static_cast<unsigned long>(bucket.moduleOffset),
				static_cast<unsigned long>(bucket.threadID),
				GameState::GetSingleton() &&
					bucket.threadID == GameState::GetSingleton()->uiMainThreadID,
				static_cast<unsigned long>(bucket.count));
			for (uint32_t index = 0; index < bucket.stackCount; ++index) {
				const size_t stackUsed = strnlen_s(topologyLine, _countof(topologyLine));
				if (stackUsed >= _countof(topologyLine) - 1)
					break;
				sprintf_s(
					topologyLine + stackUsed, _countof(topologyLine) - stackUsed,
					"%s%08lX", index ? "/" : "",
					static_cast<unsigned long>(bucket.stackOffsets[index]));
			}
			firstCaller = false;
		}
		if (otherPresentCallerCount) {
			const size_t used = strnlen_s(topologyLine, _countof(topologyLine));
			if (used < _countof(topologyLine) - 1) {
				sprintf_s(
					topologyLine + used, _countof(topologyLine) - used,
					"%sother:%lu", firstCaller ? "" : ",",
					static_cast<unsigned long>(otherPresentCallerCount));
			}
		}

		sampleStart = now;
		presentCount = 0;
		presentIntervalCount = 0;
		shortCount = 0;
		ordinaryCount = 0;
		doubleCount = 0;
		longCount = 0;
		intervalTotalMS = 0.0;
		intervalSquaredTotalMS = 0.0;
		blockTotalMS = 0.0;
		blockSquaredTotalMS = 0.0;
		workTotalMS = 0.0;
		workSquaredTotalMS = 0.0;
		intervalMinMS = DBL_MAX;
		intervalMaxMS = 0.0;
		blockMinMS = DBL_MAX;
		blockMaxMS = 0.0;
		workMinMS = DBL_MAX;
		workMaxMS = 0.0;
		loopSamples = 0;
		timerSamples = 0;
		timerZeroCount = 0;
		timerShortCount = 0;
		timerOrdinaryCount = 0;
		timerDoubleCount = 0;
		timerLongCount = 0;
		timerRealTotalS = 0.0;
		timerGameTotalS = 0.0;
		timerClampTotalMS = 0.0;
		mainLoopPhaseStarted = false;
		presentsInCurrentLoop = 0;
		completedLoopCount = 0;
		completedLoopPresentTotal = 0;
		loopPresentMin = UINT32_MAX;
		loopPresentMax = 0;
		loopPresentZeroCount = 0;
		loopPresentOneCount = 0;
		loopPresentTwoCount = 0;
		loopPresentThreePlusCount = 0;
		for (PresentCaller& bucket : presentCallers)
			bucket = {};
		otherPresentCallerCount = 0;
		ReleaseSRWLockExclusive(&timingLock);

		WriteLine(cadenceLine);
		WriteLine(topologyLine);
	}
}
