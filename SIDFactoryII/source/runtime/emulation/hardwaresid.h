#pragma once

namespace Emulation
{
	// An output that plays on real SID chips and replays the cycle distance between the writes.
	// The execution handler feeds it frames instead of rendering samples
	class HardwareSID
	{
	public:
		virtual ~HardwareSID() {}

		// Returns whether the output is active afterwards
		virtual bool SetActive(bool inActive) = 0;

		virtual void SetPAL(bool inPAL) = 0;

		// Number of SIDs the tune plays on
		virtual void SetSIDCount(unsigned int inSIDCount) = 0;

		// Restart the write timeline on the first following write
		virtual void Resync() = 0;
		// Zero all SID registers
		virtual void Silence() = 0;

		// Number of frames to feed now. inCallbackPeriod: seconds between two calls
		virtual unsigned int FramesDue(unsigned int inCyclesInFrame, double inCallbackPeriod) = 0;

		// Frame feed, cycles count from the start of the frame
		virtual void BeginFrame() = 0;
		virtual void Write(unsigned int inSID, unsigned char inSidReg, unsigned char inData, int inCycle) = 0;
		virtual void EndFrame(unsigned int inCyclesInFrame) = 0;
		virtual void Flush() = 0;
	};
}
