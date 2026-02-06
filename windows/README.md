# MAC Address Spoofer - Windows Edition

A Windows port of the [ConTronTech mac-spoof](https://github.com/ConTronTech/mac-spoof) tool.

Automatically monitors your WiFi connection and spoofs your MAC address when internet connectivity is lost — useful for bypassing MAC-based captive portals and session limits.

## Features

- **Manual Mode**: One-time MAC address change
- **Auto-Spoof Mode**: Continuous monitoring with automatic spoofing
- **Network Lock**: Optionally lock to a specific SSID
- **Toast Notifications**: Windows desktop notifications for events
- **Interactive UI**: Easy-to-use menu system
- **CLI Support**: Full command-line operation for automation

## Requirements

- Windows 10/11
- Administrator privileges
- C++ compiler (one of):
  - Visual Studio 2019/2022 with C++ workload
  - MinGW-w64
  - CMake 3.10+

## Building

### Option 1: Using the build script

```batch
build.bat
```

### Option 2: Using CMake

```batch
cmake -B build
cmake --build build --config Release
```

### Option 3: Direct compilation (MSVC)

```batch
cl /EHsc /O2 /Fe:spoof.exe spoof.cpp iphlpapi.lib wlanapi.lib ws2_32.lib setupapi.lib wininet.lib
```

### Option 4: Direct compilation (MinGW)

```batch
g++ -std=c++17 -O2 -o spoof.exe spoof.cpp -liphlpapi -lwlanapi -lws2_32 -lsetupapi -lwininet
```

## Usage

**Important:** Must be run as Administrator!

### Interactive Mode (default)

```batch
spoof.exe
```

### List Network Interfaces

```batch
spoof.exe -l
```

### Manual MAC Change

```batch
spoof.exe -m "Wi-Fi"
```

### Auto-Spoof Mode

```batch
# Monitor any network
spoof.exe -a "Wi-Fi"

# Lock to specific SSID
spoof.exe -a "Wi-Fi" -s "CoffeeShop"

# Custom interval (10 seconds)
spoof.exe -a "Wi-Fi" -t 10

# Disable notifications
spoof.exe -a "Wi-Fi" -n
```

## Command-Line Options

| Option | Description |
|--------|-------------|
| `-i, --interactive` | Interactive menu mode (default) |
| `-a, --auto <interface>` | Auto-spoof mode with continuous monitoring |
| `-m, --manual <interface>` | Manual one-time MAC change |
| `-s, --ssid <ssid>` | Lock to specific SSID (auto mode only) |
| `-t, --interval <sec>` | Check interval in seconds (default: 5) |
| `-n, --no-notifications` | Disable Windows toast notifications |
| `-q, --quiet` | Quiet mode (minimal output) |
| `-l, --list` | List available network interfaces |
| `-h, --help` | Show help message |

## How It Works

### MAC Address Changing

1. Sets the new MAC address in the Windows Registry
2. Disables the network adapter via `netsh` (or SetupAPI)
3. Re-enables the adapter to apply the change

### Auto-Spoof Logic

1. Monitors WiFi connection state
2. When connected to WiFi but no internet is detected:
   - Generates a random locally-administered MAC address
   - Applies the new MAC via registry + adapter restart
   - Waits for reconnection
3. If locked to an SSID, only spoofs on that network

## Technical Notes

- MAC addresses are stored in the registry at:
  `HKLM\SYSTEM\CurrentControlSet\Control\Class\{4D36E972-E325-11CE-BFC1-08002BE10318}`
- Generated MACs use the locally-administered bit (0x02) to avoid conflicts
- Internet connectivity is checked using Windows' `InternetCheckConnection` API
- WiFi status uses the Windows WLAN API

## Troubleshooting

### "Not running as Administrator"
Right-click the executable and select "Run as administrator"

### "Interface not found"
Use `spoof.exe -l` to see the exact interface names. They're case-sensitive (e.g., "Wi-Fi" not "wifi")

### MAC doesn't change
Some network drivers don't support MAC changing. Try updating your network driver, or check if your adapter supports it.

### Notifications not working
Ensure Windows notifications are enabled in Settings > System > Notifications

## License

Based on [mac-spoof by ConTronTech](https://github.com/ConTronTech/mac-spoof)

## Credits

- Original Linux version: ConTronTech
- Windows port: OpenClaw/Orion
