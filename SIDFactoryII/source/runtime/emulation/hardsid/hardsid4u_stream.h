#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Command stream of the HardSID 4U.
//
// Protocol and reset sequence from https://github.com/pjthulin/hardsid4u,
// Copyright (c) 2026 Jonas Thulin, MIT license, see LICENSE-hardsid4u.

namespace Emulation
{
	namespace HardSID4UStream
	{
		// Transfers are a multiple of this size
		const size_t BLOCK_SIZE = 512;

		const unsigned int SOCKET_COUNT = 4;

		// Cycles per second of the delays and the SIDs, measured on a device
		const unsigned int DEVICE_CLOCK_RATE = 1000000;

		struct Block
		{
			std::vector<uint8_t> m_Data;	// Always BLOCK_SIZE bytes
			unsigned int m_Cycles = 0;		// Time the device takes to play the block
		};

		// Collects register writes and delays, and cuts them in blocks
		class Builder
		{
		public:
			void Delay(unsigned int inCycles);
			void Write(unsigned int inSocket, unsigned char inRegister, unsigned char inData);

			// Pads the stream to complete blocks and returns them. The builder is empty afterwards
			std::vector<Block> Finish();

		private:
			void Word(uint8_t inData, uint8_t inCommand);

			std::vector<uint8_t> m_Data;
		};

		// Resets the SIDs in all sockets
		void AddReset(Builder& ioBuilder);

		// Selects the mode in which the device plays register writes. Do not send it to a device
		// that is in this mode already
		std::vector<uint8_t> MakeStartBlock();
	}
}
