# Smart Home - IOT Project

ESP8266 (NodeMCU) controller for two lamps, a PIR staircase light, a fan over IR,
a DHT11 climate sensor and an MQ-5 gas sensor. It serves its own dashboard from
LittleFS, answers DNS for the house with a small ad blocker, and is reachable as
`http://smart-home.local`.

## NodeMCU wiring

Connect each module to the NodeMCU ESP8266 pins below. `D#` is the NodeMCU
silkscreen label; the GPIO number is the ESP8266 pin used by the firmware.

| NodeMCU pin | ESP8266 GPIO | Connect to | Module terminal / purpose |
| --- | ---: | --- | --- |
| `D1` | GPIO5 | Staircase lamp relay module | `IN` |
| `D2` | GPIO4 | Living room lamp relay module | `IN` |
| `D8` | GPIO15 | PIR motion sensor | `OUT` / signal; must be LOW during boot |
| `RX` | GPIO3 | DHT11 temperature/humidity sensor | `DATA` / signal |
| `A0` | ADC0 | MQ-5 gas sensor module | `AO` / analog output |
| `D3` | GPIO0 | SD card module | `CS` / chip select |
| `D5` | GPIO14 | SD card module | `SCK` / clock |
| `D6` | GPIO12 | SD card module | `MISO` / card to NodeMCU |
| `D7` | GPIO13 | SD card module | `MOSI` / NodeMCU to card |
| `TX` | GPIO1 | IR LED driver for the fan | Transistor driver input |

### Power and load connections

- Connect each module's `GND` to NodeMCU `GND` so the signal has a common
  reference. Power each module from a supply appropriate to that module; do
  not power motors, pumps, or lamps from the NodeMCU.
- Connect the MQ-5 module's `AO` output to `A0`. Its voltage must stay within
  the A0 input range of the exact NodeMCU board being used.
- Add a 10 kΩ pull-up from `D3` / GPIO0 (`CS`) to 3.3 V so the SD card stays
  deselected while the ESP8266 boots. This pin affects ESP8266 startup.
- Check the SD adapter before powering it: a bare microSD socket needs 3.3 V;
  use `VIN`/5 V only when the adapter has a 3.3 V regulator and suitable logic
  level shifting. Connect all module grounds together and format the card as
  FAT32.
- Connect relay contacts (`COM` and `NO` or `NC`) in series with the lamp's
  external supply as appropriate. Keep mains wiring isolated and enclosed;
  never connect a mains load directly to the NodeMCU.
- The relay modules use active-low inputs: LOW turns the relay ON and HIGH
  turns it OFF. The firmware initializes both relay outputs OFF. A brief relay-module LED
  flash at power-up can happen while ESP8266 pins are resetting; if the relay
  clicks or the lamp flashes, use relay modules with suitable input circuitry
  and add a 10 kΩ pull-down from each active-HIGH relay `IN` to `GND`.
- `D8` / GPIO15 is a boot-configuration pin that must be LOW while the ESP8266
  starts. Confirm the PIR output stays LOW during reset/boot; a HIGH level can
  prevent the ESP8266 from starting. Keep the PIR output at or below 3.3 V.
- Connect an infrared LED through a transistor driver to `TX` (`GPIO1`) so the
  controller can send the fan's remote commands. Do not drive a high-power IR
  LED directly from the GPIO. `TX` is reassigned to the IR output, so firmware
  serial logging and the serial monitor are disabled. The dashboard's **Fan
  Setting** is stored on the SD card, or in flash when no card is present; when
  enabled, the saved power/speed and swing sequence is sent after the controller
  starts.
- For a bare DHT11, connect `VCC`, `GND`, and `DATA`; add a pull-up from
  `DATA` to 3.3 V if the sensor board does not already include one. Connect its
  `DATA` wire to `RX` / GPIO3. PIR signal
  output must also stay at or below 3.3 V.

The firmware reads the MQ-5 analog output (`A0`) and shows its raw value on the
dashboard. It treats readings of 400 or higher as a gas alert. Adjust
`GAS_ALERT_THRESHOLD` in `lib/Config/Config.h` after observing normal readings
in the dashboard.

## First run: Wi-Fi and admin password

Copy `lib/Config/secrets.example.h` to `lib/Config/secrets.h` (git-ignored) and
fill in:

- `WIFI_SSID` and `WIFI_PASSWORD`.
- `ADMIN_PASSWORD_SALT` and `ADMIN_PASSWORD_HASH`. Generate both with:

```sh
python3 tools/hash_password.py
```

The script asks for the password, prints the two lines, and the password itself
is never stored anywhere: only its SHA-256 (with the salt) goes into the
firmware. Nothing secret is committed.

With no hash configured the device still runs and still serves DNS and the
dashboard, but every write is refused and the login page says the password is
missing.

## Dashboard and login

- `http://smart-home.local` (or `http://192.168.100.50`) is the dashboard.
- `http://smart-home.local/login` is the admin login.
- Reading the dashboard and the ad-blocker stats is open on the LAN. Changing a
  relay, the staircase mode, the fan, the blocklist, or uploading firmware all
  require the admin login. Set `REQUIRE_LOGIN_FOR_READ` to `1` in
  `lib/Config/Config.h` to put the read-only pages behind the login too.
- A login lasts 12 hours, or 30 minutes of inactivity, and at most 4 sessions
  are kept. Sessions live in RAM, so a reboot logs everyone out.

## Health endpoint

`http://smart-home.local/api/health` returns the numbers needed to tell a slow
leak from a blocked loop:

```json
{"uptime":3600,"freeHeap":31200,"maxBlock":28000,"fragmentation":10,"cpuMhz":80,
 "rssi":-58,"clients":1,"sessions":1,"authConfigured":true,"sd":false,
 "sdProbeMs":12,"dns":{"queries":4210,"blocked":310,"forwarded":3900,"dropped":0}}
```

Watch `freeHeap` and `maxBlock` over a few days. A slowly falling `freeHeap`, or
a `maxBlock` far below `freeHeap`, is a leak or fragmentation. `dropped` counts
DNS queries that could not be forwarded (more than 6 in flight).

## DNS ad blocker

Web files are kept separately in `data/` and served from LittleFS:

```text
data/
├── index.html
├── style.css
├── app.js
├── login.html
├── adblock.html
├── adblock.css
├── adblock.js
├── update.html
├── update.css
└── update.js
```

Open `http://smart-home.local` for the dashboard. The ESP8266 answers this name
over mDNS, which is normally available automatically on the same Wi-Fi/LAN.
Open `http://192.168.100.50` if the client network or browser does not support
mDNS. The ESP8266 must be online, and the client must be on the same local
network; guest Wi-Fi or client isolation can prevent discovery. The mDNS
responder is re-registered after every reconnect or IP change, so the name keeps
working across router restarts.

Open `http://smart-home.local/adblock` to view DNS statistics, add or remove
blocked domains, and see recent blocked-domain history. The domain list is kept
in RAM while filtering, and saved to the SD card when one is mounted, otherwise
to flash. The blocked-domain history lives in a 30-entry RAM buffer and is only
written to the SD card, once a minute, when a card is present; without a card it
is simply lost on reboot.

Only blocked-domain requests are written to the history log, so no storage write
happens per DNS lookup. DNS counters are checkpointed once per minute.

After editing files in `data/`, build and upload the filesystem image from the
project directory:

```sh
pio run -e esp8266 -t buildfs
pio run -e esp8266 -t uploadfs
```

In VS Code, the equivalent PlatformIO actions are **Build Filesystem Image**
and **Upload Filesystem Image**. Upload firmware separately with the normal
PlatformIO upload action.

To apply filtering to a phone or computer, set its DNS server to
`192.168.100.50`, or configure that address as the DNS server distributed by
your router's DHCP settings. This DNS setting is only needed for DNS filtering
and the custom DNS fallback; mDNS hostname access does not require changing the
client's DNS server. The ESP8266 forwards allowed lookups to Cloudflare
DNS (`1.1.1.1`) and reserves `smart-home.local` for the local dashboard.
DNS-based blocking does not cover apps that use encrypted DNS or every ad
provider. Without an SD card the dashboard and built-in DNS blocklist still run
normally; only the saved history is lost on reboot.

## Power behaviour

There is no deep sleep here: the board has to answer DNS for the house, serve
the site and watch the PIR. Instead the firmware saves power when nobody is
using it:

- When no browser is connected to the dashboard and no DNS query has arrived for
  two minutes, the CPU drops to 80 MHz and the Wi-Fi radio switches to modem
  sleep.
- The moment a dashboard client connects or a DNS query arrives, it returns to
  160 MHz with modem sleep off, so DNS latency and the staircase light are not
  affected while the house is in use.
- Sensor state is only pushed over WebSocket while a browser is connected, so an
  idle controller does no JSON work and no socket writes.

## Firmware update

`http://smart-home.local/update` accepts a `.bin` build. It requires the admin
login, because uploading firmware is remote code execution on the device.

## Recovery

If the free heap stays below 5 KB for 30 seconds the firmware restarts itself
rather than waiting for a physical reset. The restart is not silent: `uptime` in
`/api/health` starts again from zero, and the boot is logged by the dashboard
reconnecting.

## Security notes

- Every write endpoint requires the admin session; the WebSocket carries state
  only and cannot be used to toggle anything.
- Credentials live in `lib/Config/secrets.h`, which is git-ignored.
- The dashboard and the ad-blocker statistics are read-only and, by default, open
  to anyone on the same LAN. If that is not acceptable, set
  `REQUIRE_LOGIN_FOR_READ` to `1`.
- Use a separate network or a VPN if the device must be reached from outside the
  house; do not forward its ports on the router.
