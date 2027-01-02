// Plays on the simulated HardSID 4U, or UPlay with the argument "uplay", and checks what arrives there

#include "simulator.h"

#include "runtime/emulation/hardsid/hardsid4u.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

using Emulation::HardSID4U;
using Model = Emulation::HardSID4UStream::Model;
using Clock = std::chrono::steady_clock;

namespace
{
	const int CYCLES_PER_FRAME = 19656;
	const int CYCLES_PER_FRAME_NTSC = 17095;
	const double C64_CLOCK_RATE = 985248.0;

	// The same time on the clock of the device
	const int DEVICE_CYCLES_PER_FRAME = 19950;

	struct FrameWrite
	{
		int m_Cycle;
		unsigned char m_Register;
		unsigned char m_Data;
	};

	// Includes writes too close to each other, also across the end of the frame. No frequencies, these are
	// converted, see TestPitch
	const std::vector<FrameWrite> FRAME =
	{
		{ 3, 0x04, 0x41 }, { 4, 0x02, 0x01 }, { 5, 0x03, 0x02 }, { 1000, 0x05, 0x09 }, { 19654, 0x18, 0x0f }, { 19655, 0x17, 0x01 }
	};

	int s_Failures = 0;


	void Check(bool inPassed, const char* inDescription)
	{
		std::printf("%s  %s\n", inPassed ? "ok  " : "FAIL", inDescription);
		s_Failures += inPassed ? 0 : 1;
	}


	// Feeds frames the way the audio callback does. Every 4th callback can be late, the ones after it are on time
	// again. Returns the number of frames
	int Feed(HardSID4U& ioOutput, double inSeconds, int inCallbackMicroseconds = 5800, unsigned int inSIDCount = 1,
		int inCyclesPerFrame = CYCLES_PER_FRAME, int inLateMicroseconds = 0)
	{
		const Clock::time_point start = Clock::now();
		Clock::time_point next = start;
		int frames = 0;
		int callbacks = 0;

		while (std::chrono::duration<double>(Clock::now() - start).count() < inSeconds)
		{
			const unsigned int frames_due = ioOutput.FramesDue(inCyclesPerFrame, inCallbackMicroseconds / 1000000.0);

			for (unsigned int i = 0; i < frames_due; ++i)
			{
				ioOutput.BeginFrame();

				for (const FrameWrite& write : FRAME)
				{
					for (unsigned int sid = 0; sid < inSIDCount; ++sid)
						ioOutput.Write(sid, write.m_Register, write.m_Data, write.m_Cycle);
				}

				ioOutput.EndFrame(inCyclesPerFrame);
				++frames;
			}

			ioOutput.Flush();

			next += std::chrono::microseconds(inCallbackMicroseconds);
			std::this_thread::sleep_until(next + std::chrono::microseconds(++callbacks % 4 == 0 ? inLateMicroseconds : 0));
		}

		return frames;
	}


	// Feeds until the output reports a failure
	HardSID4U::Event FeedUntilEvent(HardSID4U& ioOutput)
	{
		HardSID4U::Event event = HardSID4U::Event::None;

		for (int i = 0; i < 100 && event == HardSID4U::Event::None; ++i)
		{
			Feed(ioOutput, 0.05);
			event = ioOutput.Update();
		}

		return event;
	}


	bool PlaysOnlyOn(const std::vector<HardSID4USim::Write>& inWrites, unsigned int inSocket)
	{
		return !inWrites.empty() && std::all_of(inWrites.begin(), inWrites.end(),
			[&](const HardSID4USim::Write& inWrite) { return inWrite.m_Socket == inSocket; });
	}


	void TestPace(HardSID4U& ioOutput)
	{
		// 128, 256, 1024, 2048, 4096 and 8192 samples at 44100 Hz
		for (const int callback_microseconds : { 2900, 5800, 23000, 46400, 93000, 186000 })
		{
			const double seconds = 3.0;

			Feed(ioOutput, 0.2, callback_microseconds);
			HardSID4USim::WatchPlayback(true);

			const int frames = Feed(ioOutput, seconds, callback_microseconds);
			const HardSID4USim::Counters counters = HardSID4USim::GetCounters();
			const unsigned int underruns = counters.m_Underruns;
			const double expected_frames = seconds * C64_CLOCK_RATE / CYCLES_PER_FRAME;

			HardSID4USim::WatchPlayback(false);

			std::printf("      callback every %d us: %d frames, %.0f expected, %u underruns\n", callback_microseconds, frames, expected_frames, underruns);

			// One callback more or less may fall into the measured time
			const double frames_per_callback = callback_microseconds / 1000000.0 * C64_CLOCK_RATE / CYCLES_PER_FRAME;

			Check(std::fabs(frames - expected_frames) <= 4.0 + frames_per_callback, "the device sets the pace");
			Check(counters.m_SecondsLost < 0.0001 * seconds, "padding and crowded writes do not slow the device down");

			// One is forgiven, a busy computer may hold up the test itself
			Check(underruns <= 1, "the device does not run dry");
		}
	}


	// With a large audio buffer a callback may come late without a gap in the playback
	void TestLateCallbacks(HardSID4U& ioOutput)
	{
		struct Case
		{
			const char* m_Description;
			bool m_PAL;
			int m_CallbackMicroseconds;
		};

		// 2048 and 4096 samples at 44100 Hz, the lengths that leave the least room after rounding up to whole frames
		for (const Case& late_case : { Case{ "NTSC", false, 46440 }, Case{ "PAL", true, 92880 } })
		{
			const int late_microseconds = 10000;
			const int cycles_per_frame = late_case.m_PAL ? CYCLES_PER_FRAME : CYCLES_PER_FRAME_NTSC;

			ioOutput.SetPAL(late_case.m_PAL);
			Feed(ioOutput, 0.2, late_case.m_CallbackMicroseconds, 1, cycles_per_frame, late_microseconds);
			HardSID4USim::WatchPlayback(true);
			Feed(ioOutput, 4.0, late_case.m_CallbackMicroseconds, 1, cycles_per_frame, late_microseconds);

			const unsigned int underruns = HardSID4USim::GetCounters().m_Underruns;

			HardSID4USim::WatchPlayback(false);

			std::printf("      %s, callback every %d us, every 4th %d us late: %u underruns\n", late_case.m_Description,
				late_case.m_CallbackMicroseconds, late_microseconds, underruns);

			// One is forgiven, a busy computer may hold up the test itself
			Check(underruns <= 1, "a late callback leaves no gap");
		}

		ioOutput.SetPAL(true);
	}


	void TestTiming(HardSID4U& ioOutput)
	{
		HardSID4USim::TakeWrites();
		Feed(ioOutput, 1.0);

		const std::vector<HardSID4USim::Write> writes = HardSID4USim::TakeWrites();

		// Start at the first complete frame
		size_t first = 0;

		while (first < writes.size() && writes[first].m_Register != FRAME[0].m_Register)
			++first;

		bool order = writes.size() > first + FRAME.size() * 10;
		bool timing = order;
		bool distance = order;

		for (size_t i = first; i < writes.size(); ++i)
		{
			const size_t index = i - first;
			const FrameWrite& expected = FRAME[index % FRAME.size()];
			const int64_t frame_start = static_cast<int64_t>(index / FRAME.size()) * DEVICE_CYCLES_PER_FRAME - FRAME[0].m_Cycle;
			const int64_t error = static_cast<int64_t>(writes[i].m_Cycle - writes[first].m_Cycle) - (frame_start + expected.m_Cycle);

			order = order && writes[i].m_Register == expected.m_Register && writes[i].m_Data == expected.m_Data;

			// Crowded writes move by a few cycles, this must not add up
			timing = timing && std::abs(static_cast<int>(error)) <= 16;
			distance = distance && (i == first || writes[i].m_Cycle - writes[i - 1].m_Cycle >= 6);
		}

		Check(order, "all writes arrive in order");
		Check(timing, "writes land on their cycle, frames last as long as on a C64");
		Check(distance, "writes are 6 cycles apart at least");
	}


	void TestSockets(HardSID4U& ioOutput)
	{
		ioOutput.SetSIDCount(4);
		Feed(ioOutput, 0.2, 5800, 4);
		HardSID4USim::TakeWrites();
		Feed(ioOutput, 0.5, 5800, 4);

		int writes_per_socket[4] = {};

		for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
			++writes_per_socket[write.m_Socket];

		Check(*std::min_element(writes_per_socket, writes_per_socket + 4) > 50, "4 SIDs play on 4 sockets");

		ioOutput.SetSIDCount(1);
		Feed(ioOutput, 0.2);
		HardSID4USim::TakeWrites();
		Feed(ioOutput, 0.3);
		Check(PlaysOnlyOn(HardSID4USim::TakeWrites(), 0), "1 SID plays on the first socket");

		ioOutput.SelectSockets({ 2 });
		Feed(ioOutput, 0.2);
		HardSID4USim::TakeWrites();
		Feed(ioOutput, 0.3);
		Check(PlaysOnlyOn(HardSID4USim::TakeWrites(), 2), "a selected socket plays alone");
	}


	// Plays one frame of writes, and applies what arrives to the registers of the sockets
	void PlayWrites(HardSID4U& ioOutput, const std::vector<HardSID4USim::Write>& inWrites, unsigned int (&ioRegisters)[4][0x20])
	{
		ioOutput.BeginFrame();

		for (size_t i = 0; i < inWrites.size(); ++i)
			ioOutput.Write(inWrites[i].m_Socket, static_cast<unsigned char>(inWrites[i].m_Register), static_cast<unsigned char>(inWrites[i].m_Data), 100 + static_cast<int>(i) * 10);

		ioOutput.EndFrame(CYCLES_PER_FRAME);
		std::this_thread::sleep_for(std::chrono::milliseconds(60));

		for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
			ioRegisters[write.m_Socket][write.m_Register] = write.m_Data;
	}


	void TestPitch(HardSID4U& ioOutput)
	{
		const unsigned int voice_registers[] = { 0x00, 0x07, 0x0e };

		ioOutput.SetSIDCount(2);
		ioOutput.SelectSockets({});
		HardSID4USim::TakeWrites();

		for (const bool pal : { true, false })
		{
			ioOutput.SetPAL(pal);
			ioOutput.Silence();

			unsigned int registers[4][0x20] = {};
			unsigned int tune[2][3] = {};
			const double factor = (pal ? C64_CLOCK_RATE : 1022727.0) / HardSID4USim::CLOCK_RATE;
			bool pitch = true;

			// Low byte only, high byte only, then both, in either order
			for (const unsigned int step : { 0, 1, 2, 3, 4, 5, 6, 7 })
			{
				std::vector<HardSID4USim::Write> writes;

				for (unsigned int sid = 0; sid < 2; ++sid)
				{
					for (unsigned int voice = 0; voice < 3; ++voice)
					{
						// The last step goes beyond what fits in 16 bits on NTSC
						const unsigned int value = step == 7 ? 0xffff : (step * 0x1a35 + voice * 0x0b17 + sid * 0x2c03 + 0x00ff) & 0xffff;
						const HardSID4USim::Write low = { 0, sid, voice_registers[voice], value & 0xff };
						const HardSID4USim::Write high = { 0, sid, voice_registers[voice] + 1, value >> 8 };
						const bool write_low = step % 4 != 1;
						const bool write_high = step % 4 != 0;

						if (write_high && step % 2 == 0)
							writes.push_back(high);
						if (write_low)
							writes.push_back(low);
						if (write_high && step % 2 != 0)
							writes.push_back(high);

						if (write_low)
							tune[sid][voice] = (tune[sid][voice] & 0xff00) | (value & 0xff);
						if (write_high)
							tune[sid][voice] = (tune[sid][voice] & 0xff) | (value & 0xff00);
					}
				}

				PlayWrites(ioOutput, writes, registers);

				for (unsigned int sid = 0; sid < 2; ++sid)
				{
					for (unsigned int voice = 0; voice < 3; ++voice)
					{
						const unsigned int played = registers[sid][voice_registers[voice]] | (registers[sid][voice_registers[voice] + 1] << 8);
						pitch = pitch && std::fabs(played - std::min(tune[sid][voice] * factor, 65535.0)) <= 0.51;
					}
				}
			}

			Check(pitch, pal ? "notes have the pitch of a PAL C64" : "notes have the pitch of an NTSC C64");
		}

		// The silence clears the registers of the device, so what the tune wrote before must be forgotten
		unsigned int registers[4][0x20] = {};

		ioOutput.SetPAL(true);
		ioOutput.Silence();
		PlayWrites(ioOutput, { { 0, 0, 0x00, 0x80 } }, registers);
		Check(registers[0][0x00] == 0x7e && registers[0][0x01] == 0, "a silence resets the notes");

		ioOutput.SetSIDCount(1);
	}


	void TestCloseAndReopen(HardSID4U& ioOutput)
	{
		HardSID4USim::TakeWrites();
		ioOutput.SetActive(false);

		unsigned char registers[4][0x20] = {};
		bool silent[4][0x20] = {};

		for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
		{
			registers[write.m_Socket][write.m_Register] = static_cast<unsigned char>(write.m_Data);
			silent[write.m_Socket][write.m_Register] = write.m_Data == 0;
		}

		bool all_silent = true;

		for (int socket = 0; socket < 4; ++socket)
		{
			for (int sid_register = 0; sid_register <= 0x18; ++sid_register)
				all_silent = all_silent && silent[socket][sid_register] && registers[socket][sid_register] == 0;
		}

		Check(all_silent, "closing silences every socket");
		Check(ioOutput.SetActive(true), "opens again");
	}


	// The audio callback runs on a thread of its own, closing must not let one of its frames pass the silence
	void TestCloseWhileFeeding(HardSID4U& ioOutput)
	{
		// Short frames, to have as many of them as possible around the moment of closing
		const int cycles_per_frame = 1000;
		const unsigned char control_registers[] = { 0x04, 0x0b, 0x12 };

		bool silent = true;

		for (int i = 0; i < 10; ++i)
		{
			ioOutput.SetActive(true);
			HardSID4USim::TakeWrites();

			std::atomic<bool> quit(false);

			std::thread feeder([&]()
			{
				while (!quit)
				{
					ioOutput.BeginFrame();

					for (const unsigned char control_register : control_registers)
						ioOutput.Write(0, control_register, 0x41, 0);

					ioOutput.EndFrame(cycles_per_frame);
				}
			});

			std::this_thread::sleep_for(std::chrono::microseconds(500));
			ioOutput.SetActive(false);
			quit = true;
			feeder.join();

			unsigned int registers[0x20] = {};

			for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
			{
				if (write.m_Socket == 0)
					registers[write.m_Register] = write.m_Data;
			}

			for (const unsigned char control_register : control_registers)
				silent = silent && registers[control_register] == 0;
		}

		Check(silent, "closing during playback leaves no note behind");
		Check(ioOutput.SetActive(true), "opens again after that");
	}


	void TestFailures(HardSID4U& ioOutput)
	{
		Feed(ioOutput, 0.3);
		HardSID4USim::SetAttached(false);
		Check(FeedUntilEvent(ioOutput) == HardSID4U::Event::Lost, "unplugging is reported");
		Check(!HardSID4U::IsConnected(), "an unplugged device is not detected");
		Check(!ioOutput.SetActive(true) && ioOutput.GetOpenError().empty(), "without a device it stays closed, without an error");
		HardSID4USim::SetAttached(true);
		Check(ioOutput.SetActive(true), "opens once it is plugged in again");

		Feed(ioOutput, 0.6);
		HardSID4USim::SetSwallowing(true);
		Check(FeedUntilEvent(ioOutput) == HardSID4U::Event::Stalled, "a device that swallows the stream is reported");
		Check(!ioOutput.SetActive(true) && !ioOutput.GetOpenError().empty(), "it does not open, and says why");
		HardSID4USim::SetSwallowing(false);
		Check(ioOutput.SetActive(true), "opens once it plays again");

		Feed(ioOutput, 0.3);
		HardSID4USim::SetFrozen(true);
		Check(FeedUntilEvent(ioOutput) == HardSID4U::Event::Stalled, "a device that hangs is reported");
		HardSID4USim::SetFrozen(false);
	}
}


// Opening resets every SID
static void CheckReset()
{
	bool test_bits[4][3] = {};
	unsigned int registers[4][0x19];
	bool all_reset = true;

	std::memset(registers, 0xff, sizeof(registers));

	for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
	{
		registers[write.m_Socket][write.m_Register] = write.m_Data;

		for (int voice = 0; voice < 3; ++voice)
			test_bits[write.m_Socket][voice] |= write.m_Register == voice * 7u + 4u && (write.m_Data & 0x08) != 0;
	}

	for (int socket = 0; socket < 4; ++socket)
	{
		for (const unsigned int value : registers[socket])
			all_reset = all_reset && value == 0;
		for (const bool test_bit : test_bits[socket])
			all_reset = all_reset && test_bit;
	}

	Check(all_reset, "opening resets every SID");
}


namespace
{
	// Writes that arrive while feeding with this number of SIDs. Each SID writes its own volume
	std::vector<HardSID4USim::Write> FeedSIDs(HardSID4U& ioOutput, double inSeconds, unsigned int inSIDCount)
	{
		HardSID4USim::TakeWrites();

		const Clock::time_point start = Clock::now();

		while (std::chrono::duration<double>(Clock::now() - start).count() < inSeconds)
		{
			const unsigned int frames_due = ioOutput.FramesDue(CYCLES_PER_FRAME, 0.0058);

			for (unsigned int i = 0; i < frames_due; ++i)
			{
				ioOutput.BeginFrame();

				for (unsigned int sid = 0; sid < inSIDCount; ++sid)
					ioOutput.Write(sid, 0x18, static_cast<unsigned char>(0x0f - sid), 100);

				ioOutput.EndFrame(CYCLES_PER_FRAME);
			}

			std::this_thread::sleep_for(std::chrono::microseconds(5800));
		}

		return HardSID4USim::TakeWrites();
	}


	void TestUPlayPace(HardSID4U& ioOutput)
	{
		// 256 and 4096 samples at 44100 Hz
		for (const int callback_microseconds : { 5800, 93000 })
		{
			const double seconds = 3.0;

			Feed(ioOutput, 0.3, callback_microseconds);
			HardSID4USim::WatchPlayback(true);

			const int frames = Feed(ioOutput, seconds, callback_microseconds);
			const HardSID4USim::Counters counters = HardSID4USim::GetCounters();
			const double expected_frames = seconds * C64_CLOCK_RATE / CYCLES_PER_FRAME;
			const double frames_per_callback = callback_microseconds / 1000000.0 * C64_CLOCK_RATE / CYCLES_PER_FRAME;

			HardSID4USim::WatchPlayback(false);

			std::printf("      callback every %d us: %d frames, %.0f expected, %u underruns\n", callback_microseconds, frames, expected_frames, counters.m_Underruns);

			Check(std::fabs(frames - expected_frames) <= 4.0 + frames_per_callback, "the device sets the pace");
			Check(counters.m_SecondsLost < 0.0001 * seconds, "padding and crowded writes do not slow the device down");
			Check(counters.m_Underruns <= 1, "the device does not run dry");
		}
	}


	// Closes the output and checks what is left behind
	void CheckUPlayClose(HardSID4U& ioOutput, unsigned int inSocket)
	{
		Feed(ioOutput, 0.3);
		HardSID4USim::TakeWrites();
		ioOutput.SetActive(false);

		unsigned int registers[0x20];
		std::memset(registers, 0xff, sizeof(registers));
		bool only_socket = true;

		for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
		{
			registers[write.m_Register] = write.m_Data;
			only_socket = only_socket && write.m_Socket == inSocket;
		}

		Check(only_socket && std::all_of(registers, registers + 0x19, [](unsigned int inValue) { return inValue == 0; }), "closing silences the SID");
		Check(!HardSID4USim::GetPower(), "closing switches the power off");
	}


	int TestUPlay()
	{
		HardSID4USim::SetModel(HardSID4USim::Device::UPlay);

		HardSID4U output(Model::UPlay);
		HardSID4U output_4u;

		Check(std::strcmp(output.GetName(), "HardSID UPlay") == 0 && output.GetModel() == Model::UPlay, "has its name");
		Check(HardSID4U::IsConnected(Model::UPlay), "detected before it is opened");
		Check(!HardSID4U::IsConnected(), "not detected as a 4U");
		Check(!output_4u.SetActive(true) && output_4u.GetOpenError().empty(), "a 4U output does not open it");

		Check(output.SetActive(true), "opens");
		Check(HardSID4USim::GetRelaySocket() == 0 && HardSID4USim::GetPower(), "socket 1 connected and powered");

		const std::vector<HardSID4USim::Write> reset = HardSID4USim::TakeWrites();
		Check(PlaysOnlyOn(reset, 0), "opening resets the connected SID only");

		TestUPlayPace(output);

		Check(PlaysOnlyOn(FeedSIDs(output, 0.3, 1), 0), "writes arrive on the connected socket");

		output.SetSIDCount(2);
		FeedSIDs(output, 0.2, 2);

		const std::vector<HardSID4USim::Write> first_sid = FeedSIDs(output, 0.3, 2);

		Check(output.GetSocketsInUse() == std::vector<unsigned int>{ 0 }, "one socket in use with a 2 SID tune");
		Check(PlaysOnlyOn(first_sid, 0) && std::all_of(first_sid.begin(), first_sid.end(),
			[](const HardSID4USim::Write& inWrite) { return inWrite.m_Data == 0x0f; }), "the second SID of the tune is dropped");

		// Switch while playing. Invalid entries and further ones are ignored
		HardSID4USim::TakeWrites();
		output.SelectSockets({ 3, 1, 0 });

		const std::vector<HardSID4USim::Write> switching = FeedSIDs(output, 0.8, 2);

		Check(output.GetSocketsInUse() == std::vector<unsigned int>{ 1 }, "one socket in use after selecting");
		Check(HardSID4USim::GetRelaySocket() == 1 && HardSID4USim::GetPower(), "the relay moves to socket 2");

		const auto moved = std::find_if(switching.begin(), switching.end(),
			[](const HardSID4USim::Write& inWrite) { return inWrite.m_Socket == 1; });

		Check(moved != switching.end() && std::all_of(moved, switching.end(),
			[](const HardSID4USim::Write& inWrite) { return inWrite.m_Socket == 1; }), "no writes to the old socket afterwards");
		Check(PlaysOnlyOn(FeedSIDs(output, 0.3, 2), 1), "plays on socket 2");

		// A relay switch takes 210 ms of delays
		const uint64_t before = FeedSIDs(output, 0.2, 2).back().m_Cycle;
		output.SelectSockets({ 1 });

		const std::vector<HardSID4USim::Write> same = FeedSIDs(output, 0.3, 2);
		bool steady = !same.empty();
		uint64_t previous = before;

		for (const HardSID4USim::Write& write : same)
		{
			steady = steady && write.m_Socket == 1 && write.m_Cycle - previous < 100000;
			previous = write.m_Cycle;
		}

		Check(steady && HardSID4USim::GetPower(), "selecting the same socket does not switch");

		output.SetSIDCount(1);

		// Stopped playback: no frames follow the silence
		Feed(output, 0.3);
		HardSID4USim::TakeWrites();
		output.Silence();
		std::this_thread::sleep_for(std::chrono::milliseconds(150));

		unsigned int silenced = 0;

		for (const HardSID4USim::Write& write : HardSID4USim::TakeWrites())
			silenced += write.m_Register == 0x18 && write.m_Data == 0 ? 1 : 0;

		Check(silenced > 0, "a silence arrives without further frames");

		CheckUPlayClose(output, 1);

		HardSID4USim::TakeWrites();
		Check(output.SetActive(true), "opens again");
		Check(HardSID4USim::GetRelaySocket() == 1 && HardSID4USim::GetPower(), "the selected socket is connected and powered again");
		Check(PlaysOnlyOn(FeedSIDs(output, 0.3, 1), 1), "plays after opening again");
		CheckUPlayClose(output, 1);
		Check(output.SetActive(true), "opens once more");

		Check(output.Update() == HardSID4U::Event::None, "no failure reported while the device works");
		Check(HardSID4USim::GetCounters().m_ProtocolErrors == 0, "nothing sent that the device chokes on");

		Feed(output, 0.3);
		HardSID4USim::SetAttached(false);
		Check(FeedUntilEvent(output) == HardSID4U::Event::Lost, "unplugging is reported");
		Check(!HardSID4U::IsConnected(Model::UPlay), "an unplugged device is not detected");

		std::printf("\n%d failure(s)\n", s_Failures);

		return s_Failures == 0 ? 0 : 1;
	}
}


int main(int inArgumentCount, char** inArguments)
{
	HardSID4USim::SetRecording(true);

	if (inArgumentCount > 1 && std::strcmp(inArguments[1], "uplay") == 0)
		return TestUPlay();

	HardSID4USim::SetModel(HardSID4USim::Device::HardSID4U);

	HardSID4U output;

	Check(HardSID4U::IsConnected(), "detected before it is opened");
	Check(!HardSID4U::IsConnected(Model::UPlay), "not detected as a UPlay");

	{
		HardSID4U output_uplay(Model::UPlay);
		Check(!output_uplay.SetActive(true) && output_uplay.GetOpenError().empty(), "a UPlay output does not open it");
	}

	Check(output.SetActive(true), "opens");
	CheckReset();

	TestPace(output);
	TestLateCallbacks(output);
	TestTiming(output);
	TestSockets(output);
	TestPitch(output);
	TestCloseAndReopen(output);
	TestCloseWhileFeeding(output);
	Check(output.Update() == HardSID4U::Event::None, "no failure reported while the device works");
	Check(HardSID4USim::GetCounters().m_ProtocolErrors == 0, "nothing sent that the device chokes on");
	Check(HardSID4USim::GetCounters().m_WritesBehindSID == 0, "only SID registers are written, $00 to $18");
	TestFailures(output);

	std::printf("\n%d failure(s)\n", s_Failures);

	return s_Failures == 0 ? 0 : 1;
}
