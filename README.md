# ESP32 PC switch

Turn your PC on, shut it down and check whether it is running, from your phone, from anywhere. Choose one of two versions:

- `telegram/`: a Telegram bot with `/on`, `/off`, `/status`. On and off ask for a confirmation.
- `homekit/`: a switch in the Apple Home app. Remote use needs a HomePod or Apple TV at home.

## You need

- An ESP32-S3 board and a USB charger to keep it powered.
- The PC connected by Ethernet.
- A 2.4 GHz Wi-Fi network.
- Arduino IDE with the **esp32** board package, and the **ArduinoJson** (Telegram) or **HomeSpan** (Apple Home) library.

## 1. PC

1. In BIOS: enable wake on PCI-E / LAN, disable ErP.
2. In Windows: turn off Fast Startup (Control Panel > Power Options > Choose what the power buttons do).
3. In your router: give the PC and the board fixed IP addresses.
4. Note the PC's IP and Ethernet MAC address (`ipconfig /all`).

## 2. Shutdown agent

In PowerShell, in the `pc` folder, with the board's IP:

```powershell
powershell -ExecutionPolicy Bypass -File .\install-agent.ps1 -Board 192.168.1.60:8080
```

It prints a `#define AGENT_KEY ...` line for step 3. To remove the agent, run `uninstall-agent.ps1`.

## 3a. Telegram

1. Create a bot with **@BotFather** in Telegram and send your bot any message.
2. Open `https://api.telegram.org/bot<TOKEN>/getUpdates` and copy your `chat.id`.
3. Copy `secrets.example.h` to `secrets.h` and fill it in.
4. Flash `telegram.ino` (board **ESP32S3 Dev Module**, **USB CDC On Boot: Enabled**). The bot writes "PC switch ready.".

## 3b. Apple Home

1. Copy `secrets.example.h` to `secrets.h`, fill it in and pick your own 8-digit pairing code.
2. Flash `homekit.ino` with **Partition Scheme: Huge APP**.
3. In the Home app: + > Add Accessory > More options > **PC Switch**, and enter the pairing code.

A tap in the Home app acts at once, with no confirmation, so keep the tile out of Favorites.

## Limits

- Shutdown closes programs without saving.
- Shutdown works only while you are logged in to Windows, and can't stop a frozen PC.
