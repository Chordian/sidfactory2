# libusb (vendored)

Subset of libusb 1.0.30, used by the USBSID-Pico and HardSID 4U output on
macOS and Windows. Linux builds link the system libusb-1.0 through pkg-config instead.

- Source: https://github.com/libusb/libusb/releases/download/v1.0.30/libusb-1.0.30.tar.bz2
- SHA-256: fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf
- License: LGPL-2.1-or-later, see `COPYING`

One change was made to the release: `darwin_get_pipe_properties` in `libusb/os/darwin_usb.c` no longer
calls `GetEndpointPropertiesV3`. On some versions of macOS this call panics the kernel, the whole
computer restarts, as soon as the interface of a HardSID 4U is claimed. The cause is a bug in Apple's USB
driver (`IOUSBHostFamily`), not in libusb: it can not handle isochronous endpoints in alternate setting 0.
Seen on macOS 27.0.1 with a HardSID 4U, and reported on 26.3.1 with another device. A HardSID 4U works
without the change on 27.3.1, but users of older versions still need it. See
https://github.com/libusb/libusb/issues/1762.

libusb 1.0.28 and up make this call, Homebrew's included. `Xcode/config.h` sets
`LIBUSB_RC` to `-sf2` to tell this copy apart, the HardSID 4U output refuses to run without it on macOS.

All other files are unmodified copies from the release tarball, except where noted:

- `libusb/`: core sources and headers
- `libusb/os/`: darwin, posix and windows (WinUSB, UsbDk) backends
- `Xcode/config.h`: build config for macOS, used by `Makefile` and `macos/Makefile`. Only `LIBUSB_RC` is added
- `msvc/config.h`: build config for the Visual Studio project

`msvc/config.h` must never be visible to a non-MSVC compile.

To update, copy the same files from a newer release tarball, update the
version and checksum above, and apply the change again unless libusb has fixed it.
