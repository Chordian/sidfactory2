/*
 * USBSID-Pico is a RPi Pico (RP2040/RP2350) based board for interfacing one
 * or two MOS SID chips and/or hardware SID emulators over (WEB)USB with your
 * computer, phone or ASID supporting player.
 *
 * USBSID_Manager.cpp
 * This file is part of USBSID-Pico-driver (https://github.com/LouDnl/USBSID-Pico-driver)
 * File author: LouD
 *
 * USBSID-Pico-driver
 * Copyright (C) 2024-2026  LouD
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include <algorithm>
#include <cstring>
#include "USBSID_Manager.h"

using namespace USBSID_NS;

#ifdef USBSID_HARDSID
static bool IsHardSID(const std::string & serial)
{
  return serial.compare(0, 8, "hardsid:") == 0;
}
#endif /* USBSID_HARDSID */

std::vector<USBSID_DeviceInfo> USBSID_Manager::Enumerate(void)
{
  return USBSID_EnumerateDevices();
}

bool USBSID_Manager::OpenAll(
  const std::vector<std::string> & serials,
  bool start_threaded, bool with_cycles
)
{
  /* Make sure there are not previously opened boards */
  CloseAll();

  std::vector<USBSID_DeviceInfo> found;
  if (serials.empty()) {
    found = Enumerate();
    if (found.empty()) return false;
  }
  const size_t want = serials.empty() ? found.size() : serials.size();

  for (size_t i = 0; i < want; i++) {
#ifdef USBSID_HARDSID
    if (!serials.empty() && IsHardSID(serials[i])) continue;
#endif /* USBSID_HARDSID */
    std::unique_ptr<USBSID_Class> dev(new USBSID_Class());  /* C++11, VICE minimum */
    // auto dev = std::make_unique<USBSID_Class>(); /* C++14 */
    if (!serials.empty()) {
      dev->USBSID_SetTargetSerial(serials[i]);
    } else if (!found[i].serial.empty()) {
      dev->USBSID_SetTargetSerial(found[i].serial);
    } else {
      dev->USBSID_SetTargetIndex((int)i);
    }

    if (dev->USBSID_Init(start_threaded, with_cycles) < 0) {
      /* Couldn't open this particular board (permissions, unplugged between
       * Enumerate() and this call, ... or whatever other reason)
       * Skip it and keep going with the rest */
      continue;
    }

    BoardInfo info;
    info.serial = dev->USBSID_GetSerial();
    info.index = (int)boards_.size();
    info.numsids = dev->USBSID_GetNumSIDs();
    info.fmoplsid = dev->USBSID_GetFMOplSID();
    info.pcbversion = dev->USBSID_GetPCBVersion();
    (void)dev->USBSID_GetFirmwareVersionInt();  /* one-time read at open, cached in the device, avoids a read during playback */

    uint8_t cfg[SOCKET_BUFFER_SIZE];
    info.socketconfig_valid = (dev->USBSID_GetSocketConfig(cfg) != nullptr);
    if (info.socketconfig_valid) {
      memcpy(info.socketconfig, cfg, SOCKET_BUFFER_SIZE);
    }

    boards_.push_back(info);
    devices_.push_back(std::move(dev));
  }

#ifdef USBSID_HARDSID
  int count[2] = {0, 0};
  for (const std::string & serial : serials) {
    if (IsHardSID(serial)) OpenHardSID(serial, count);
  }
  if (devices_.empty() && !hardsids_.empty()) {
    BuildLogicalMap();
    return true;
  }
#endif /* USBSID_HARDSID */

  BuildLogicalMap();
  return !devices_.empty();
}

#ifdef USBSID_HARDSID
/* Entry: hardsid:4u[:<socket>[,<socket>...]] or hardsid:uplay[:<socket>]
 * count holds the entries seen per model, the n-th one opens the n-th device */
void USBSID_Manager::OpenHardSID(const std::string & serial, int (&count)[2])
{
  using namespace HardSID_NS;
  const bool uplay = serial.compare(8, 5, "uplay") == 0;
  const size_t name = uplay ? 13 : 10;
  const int sockets = uplay ? 2 : (int)HS_CHIPS;
  std::vector<int> chosen;
  bool valid = uplay || serial.compare(8, 2, "4u") == 0;
  if (valid && serial.size() == name) {
    for (int i = 0; i < (uplay ? 1 : sockets); i++) chosen.push_back(i);
  } else {
    valid = valid && serial[name] == ':' && (serial.size() - name) % 2 == 0;
    for (size_t i = name + 1; valid && i < serial.size(); i += 2) {
      const int socket = serial[i] - '1';
      valid = socket >= 0 && socket < sockets
        && (i + 1 == serial.size() || serial[i + 1] == ',')
        && std::find(chosen.begin(), chosen.end(), socket) == chosen.end();
      chosen.push_back(socket);
    }
    valid = valid && !chosen.empty() && (!uplay || chosen.size() == 1);
  }
  if (!valid) {
    USBERR(stderr, "[HARDSID] Unknown device '%s'\n", serial.c_str());
    return;
  }

  HardSID_Class::Settings settings;
  settings.model = uplay ? HS_UPLAY : HS_4U;
  settings.socket = uplay ? chosen[0] : 0;
  if (hardsid_buffer_ms_ > 0) settings.cushion_ms = hardsid_buffer_ms_;
  HardSIDBoard board;
  if (uplay) board.chips.push_back(0);
  else board.chips = chosen;
  board.dev.reset(new HardSID_Class());
  if (!board.dev->Open(count[settings.model]++, settings)) {
    USBERR(stderr, "[HARDSID] %s: %s\n", serial.c_str(), board.dev->Error().c_str());
    return;
  }
  BoardInfo info;
  info.serial = serial;
  info.index = (int)boards_.size();
  info.numsids = (int)board.chips.size();
  boards_.push_back(info);
  hardsids_.push_back(std::move(board));
}

double USBSID_Manager::HardSIDLead(void)
{
  return devices_.empty() && hardsids_.size() == 1 ? hardsids_[0].dev->Lead() : 0;
}

USBSID_Manager::HardSIDBoard * USBSID_Manager::HardSIDOf(int logical_sid)
{
  const size_t board = (size_t)logical_map_[logical_sid].board_index;
  return board >= devices_.size() ? &hardsids_[board - devices_.size()] : nullptr;
}

/* USBSID-Pico spends one cycle more than the value it gets, a HardSID does not */
void USBSID_Manager::WriteHardSID(HardSIDBoard & board, uint8_t reg, uint8_t val, uint16_t cycles)
{
  const size_t slot = reg >> 5;
  const int chip = slot < board.chips.size() ? board.chips[slot] : -1;
  board.dev->Write(chip, reg & 0x1F, val, (uint32_t)cycles + 1);
}

uint8_t USBSID_Manager::ReadHardSID(HardSIDBoard & board, uint8_t reg)
{
  const size_t slot = reg >> 5;
  return slot < board.chips.size() ? board.dev->Read(board.chips[slot], reg & 0x1F) : 0;
}
#endif /* USBSID_HARDSID */

/* BuildLogicalMap() numbers SIDs of a board by the SID id from its firmware
 * (READ_SOCKETCFG bytes 8 and 9, one nibble per socket SID)
 * This id is also the register block that firmware routes to it (id * 0x20)
 * Default presets keep ids in socket order, flipped and mixed presets do not */
void USBSID_Manager::BuildLogicalMap(void)
{
  logical_map_.clear();

  for (size_t b = 0; b < boards_.size(); b++) {
    BoardInfo &board = boards_[b];

    if (!board.socketconfig_valid) {
      /* No usable socket config reply for this board
       * Fall back to its flat SID count with an unknown type */
      for (int n = 0; n < board.numsids; n++) {
        logical_map_.push_back({(int)b, n, 0, 0});
      }
      continue;
    }

    auto &dev = devices_[b];
    const uint8_t *cfg = board.socketconfig;
    const bool mirrored = (cfg[10] & 0x1) != 0;

    /* Every configured SID in socket order, with its firmware id */
    struct Found { int id; int type; int socket; };
    std::vector<Found> found;
    for (int socket = 1; socket <= 2; socket++) {
      if (mirrored && !found.empty()) break;   /* Socket two repeats socket one */
      int n = dev->USBSID_GetSocketNumSIDS(socket, board.socketconfig);
      if (n <= 0) continue;
      const uint8_t ids = cfg[(socket == 1) ? 8 : 9];
      found.push_back({ids & 0xF, dev->USBSID_GetSocketSIDType1(socket, board.socketconfig), socket});
      if (n == 2) {
        found.push_back({(ids >> 4) & 0xF,
                         dev->USBSID_GetSocketSIDType2(socket, board.socketconfig), socket});
      }
    }

    /* Ids are 0..3 and used once each
     * Anything else (firmware that does not fill bytes 8/9 sends all zeroes)
     * falls back to socket order, the same order such firmware routes by
     * Firmware ignores ids of a mirrored board, SIDs of socket one are 0 and 1 */
    bool ids_valid = !mirrored;
    uint8_t seen = 0;
    for (const Found &f : found) {
      if (f.id > 3 || (seen & (1u << f.id)) != 0) { ids_valid = false; break; }
      seen |= (uint8_t)(1u << f.id);
    }
    if (!ids_valid) {
      for (size_t n = 0; n < found.size(); n++) {
        logical_map_.push_back({(int)b, (int)n, found[n].type, found[n].socket});
      }
      continue;
    }

    /* In id order */
    std::stable_sort(found.begin(), found.end(),
                     [](const Found &x, const Found &y) { return x.id < y.id; });
    for (const Found &f : found) {
      logical_map_.push_back({(int)b, f.id, f.type, f.socket});
    }
  }
}

int USBSID_Manager::FirmwareVersionInt(int board) const
{
  if (board < 0 || board >= (int)devices_.size() || !devices_[board]) return -1;
  return devices_[board]->USBSID_GetFirmwareVersionInt();
}

int USBSID_Manager::GetStereo(int board)
{
  if (board < 0 || board >= (int)devices_.size() || !devices_[board]) return -1;
  return devices_[board]->USBSID_GetStereo();
}

void USBSID_Manager::SetStereoAll(int state)
{
  for (auto &dev : devices_) dev->USBSID_SetStereo(state);
}

bool USBSID_Manager::RefreshBoardInfo(int board)
{
  if (board < 0 || board >= (int)devices_.size() || !devices_[board]) return false;
  USBSID_NS::USBSID_Class *dev = devices_[board].get();

  uint8_t cfg[SOCKET_BUFFER_SIZE];
  if (dev->USBSID_RefreshSocketConfig(cfg) < 0) return false;  /* also re-reads the numsids and fmoplsid caches */

  BoardInfo &info = boards_[board];
  info.numsids = dev->USBSID_GetNumSIDs();
  info.fmoplsid = dev->USBSID_GetFMOplSID();
  info.pcbversion = dev->USBSID_GetPCBVersion();
  memcpy(info.socketconfig, cfg, SOCKET_BUFFER_SIZE);
  info.socketconfig_valid = true;

  BuildLogicalMap();
  return true;
}

void USBSID_Manager::CloseAll(void)
{
  devices_.clear();  /* ~USBSID_Class() closes each board's connection */
#ifdef USBSID_HARDSID
  hardsids_.clear();
#endif /* USBSID_HARDSID */
  boards_.clear();
  logical_map_.clear();
}

void USBSID_Manager::StartAll(void)
{
  for (auto &dev : devices_) {
    dev->USBSID_Reset();
  }
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) hs.dev->Reset();
#endif /* USBSID_HARDSID */
}


/* WRAPPERS */

void USBSID_Manager::WriteRing(int logical_sid, uint8_t reg, uint8_t val)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return;
#ifdef USBSID_HARDSID
  if (HardSIDBoard * hs = HardSIDOf(logical_sid)) return WriteHardSID(*hs, reg, val, 0);
#endif /* USBSID_HARDSID */
  devices_[logical_map_[logical_sid].board_index]->USBSID_WriteRing(reg, val);
}

void USBSID_Manager::WriteRingCycled(int logical_sid, uint8_t reg, uint8_t val, uint16_t cycles)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return;
#ifdef USBSID_HARDSID
  if (HardSIDBoard * hs = HardSIDOf(logical_sid)) return WriteHardSID(*hs, reg, val, cycles);
#endif /* USBSID_HARDSID */
  devices_[logical_map_[logical_sid].board_index]->USBSID_WriteRingCycled(reg, val, cycles);
}

unsigned char USBSID_Manager::Read(int logical_sid, uint8_t reg)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return 0;
#ifdef USBSID_HARDSID
  if (HardSIDBoard * hs = HardSIDOf(logical_sid)) return ReadHardSID(*hs, reg);
#endif /* USBSID_HARDSID */
  return devices_[logical_map_[logical_sid].board_index]->USBSID_Read(reg);
}

int USBSID_Manager::ReadMulti(int logical_sid, const uint8_t *regs, uint8_t *out, int n)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return -1;
#ifdef USBSID_HARDSID
  if (HardSIDBoard * hs = HardSIDOf(logical_sid)) {
    if (n < 1 || n > 63) return -1;
    for (int i = 0; i < n; i++) out[i] = ReadHardSID(*hs, regs[i]);
    return n;
  }
#endif /* USBSID_HARDSID */
  return devices_[logical_map_[logical_sid].board_index]->USBSID_ReadMulti(regs, out, n);
}

#ifdef USBSID_SID_STREAM
int USBSID_Manager::StreamStartAll(int rate_hz)
{
  int started = 0;
  for (auto & dev : devices_) {
    if (dev->USBSID_StreamStart(rate_hz, 0) == 0) started++;
  }
  return started;
}

void USBSID_Manager::StreamStopAll(void)
{
  for (auto & dev : devices_) dev->USBSID_StreamStop();
}

int USBSID_Manager::ReadCached(int logical_sid, uint8_t reg)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return -1;
#ifdef USBSID_HARDSID
  if (HardSIDOf(logical_sid)) return -1;
#endif /* USBSID_HARDSID */
  return devices_[logical_map_[logical_sid].board_index]->USBSID_ReadCached(reg);
}
#endif /* USBSID_SID_STREAM */

void USBSID_Manager::WriteRingCycledN(int logical_sid, const uint8_t *items, int count)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return;
#ifdef USBSID_HARDSID
  if (HardSIDBoard * hs = HardSIDOf(logical_sid)) {
    for (const uint8_t * p = items; count > 0; count--, p += 4) {
      WriteHardSID(*hs, p[0], p[1], (uint16_t)(p[2] << 8 | p[3]));
    }
    return;
  }
#endif /* USBSID_HARDSID */
  devices_[logical_map_[logical_sid].board_index]->USBSID_WriteRingCycledN(items, count);
}

int USBSID_Manager::RingFreeBytes(int logical_sid)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return 0;
#ifdef USBSID_HARDSID
  if (HardSIDBoard * hs = HardSIDOf(logical_sid)) return hs->dev->HasRoom() ? 4096 : 0;
#endif /* USBSID_HARDSID */
  return devices_[logical_map_[logical_sid].board_index]->USBSID_RingFree();
}

void USBSID_Manager::FlushBoard(int logical_sid)
{
  if (logical_sid < 0 || (size_t)logical_sid >= logical_map_.size()) return;
#ifdef USBSID_HARDSID
  if (HardSIDOf(logical_sid)) return;
#endif /* USBSID_HARDSID */
  devices_[logical_map_[logical_sid].board_index]->USBSID_SetFlush();
}

bool USBSID_Manager::BoardLost(int board_index)
{
#ifdef USBSID_HARDSID
  if (board_index >= (int)devices_.size() && board_index < (int)boards_.size()) {
    return !hardsids_[board_index - devices_.size()].dev->IsOpen();
  }
#endif /* USBSID_HARDSID */
  if (board_index < 0 || (size_t)board_index >= devices_.size()) return false;
  return devices_[board_index]->USBSID_IsDeviceLost();
}

bool USBSID_Manager::AnyBoardLost(void)
{
  for (auto &dev : devices_) {
    if (dev->USBSID_IsDeviceLost()) return true;
  }
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) {
    if (!hs.dev->IsOpen()) return true;
  }
#endif /* USBSID_HARDSID */
  return false;
}

void USBSID_Manager::FlushAll(void)
{
  for (auto &dev : devices_) dev->USBSID_SetFlush();
}

void USBSID_Manager::ResetAllRegistersAll(void)
{
  for (auto &dev : devices_) dev->USBSID_ResetAllRegisters();
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) hs.dev->Reset();
#endif /* USBSID_HARDSID */
}

void USBSID_Manager::UnMuteAll(void)
{
  for (auto &dev : devices_) dev->USBSID_UnMute();
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) hs.dev->SetMuted(false);
#endif /* USBSID_HARDSID */
}

void USBSID_Manager::MuteAll(void)
{
  for (auto &dev : devices_) dev->USBSID_Mute();
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) hs.dev->SetMuted(true);
#endif /* USBSID_HARDSID */
}

void USBSID_Manager::SetMutedAll(bool muted)
{
  for (auto &dev : devices_) dev->USBSID_SetMuted(muted);
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) hs.dev->SetMuted(muted);
#endif /* USBSID_HARDSID */
}

void USBSID_Manager::SetClockRateAll(long clockrate_cycles, bool suspend_sids)
{
  SetClockRateAll(clockrate_cycles, suspend_sids, false);
}

void USBSID_Manager::SetClockRateAll(long clockrate_cycles, bool suspend_sids, bool force)
{
  for (auto &dev : devices_) dev->USBSID_SetClockRate(clockrate_cycles, suspend_sids, force);
#ifdef USBSID_HARDSID
  for (auto &hs : hardsids_) hs.dev->SetClock((uint32_t)clockrate_cycles);
#endif /* USBSID_HARDSID */
}

void USBSID_Manager::SetBufferSizeAll(int size)
{
  for (auto &dev : devices_) dev->USBSID_SetBufferSize(size);
}

void USBSID_Manager::ResetRingBufferAll(void)
{
  for (auto &dev : devices_) dev->USBSID_ResetRingBuffer();
}

void USBSID_Manager::RestartRingBufferAll(void)
{
  for (auto &dev : devices_) dev->USBSID_RestartRingBuffer();
}
