# Simulated HardSID 4U

Lets you work on the HardSID 4U output of SID Factory II without having the device. `fake_libusb.cpp`
takes the place of libusb and pretends that a HardSID 4U is attached. The output itself
(`SIDFactoryII/source/runtime/emulation/hardsid`) runs unchanged.

It makes no sound. For macOS and Linux.

## Test

    make test

Checks the pace with small and large audio buffers, late audio callbacks, the timing of the writes, the sockets,
the pitch, closing during playback, and what happens when the device goes away or stops playing. Takes about
45 seconds. The test runs in real time: keep the computer free of heavy
work. `make test SANITIZE=thread` looks for data races as well.

## The editor with a simulated device

From the root folder of the repository (add `PLATFORM=MACOS` on macOS):

    make hardsid4u-sim
    cd artifacts && ./SIDFactoryII_hardsid4u_sim

Press F3 on the startup screen to choose the sockets and switch to the simulated device. In the editor
Alt+O changes the output and Shift+Alt+O the sockets. No other USB device is visible in this build, a
USBSID-Pico is not found.

Trigger a failure from another terminal, the same command again repairs it:

    pkill -USR1 -f SIDFactoryII_hardsid4u_sim    # stops playing, the status still looks healthy
    pkill -USR2 -f SIDFactoryII_hardsid4u_sim    # unplugged

## What it simulates

Taken from the notes in https://github.com/pjthulin/hardsid4u, the clock and the times are measured on a
real device:

- the ring buffer of 8 KB, its pointers in the status, and the start block
- the delays: a block leaves the ring once its cycles have passed, at 1 MHz
- the time each command takes, which slows the stream down unless a delay is long enough to hide it

It counts protocol errors for what the real device is known to choke on: `$ffff` as padding, a start
block while playing, transfers that are not a multiple of 512 bytes, and a ring that is filled up.

It also counts writes to the registers behind the SID. The output must not use them: an ARMSID or FPGASID
takes its settings there.

It can not show where these are wrong or incomplete. Test on a real device before a release.
