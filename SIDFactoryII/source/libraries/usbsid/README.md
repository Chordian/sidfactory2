# USBSID-Pico-driver
This repo contains the driver code for USBSID-Pico in C, Java and JAvascript.

For more information about [USBSID-Pico](https://github.com/LouDnl/USBSID-Pico) visit the main [repo](https://github.com/LouDnl/USBSID-Pico).  

# Cycle timing
Cycled write carries delay value. Board spends **delay + 1** PHI2 cycles on it, write cycle included.

| Host path | Value to send |
|---|---|
| USB (CDC or WebUSB), any driver or own protocol code | spacing since previous write **minus 1**, 0 stays 0 |
| Network SID Device (NSD) | spacing unchanged, firmware subtracts: **do not** subtract in host |

Drivers (C/C++, Java, Javascript) send values as given: subtract in emulator or player code.
```c
delay = (spacing > 0) ? (spacing - 1) : 0;
```
Without it every write plays 1 cycle late. With matching board clock and continuous writes lag keeps growing, digi tunes can click or skip.

# C/C++ API
Full API documentation: [docs/CPP_API.md](https://github.com/LouDnl/USBSID-Pico-driver/blob/master/docs/CPP_API.md).  
Usage information is available in [USBSID.h](src/USBSID.h).  
For native C applications refer to [USBSIDInterface.h](src/USBSIDInterface.h) which is a wrapper around the C++ functions.  
For using multiple boards at once refer to [USBSID_Manager.h](src/USBSID_Manager.h), which opens every attached board and addresses all their SIDs as one continuous range of SID numbers. Each board's SIDs follow that board's own configuration (its SID numbering, flipped/mixed socket presets included). Remapping them is up to the player/emulator settings or command line.  
For native C applications refer to [USBSIDManagerInterface.h](src/USBSIDManagerInterface.h) which is a wrapper around the multiboard C++ functions.  
Optional HardSID 4U and UPlay support, off by default, see [docs/HARDSID.md](https://github.com/LouDnl/USBSID-Pico-driver/blob/master/docs/HARDSID.md).  

## Vice
[libusbsiddrv-vice](libusbsiddrv-vice) holds `Makefile.am` for the driver in Vice (`vice/src/lib/libusbsiddrv`), its sources are in [src](src). Run `test/ci/sync_vice.sh` to copy `src/*.cpp`, `src/*.h`, `README.md`, `LICENSE` and `LICENSE-hardsid4u` into it, or use the `USBSID-Pico-driver-vice-<version>` archive of a release. See [NOTICE.md](libusbsiddrv-vice/NOTICE.md).  

# Java API
Full API documentation: [docs/JAVA_API.md](https://github.com/LouDnl/USBSID-Pico-driver/blob/master/docs/JAVA_API.md).  
See the interface file for available functions [IUSBSID.java](java/usbsid-usb-driver-library-java/src/main/java/usbsid/IUSBSID.java).  

## Board selection
Driver 1.3.0 adds four static methods in [USBSIDDevice.java](java/usbsid-usb-driver-library-java/src/main/java/usbsid/USBSIDDevice.java). Without target, `new USBSID()` + `USBSID_init()` opens first board found.  

| Method | Description |
|---|---|
| `List<DeviceInfo> enumerate_USBSID()` | List attached boards in bus and port path order: `serial`, `product`, `bus`, `portPath` (`portPathString()`), `index`. Opens each board briefly, claims none |
| `void settargetserial_USBSID(String serial)` | Select board by serial number, case insensitive. Empty or null: no serial target. Wins over index target |
| `void settargetindex_USBSID(int index)` | Select board by `index`, negative: no index target. libusb drivers only: usbx without serial target fails to open |
| `String getserial_USBSID()` | Return serial number of open board, empty when closed or unreadable |

Target applies to every following open until changed. Open fails when no board matches. Windows with non-default driver (default: UsbDk): call `setdriver_USBSID()` before `enumerate_USBSID()`.  

# Javascript
`javascript/` holds three standalone files. None of them imports the another, pick the one that fits.  

| File | Use it for | Link |
|---|---|---|
| `usbsid-driver.js` | Config and control of a board (read and write config, clock, SID setup, reset, save), plus plain register writes. One write per call: not suited to streaming a whole tune | WebUSB |
| `usbsid-webusb.js` | Cycle exact playback. Batches up to 15 cycled writes per packet with several transfers in flight, and controls the onboard player (`playerStart`, `uploadSIDFile`, ...) | WebUSB (Chromium) |
| `usbsid-webserial.js` | The same cycle exact playback over Web Serial, for browsers without WebUSB (Firefox) | Web Serial (CDC) |

`usbsid-driver.js` is a copy of `examples/config-tool-web/usbsid-driver.js` in the main [repo](https://github.com/LouDnl/USBSID-Pico/tree/master/examples/config-tool-web). The two transports are copies of `web/usbsid-webusb.js` and `web/usbsid-webserial.js` in [USBSID-Player](https://github.com/LouDnl/USBSID-Player). None of them contains emulator code. The player's emulator is its WebAssembly build.  
Command encoding is duplicated between the driver and the transports, there is no shared code.  

`usbsid-driver.js` loads with a script tag or as a module and registers `USBSIDDevice` (class) and `usbsidDevice` (instance) on `globalThis`.  
```html
<script src="usbsid-driver.js"></script>
<button id="connect">Connect</button>
<script>
  document.getElementById('connect').onclick = async () => {
    await usbsidDevice.connect();            // browser asks to select a board
    await usbsidDevice.writeReg(0x18, 0x0F); // SID register address, value
    await usbsidDevice.close();
  };
</script>
```
Other calls: `writeArray()`, `muteAll()`, `unmuteAll()`, `resetSID()`, `readConfig()`, `setConfigItem()`, `saveConfig()`. See the source for the full set.  

The transports are ES modules: `USBSIDWebUSBTransport` and `USBSIDWebSerialTransport`. Both expose `connect()`, `writeCycled(reg, val, cycles)`, `flush()`, `mute()`, `unmute()`, `resetSID()` and `setClock()`. `cycles` is the delay since the previous write, see Cycle timing above.  
```js
import { USBSIDWebUSBTransport } from './usbsid-webusb.js';

const t = new USBSIDWebUSBTransport();
await t.connect();            // from a user gesture
t.writeCycled(0x18, 0x0F, 0); // reg, value, cycles
t.flush();
```

The two older jsSID examples are deprecated and live in [javascript/deprecated](https://github.com/LouDnl/USBSID-Pico-driver/tree/master/javascript/deprecated).  
```shell
# to run them clone this repository and run `web.py` in the example directory.
git clone https://github.com/LouDnl/USBSID-Pico-driver

# change directory
cd USBSID-Pico-driver/javascript/deprecated/webusb-jsSID
# or
cd USBSID-Pico-driver/javascript/deprecated/webusb-jsSID-worker_driver

# run the example
python3 web.py

# open a webbrowser and go to http://localhost:8000
# click connect and select your board
# click the two dots .. to load the sample SID file
# auto play commences
```

# Usage
This driver code (or an adapted/ rewritten variant of it) is used in:
- [Vice](https://github.com/VICE-Team/svn-mirror/tree/main/vice/src/lib/libusbsiddrv)
- [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp/tree/master/src/builders/usbsid-builder)
- [JSidplay2](https://sourceforge.net/p/jsidplay2/git/ci/master/tree/lib/usbsid/)
- [Denise](https://github.com/piciji/denise/tree/master/deps/USBSID-Pico)
- [RetroDebugger](https://github.com/slajerek/RetroDebugger/tree/devel/src/Emulators/vice/lib/libusbsiddrv)
- [SIDFactory II](https://github.com/Chordian/sidfactory2/tree/usbsid-support/SIDFactoryII/source/libraries/usbsid)
- [Acid64 Pro](https://acid64.com/download)
- [Phosphor](https://github.com/sandlbn/Phosphor)
  * Uses an in Rust rewritten variant [USBSID-Pico-Rust-driver](https://github.com/sandlbn/USBSID-Pico-Rust-driver)
- [Deepsid](https://github.com/Chordian/deepsid/tree/master/js/handlers)
- [USBSID-Player](https://github.com/LouDnl/USBSID-Player)
- [SidBerry (fork)](https://github.com/LouDnl/SidBerry_usbsid)
- [gt2ultra (fork)](https://github.com/LouDnl/GTUltra_usbsid/tree/master/src/driver)
- [RetroDebugger (fork)](https://github.com/LouDnl/RetroDebugger_usbsid)
- [emudore embedded (fork of emudore)](https://github.com/LouDnl/emudore_usbsid)
- [goattracker2 (fork)](https://github.com/LouDnl/goattracker2_usbsid)
- [C64GrooveGoat (fork)](https://github.com/LouDnl/C64GrooveGoat_usbsid)
- [ultraSID (fork)](https://github.com/LouDnl/ultraSID_usbsid)
- [SIDwire (fork)](https://github.com/LouDnl/sidwire_usbsid)
