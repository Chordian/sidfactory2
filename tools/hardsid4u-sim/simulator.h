#pragma once

#include <cstdint>
#include <vector>

// Controls of the simulated HardSID 4U or UPlay, see README.md
namespace HardSID4USim
{
	enum class Device
	{
		HardSID4U,
		UPlay
	};

	struct Write
	{
		uint64_t m_Cycle;		// Sum of all delays in the stream up to the write
		unsigned int m_Socket;		// On a UPlay the socket the relay connects
		unsigned int m_Register;
		unsigned int m_Data;
	};

	struct Counters
	{
		unsigned int m_ProtocolErrors;	// Anything the real device is known to choke on
		unsigned int m_Underruns;		// The device had nothing to play, counted while watched
		double m_SecondsLost;			// Time the stream took longer than its delays, counted while watched
		unsigned int m_WritesBehindSID;	// To registers $19 to $1f, where an ARMSID or FPGASID takes its settings
	};

	// Cycles per second the device plays, and the time it takes to handle a delay or a write. A delay hides
	// that time if it is long enough. Both are measured on a real device
	const double CLOCK_RATE = 1000000.0;
	const double SECONDS_PER_WORD = 1.29e-6;
	const double SECONDS_PER_WRITE = 4.6e-6;

	// The device attached, a 4U unless the environment variable HARDSID_SIM is "uplay". Set it before the
	// output opens
	void SetModel(Device inDevice);

	// UPlay: socket the relay connects, 0 based, and whether the SID has power
	unsigned int GetRelaySocket();
	bool GetPower();

	// Plugged in or not
	void SetAttached(bool inAttached);

	// The device swallows the stream without playing it, its status looks healthy
	void SetSwallowing(bool inSwallowing);

	// The device no longer takes anything out of its ring buffer
	void SetFrozen(bool inFrozen);

	// Counts underruns and lost time from here on, or stops counting
	void WatchPlayback(bool inWatch);

	Counters GetCounters();

	// SID register writes played since the last call. Off until enabled
	void SetRecording(bool inRecording);
	std::vector<Write> TakeWrites();
}
