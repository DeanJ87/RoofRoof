---
description: "First boot of a RoofRoof: join its setup hotspot and connect it to your WiFi, or plug a WT32-ETH01 into your network, then open the dashboard and choose the board."
---

# First Boot

RoofRoof ships with no WiFi credentials. On first power-on it starts in **hotspot mode** — it broadcasts its own open WiFi network so you can configure it from any phone or laptop.

That is the way in for an ESP32 DevKit. A WT32-ETH01 on a network cable needs no hotspot: see [Ethernet on the WT32-ETH01](#ethernet-on-the-wt32-eth01).

<!-- diagram: DIA-07
sources: src/WiFiManager.cpp#WiFiManager::begin src/WiFiManager.cpp#WiFiManager::startCaptivePortal src/WiFiManager.cpp#WiFiManager::updateCredentials lib/CaptiveDns/ src/WebServerApi.cpp#WebServer::pollWiFiConnect src/WebServer.cpp#WebServer::setupStaticRoutes src/main.cpp#loop
blocking: false
fingerprint: 7d665a106d35a1f4
-->
<figure class="diagram" markdown>

```mermaid
sequenceDiagram
    accTitle: First setup
    accDescr: The device opens the RoofRoof-Setup hotspot and answers every name lookup with itself, so the phone's sign-in window opens the WiFi setup screen. After you pick a network, the device joins it while keeping the hotspot, saves it once joined, shows its new address and restarts on your network about 15 seconds later.
    participant P as Phone or laptop
    participant D as RoofRoof
    participant R as Your WiFi
    Note over D: No saved network, or it isn't joined within 45 s of power-on
    D->>D: Open the RoofRoof-Setup hotspot, 192.168.4.1
    P->>D: Join RoofRoof-Setup
    P->>D: Look up any name
    D-->>P: Every name is 192.168.4.1
    P->>D: Sign-in check, e.g. /hotspot-detect.html
    D-->>P: Redirect to /wifi
    Note over P: The sign-in window shows the WiFi setup screen
    P->>D: Choose a network, enter its password
    D->>R: Join, keeping the hotspot up
    opt Joined within 10 s
        D->>D: Save the network
        D-->>P: Joined: roofroof.local and its IP
        D->>D: About 15 s later, restart on your network
        P->>R: Rejoin your own network
        P->>D: Open roofroof.local or the IP
    end
    opt Wrong password or no answer within 10 s
        D-->>P: Not joined, try again
    end
```

<figcaption>First setup: from the RoofRoof-Setup hotspot to the device on your own network.</figcaption>
</figure>

??? info "Diagram in words"

    1. With no saved network, or when the saved one hasn't been joined within 45 seconds of power-on, the device opens the open **RoofRoof-Setup** hotspot at 192.168.4.1 (and keeps retrying the saved network in the background).
    2. Your phone or laptop joins RoofRoof-Setup. The device answers every name lookup with its own address, and redirects the system's sign-in checks (such as `/hotspot-detect.html`) to `/wifi`, so the sign-in window opens the WiFi setup screen. Only requests that arrive over the hotspot are redirected: from your home network the device never sends a browser to 192.168.4.1.
    3. You choose a network and enter its password. The device joins it while keeping the hotspot up.
    4. **Joined within 10 seconds**: the device saves the network, the screen shows `roofroof.local` and the IP, and about 15 seconds later the device restarts on your network and the hotspot goes. Rejoin your own network and open that address.
    5. **Wrong password or no answer**: the screen says it didn't join, and you can try again.

---

## Ethernet on the WT32-ETH01

A new WT32-ETH01 has no board chosen yet, so it drives none of the roof's pins. At its first start it looks for its own Ethernet chip, finds it and starts Ethernet ([Pins](../user-guide/pins.md#a-new-device-no-board-chosen)). With a cable to your network:

1. Plug in the cable and power the board. It takes an address by DHCP within a few seconds.
2. Open `http://roofroof.local`, or the address your router's DHCP client list shows for `roofroof`.
3. The [setup wizard](../user-guide/setup-wizard.md) opens over Ethernet. Its board question has **WT32-ETH01 + RoofRoof carrier v1** preselected: confirm it, save, and restart when asked. Its WiFi question can be skipped (*"You're on Ethernet"*): WiFi is optional on this board.

No setup hotspot opens while the cable works. Without a cable (or a network) the hotspot opens 45 seconds after power-on, and the steps below apply; see [Network](../user-guide/network.md#the-setup-hotspot) for the rules on a board with Ethernet.

---

## Step 1 — Power On

Connect the ESP32 to USB or a 5V supply. Within a few seconds it broadcasts:

```
SSID:     RoofRoof-Setup
Password: (none — open network)
```

---

## Step 2 — Connect to the Hotspot

Connect your phone or laptop to **RoofRoof-Setup**. No password required.

=== "iOS / Android"
    A **"Sign in to network"** notification will appear automatically. Tap it to open the captive portal in your browser.

=== "macOS"
    A sign-in sheet pops up automatically in Safari after joining the network.

=== "Windows"
    Click the network notification or open a browser — Windows will redirect you to the portal.

=== "Linux"
    Open a browser and navigate to `http://192.168.4.1/wifi` manually.

If no sign-in window appears on any system, open `http://192.168.4.1/wifi`.

---

## Step 3 — Configure WiFi

The sign-in window opens the **WiFi setup** screen with a list of nearby networks:

![WiFi setup screen with a list of nearby networks](../assets/screenshots/wifi-setup.png)

1. Select your home/lab network (or **Other network...** for a hidden one)
2. Enter the password
3. Tap **Connect**

When the device has joined, the screen shows its new address — `http://roofroof.local` and its IP. About 15 seconds later the device restarts on your network and the hotspot disappears. Reconnect your phone or laptop to your own network and open that address.

If the password is wrong the screen says so and you can try again.

!!! note "2.4 GHz only"
    ESP32 does not support 5 GHz. If your router broadcasts both bands under the same SSID, the device will pick the 2.4 GHz band automatically.

---

## Step 4 — Find the Device

After connecting, RoofRoof is reachable at:

```
http://roofroof.local      # mDNS — works on most networks
http://<device-ip>        # Direct IP — always works
```

The name comes from **Settings → Network → WiFi → Hostname** (default `roofroof`). **Advertise on the network (mDNS)** can be turned off there if your network doesn't allow multicast; then use the IP.

The IP address is logged over serial (115200 baud) if you have a monitor connected. You can also check your router's DHCP client list for a host named `roofroof`.

---

## Step 5 — Access the Dashboard

Open the web UI. The Dashboard shows the **Status**, **Roof** and **Device & Network** cards ([Dashboard](../user-guide/dashboard.md)). Further settings (device name, the roof, password protection, time zone, MQTT, alerts) are under **Settings**; see [Configuration](../user-guide/configuration.md).

---

## If the WiFi is Down at Startup

If the saved network can't be joined within 45 seconds of power-on (for example the router is slower to start after a power cut), RoofRoof also opens the **RoofRoof-Setup** hotspot so you can change the network, and keeps retrying the saved one in the background. As soon as it reconnects, it restarts onto your network (once the roof is at rest and any automatic close has finished). A shorter outage at boot, or any outage later on, only reconnects: the hotspot stays closed. A board running Ethernet has its own rules ([Network](../user-guide/network.md#the-setup-hotspot)).

!!! warning "The hotspot can't open the roof"
    The setup hotspot has no password, so anyone in range can join it. The roof can't be opened while it is on, from any network: an open is refused (`409`, reason `hotspot`). Stop, close and clearing a fault work as usual, so you can still close the roof when the router is down. Opening needs a safe weather verdict from SQMeter on your home network anyway. Trying a new network from the setup screen is refused while the roof moves or an automatic close is waiting for the park or closing: it would drop the connection N.I.N.A. is reached over.

---

## Next: the setup wizard, then commission the roof

The first time you open the dashboard after joining, the [setup wizard](../user-guide/setup-wizard.md) opens over the dashboard and asks one question at a time: the device name and network, the board and its pins, a wiring check with its live readings, whether a telescope is under the roof yet, SQMeter (address, login, Test, weather, site and time, daylight), the park switches and N.I.N.A. (with a Test), then the roof's direction, teach and calibration run, attended and inside the wizard, the alert channels, a password and a review of every check. You can leave it and carry on later, skip it, or run it again from **System → Setup**.

A device that has joined your network is not ready to move a roof. Follow the [commissioning guide](../hardware/commissioning.md) in order, with the motor disconnected, and print the [checklist](../hardware/commissioning-checklist.md) to tick off as you go.

---

## WiFi Config is Persistent

Credentials live in the NVS partition — completely separate from firmware and filesystem storage:

| Action | WiFi config |
|--------|------------|
| Flash new firmware | ✅ Preserved |
| Update web UI filesystem | ✅ Preserved |
| Power cycle | ✅ Preserved |
| Full chip erase | ❌ Cleared |

To force the hotspot again (reset WiFi config):

```bash
esptool.py --chip esp32 --port PORT erase_flash
```

Then flash the firmware and the web UI again ([Flashing](flashing.md); there is no release yet, so from your own build).
