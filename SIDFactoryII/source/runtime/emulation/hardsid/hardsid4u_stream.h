#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Command stream of the HardSID 4U and the HardSID UPlay.
//
// Protocol and reset sequence from https://github.com/pjthulin/hardsid4u,
// Copyright (c) 2026 Jonas Thulin, MIT license, see LICENSE-hardsid4u.
//
// Relay and power sequence of the UPlay from USBSID-Pico-driver.

namespace Emulation
{
	namespace HardSID4UStream
	{
		// Transfers are a multiple of this size
		const size_t BLOCK_SIZE = 512;

		// The most sockets of any model, for the size of arrays
		const unsigned int SOCKET_COUNT = 4;

		// The UPlay has two sockets, a relay connects one of them at a time
		enum class Model
		{
			HardSID4U,
			UPlay
		};

		// Sockets to choose from
		unsigned int GetSocketCount(Model inModel);

		// Chips that can be addressed at once
		unsigned int GetChipCount(Model inModel);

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
			explicit Builder(Model inModel = Model::HardSID4U);

			Model GetModel() const { return m_Model; }

			void Delay(unsigned int inCycles);
			// A UPlay ignores inSocket, its relay selects the SID
			void Write(unsigned int inSocket, unsigned char inRegister, unsigned char inData);

			// Any word, for the power and relay commands of the UPlay
			void Control(unsigned char inData, unsigned char inCommand);

			// Pads the stream to complete blocks and returns them. The builder is empty afterwards
			std::vector<Block> Finish();

		private:
			void Word(uint8_t inData, uint8_t inCommand);

			Model m_Model;
			std::vector<uint8_t> m_Data;
		};

		// Resets the SIDs that can be addressed: all sockets of a 4U, the connected one of a UPlay
		void AddReset(Builder& ioBuilder);

		// UPlay only: power off, connect a socket with the relay, power on. Nothing on a 4U
		void AddSelectSocket(Builder& ioBuilder, unsigned int inSocket);

		// UPlay only: power off the SID. Nothing on a 4U
		void AddPowerDown(Builder& ioBuilder);

		// A block of delays of zero cycles. A UPlay may hold the last block back until another one arrives
		Block MakeEmptyBlock();

		// Selects the mode in which the device plays register writes. Do not send it to a device
		// that is in this mode already
		std::vector<uint8_t> MakeStartBlock();
	}
}
