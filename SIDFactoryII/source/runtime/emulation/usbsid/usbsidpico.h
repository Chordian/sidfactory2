#pragma once

#include "runtime/emulation/hardwaresid.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

class USBSID_Manager;

namespace Emulation
{
	class USBSid : public HardwareSID
	{
	public:
		struct SIDInfo
		{
			std::string m_BoardSerial;
			int m_BoardNumber;		// 1 based, in open order
			int m_SIDNumber;		// 1 based, as numbered by the board
			int m_Type;				// 0 unknown, 1 none, 2 MOS8580, 3 MOS6581, 4 FMopl
			bool m_Selected;
			int m_ChipType = -1;	// Chip type of the socket, -1 unknown
		};

		enum class Event : int
		{
			None,
			Lost,			// A board of the active output went away, the output is closed
			Reconnected		// The boards of a lost output are back and open again
		};

		USBSid();
		~USBSid();

		USBSid(const USBSid&) = delete;
		USBSid& operator=(const USBSid&) = delete;

		// Board detection and selection
		unsigned int DetectBoards();
		const std::vector<std::string>& GetDetectedBoards() const { return m_DetectedBoards; }
		bool IsBoardSelectionRequired() const;
		void SelectBoards(const std::vector<std::string>& inSerials);

		// SID selection: list every SID on the boards in use, pick the ones that receive the writes.
		// With inAllBoards every attached board is listed, the boards in use stay as they are
		std::vector<SIDInfo> QuerySIDs(bool inAllBoards = false);
		void SelectSIDs(const std::vector<SIDInfo>& inSIDs);
		static std::string DescribeSID(const SIDInfo& inSID);

		// Board and SID number of every SID that receives the writes, both 1 based and sorted
		std::vector<std::pair<int, int>> GetSIDsInUse();

		// Main thread: close a lost output, open it again once its boards are back
		Event Update();

		// Output control
		bool SetActive(bool inActive) override;
		bool IsActive() const { return m_Active; }
		bool IsOpen() const { return m_IsOpen; }
		void SetPAL(bool inPAL) override;

		// Number of SIDs the tune plays on. Target n receives tune SID n modulo this count
		void SetSIDCount(unsigned int inSIDCount) override;

		// Restart the write timeline on the first following write
		void Resync() override;
		// Zero all SID registers
		void Silence() override;

		// Number of frames to feed to keep up with the wall clock.
		// inCallbackPeriod: audio callback period in seconds, sets most frames per call
		unsigned int FramesDue(unsigned int inCyclesInFrame, double inCallbackPeriod) override;

		// Frame feed, cycles count from the start of the frame
		void BeginFrame() override;
		void Write(unsigned int inSID, unsigned char inSidReg, unsigned char inData, int inCycle) override;
		void EndFrame(unsigned int inCyclesInFrame) override;
		void Flush() override;

	private:
		struct Target
		{
			int m_LogicalSID;
			int m_Board;
			unsigned char m_RegisterBase;
		};

		struct BoardState
		{
			uint64_t m_Clock = 0;		// Emulated cycle at which the board is free again
			bool m_Synced = false;		// Write timeline is running
			bool m_Stalled = false;		// Ring buffer stopped draining
			bool m_CatchUp = false;		// Board lags behind the timeline
			int m_LogicalSID = 0;		// Any SID on the board, routes the write batch
			int m_RingCapacity = 0;		// Free ring bytes of an empty ring
			size_t m_LastBatchSize = 0;	// Bytes queued by the previous frame
			std::vector<uint8_t> m_Pending;	// Writes of the current frame: reg, value, wait hi, wait lo
		};

		bool Open(bool inAllDetectedBoards = false);
		bool OpenBoards(const std::vector<std::string>& inSerials);
		void Close();
		void CloseIfLost();
		bool AreBoardsAttached(const std::vector<std::string>& inSerials) const;
		void ApplyClockRate();
		void BuildTargets();
		void QueueWrite(const Target& inTarget, unsigned char inSidReg, unsigned char inData, uint64_t inNow, unsigned int inCycle);
		void QueueSilence();

		std::unique_ptr<USBSID_Manager> m_Manager;
		std::mutex m_Mutex;

		std::vector<std::string> m_DetectedBoards;
		std::vector<std::string> m_SelectedBoards;
		bool m_BoardsSelected;
		std::vector<std::pair<std::string, int>> m_SelectedSIDs;	// Board serial, SID number

		std::vector<Target> m_Targets;
		std::vector<BoardState> m_BoardStates;

		// Reconnect after a lost board
		bool m_Reconnecting;
		std::vector<std::string> m_ReconnectSerials;
		std::chrono::steady_clock::time_point m_ReconnectPoll;

		std::atomic<bool> m_Active;
		bool m_IsOpen;
		bool m_PAL;
		bool m_AllSIDs;
		unsigned int m_SIDCount;

		unsigned int m_LeadTimeMs;
		unsigned int m_LeadCycles;

		uint64_t m_FrameBase;		// Emulated cycle at the start of the current frame
		std::chrono::steady_clock::time_point m_LastFrameTime;

		// Wall clock pacing
		bool m_PaceRunning;
		std::chrono::steady_clock::time_point m_PaceStart;
		double m_PacedCycles;		// Emulated cycles handed out since m_PaceStart
		unsigned int m_CatchUpFrames;	// Frames waiting in a driver ring above which its board lags
	};
}
