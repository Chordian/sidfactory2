#include "hardsid4u.h"

#include "runtime/environmentdefines.h"
#include "utils/configfile.h"
#include "utils/global.h"
#include "utils/logging.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

// Last, the Windows build pulls in windows.h through it
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
#include <libusb.h>

using namespace Utility;

namespace Emulation
{
	using namespace HardSID4UStream;

	namespace
	{
		const uint16_t VENDOR_ID = 0x6581;
		const uint16_t PRODUCT_ID_4U = 0x8580;
		const uint16_t PRODUCT_ID_UPLAY = 0x8581;

		const unsigned char ENDPOINT_STREAM = 0x02;
		const unsigned char ENDPOINT_STATUS = 0x81;
		const unsigned int TRANSFER_TIMEOUT_MS = 1000;

		const int STATUS_SIZE = 64;
		const int STATUS_READ_POINTER = 0x1a;
		const int STATUS_WRITE_POINTER = 0x1c;
		const int STATUS_STATE = 0x1e;

		// Mode 1 in the low nibble, acknowledged in bit 7. The only state that plays register writes
		const unsigned int STATE_PLAYING = 0x81;
		const unsigned int STATE_MASK = 0x8f;

		const unsigned int RING_SIZE = 0x2000;
		// Wait when less than this is free
		const unsigned int RING_LOW_WATER = 0x1000;
		// The read pointer rests one block behind the write pointer once everything is played
		const unsigned int RING_USED_AT_REST = static_cast<unsigned int>(BLOCK_SIZE);

		// Shortest time between two writes. The device takes 5.9 cycles for a write and the delay before it, a
		// shorter delay makes the stream play too slow
		const unsigned int WRITE_MIN_CYCLES = 6;

		const unsigned int LEAD_TIME_DEFAULT_MS = 40;
		const unsigned int LEAD_TIME_MIN_MS = 20;
		const unsigned int LEAD_TIME_MAX_MS = 120;

		const std::chrono::milliseconds STATUS_POLL(2);

		// The status may lag behind a transfer by this much
		const std::chrono::milliseconds SEND_SETTLE(10);

		// Without a feed for this long the device is allowed to rest
		const std::chrono::milliseconds FEED_GAP(250);

		// The read pointer moves at least once per block, a block is one frame at most
		const std::chrono::milliseconds PROGRESS_TIMEOUT(2000);

		// A device that has stopped playing swallows the stream at any speed
		const std::chrono::milliseconds SPEED_WINDOW(500);
		const double SPEED_LIMIT = 1.25;
		const int SPEED_WINDOWS_TO_FAIL = 2;

		const unsigned char SID_REGISTER_COUNT = 0x19;

		// Every voice has a block of registers, the first two are the low and high byte of its frequency
		const unsigned char VOICE_COUNT = 3;
		const unsigned char VOICE_REGISTER_COUNT = 7;

		const char* const POWER_CYCLE_HINT_4U = "HardSID 4U does not respond, switch it off and on";
		const char* const POWER_CYCLE_HINT_UPLAY = "HardSID UPlay does not respond, unplug it and plug it back in";

		const char* ModelName(Model inModel)
		{
			return inModel == Model::UPlay ? "HardSID UPlay" : "HardSID 4U";
		}

		double C64ClockRate(bool inPAL)
		{
			return inPAL ? EMULATION_CYCLES_PER_SECOND_PAL : EMULATION_CYCLES_PER_SECOND_NTSC;
		}

		// Cycles of the device that last as long as this number of C64 cycles
		unsigned int ToDeviceCycles(unsigned int inCycles, bool inPAL)
		{
			return static_cast<unsigned int>(inCycles * (DEVICE_CLOCK_RATE / C64ClockRate(inPAL)) + 0.5);
		}

		// SID frequency that gives the same pitch on the device as this one on a C64
		unsigned int ToDeviceFrequency(unsigned int inFrequency, bool inPAL)
		{
			return std::min(static_cast<unsigned int>(inFrequency * (C64ClockRate(inPAL) / DEVICE_CLOCK_RATE) + 0.5), 0xffffu);
		}

		// Claiming the HardSID with libusb 1.0.28 or later can panic the kernel of macOS, unless it is the
		// patched copy in libs/libusb. Seen on macOS 27.0.1, no longer on 27.3.1. Which other versions have
		// the problem is not known, so the version of macOS is not checked.
		// See https://github.com/libusb/libusb/issues/1762
		bool IsLibusbSafe()
		{
#ifdef __APPLE__
			const libusb_version* version = libusb_get_version();

			if (std::string(version->rc) == "-sf2")
				return true;

			return version->major == 1 && version->minor == 0 && version->micro < 28;
#else
			return true;
#endif
		}

		bool IsDevice(libusb_device* inDevice, Model inModel)
		{
			libusb_device_descriptor descriptor;

			return libusb_get_device_descriptor(inDevice, &descriptor) == 0
				&& descriptor.idVendor == VENDOR_ID
				&& descriptor.idProduct == (inModel == Model::UPlay ? PRODUCT_ID_UPLAY : PRODUCT_ID_4U);
		}

		// "1,3" to { 0, 2 }
		std::vector<unsigned int> ParseSockets(const std::string& inList, unsigned int inSocketCount)
		{
			std::vector<unsigned int> sockets;

			for (const char character : inList)
			{
				if (character < '1' || character >= static_cast<char>('1' + inSocketCount))
					continue;

				const unsigned int socket = static_cast<unsigned int>(character - '1');

				if (std::find(sockets.begin(), sockets.end(), socket) == sockets.end())
					sockets.push_back(socket);
			}

			return sockets;
		}
	}


	HardSID4U::HardSID4U(Model inModel)
		: m_Model(inModel)
		, m_Context(nullptr)
		, m_Handle(nullptr)
		, m_Active(false)
		, m_Failure(static_cast<int>(Event::None))
		, m_Quit(false)
		, m_SIDCount(1)
		, m_PAL(true)
		, m_LeadTimeMs(LEAD_TIME_DEFAULT_MS)
		, m_ConnectedSocket(0)
		, m_Builder(inModel)
		, m_FramePosition(0)
		, m_Frequencies{}
		, m_QueuedCycles(0)
		, m_WritePointerBeforeSend(0)
		, m_LastReadPointer(0)
		, m_WindowCycles(0)
		, m_FastWindows(0)
	{
		const ConfigFile& config = Global::instance().GetConfig();

		const char* const sockets_key = IsUPlay() ? "Playback.HardSIDUPlay.Socket" : "Playback.HardSID4U.Sockets";
		const char* const lead_time_key = IsUPlay() ? "Playback.HardSIDUPlay.LeadTime" : "Playback.HardSID4U.LeadTime";

		m_SelectedSockets = ParseSockets(GetSingleConfigurationValue<Config::ConfigValueString>(config, sockets_key, std::string("")), GetSocketCount(m_Model));

		if (IsUPlay() && m_SelectedSockets.size() > 1)
			m_SelectedSockets.resize(1);

		const int lead_time = GetSingleConfigurationValue<Config::ConfigValueInt>(config, lead_time_key, static_cast<int>(LEAD_TIME_DEFAULT_MS));
		m_LeadTimeMs = static_cast<unsigned int>(std::min(std::max(lead_time, static_cast<int>(LEAD_TIME_MIN_MS)), static_cast<int>(LEAD_TIME_MAX_MS)));
	}


	HardSID4U::~HardSID4U()
	{
		Close();
	}

	//----------------------------------------------------------------------------------------------------------------
	// Main thread
	//----------------------------------------------------------------------------------------------------------------

	HardSID4U::Event HardSID4U::Update()
	{
		const Event failure = static_cast<Event>(m_Failure.load());

		if (failure == Event::None)
			return Event::None;

		Close();

		return failure;
	}


	const char* HardSID4U::GetName() const
	{
		return ModelName(m_Model);
	}


	bool HardSID4U::IsConnected(Model inModel)
	{
		libusb_context* context = nullptr;

		if (libusb_init(&context) != 0)
			return false;

		libusb_device** devices = nullptr;
		const ssize_t device_count = libusb_get_device_list(context, &devices);
		bool connected = false;

		for (ssize_t i = 0; i < device_count && !connected; ++i)
			connected = IsDevice(devices[i], inModel);

		if (device_count >= 0)
			libusb_free_device_list(devices, 1);

		libusb_exit(context);

		return connected;
	}


	bool HardSID4U::SetActive(bool inActive)
	{
		if (inActive == m_Active)
			return m_Active;

		// The device is claimed while in use only, other software can play on it in the meantime
		if (!inActive || !Open())
			Close();

		return m_Active;
	}


	void HardSID4U::SelectSockets(const std::vector<unsigned int>& inSockets)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);

		if (IsUPlay())
		{
			const auto valid = std::find_if(inSockets.begin(), inSockets.end(),
				[&](unsigned int inSocket) { return inSocket < GetSocketCount(m_Model); });

			m_SelectedSockets.clear();

			if (valid != inSockets.end())
				m_SelectedSockets.push_back(*valid);

			const unsigned int socket = SocketsInUse().front();

			if (m_Active && socket != m_ConnectedSocket)
				QueueSocketSwitch(socket);

			return;
		}

		m_SelectedSockets = inSockets;

		// Do not leave notes hanging on a socket that is no longer used
		if (m_Active)
			QueueSilence();
	}


	std::vector<unsigned int> HardSID4U::GetSocketsInUse() const
	{
		std::lock_guard<std::mutex> lock(m_Mutex);
		return SocketsInUse();
	}


	void HardSID4U::SetPAL(bool inPAL)
	{
		// The clock of the device is fixed. The length of a frame and the frequencies are converted
		std::lock_guard<std::mutex> lock(m_Mutex);
		m_PAL = inPAL;
	}


	void HardSID4U::SetSIDCount(unsigned int inSIDCount)
	{
		const unsigned int sid_count = std::max(inSIDCount, 1u);

		std::lock_guard<std::mutex> lock(m_Mutex);

		if (sid_count == m_SIDCount)
			return;

		m_SIDCount = sid_count;

		if (m_Active)
			QueueSilence();
	}


	void HardSID4U::Resync()
	{
		// Every frame is complete in itself, there is no timeline to restart
	}


	void HardSID4U::Silence()
	{
		std::lock_guard<std::mutex> lock(m_Mutex);

		if (m_Active)
			QueueSilence();
	}

	//----------------------------------------------------------------------------------------------------------------
	// Frame feed
	//----------------------------------------------------------------------------------------------------------------

	unsigned int HardSID4U::FramesDue(unsigned int inCyclesInFrame, double inCallbackPeriod)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);

		if (!m_Active || inCyclesInFrame == 0)
			return 0;

		const Clock::time_point now = Clock::now();

		if (now - m_LastFrameTime > FEED_GAP)
			m_LastProgress = now;

		m_LastFrameTime = now;

		const unsigned int frame_cycles = ToDeviceCycles(inCyclesInFrame, m_PAL);

		// The device sets the pace: keep the lead time queued. With a large audio buffer the next call may come
		// later than that. One more frame is needed for the block being played, it counts in full until it ends.
		// If a call takes longer than a frame, another one makes up for late calls. Shorter calls leave the
		// latency to the lead time
		const uint64_t lead_time_cycles = static_cast<uint64_t>(m_LeadTimeMs) * (DEVICE_CLOCK_RATE / 1000);
		const uint64_t callback_cycles = static_cast<uint64_t>(inCallbackPeriod * DEVICE_CLOCK_RATE);
		const uint64_t margin_cycles = static_cast<uint64_t>(frame_cycles) * (callback_cycles > frame_cycles ? 2 : 1);
		const uint64_t lead_cycles = std::max(lead_time_cycles, callback_cycles + margin_cycles);

		if (m_QueuedCycles >= lead_cycles)
			return 0;

		return static_cast<unsigned int>((lead_cycles - m_QueuedCycles + frame_cycles - 1) / frame_cycles);
	}


	void HardSID4U::BeginFrame()
	{
	}


	void HardSID4U::Write(unsigned int inSID, unsigned char inSidReg, unsigned char inData, int inCycle)
	{
		// Look at m_Active behind the lock: once Close() has queued the silence, nothing may follow it
		std::lock_guard<std::mutex> lock(m_Mutex);

		if (!m_Active || inSidReg >= SID_REGISTER_COUNT)
			return;

		const std::vector<unsigned int> sockets = SocketsInUse();
		const unsigned int cycle = inCycle < 0 ? 0 : static_cast<unsigned int>(inCycle);

		for (size_t i = 0; i < sockets.size(); ++i)
		{
			if (i % m_SIDCount != inSID)
				continue;

			const bool is_frequency = inSidReg < VOICE_COUNT * VOICE_REGISTER_COUNT && inSidReg % VOICE_REGISTER_COUNT < 2;

			if (is_frequency)
				AddFrequencyWrite(sockets[i], inSidReg, inData, cycle);
			else
				AddWrite(sockets[i], inSidReg, inData, cycle);
		}
	}


	void HardSID4U::EndFrame(unsigned int inCyclesInFrame)
	{
		std::lock_guard<std::mutex> lock(m_Mutex);

		if (!m_Active)
			return;

		const unsigned int frame_cycles = ToDeviceCycles(inCyclesInFrame, m_PAL);

		// Fill the frame up to its full length. Writes beyond the end are taken off the next frame
		if (m_FramePosition < frame_cycles)
		{
			m_Builder.Delay(frame_cycles - m_FramePosition);
			m_FramePosition = 0;
		}
		else
			m_FramePosition -= frame_cycles;

		QueueBlocks(m_Builder.Finish());
	}


	void HardSID4U::Flush()
	{
		// EndFrame hands complete blocks to the device thread
	}

	//----------------------------------------------------------------------------------------------------------------

	std::vector<unsigned int> HardSID4U::SocketsInUse() const
	{
		if (IsUPlay())
			return { m_SelectedSockets.empty() ? 0u : m_SelectedSockets.front() };

		if (!m_SelectedSockets.empty())
			return m_SelectedSockets;

		std::vector<unsigned int> sockets;

		for (unsigned int i = 0; i < std::min(m_SIDCount, SOCKET_COUNT); ++i)
			sockets.push_back(i);

		return sockets;
	}


	void HardSID4U::AddWrite(unsigned int inSocket, unsigned char inSidReg, unsigned char inData, unsigned int inCycle)
	{
		// Writes too close to each other are moved apart, the following delays make up for it
		const unsigned int delay = std::max(inCycle > m_FramePosition ? inCycle - m_FramePosition : 0, WRITE_MIN_CYCLES);

		m_Builder.Delay(delay);
		m_Builder.Write(inSocket, inSidReg, inData);
		m_FramePosition += delay;
	}


	void HardSID4U::AddFrequencyWrite(unsigned int inSocket, unsigned char inSidReg, unsigned char inData, unsigned int inCycle)
	{
		Frequency& frequency = m_Frequencies[inSocket][inSidReg / VOICE_REGISTER_COUNT];

		const bool is_high_byte = inSidReg % VOICE_REGISTER_COUNT == 1;

		if (is_high_byte)
			frequency.m_Tune = (frequency.m_Tune & 0x00ff) | (inData << 8);
		else
			frequency.m_Tune = (frequency.m_Tune & 0xff00) | inData;

		const unsigned int device_frequency = ToDeviceFrequency(frequency.m_Tune, m_PAL);
		const unsigned int changed_bits = device_frequency ^ frequency.m_Device;
		const unsigned char low_byte = static_cast<unsigned char>(device_frequency & 0xff);
		const unsigned char high_byte = static_cast<unsigned char>(device_frequency >> 8);

		frequency.m_Device = device_frequency;

		// The byte the tune writes goes first. Converting it may change the other byte as well
		if (is_high_byte)
		{
			AddWrite(inSocket, inSidReg, high_byte, inCycle);

			if ((changed_bits & 0x00ff) != 0)
				AddWrite(inSocket, inSidReg - 1, low_byte, inCycle);
		}
		else
		{
			AddWrite(inSocket, inSidReg, low_byte, inCycle);

			if ((changed_bits & 0xff00) != 0)
				AddWrite(inSocket, inSidReg + 1, high_byte, inCycle);
		}
	}


	void HardSID4U::AddSilence(Builder& ioBuilder) const
	{
		for (unsigned int socket = 0; socket < GetChipCount(m_Model); ++socket)
		{
			for (unsigned char sid_register = 0; sid_register < SID_REGISTER_COUNT; ++sid_register)
			{
				ioBuilder.Delay(WRITE_MIN_CYCLES);
				ioBuilder.Write(socket, sid_register, 0);
			}
		}
	}


	void HardSID4U::ResetFrequencies()
	{
		for (auto& voices : m_Frequencies)
		{
			for (Frequency& frequency : voices)
				frequency = { 0, 0 };
		}
	}


	void HardSID4U::QueueSilence()
	{
		// Writes of a frame in progress would sound after the silence
		m_Builder = Builder(m_Model);
		ResetFrequencies();

		Builder builder(m_Model);
		AddSilence(builder);
		QueueBlocks(builder.Finish());

		// No frames may follow, a UPlay would hold the silence back
		if (IsUPlay())
			QueueEmptyBlock();
	}


	// Silences the SID, moves the relay and silences the SID on the other socket
	void HardSID4U::QueueSocketSwitch(unsigned int inSocket)
	{
		m_Builder = Builder(m_Model);
		ResetFrequencies();

		Builder builder(m_Model);
		AddSilence(builder);
		AddSelectSocket(builder, inSocket);
		AddSilence(builder);
		QueueBlocks(builder.Finish());
		QueueEmptyBlock();

		m_ConnectedSocket = inSocket;
	}


	// Last blocks before closing
	void HardSID4U::QueueShutdown()
	{
		if (!IsUPlay())
		{
			QueueSilence();
			return;
		}

		m_Builder = Builder(m_Model);
		ResetFrequencies();

		Builder builder(m_Model);
		AddSilence(builder);
		AddPowerDown(builder);
		QueueBlocks(builder.Finish());
		QueueEmptyBlock();
	}


	void HardSID4U::QueueEmptyBlock()
	{
		std::vector<Block> blocks;
		blocks.push_back(MakeEmptyBlock());
		QueueBlocks(std::move(blocks));
	}


	// The silence clears every register, so nothing is lost by not playing what waits in front of it
	void HardSID4U::DropPendingBlocks()
	{
		for (const Block& block : m_Pending)
			m_QueuedCycles -= block.m_Cycles;

		m_Pending.clear();
	}


	void HardSID4U::QueueBlocks(std::vector<Block>&& inBlocks)
	{
		for (Block& block : inBlocks)
		{
			m_QueuedCycles += block.m_Cycles;
			m_Pending.push_back(std::move(block));
		}

		m_BlocksQueued.notify_one();
	}

	//----------------------------------------------------------------------------------------------------------------
	// Open and close
	//----------------------------------------------------------------------------------------------------------------

	bool HardSID4U::Open()
	{
		// Leftovers of an output that failed
		Close();

		m_OpenError.clear();

		if (!OpenDevice())
			return false;

		if (!StartDevice() || !ResetSockets())
		{
			m_OpenError = IsUPlay() ? POWER_CYCLE_HINT_UPLAY : POWER_CYCLE_HINT_4U;
			return false;
		}

		const Clock::time_point now = Clock::now();

		m_Quit = false;
		m_Builder = Builder(m_Model);
		m_FramePosition = 0;
		ResetFrequencies();
		m_Pending.clear();
		m_InFlight.clear();
		m_QueuedCycles = 0;
		m_LastSend = now - SEND_SETTLE;
		m_LastFrameTime = now;
		m_LastProgress = now;
		m_WindowStart = now;
		m_WindowCycles = 0;
		m_FastWindows = 0;

		m_Thread = std::thread(&HardSID4U::DeviceThread, this);
		m_Active = true;

		Logging::instance().Info("%s: opened", GetName());

		return true;
	}


	bool HardSID4U::OpenDevice()
	{
		if (libusb_init(&m_Context) != 0)
		{
			m_Context = nullptr;
			m_OpenError = std::string(GetName()) + ": libusb failed to start";
			return false;
		}

		if (!FindDevice())
			return false;

		// 4U: always set the configuration, also if it is the current one: it resets the device. Without
		// the reset the sockets may stay silent. UPlay: set it only if it is not the current one
		int configuration = 0;

		if (!IsUPlay() || libusb_get_configuration(m_Handle, &configuration) != 0 || configuration != 1)
		{
			const int set_result = libusb_set_configuration(m_Handle, 1);

			if (set_result != 0)
				Logging::instance().Warning("%s: set configuration failed, %s", GetName(), libusb_error_name(set_result));

			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}

		const int result = libusb_claim_interface(m_Handle, 0);

		if (result != 0)
		{
			Logging::instance().Warning("%s: claim failed, %s", GetName(), libusb_error_name(result));
			m_OpenError = std::string(GetName()) + " is in use by another program";
			return false;
		}

		return true;
	}


	// Opens the first device of the model in m_Handle
	bool HardSID4U::FindDevice()
	{
		libusb_device** devices = nullptr;
		const ssize_t device_count = libusb_get_device_list(m_Context, &devices);
		int result = LIBUSB_ERROR_NO_DEVICE;

		const bool safe = IsLibusbSafe();

		for (ssize_t i = 0; i < device_count && m_Handle == nullptr; ++i)
		{
			if (IsDevice(devices[i], m_Model))
			{
				if (!safe)
				{
					result = LIBUSB_ERROR_NOT_SUPPORTED;
					break;
				}

				result = libusb_open(devices[i], &m_Handle);

				if (result != 0)
					m_Handle = nullptr;
			}
		}

		if (device_count >= 0)
			libusb_free_device_list(devices, 1);

		if (m_Handle == nullptr)
		{
			if (result == LIBUSB_ERROR_NO_DEVICE)
				Logging::instance().Info("%s: no device found", GetName());
			else if (!safe)
			{
				Logging::instance().Warning("%s: not opened, this version of libusb crashes macOS", GetName());
				m_OpenError = std::string(GetName()) + " not used, this libusb crashes macOS";
			}
			else
			{
				Logging::instance().Warning("%s: open failed, %s", GetName(), libusb_error_name(result));
				m_OpenError = std::string(GetName()) + " not opened, check driver or permissions";
			}

			return false;
		}

		return true;
	}


	bool HardSID4U::StartDevice()
	{
		const std::vector<uint8_t> start_block = MakeStartBlock();

		for (int attempt = 0; attempt < 3; ++attempt)
		{
			Status status;

			if (ReadStatus(status) != 0)
				return false;

			// A device that plays already stops on another start block
			if ((status.m_State & STATE_MASK) == STATE_PLAYING)
				return true;

			if (SendBlock(start_block) != 0)
				return false;

			const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(1000);

			while (Clock::now() < deadline)
			{
				if (ReadStatus(status) != 0)
					return false;

				if ((status.m_State & STATE_MASK) == STATE_PLAYING)
					return true;

				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}

			Logging::instance().Warning("%s: no response to the start block, state %04x", GetName(), static_cast<int>(status.m_State));
		}

		return false;
	}


	bool HardSID4U::ResetSockets()
	{
		unsigned int socket = 0;

		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			socket = SocketsInUse().front();
			m_ConnectedSocket = socket;
		}

		Builder builder(m_Model);

		AddSelectSocket(builder, socket);
		AddReset(builder);
		AddSilence(builder);

		std::vector<Block> blocks = builder.Finish();

		if (IsUPlay())
			blocks.push_back(MakeEmptyBlock());

		unsigned int cycles = 0;

		const Clock::time_point start = Clock::now();
		const Clock::time_point deadline = start + std::chrono::milliseconds(3000);

		// Returns once at most inUsed bytes are left in the ring buffer
		auto wait_for_ring = [&](unsigned int inUsed)
		{
			while (Clock::now() < deadline)
			{
				Status status;

				if (ReadStatus(status) != 0)
					return false;
				if (status.m_Used <= inUsed)
					return true;

				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}

			Logging::instance().Warning("%s: the device does not play the reset sequence", GetName());
			return false;
		};

		for (const Block& block : blocks)
		{
			if (!wait_for_ring(RING_SIZE - RING_LOW_WATER) || SendBlock(block.m_Data) != 0)
				return false;

			cycles += block.m_Cycles;
		}

		std::this_thread::sleep_for(SEND_SETTLE);

		if (!wait_for_ring(RING_USED_AT_REST))
			return false;

		// The status looks healthy on a device that no longer plays. What gives it away is that it
		// swallows delays without waiting
		const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
		const double expected_seconds = static_cast<double>(cycles) / DEVICE_CLOCK_RATE;

		if (seconds < expected_seconds * 0.5)
		{
			Logging::instance().Warning("%s: the device ignores delays, the reset took %d ms instead of %d ms", GetName(),
				static_cast<int>(seconds * 1000.0), static_cast<int>(expected_seconds * 1000.0));
			return false;
		}

		return true;
	}


	void HardSID4U::Close()
	{
		if (m_Thread.joinable())
		{
			// The device thread quits once everything is sent. End with the silence: under the same lock the
			// audio callback can not queue another frame behind it
			{
				std::lock_guard<std::mutex> lock(m_Mutex);
				m_Active = false;
				DropPendingBlocks();
				QueueShutdown();
				m_Quit = true;
			}

			m_BlocksQueued.notify_one();
			m_Thread.join();

			Logging::instance().Info("%s: closed", GetName());
		}

		m_Active = false;
		m_Failure = static_cast<int>(Event::None);

		ReleaseDevice();
	}


	void HardSID4U::ReleaseDevice()
	{
		if (m_Handle != nullptr)
		{
			libusb_release_interface(m_Handle, 0);
			libusb_close(m_Handle);
			m_Handle = nullptr;
		}

		if (m_Context != nullptr)
		{
			libusb_exit(m_Context);
			m_Context = nullptr;
		}
	}

	//----------------------------------------------------------------------------------------------------------------
	// USB transfers
	//----------------------------------------------------------------------------------------------------------------

	int HardSID4U::ReadStatus(Status& outStatus)
	{
		unsigned char data[STATUS_SIZE] = {};
		int transferred = 0;

		const int result = libusb_bulk_transfer(m_Handle, ENDPOINT_STATUS, data, STATUS_SIZE, &transferred, TRANSFER_TIMEOUT_MS);

		if (result != 0 || transferred < STATUS_SIZE)
		{
			Logging::instance().Warning("%s: status read failed, %s", GetName(), libusb_error_name(result));
			return result != 0 ? result : LIBUSB_ERROR_IO;
		}

		auto word = [&](int inOffset) { return static_cast<unsigned int>(data[inOffset] | (data[inOffset + 1] << 8)); };

		outStatus.m_ReadPointer = word(STATUS_READ_POINTER);
		outStatus.m_WritePointer = word(STATUS_WRITE_POINTER);
		outStatus.m_Used = (outStatus.m_WritePointer - outStatus.m_ReadPointer) & (RING_SIZE - 1);
		outStatus.m_State = word(STATUS_STATE);

		return 0;
	}


	int HardSID4U::SendBlock(const std::vector<uint8_t>& inData)
	{
		int transferred = 0;

		const int result = libusb_bulk_transfer(m_Handle, ENDPOINT_STREAM, const_cast<unsigned char*>(inData.data()),
			static_cast<int>(inData.size()), &transferred, TRANSFER_TIMEOUT_MS);

		if (result != 0 || transferred != static_cast<int>(inData.size()))
		{
			Logging::instance().Warning("%s: write failed, %s", GetName(), libusb_error_name(result));
			return result != 0 ? result : LIBUSB_ERROR_IO;
		}

		return 0;
	}

	//----------------------------------------------------------------------------------------------------------------
	// Device thread
	//----------------------------------------------------------------------------------------------------------------

	void HardSID4U::DeviceThread()
	{
		Clock::time_point quit_deadline = Clock::time_point::max();

		for (;;)
		{
			Status status;

			if (ReadStatus(status) != 0)
			{
				Fail(Event::Lost, "device lost");
				return;
			}

			if ((status.m_State & STATE_MASK) != STATE_PLAYING)
			{
				Fail(Event::Stalled, "device left the play mode");
				return;
			}

			Block block;

			{
				std::unique_lock<std::mutex> lock(m_Mutex);

				const Clock::time_point now = Clock::now();

				AccountPlayedBlocks(status, now);

				if (IsStalled(now))
				{
					lock.unlock();
					Fail(Event::Stalled, "device stopped playing");
					return;
				}

				if (m_Quit)
				{
					// Let the silence at the end of the stream play, behind everything that is queued already
					if (quit_deadline == Clock::time_point::max())
						quit_deadline = now + std::chrono::milliseconds(500 + m_QueuedCycles / (DEVICE_CLOCK_RATE / 1000));

					if ((m_Pending.empty() && m_InFlight.empty()) || now > quit_deadline)
						return;
				}

				if (m_Pending.empty() || status.m_Used > RING_SIZE - RING_LOW_WATER)
				{
					m_BlocksQueued.wait_for(lock, STATUS_POLL);
					continue;
				}

				block = std::move(m_Pending.front());
				m_Pending.pop_front();
				m_InFlight.push_back(block.m_Cycles);
				m_WritePointerBeforeSend = status.m_WritePointer;
			}

			if (SendBlock(block.m_Data) != 0)
			{
				Fail(Event::Lost, "device lost");
				return;
			}

			std::lock_guard<std::mutex> lock(m_Mutex);
			m_LastSend = Clock::now();
		}
	}


	void HardSID4U::Fail(Event inEvent, const char* inReason)
	{
		Logging::instance().Warning("%s: %s", GetName(), inReason);

		// Update() closes the output on the main thread
		m_Active = false;
		m_Failure = static_cast<int>(inEvent);
	}


	void HardSID4U::AccountPlayedBlocks(const Status& inStatus, Clock::time_point inNow)
	{
		if (inStatus.m_ReadPointer != m_LastReadPointer)
		{
			m_LastReadPointer = inStatus.m_ReadPointer;
			m_LastProgress = inNow;
		}

		// Right after a transfer the status may not show the block yet, it would count as played
		if (inStatus.m_WritePointer == m_WritePointerBeforeSend && inNow - m_LastSend < SEND_SETTLE)
			return;

		const unsigned int bytes_left = inStatus.m_Used > RING_USED_AT_REST ? inStatus.m_Used - RING_USED_AT_REST : 0;
		const size_t blocks_left = (bytes_left + BLOCK_SIZE - 1) / BLOCK_SIZE;

		while (m_InFlight.size() > blocks_left)
		{
			m_QueuedCycles -= m_InFlight.front();
			m_WindowCycles += m_InFlight.front();
			m_InFlight.pop_front();
		}
	}


	bool HardSID4U::IsStalled(Clock::time_point inNow)
	{
		// The device holds blocks and does not move on
		const bool feeding = inNow - m_LastFrameTime < FEED_GAP;

		if (feeding && !m_InFlight.empty() && inNow - m_LastProgress > PROGRESS_TIMEOUT)
			return true;

		// The device swallows blocks faster than it can play them
		if (inNow - m_WindowStart < SPEED_WINDOW)
			return false;

		const double window_seconds = std::chrono::duration<double>(inNow - m_WindowStart).count();
		const double cycle_limit = window_seconds * SPEED_LIMIT * DEVICE_CLOCK_RATE + EMULATION_CYCLES_PER_FRAME_PAL;

		m_FastWindows = m_WindowCycles > cycle_limit ? m_FastWindows + 1 : 0;
		m_WindowStart = inNow;
		m_WindowCycles = 0;

		return m_FastWindows >= SPEED_WINDOWS_TO_FAIL;
	}
}
