# ESP32-C3 x402 Resource Server

An [x402 v2](https://github.com/x402-foundation/x402) resource server on ESP32-C3 that serves **GY-21 (HTU21D)** temperature and humidity readings behind Algorand TestNet USDC micropayments.

Architecture matches [algorandfoundation/x402-demo](https://github.com/algorandfoundation/x402-demo): the ESP32 never talks to Algorand directly. It returns `402` + `PAYMENT-REQUIRED`, forwards `PAYMENT-SIGNATURE` to the hosted facilitator for verify/settle, then returns sensor data + `PAYMENT-RESPONSE`.

## Hardware

### Parts

| Part | Notes | Link |
|------|-------|------|
| ESP32-C3 Super Mini | USB power/flash; PlatformIO board `esp32-c3-devkitm-1` | [AliExpress — ESP32-C3 Super Mini](https://s.click.aliexpress.com/e/_c40F2qwZ) |
| [GY-21](https://s.click.aliexpress.com/e/_c3FTMtN3) (HTU21D) | Temperature + humidity, I2C `0x40` | [AliExpress — GY-21 module](https://s.click.aliexpress.com/e/_c3FTMtN3) |
| Jumper wires | SDA, SCL, 3.3V, GND | — |

### Wiring

| GY-21 pin | Connect to |
|-----------|------------|
| VCC | 3.3V |
| GND | GND |
| SDA | `I2C_SDA_GPIO` (default GPIO8) |
| SCL | `I2C_SCL_GPIO` (default GPIO9) |

The GY-21 is an **HTU21D** breakout — four wires only, no CS or ADDR pins. Change GPIO pins in `config.h` if your wiring differs.

## Sensor driver

Firmware uses [`esp-idf-lib/si7021`](https://components.espressif.com/components/esp-idf-lib/si7021) (HTU21D / Si7021 / SHT2x family). Application code is a thin wrapper in `firmware/src/sensor.c` — no custom I2C or compensation logic.

If sensor init fails at boot, `/sensor` returns **503** for paid requests (x402 unpaid flow still returns **402**).

## Project layout

```
x402/
├── firmware/          PlatformIO project (ESP-IDF, esp32c3)
│   ├── platformio.ini
│   ├── src/
│   │   ├── config.h.example   template (copy to config.h)
│   │   ├── config.h           your settings (gitignored)
│   │   ├── sensor.c           HTU21D wrapper
│   │   ├── http_server.c      GET /sensor
│   │   └── x402.c             402 + facilitator verify/settle
│   ├── sdkconfig.defaults
│   └── partitions.csv
├── client/            Node.js x402 test client
└── README.md
```

## Prerequisites

- [PlatformIO](https://platformio.org/) (VS Code extension or `pio` CLI)
- Node.js LTS + pnpm (or npm)
- Algorand **TestNet** account with USDC ASA `10458941` (client pays via gasless facilitator)
- Your TestNet address as `X402_PAY_TO` in `firmware/src/config.h` — exactly **58 characters**, **opted into USDC** `10458941`

## Firmware setup

### 1. Configure `config.h`

```bash
cd firmware/src
cp config.h.example config.h
```

Edit `config.h`:

| Setting | Purpose |
|---------|---------|
| `WIFI_SSID` / `WIFI_PASSWORD` | WiFi credentials |
| `MDNS_HOSTNAME` | Hostname for `http://<name>.local/sensor` |
| `I2C_SDA_GPIO` / `I2C_SCL_GPIO` | GY-21 I2C pins |
| `X402_PAY_TO` | Your 58-char TestNet address (receives USDC) |
| `X402_AMOUNT` | Price in USDC atomic units (`1000` = 0.001 USDC) |
| `X402_FACILITATOR_URL` | Default: `https://facilitator.goplausible.xyz` |

`config.h` is gitignored — only `config.h.example` is committed.

### 2. Build and flash

```bash
cd firmware
pio run -t upload -t monitor
```

On success the serial log shows:

```
I (...) htu21: ready on I2C port 0 SDA=8 SCL=9
I (...) htu21: sample: 23.4 C 45.2 %
I (...) main: ready at http://esp32-x402.local/sensor
```

The device advertises `_http._tcp` via mDNS as `<MDNS_HOSTNAME>.local`.

### 3. Verify unpaid access (optional)

```bash
curl -i http://esp32-x402.local/sensor
```

Expect `402 Payment Required` with a `PAYMENT-REQUIRED` header.

## Test client

### 1. Install and configure

```bash
cd client
cp .env.template .env
pnpm install   # or npm install
```

Set in `.env`:

- `AVM_MNEMONIC` — 12/24-word BIP39 or 25-word legacy secret (TestNet, funded with USDC)
- `RESOURCE_SERVER_URL` — e.g. `http://esp32-x402.local/sensor`

The client uses `AlgorandClient.testNet().account.fromSecret()`. For BIP39 HD wallets, `HD_ACCOUNT` / `HD_INDEX` default to `0` / `0`. Match the printed `AVM signer` address to your Pera/Defly TestNet account.

If mDNS does not resolve, use the ESP32 IP:

```
RESOURCE_SERVER_URL=http://192.168.1.42/sensor
```

The URL must match what the ESP32 advertises in `PaymentRequired.resource.url`.

### 2. Run paid request

```bash
pnpm start
```

Flow:

1. `GET /sensor` → `402` + `PAYMENT-REQUIRED`
2. Client signs Algorand USDC payment → your `X402_PAY_TO` address
3. Retry with `PAYMENT-SIGNATURE`
4. ESP32 `POST`s to facilitator `/verify` then `/settle`
5. `200` with sensor JSON + `PAYMENT-RESPONSE` header

Example body:

```json
{ "temperature": 23.5, "humidity": 45.2 }
```

## x402 protocol details

| Header | When | Purpose |
|--------|------|---------|
| `PAYMENT-REQUIRED` | 402 response | Base64 `PaymentRequired` JSON |
| `PAYMENT-SIGNATURE` | Client retry | Base64 signed `PaymentPayload` |
| `PAYMENT-RESPONSE` | 200 response | Base64 settlement proof from facilitator |

Default payment terms (from `config.h.example`):

- Network: Algorand TestNet (`algorand:SGO1GKSzyE7IEPItTxCByw9x8FmnrCDexi9/cOUJOiI=`)
- Scheme: `exact`
- Amount: `1000` atomic USDC units (0.001 USDC)
- Asset: ASA `10458941`

## Troubleshooting

| Symptom | Fix |
|---------|-----|
| WiFi connect fails | Check `WIFI_SSID` / `WIFI_PASSWORD`; Super Mini antenna fix in `firmware/src/wifi.c` (8.5 dBm TX, sleep off) |
| `sensor init failed` / 503 on paid `/sensor` | Check GY-21 wiring (3.3V, GND, SDA, SCL), `I2C_*` pins in `config.h` |
| `402` after payment | `X402_PAY_TO` must be valid 58-char address opted into USDC `10458941`; check serial log for facilitator errors |
| mDNS not resolving | Use IP in `RESOURCE_SERVER_URL` and client `.env` |
| HTTPS facilitator errors (`mbedtls_ssl_handshake -0x7780`) | Facilitator needs TLS 1.3 + CA bundle — see `sdkconfig.defaults`; ESP32 needs internet |
| Build too large | Custom 1.875 MB app partition — see `partitions.csv` |

## References

- [x402-demo](https://github.com/algorandfoundation/x402-demo)
- [x402 HTTP transport spec](https://github.com/x402-foundation/x402/blob/main/specs/transports-v2/http.md)
- [Algorand x402 tutorial](https://dev.algorand.co/resources/x402-on-algorand/)
- [esp-idf-lib/si7021](https://components.espressif.com/components/esp-idf-lib/si7021) (HTU21D driver)

## Disclaimer

This repository is provided **for educational and demonstration purposes only**. It is sample firmware and client code illustrating the x402 payment flow on embedded hardware — not production software, financial advice, or a recommendation to use any particular payment rail, facilitator, or token.

- Use at your own risk. The authors and contributors make **no warranties** of any kind, express or implied, including fitness for a particular purpose, security, or correctness.
- **TestNet only** by default. Do not point this at Mainnet or real funds without a full security review and your own facilitator/payment configuration.
- You are responsible for securing WiFi credentials, mnemonics, `config.h`, and any keys or addresses you configure. Never commit secrets or use example defaults in production.
- Third-party services (e.g. hosted facilitators) are not endorsed or guaranteed. Their availability, terms, and fee-payer addresses may change without notice.
- Micropayments, stablecoins, and blockchain transactions may be subject to laws and regulations in your jurisdiction. Comply with applicable rules before deploying anything beyond a personal lab setup.

## Version

`1.0.0` ([SemVer](https://semver.org/))
