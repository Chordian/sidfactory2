#pragma once

#include "hardsid4u_stream.h"
#include "runtime/emulation/hardwaresid.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct libusb_context;
struct libusb_device_handle;

namespace Emulation
{
	// Native output to a HardSID 4U or a HardSID UPlay over USB
	//
	// The execution handler asks FramesDue() how many frames to run, and passes the SID writes of each
	// frame with the cycle they happen on. EndFrame() turns them into blocks of register writes and delays,
	// see hardsid4u_stream.h. The device thread sends these blocks and polls the status of the device, to
	// see how much of its ring buffer is played.
	//
	// The device plays the delays by its own clock of 1 MHz and sets the tempo, not the audio device or the
	// wall clock: FramesDue() only keeps LeadTime milliseconds queued, more with a large audio buffer. A C64
	// has a slightly different clock. The distance between the writes of a frame stays the same number of
	// cycles, the delay at the end of the frame makes the frame last as long as on a C64.
	//
	// The SIDs run at 1 MHz as well, so Write() converts the frequencies of the voices to the same pitch. The
	// envelopes can not be converted, they are 1.5% faster than on a PAL C64 and 2.2% slower than on NTSC.
	//
	// A UPlay takes the same stream, but has one SID at a time: a relay connects one of its two sockets.
	// Only the first SID of a tune plays on it.
	class HardSID4U final : public HardwareSID
	{
	public:
		enum class Event : int
		{
			None,
			Lost,			// The device went away, the output is closed
			Stalled			// The device stopped playing and needs a power cycle, the output is closed
		};

		explicit HardSID4U(HardSID4UStream::Model inModel = HardSID4UStream::Model::HardSID4U);
		~HardSID4U();

		HardSID4U(const HardSID4U&) = delete;
		HardSID4U& operator=(const HardSID4U&) = delete;

		// Main thread: close the output after a failure
		Event Update();

		HardSID4UStream::Model GetModel() const { return m_Model; }
		const char* GetName() const;

		// Whether a device of this model is connected. Only looks for it, other software can keep using it
		static bool IsConnected(HardSID4UStream::Model inModel = HardSID4UStream::Model::HardSID4U);

		// Why the last activation failed, empty if no device is attached
		const std::string& GetOpenError() const { return m_OpenError; }

		// The sockets to play on, 0 based. Entry n receives tune SID n modulo the SID count of the
		// tune. No selection: the first sockets, one for every SID of the tune.
		// A UPlay takes the first valid entry only, without one it uses the first socket
		void SelectSockets(const std::vector<unsigned int>& inSockets);
		std::vector<unsigned int> GetSocketsInUse() const;

		// HardwareSID
		bool SetActive(bool inActive) override;
		void SetPAL(bool inPAL) override;
		void SetSIDCount(unsigned int inSIDCount) override;
		void Resync() override;
		void Silence() override;
		unsigned int FramesDue(unsigned int inCyclesInFrame, double inCallbackPeriod) override;
		void BeginFrame() override;
		void Write(unsigned int inSID, unsigned char inSidReg, unsigned char inData, int inCycle) override;
		void EndFrame(unsigned int inCyclesInFrame) override;
		void Flush() override;

	private:
		using Clock = std::chrono::steady_clock;

		struct Status
		{
			unsigned int m_ReadPointer;
			unsigned int m_WritePointer;
			unsigned int m_Used;		// Bytes in the ring buffer of the device
			unsigned int m_State;
		};

		// Frequency registers of a voice
		struct Frequency
		{
			unsigned int m_Tune;		// As written by the tune
			unsigned int m_Device;		// As sent to the device
		};

		bool Open();
		bool OpenDevice();
		bool FindDevice();
		bool StartDevice();
		bool ResetSockets();
		bool IsUPlay() const { return m_Model == HardSID4UStream::Model::UPlay; }
		void Close();
		void ReleaseDevice();

		int ReadStatus(Status& outStatus);
		int SendBlock(const std::vector<uint8_t>& inData);

		void DeviceThread();
		void Fail(Event inEvent, const char* inReason);
		void AccountPlayedBlocks(const Status& inStatus, Clock::time_point inNow);
		bool IsStalled(Clock::time_point inNow);

		std::vector<unsigned int> SocketsInUse() const;
		void AddWrite(unsigned int inSocket, unsigned char inSidReg, unsigned char inData, unsigned int inCycle);
		void AddFrequencyWrite(unsigned int inSocket, unsigned char inSidReg, unsigned char inData, unsigned int inCycle);
		void AddSilence(HardSID4UStream::Builder& ioBuilder) const;
		void ResetFrequencies();
		void QueueSilence();
		void QueueSocketSwitch(unsigned int inSocket);
		void QueueShutdown();
		void QueueEmptyBlock();
		void DropPendingBlocks();
		void QueueBlocks(std::vector<HardSID4UStream::Block>&& inBlocks);

		const HardSID4UStream::Model m_Model;

		// Owned by the main thread while no device thread runs, else by the device thread
		libusb_context* m_Context;
		libusb_device_handle* m_Handle;

		std::string m_OpenError;
		std::atomic<bool> m_Active;
		std::atomic<int> m_Failure;		// Event reported by the device thread

		std::thread m_Thread;

		// Guards everything below
		mutable std::mutex m_Mutex;
		std::condition_variable m_BlocksQueued;
		bool m_Quit;

		std::vector<unsigned int> m_SelectedSockets;
		unsigned int m_SIDCount;
		bool m_PAL;
		unsigned int m_LeadTimeMs;
		unsigned int m_ConnectedSocket;		// Socket the relay of a UPlay connects, once the queue is played

		// Frame being built
		HardSID4UStream::Builder m_Builder;
		unsigned int m_FramePosition;		// Cycle up to which the stream is built
		Frequency m_Frequencies[HardSID4UStream::SOCKET_COUNT][3];

		std::deque<HardSID4UStream::Block> m_Pending;	// Not sent yet
		std::deque<unsigned int> m_InFlight;			// Cycles of the blocks in the device
		uint64_t m_QueuedCycles;						// Cycles of all blocks not played yet

		// The last transfer. The status shows the new write pointer a moment later
		unsigned int m_WritePointerBeforeSend;
		Clock::time_point m_LastSend;

		// Watch over the speed of the device
		Clock::time_point m_LastFrameTime;
		Clock::time_point m_LastProgress;
		unsigned int m_LastReadPointer;
		Clock::time_point m_WindowStart;
		uint64_t m_WindowCycles;
		int m_FastWindows;
	};
}
