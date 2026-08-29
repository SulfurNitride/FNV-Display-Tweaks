#pragma once

namespace FNVDT::Diagnostics {
	enum class D3DDrawCall : uint32_t {
		DrawPrimitive,
		DrawIndexedPrimitive,
		DrawPrimitiveUP,
		DrawIndexedPrimitiveUP,
		Count
	};

	void Initialize(const char* iniPath);
	void WriteEvent(const char* message);
	void HandleNVSEMessage(void* receivedMessage);
	bool IsPresentTimingEnabled();
	bool IsD3DDrawTimingEnabled();
	int64_t RecordD3DDrawBegin();
	void RecordD3DDrawEnd(D3DDrawCall call, int64_t beginCounter);
	int64_t RecordPresentBegin(uintptr_t caller);
	void RecordPresentEnd(int64_t beginCounter);
}
