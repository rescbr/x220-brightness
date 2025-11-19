# X220/X230 FHD Mod Brightness Controller

This tool provides brightness control for the "Agan" FHD/WQHD adapter boards used in ThinkPad X220 and X230 modifications.

It is specifically designed to bypass the common Linux kernel error where the device fails to probe, allowing for native brightness control (Fn keys) via a background daemon.

## The Problem it Solves

On many Linux kernels, the USB HID descriptor provided by the adapter board is malformed (claiming incorrect sizes), leading to the following error in `dmesg`:

```text
usbhid 1-1.1:1.0: can't add hid device: -22
usbhid 1-1.1:1.0: probe with driver usbhid failed with error -22
```

Because the kernel rejects the device, standard userspace tools cannot access it. This tool uses `libusb` to manually detach the kernel driver, ignore the descriptor errors, and communicate directly with the hardware.

## Features

  * **Daemon Mode:** Runs in the background, monitoring the system's native backlight (`intel_backlight`) and syncing changes to the hardware adapter. This enables **native Fn-key brightness control**.
  * **Standalone Control:** Set brightness manually via command line.
  * **Percentage Support:** Set brightness using 0-100% scale.
  * **Relative Control:** Increment or decrement brightness levels.
  * **Read Support:** Read the current brightness level from the hardware.

## Prerequisites

You need `gcc`, `make`, and the `libusb-1.0` development headers.

**Debian/Ubuntu/Mint:**

```bash
sudo apt update
sudo apt install build-essential libusb-1.0-0-dev
```

**Fedora/RHEL:**

```bash
sudo dnf install gcc make libusb1-devel
```

**Arch Linux:**

```bash
sudo pacman -S base-devel libusb
```

## Installation

1.  Clone or download this repository.
2.  Run the following commands to build and install:

```bash
make
sudo make install
```

**What `make install` does:**

1.  Compiles the binary to `x220-brightness`.
2.  Installs the binary to `/usr/local/bin/`.
3.  Installs a Systemd service to `/etc/systemd/system/`.
4.  Enables and starts the daemon immediately.

## Usage

### Automatic (Daemon)

Once installed, the daemon runs automatically. You should be able to use your desktop environment's brightness slider or your laptop's brightness keys (Fn+Home / Fn+End) immediately.

### Manual (Command Line)

You can use the tool manually if you prefer scriptable control.

**Help Menu:**

```bash
sudo x220-brightness
```

**Set by Percentage (0-100):**

```bash
sudo x220-brightness 50
sudo x220-brightness 100
```

**Increment/Decrement:**

```bash
sudo x220-brightness inc
sudo x220-brightness dec
```

**Read Current Level:**

```bash
sudo x220-brightness -r
# Output: Level: 8/15 (Raw: 128)
```

## Uninstallation

To remove the binary and the system service:

```bash
sudo make uninstall
```

## Troubleshooting

**"Error: Unable to open device."**

  * Ensure you are running with `sudo`.
  * Check if the USB device is detected: `lsusb -d 10C4:83CE`.

**Daemon not working:**

  * Check the status of the service: `systemctl status x220-brightness`.
  * Ensure your system uses `intel_backlight`. This tool monitors `/sys/class/backlight/intel_backlight/`.
