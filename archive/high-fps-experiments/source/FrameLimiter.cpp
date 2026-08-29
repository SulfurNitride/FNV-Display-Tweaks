#include "FrameLimiter.hpp"

#include "Diagnostics.hpp"
#include "MenuState.hpp"

#include "nvse/PluginAPI.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace FNVDT::FrameLimiter {
	namespace {
		constexpr double kMaximumFramerate = 240.0;
		constexpr double kCoarseWaitThresholdMS = 2.0;

		double framerateLimit = 0.0;
		bool logTiming = false;
		LARGE_INTEGER frequency = {};
		LARGE_INTEGER lastLoop = {};
		LARGE_INTEGER lastMoviePaceEnd = {};
		bool lastMovieFrameReady = false;
		double movieReadyWorkTicks = 0.0;
		double movieRepeatWorkTicks = 0.0;
		LARGE_INTEGER sampleStart = {};
		uint32_t sampleLoops = 0;
		uint32_t waitedLoops = 0;
		uint32_t overrunLoops = 0;
		double intervalTotalMS = 0.0;
		double intervalSquaredTotalMS = 0.0;
		double intervalMinMS = DBL_MAX;
		double intervalMaxMS = 0.0;
		double waitTotalMS = 0.0;
		double waitMaxMS = 0.0;
		double lateTotalMS = 0.0;
		double lateMaxMS = 0.0;

		double CounterDeltaMS(
			const LARGE_INTEGER& first, const LARGE_INTEGER& second) {
			return static_cast<double>(second.QuadPart - first.QuadPart) *
				1000.0 / static_cast<double>(frequency.QuadPart);
		}

		double ReadLimit(const char* iniPath) {
			char value[64] = {};
			GetPrivateProfileStringA(
				"Render", "FramerateLimit", "0", value, _countof(value), iniPath);

			char environment[64] = {};
			if (GetEnvironmentVariableA(
				"FNVDT_FRAMERATE_LIMIT", environment, _countof(environment))) {
				strcpy_s(value, environment);
			}

			char* end = nullptr;
			const double parsed = strtod(value, &end);
			while (end && *end && isspace(static_cast<unsigned char>(*end)))
				++end;
			if (!end || end == value || *end || !std::isfinite(parsed) || parsed < 0.0) {
				Diagnostics::WriteEvent(
					"event=configuration-warning key=FramerateLimit action=disable");
				return 0.0;
			}
			if (parsed > kMaximumFramerate) {
				Diagnostics::WriteEvent(
					"event=configuration-warning key=FramerateLimit action=clamp-240");
				return kMaximumFramerate;
			}
			return parsed;
		}

		void PreciseWait(const LARGE_INTEGER& deadline) {
			for (;;) {
				LARGE_INTEGER now = {};
				QueryPerformanceCounter(&now);
				const double remainingMS = CounterDeltaMS(now, deadline);
				if (remainingMS <= 0.0)
					return;
				if (remainingMS > kCoarseWaitThresholdMS) {
					const DWORD sleepMS = static_cast<DWORD>(remainingMS - 1.0);
					Sleep((std::max)(sleepMS, 1ul));
				}
				else {
					Sleep(0);
				}
			}
		}

		void ResetSample(const LARGE_INTEGER& now) {
			sampleStart = now;
			sampleLoops = 0;
			waitedLoops = 0;
			overrunLoops = 0;
			intervalTotalMS = 0.0;
			intervalSquaredTotalMS = 0.0;
			intervalMinMS = DBL_MAX;
			intervalMaxMS = 0.0;
			waitTotalMS = 0.0;
			waitMaxMS = 0.0;
			lateTotalMS = 0.0;
			lateMaxMS = 0.0;
		}

		void WriteSample(const LARGE_INTEGER& now) {
			if (!logTiming || !sampleLoops)
				return;

			const double wallSeconds = CounterDeltaMS(sampleStart, now) / 1000.0;
			if (wallSeconds < 1.0)
				return;

			const double intervalAverageMS =
				intervalTotalMS / static_cast<double>(sampleLoops);
			const double intervalStdDevMS = std::sqrt((std::max)(0.0,
				intervalSquaredTotalMS / static_cast<double>(sampleLoops) -
				intervalAverageMS * intervalAverageMS));
			const MenuState::Snapshot menuState = MenuState::Capture();
			char line[480] = {};
			sprintf_s(line,
				"event=limiter-cadence wall-s=%.6f target-hz=%.3f loop-hz=%.2f "
				"interval-ms=%.3f/%.3f/%.3f/%.3f waited=%lu overrun=%lu "
				"wait-ms=%.3f/%.3f late-ms=%.3f/%.3f menu=%s menu-type=0x%03lX "
				"policy=debt-free-main-loop",
				wallSeconds,
				framerateLimit,
				static_cast<double>(sampleLoops) / wallSeconds,
				intervalAverageMS,
				intervalMinMS == DBL_MAX ? 0.0 : intervalMinMS,
				intervalMaxMS,
				intervalStdDevMS,
				static_cast<unsigned long>(waitedLoops),
				static_cast<unsigned long>(overrunLoops),
				waitedLoops
					? waitTotalMS / static_cast<double>(waitedLoops) : 0.0,
				waitMaxMS,
				overrunLoops
					? lateTotalMS / static_cast<double>(overrunLoops) : 0.0,
				lateMaxMS,
				MenuState::Name(menuState.primary),
				static_cast<unsigned long>(menuState.primary));
			Diagnostics::WriteEvent(line);
			ResetSample(now);
		}

		void LimitMainLoop() {
			if (framerateLimit <= 0.0 || !frequency.QuadPart)
				return;

			LARGE_INTEGER arrival = {};
			QueryPerformanceCounter(&arrival);
			if (!lastLoop.QuadPart) {
				lastLoop = arrival;
				ResetSample(arrival);
				return;
			}

			const LONGLONG intervalTicks = static_cast<LONGLONG>(
				static_cast<double>(frequency.QuadPart) / framerateLimit + 0.5);
			LARGE_INTEGER deadline = {};
			deadline.QuadPart = lastLoop.QuadPart + intervalTicks;

			LARGE_INTEGER completed = arrival;
			if (arrival.QuadPart < deadline.QuadPart) {
				PreciseWait(deadline);
				QueryPerformanceCounter(&completed);
				const double waitedMS = CounterDeltaMS(arrival, completed);
				waitTotalMS += waitedMS;
				waitMaxMS = (std::max)(waitMaxMS, waitedMS);
				++waitedLoops;
			}
			else {
				const double lateMS = CounterDeltaMS(deadline, arrival);
				lateTotalMS += lateMS;
				lateMaxMS = (std::max)(lateMaxMS, lateMS);
				++overrunLoops;
			}

			const double actualIntervalMS = CounterDeltaMS(lastLoop, completed);
			intervalTotalMS += actualIntervalMS;
			intervalSquaredTotalMS += actualIntervalMS * actualIntervalMS;
			intervalMinMS = (std::min)(intervalMinMS, actualIntervalMS);
			intervalMaxMS = (std::max)(intervalMaxMS, actualIntervalMS);
			++sampleLoops;

			// Reset to the completed loop boundary. Missed time is never carried into
			// a later frame, so an overrun cannot cause a catch-up burst.
			lastLoop = completed;
			WriteSample(completed);
		}
	}

	void Initialize(const char* iniPath) {
		if (!iniPath)
			return;

		framerateLimit = ReadLimit(iniPath);
		logTiming = GetPrivateProfileIntA(
			"Diagnostics", "LogLimiterTiming", 0, iniPath) != 0;
		char timingEnvironment[8] = {};
		if (GetEnvironmentVariableA(
			"FNVDT_LIMITER_TIMING", timingEnvironment,
			_countof(timingEnvironment)) && strcmp(timingEnvironment, "1") == 0) {
			logTiming = true;
		}
		QueryPerformanceFrequency(&frequency);

		char line[128] = {};
		sprintf_s(line,
			"event=framerate-limiter status=%s target-hz=%.3f placement=main-loop policy=debt-free",
			framerateLimit > 0.0 ? "enabled" : "disabled",
			framerateLimit);
		Diagnostics::WriteEvent(line);
	}

	void HandleNVSEMessage(void* receivedMessage) {
		if (!receivedMessage || framerateLimit <= 0.0)
			return;

		const auto* message = static_cast<const NVSEMessagingInterface::Message*>(
			receivedMessage);
		if (message->type == NVSEMessagingInterface::kMessage_MainGameLoop)
			LimitMainLoop();
	}

	bool IsEnabled() {
		return framerateLimit > 0.0 && frequency.QuadPart;
	}

	void LimitMovieIteration(bool frameReady) {
		if (!IsEnabled())
			return;

		LARGE_INTEGER arrival = {};
		QueryPerformanceCounter(&arrival);
		const double intervalTicks =
			static_cast<double>(frequency.QuadPart) / framerateLimit;
		if (lastMoviePaceEnd.QuadPart &&
			static_cast<double>(arrival.QuadPart - lastMoviePaceEnd.QuadPart) <=
				intervalTicks * 4.0) {
			const double completedWorkTicks = static_cast<double>(
				arrival.QuadPart - lastMoviePaceEnd.QuadPart);
			double& estimate = lastMovieFrameReady
				? movieReadyWorkTicks : movieRepeatWorkTicks;
			estimate = estimate > 0.0
				? estimate * 0.5 + completedWorkTicks * 0.5
				: completedWorkTicks;
		}
		else {
			movieReadyWorkTicks = 0.0;
			movieRepeatWorkTicks = 0.0;
		}

		const double predictedWorkTicks = frameReady
			? movieReadyWorkTicks : movieRepeatWorkTicks;
		const double waitTicks = intervalTicks - predictedWorkTicks;
		if (waitTicks > 0.0) {
			LARGE_INTEGER deadline = {};
			deadline.QuadPart = arrival.QuadPart +
				static_cast<LONGLONG>(waitTicks + 0.5);
			PreciseWait(deadline);
		}
		QueryPerformanceCounter(&lastMoviePaceEnd);
		lastMovieFrameReady = frameReady;
	}
}
