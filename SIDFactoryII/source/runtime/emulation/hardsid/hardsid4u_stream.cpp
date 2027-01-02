#include "hardsid4u_stream.h"

#include <algorithm>
#include <utility>

namespace Emulation
{
	namespace HardSID4UStream
	{
		namespace
		{
			// A word on the wire is a data byte followed by a command byte. Commands below $80 write
			// a register: socket in bit 5 and 6, register in bit 0 to 4
			const uint8_t COMMAND_DELAY_LOW = 0xee;
			const uint8_t COMMAND_DELAY_HIGH = 0xef;


			// Zeroes the registers, with all test bits set for a moment. Then waits until the envelopes are down.
			// Keep to the SID registers, an ARMSID or FPGASID takes its settings in the ones behind them
			void AddSocketReset(Builder& ioBuilder, unsigned int inSocket)
			{
				static const uint8_t silence_registers[] =
				{
					0x01, 0x00, 0x08, 0x07, 0x0f, 0x0e, 0x04, 0x05, 0x06, 0x0b, 0x0c, 0x0d, 0x12, 0x13, 0x14
				};
				static const uint8_t reset_registers[] =
				{
					0x02, 0x03, 0x04, 0x05, 0x06, 0x09, 0x0a, 0x0b, 0x0c, 0x0d,
					0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17
				};

				auto write = [&](uint8_t inRegister, uint8_t inData)
				{
					ioBuilder.Delay(8);
					ioBuilder.Write(inSocket, inRegister, inData);
				};

				for (const uint8_t sid_register : silence_registers)
					write(sid_register, 0x00);

				for (const uint8_t sid_register : reset_registers)
				{
					write(sid_register, 0xff);
					write(sid_register, 0x08);
				}

				ioBuilder.Delay(50);

				for (const uint8_t sid_register : reset_registers)
					write(sid_register, 0x00);

				ioBuilder.Delay(40000);
			}
		}


		void Builder::Word(uint8_t inData, uint8_t inCommand)
		{
			m_Data.push_back(inData);
			m_Data.push_back(inCommand);
		}


		void Builder::Delay(unsigned int inCycles)
		{
			while (inCycles > 0)
			{
				const unsigned int cycles = std::min(inCycles, 0xffffu);

				if (cycles >= 0x100)
					Word(static_cast<uint8_t>(cycles >> 8), COMMAND_DELAY_HIGH);
				if ((cycles & 0xff) != 0)
					Word(static_cast<uint8_t>(cycles & 0xff), COMMAND_DELAY_LOW);

				inCycles -= cycles;
			}
		}


		void Builder::Write(unsigned int inSocket, unsigned char inRegister, unsigned char inData)
		{
			Word(inData, static_cast<uint8_t>(((inSocket & 3) << 5) | (inRegister & 0x1f)));
		}


		std::vector<Block> Builder::Finish()
		{
			auto get_delay = [&](size_t inOffset) -> unsigned int
			{
				if (m_Data[inOffset + 1] == COMMAND_DELAY_HIGH)
					return m_Data[inOffset] << 8;

				return m_Data[inOffset + 1] == COMMAND_DELAY_LOW ? m_Data[inOffset] : 0;
			};

			// Every delay takes the device about 1.3 cycles to handle, padding too. A long delay makes up for the words before it, a
			// short one does not, and the stream plays too slow. So the padding goes before the longest delay
			size_t padding_offset = m_Data.size();
			unsigned int longest_delay = 0;

			for (size_t offset = 0; offset < m_Data.size(); offset += 2)
			{
				if (get_delay(offset) > longest_delay)
				{
					longest_delay = get_delay(offset);
					padding_offset = offset;
				}
			}

			// Pad with delays of zero cycles. Never pad with $ffff, which looks like a filler but is an
			// escape prefix: the device stops playing after a while, until it is switched off and on
			std::vector<uint8_t> padding;

			while ((m_Data.size() + padding.size()) % BLOCK_SIZE != 0)
			{
				padding.push_back(0x00);
				padding.push_back(COMMAND_DELAY_LOW);
			}

			m_Data.insert(m_Data.begin() + padding_offset, padding.begin(), padding.end());

			std::vector<Block> blocks;

			for (size_t offset = 0; offset < m_Data.size(); offset += 2)
			{
				if (offset % BLOCK_SIZE == 0)
				{
					blocks.emplace_back();
					blocks.back().m_Data.assign(m_Data.begin() + offset, m_Data.begin() + offset + BLOCK_SIZE);
				}

				blocks.back().m_Cycles += get_delay(offset);
			}

			m_Data.clear();

			return blocks;
		}


		void AddReset(Builder& ioBuilder)
		{
			for (unsigned int socket = 0; socket < SOCKET_COUNT; ++socket)
				AddSocketReset(ioBuilder, socket);
		}


		std::vector<uint8_t> MakeStartBlock()
		{
			// Escape prefix, followed by mode 1. The rest of the block has to be zero
			std::vector<uint8_t> block(BLOCK_SIZE, 0x00);

			block[0] = 0xff;
			block[1] = 0xff;
			block[2] = 0x01;

			return block;
		}
	}
}
