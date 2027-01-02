// A libusb with a single device attached: a simulated HardSID 4U or UPlay. See README.md

#include "simulator.h"

#include <libusb.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>

namespace
{
	const unsigned int BLOCK_SIZE = 512;
	const unsigned int RING_BASE = 0x2000;
	const unsigned int RING_SIZE = 0x2000;

	const unsigned int STATE_PLAYING = 0x81;

	std::atomic<bool> s_Attached(true);
	std::atomic<bool> s_Swallowing(false);
	std::atomic<bool> s_Frozen(false);


	bool IsUPlayRequested()
	{
		const char* const device = std::getenv("HARDSID_SIM");
		return device != nullptr && std::strcmp(device, "uplay") == 0;
	}

	std::atomic<bool> s_UPlay(IsUPlayRequested());

	// Guards everything below
	std::mutex s_Mutex;

	unsigned int s_State = 0;
	unsigned int s_ReadPointer = RING_BASE;
	unsigned int s_WritePointer = RING_BASE + BLOCK_SIZE;
	std::deque<double> s_BlockEnds;		// Time at which each block in the ring is played
	double s_LastBlockEnd = 0.0;
	double s_SecondsBehind = 0.0;		// Spent on words since the last delay

	// A UPlay holds the last block back until another one arrives
	std::vector<unsigned char> s_HeldBlock;

	// UPlay
	unsigned int s_RelaySocket = 1;
	bool s_RelayPulse = false;
	bool s_Power = false;

	uint64_t s_Cycle = 0;

	bool s_WatchPlayback = false;
	bool s_Recording = false;
	unsigned int s_ProtocolErrors = 0;
	unsigned int s_Underruns = 0;
	unsigned int s_WritesBehindSID = 0;
	double s_SecondsLost = 0.0;
	std::vector<HardSID4USim::Write> s_Writes;

	// Any non null pointer does, nobody looks behind it
	int s_Dummy;
	libusb_device* const DEVICE = reinterpret_cast<libusb_device*>(&s_Dummy);
	libusb_device* s_DeviceList[2] = {};


	double Now()
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}


	void Advance(unsigned int& ioPointer)
	{
		ioPointer = RING_BASE + ((ioPointer - RING_BASE + BLOCK_SIZE) & (RING_SIZE - 1));
	}


	// Takes the blocks played by now out of the ring
	void Play()
	{
		const double now = Now();

		while (!s_Frozen && !s_BlockEnds.empty() && (s_Swallowing || s_BlockEnds.front() <= now))
		{
			s_BlockEnds.pop_front();
			Advance(s_ReadPointer);
		}
	}


	void PlayWrite(unsigned int inSocket, unsigned int inRegister, unsigned char inData)
	{
		if (inRegister > 0x18)
			++s_WritesBehindSID;
		else if (s_Recording)
			s_Writes.push_back({ s_Cycle, inSocket, inRegister, inData });
	}


	// A delay counts from the end of the previous one. The device is late if the words in between took longer
	void PlayDelay(unsigned int inCycles)
	{
		const double seconds = inCycles / HardSID4USim::CLOCK_RATE;

		s_Cycle += inCycles;
		s_LastBlockEnd += seconds;

		if (inCycles == 0)
			return;

		if (s_SecondsBehind > seconds)
		{
			s_LastBlockEnd += s_SecondsBehind - seconds;
			s_SecondsLost += s_WatchPlayback ? s_SecondsBehind - seconds : 0.0;
		}

		s_SecondsBehind = 0.0;
	}


	// A word of a UPlay that is no delay: SID write, relay or power
	void PlayUPlayWord(unsigned int inCommand, unsigned char inData)
	{
		if (inCommand == 0xf0)
		{
			if (inData == 7)
				s_Power = false;
			else if (inData == 2)
				s_Power = true;
		}
		else if ((inCommand == 0xa0 || inCommand == 0xc0) && !s_Power)
		{
			s_RelaySocket = inCommand == 0xc0 ? 1 : 0;
			s_RelayPulse = true;
		}
		else if (inCommand == 0x80 && s_RelayPulse)
			s_RelayPulse = false;		// Same command as a write to register 0
		else if (inCommand >= 0x80 && inCommand <= 0x98 && s_Power)
			PlayWrite(s_RelaySocket, inCommand & 0x1f, inData);
		else
			++s_ProtocolErrors;		// Also a write while the SID has no power
	}


	void PlayBlock(const unsigned char* inData)
	{
		const double now = Now();

		if (s_Swallowing)
			s_LastBlockEnd = now;
		else if (s_BlockEnds.empty() && s_LastBlockEnd < now)
		{
			// Allow for the time it takes to get here
			if (s_WatchPlayback && now - s_LastBlockEnd > 0.0005)
				++s_Underruns;

			s_LastBlockEnd = now;
		}

		for (unsigned int i = 0; i < BLOCK_SIZE; i += 2)
		{
			const unsigned char data = inData[i];
			const unsigned char command = inData[i + 1];
			const bool uplay = s_UPlay;
			const bool is_write = uplay ? command >= 0x80 && command <= 0x98 : command < 0x80;

			s_SecondsBehind += is_write ? HardSID4USim::SECONDS_PER_WRITE : HardSID4USim::SECONDS_PER_WORD;

			if (command == 0xef)
				PlayDelay(static_cast<unsigned int>(data) << 8);
			else if (command == 0xee)
				PlayDelay(data);
			else if (uplay)
				PlayUPlayWord(command, data);
			else if (command < 0x80)
				PlayWrite(command >> 5, command & 0x1f, data);
			else
				++s_ProtocolErrors;		// Includes $ff, which makes the real device stop after a while
		}

		s_BlockEnds.push_back(s_LastBlockEnd);
	}


	void TakeBlock(const unsigned char* inData)
	{
		static const unsigned char start[4] = { 0xff, 0xff, 0x01, 0x00 };

		if (std::memcmp(inData, start, sizeof(start)) == 0)
		{
			// A device that plays already stops on another start block
			if (s_State == STATE_PLAYING)
			{
				++s_ProtocolErrors;
				s_State = 0x01;
				return;
			}

			s_State = STATE_PLAYING;
			s_ReadPointer = RING_BASE;
			s_WritePointer = s_UPlay ? RING_BASE : RING_BASE + BLOCK_SIZE;
			s_BlockEnds.clear();
			s_HeldBlock.clear();
			return;
		}

		// The pointers can not tell a full ring from an empty one
		if ((s_BlockEnds.size() + 2) * BLOCK_SIZE >= RING_SIZE)
			++s_ProtocolErrors;

		if (!s_UPlay)
			PlayBlock(inData);
		else
		{
			if (!s_HeldBlock.empty())
				PlayBlock(s_HeldBlock.data());

			s_HeldBlock.assign(inData, inData + BLOCK_SIZE);
		}

		Advance(s_WritePointer);
	}


	// Failures on demand in the simulated application
	struct SignalHandlers
	{
		SignalHandlers()
		{
			std::signal(SIGUSR1, [](int) { s_Swallowing = !s_Swallowing; });
			std::signal(SIGUSR2, [](int) { s_Attached = !s_Attached; });
		}
	} s_SignalHandlers;
}


namespace HardSID4USim
{
	void SetModel(Device inDevice)
	{
		std::lock_guard<std::mutex> lock(s_Mutex);

		s_UPlay = inDevice == Device::UPlay;

		// Start like a device that is plugged in afresh
		s_State = 0;
		s_BlockEnds.clear();
		s_HeldBlock.clear();
		s_RelaySocket = 1;
		s_RelayPulse = false;
		s_Power = false;
	}


	unsigned int GetRelaySocket()
	{
		std::lock_guard<std::mutex> lock(s_Mutex);
		return s_RelaySocket;
	}


	bool GetPower()
	{
		std::lock_guard<std::mutex> lock(s_Mutex);
		return s_Power;
	}


	void SetAttached(bool inAttached) { s_Attached = inAttached; }
	void SetSwallowing(bool inSwallowing) { s_Swallowing = inSwallowing; }
	void SetFrozen(bool inFrozen) { s_Frozen = inFrozen; }


	void WatchPlayback(bool inWatch)
	{
		std::lock_guard<std::mutex> lock(s_Mutex);
		s_WatchPlayback = inWatch;
		s_Underruns = 0;
		s_SecondsLost = 0.0;
	}


	Counters GetCounters()
	{
		std::lock_guard<std::mutex> lock(s_Mutex);

		return { s_ProtocolErrors, s_Underruns, s_SecondsLost, s_WritesBehindSID };
	}


	void SetRecording(bool inRecording)
	{
		std::lock_guard<std::mutex> lock(s_Mutex);
		s_Recording = inRecording;
	}


	std::vector<Write> TakeWrites()
	{
		std::lock_guard<std::mutex> lock(s_Mutex);

		std::vector<Write> writes;
		writes.swap(s_Writes);

		return writes;
	}
}


extern "C"
{
	//------------------------------------------------------------------------------------------------------------
	// Used by the HardSID output
	//------------------------------------------------------------------------------------------------------------

	int LIBUSB_CALL libusb_init(libusb_context** outContext)
	{
		if (outContext != nullptr)
			*outContext = reinterpret_cast<libusb_context*>(&s_Dummy);
		return 0;
	}

	void LIBUSB_CALL libusb_exit(libusb_context*) {}

	const struct libusb_version* LIBUSB_CALL libusb_get_version(void)
	{
		// The output accepts the patched copy of libusb only on macOS
		static const struct libusb_version version = { 1, 0, 30, 0, "-sf2", "" };
		return &version;
	}

	ssize_t LIBUSB_CALL libusb_get_device_list(libusb_context*, libusb_device*** outList)
	{
		const bool attached = s_Attached;

		s_DeviceList[0] = attached ? DEVICE : nullptr;
		*outList = s_DeviceList;

		return attached ? 1 : 0;
	}

	void LIBUSB_CALL libusb_free_device_list(libusb_device**, int) {}

	int LIBUSB_CALL libusb_get_device_descriptor(libusb_device*, libusb_device_descriptor* outDescriptor)
	{
		std::memset(outDescriptor, 0, sizeof(*outDescriptor));
		outDescriptor->idVendor = 0x6581;
		outDescriptor->idProduct = s_UPlay ? 0x8581 : 0x8580;
		return 0;
	}

	int LIBUSB_CALL libusb_open(libusb_device*, libusb_device_handle** outHandle)
	{
		*outHandle = reinterpret_cast<libusb_device_handle*>(&s_Dummy);
		return 0;
	}

	void LIBUSB_CALL libusb_close(libusb_device_handle*) {}

	int LIBUSB_CALL libusb_get_configuration(libusb_device_handle*, int* outConfiguration)
	{
		*outConfiguration = 1;
		return 0;
	}

	int LIBUSB_CALL libusb_set_configuration(libusb_device_handle*, int) { return 0; }
	int LIBUSB_CALL libusb_claim_interface(libusb_device_handle*, int) { return 0; }
	int LIBUSB_CALL libusb_release_interface(libusb_device_handle*, int) { return 0; }

	int LIBUSB_CALL libusb_bulk_transfer(libusb_device_handle*, unsigned char inEndpoint, unsigned char* ioData, int inLength, int* outTransferred, unsigned int)
	{
		std::lock_guard<std::mutex> lock(s_Mutex);

		*outTransferred = 0;

		if (!s_Attached)
			return LIBUSB_ERROR_NO_DEVICE;

		Play();

		if (inEndpoint == 0x81 && inLength == 64)
		{
			auto put = [&](int inOffset, unsigned int inValue)
			{
				ioData[inOffset] = static_cast<unsigned char>(inValue & 0xff);
				ioData[inOffset + 1] = static_cast<unsigned char>(inValue >> 8);
			};

			std::memset(ioData, 0, 64);
			put(0x1a, s_ReadPointer);
			put(0x1c, s_WritePointer);
			put(0x1e, s_State);
		}
		else if (inEndpoint == 0x02 && inLength > 0 && inLength % BLOCK_SIZE == 0)
		{
			for (int offset = 0; offset < inLength; offset += BLOCK_SIZE)
				TakeBlock(ioData + offset);
		}
		else
			++s_ProtocolErrors;		// The real device ignores it

		*outTransferred = inLength;
		return 0;
	}

	const char* LIBUSB_CALL libusb_error_name(int inError)
	{
		return inError == LIBUSB_ERROR_NO_DEVICE ? "LIBUSB_ERROR_NO_DEVICE" : "LIBUSB_ERROR";
	}

	//------------------------------------------------------------------------------------------------------------
	// Used by the USBSID-Pico driver only. It finds no board, these are here for the linker
	//------------------------------------------------------------------------------------------------------------

	int LIBUSB_CALL libusb_init_context(libusb_context** outContext, const struct libusb_init_option*, int) { return libusb_init(outContext); }
	int LIBUSB_CALL libusb_set_option(libusb_context*, enum libusb_option, ...) { return 0; }
	const char* LIBUSB_CALL libusb_strerror(int inError) { return libusb_error_name(inError); }
	uint8_t LIBUSB_CALL libusb_get_bus_number(libusb_device*) { return 0; }
	int LIBUSB_CALL libusb_get_port_numbers(libusb_device*, uint8_t*, int) { return 0; }
	libusb_device* LIBUSB_CALL libusb_get_device(libusb_device_handle*) { return DEVICE; }
	int LIBUSB_CALL libusb_get_string_descriptor_ascii(libusb_device_handle*, uint8_t, unsigned char*, int) { return LIBUSB_ERROR_NOT_SUPPORTED; }
	int LIBUSB_CALL libusb_set_interface_alt_setting(libusb_device_handle*, int, int) { return LIBUSB_ERROR_NOT_SUPPORTED; }
	int LIBUSB_CALL libusb_kernel_driver_active(libusb_device_handle*, int) { return 0; }
	int LIBUSB_CALL libusb_attach_kernel_driver(libusb_device_handle*, int) { return 0; }
	int LIBUSB_CALL libusb_detach_kernel_driver(libusb_device_handle*, int) { return 0; }
	int LIBUSB_CALL libusb_set_auto_detach_kernel_driver(libusb_device_handle*, int) { return 0; }
	int LIBUSB_CALL libusb_clear_halt(libusb_device_handle*, unsigned char) { return LIBUSB_ERROR_NOT_SUPPORTED; }
	int LIBUSB_CALL libusb_control_transfer(libusb_device_handle*, uint8_t, uint8_t, uint16_t, uint16_t, unsigned char*, uint16_t, unsigned int) { return LIBUSB_ERROR_NOT_SUPPORTED; }
	unsigned char* LIBUSB_CALL libusb_dev_mem_alloc(libusb_device_handle*, size_t) { return nullptr; }
	int LIBUSB_CALL libusb_dev_mem_free(libusb_device_handle*, unsigned char*, size_t) { return LIBUSB_ERROR_NOT_SUPPORTED; }
	struct libusb_transfer* LIBUSB_CALL libusb_alloc_transfer(int) { return nullptr; }
	void LIBUSB_CALL libusb_free_transfer(struct libusb_transfer*) {}
	int LIBUSB_CALL libusb_submit_transfer(struct libusb_transfer*) { return LIBUSB_ERROR_NOT_SUPPORTED; }
	int LIBUSB_CALL libusb_cancel_transfer(struct libusb_transfer*) { return LIBUSB_ERROR_NOT_FOUND; }
	int LIBUSB_CALL libusb_handle_events_completed(libusb_context*, int*) { return 0; }
	int LIBUSB_CALL libusb_handle_events_timeout_completed(libusb_context*, struct timeval*, int*) { return 0; }
}
