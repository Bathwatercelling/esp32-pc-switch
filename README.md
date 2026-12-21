# ESP32 PC switch

Turn your PC on, shut it down and check whether it is running, from your phone, from anywhere. No port forwarding, no soldering, nothing open on the PC.

An ESP32-S3 sits on your home Wi-Fi and stays powered when the PC is off. You talk to it in one of two ways:

| | Telegram bot (`telegram/`) | Apple Home (`homekit/`) |
| --- | --- | --- |
| Control | `/on`, `/off`, `/status` in a chat | A switch tile in the Home app, Siri, Control Center |
| From outside your home | Always | Only with a home hub (HomePod or Apple TV) |
| Accidental taps | Confirm button that works only after 3 s | None: a tap acts at once (see below) |
| Phones | Any phone with Telegram | Apple devices in your Home |
| Secrets on the board | Bot token | None besides Wi-Fi; paired with a code |

Pick one. Both use the same PC setup and the same shutdown agent.

## How it works

- **Power on:** Wake-on-LAN. The board broadcasts a magic packet to the PC's Ethernet card.
- **Status:** the board sends an ARP request for the PC's IP address. Windows Firewall can block ping and RDP, but not ARP.
- **Shutdown:** a small PowerShell agent on the PC asks the board every 5 s whether to shut down. The board signs each answer with HMAC-SHA256 and a key shared with the agent. Each question carries a fresh random nonce, so answers can't be forged or replayed by another device on your network. The agent runs `shutdown /s /f` only on a valid signed "yes". Nothing on the PC listens to the network.

## What you need

- An ESP32-S3 dev board and a USB phone charger to power it (the PC's USB ports usually go dark when it's off).
- The PC on **Ethernet**. Wake-on-LAN over Wi-Fi almost never works.
- A **2.4 GHz** Wi-Fi network for the board.
- Arduino IDE 2 or `arduino-cli` with the **esp32 by Espressif** board package (3.x).
- Libraries: **ArduinoJson** (Telegram version) or **HomeSpan** (Apple Home version), from the Library Manager.

## 1. Set up the PC

1. **BIOS/UEFI:** enable wake from PCI-E / LAN (name varies, e.g. "Resume by PCI-E Device", "Wake on LAN") and disable **ErP**.
2. **Network card:** Device Manager > your Ethernet adapter > Power Management: allow it to wake the computer, and Advanced: "Wake on Magic Packet" enabled.
3. **Windows:** turn off Fast Startup (Control Panel > Power Options > Choose what the power buttons do), or in an admin PowerShell:
   ```powershell
   reg add "HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Power" /v HiberbootEnabled /t REG_DWORD /d 0 /f
   ```
4. **Router:** reserve a fixed IP address for the PC and, once it's connected, for the board.
5. Note the PC's Ethernet MAC address and IP: `Get-NetAdapter` and `Get-NetIPAddress -AddressFamily IPv4` in PowerShell.

## 2. Install the shutdown agent on the PC

From the `pc` folder, in a normal (non-admin) PowerShell, with the board's address and port 8080:

```powershell
powershell -ExecutionPolicy Bypass -File .\install-agent.ps1 -Board 192.168.1.60:8080
```

It copies the agent to `%LOCALAPPDATA%\pc-switch`, creates a random key readable only by your account, adds the agent to your logon startup (hidden, no window) and starts it. It prints a `#define AGENT_KEY ...` line: put it into `secrets.h` in step 3.

If you don't know the board's address yet, run the installer with a guess, flash the board, read its address from the serial monitor, then run the installer again with the right one. The key stays the same.

To remove the agent: `powershell -ExecutionPolicy Bypass -File .\uninstall-agent.ps1`.

## 3a. Telegram version

1. In Telegram, message **@BotFather**, send `/newbot` and copy the token. Then open your new bot and send it any message.
2. Get your chat ID: open `https://api.telegram.org/bot<TOKEN>/getUpdates` in a browser and copy `message.chat.id`.
3. Copy `telegram/secrets.example.h` to `telegram/secrets.h` and fill in Wi-Fi, token, chat ID, agent key, the PC's MAC and IP.
4. Flash it (board **ESP32S3 Dev Module**, **USB CDC On Boot: Enabled**), or with `arduino-cli`:
   ```
   arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc -u -p COM4 telegram
   ```
5. The bot writes "PC switch ready.". Try `/status`.

`/on` and `/off` reply with a confirm button. It works only after 3 s and expires after 30 s. `/status` answers at once. The bot ignores everyone but your chat ID.

Optional shortcut: links like `https://t.me/<your_bot>?start=on` (or `off`, `status`) send the command when you tap Start in Telegram. Put them on your home screen; the confirm step still applies.

## 3b. Apple Home version

1. Copy `homekit/secrets.example.h` to `homekit/secrets.h` and fill in Wi-Fi, agent key, the PC's MAC and IP. Change `PAIRING_CODE` to your own 8 digits (not trivial ones like 12345678).
2. Flash it with the large app partition, which HomeSpan needs. In Arduino IDE pick **Partition Scheme: Huge APP**, or:
   ```
   arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,PartitionScheme=huge_app -u -p COM4 homekit
   ```
3. On the iPhone: Home > + > Add Accessory > More options > **PC Switch**, and enter the pairing code. Accept the "uncertified accessory" warning.
4. The tile **PC** is a switch: on sends Wake-on-LAN, off asks the agent to shut down. Every 5 s the board checks the PC and updates the tile. After you flip it, the tile is left alone for 2 minutes while the PC boots or shuts down.

**No confirmation in Home.** A tap acts immediately, and Home offers no "hold" or "are you sure". To avoid accidents, keep the tile out of Favorites and Control Center. If you want a confirm step, make a Shortcut that asks "Shut down the PC?" before setting the accessory, and use that instead of the tile.

**Remote control** needs a HomePod or Apple TV at home as a home hub. Without one, the switch works only on your home Wi-Fi.

## Gotchas we hit

- The ESP32 only joins **2.4 GHz** Wi-Fi.
- Some ISP routers drop a Wi-Fi client that stays silent for about 30 s and then refuse it for a while. Both sketches send a tiny UDP packet to the gateway every 2 s to prevent that.
- Wi-Fi power saving is off (`WiFi.setSleep(false)`); with it on, the board stopped answering on the local network.
- Telegram: `HTTPClient.setReuse(false)`. Telegram closes the connection after a long poll, and reusing it fails.
- Telegram: old messages are skipped after the board boots, so a stale `/on` can't start the PC after a power cut.
- One board per bot token. Two boards on the same token steal each other's messages.
- If the agent's window shows up anyway: Windows Terminal ignores `-WindowStyle Hidden`, which is why the installer uses `conhost.exe --headless`.

## Security and limits

- `/off` force-closes programs: unsaved work is lost.
- The agent works only while you are logged in to Windows, and can't shut down a frozen PC. For that, wire two optocouplers (e.g. PC817 with 330 Ω resistors) across the motherboard's POWER and RESET header pins and press them from the board.
- Anyone who takes over your Telegram account (Telegram version) or your Apple Home (Home version) can turn the PC on and off. Turn on two-step verification in Telegram.
- The repo has only `secrets.example.h` templates. Your own `secrets.h` (Wi-Fi password, and the bot token in the Telegram version) is listed in `.gitignore`, so git leaves it out if you push your copy anywhere.
- If the agent stops working, look at `%LOCALAPPDATA%\pc-switch\agent.log`.
