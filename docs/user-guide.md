# airflash user guide

Reference for airflash: flash, monitor and debug an ESP32-S3 over Wi-Fi with `idf.py`.
Setup: see the [README](../README.md#quick-start).

## Requirements

- ESP32-S3, in an `idf.py` (CMake) project.
- ESP-IDF 5.2 to 5.5. Every version is built on each change; boards are tested with 5.4.3.
- The laptop and the board on the same 2.4 GHz Wi-Fi. A USB cable, once per board.
- Tested on Seeed XIAO ESP32-S3 (8 MB), ESP32-S3 DevKit (16 MB) and ESP32-S3-Korvo-2 (16 MB).

## How it works

- `airflash-install` (USB, once) puts a small updater in the `factory` partition, with your Wi-Fi and a pairing token.
- Your app runs from `ota_0`.
- `airflash-flash` asks the running app to reboot into the updater, which receives the new app, checks it and boots it.
- A new app that crashes, or isn't online within 60 s, rolls back to the updater, so the board stays flashable.
- The app streams its logs from its first startup line (`ESP_LOGx`, `printf`, panic text).
- Ports: log stream on TCP 3333 and control on HTTP 8080 (your app; both changeable in menuconfig → airflash), the updater on HTTP 80.

## Commands and options

| Command | What it does |
|---|---|
| `idf.py -p PORT airflash-install` | USB, once per board: updater, layout, Wi-Fi, token, then your app over Wi-Fi |
| `idf.py airflash-flash` | build, check, flash over Wi-Fi, wait for the new app to confirm itself |
| `idf.py airflash-monitor` | `idf.py monitor` over Wi-Fi with decoding, through crashes and reboots (Ctrl+] quits) |
| `idf.py airflash-logs` | plain log stream |
| `idf.py airflash-coredump` | download, clear and decode the last crash dump (kept in `build/airflash_coredump.bin`) |
| `idf.py airflash-info` | what's running, its state, last reset, pairing, waiting crash dump, partitions |
| `idf.py airflash-find` | list the airflash boards on this network |
| `idf.py airflash-run` | when the updater is running: boot the installed app again |

| Option | Env variable | What it does |
|---|---|---|
| `--airflash-host <ip or name>` | `AIRFLASH_HOST` | use this board, without searching |
| `--airflash-token <token>` | `AIRFLASH_TOKEN` | use this pairing token instead of `~/.airflash/token` |
| `--airflash-force` | | `airflash-flash`: flash even if the checks fail |
| `--airflash-subnet <net>` | | `airflash-find`: scan this network instead of the laptop's /24, e.g. `10.0.0.0/22` |
| `-p PORT` | `ESPPORT` | `airflash-install` only: the USB port (`airflash-flash` ignores it) |

Options go after the command: `idf.py airflash-flash --airflash-host 192.168.1.50`.

The tool also runs as `python managed_components/hexcore__airflash/tool/airflash.py <command> [project]`, with
`--host`, `--token`, `--force`, `--subnet`, `--port`. `logs`, `info`, `find` and `run` need only Python 3.

## Wi-Fi

- The install takes your app's `CONFIG_EXAMPLE_WIFI_SSID`, `CONFIG_ESP_WIFI_SSID` or `CONFIG_WIFI_SSID`, else
  menuconfig → airflash → Wi-Fi. It prints which one:
  `Wi-Fi for the board: 'my-wifi' (from your app's CONFIG_EXAMPLE_WIFI_SSID)`.
- 2.4 GHz only. A dual-band router works if its 2.4 GHz band is on.
- New network or password → set it, then `idf.py -p PORT airflash-install` again.
- `sdkconfig` holds the password in plain text: don't commit it.

## Partition layout

Made at install from your app's partition table and the board's real flash size:

| Partition | Size | Holds |
|---|---|---|
| `nvs` (0x9000) | your app's, 24 KB by default | your NVS; keeps its place |
| `otadata` | 8 KB | which app boots |
| `phy_init` | 4 KB | radio calibration |
| `upd_cfg` | 16 KB | the updater's Wi-Fi and token |
| `factory` | 1 MB on 4 MB flash, else 1.5 MB | the updater |
| `ota_0` | the rest | your app |
| your data partitions | your sizes | `storage`, `fatfs`, ... |
| `coredump` | 64 KB, at the end | the last crash dump |

- Your table's app partitions, `otadata`, `phy_init` and `coredump` are ignored. Don't name a partition `upd_cfg`.
- Data partitions added, removed or resized, or an app bigger than `ota_0` → the tool says so: `airflash-install` again.
- A re-install erases data partitions that move, after a `continue? [y/N]` question. `nvs` keeps its place.

## Pairing

- The install writes a token to the board. First found: menuconfig → airflash → Pairing token, `AIRFLASH_TOKEN`,
  `~/.airflash/token`, else a new random one saved to `~/.airflash/token`.
- Needed to flash, read logs and download crash dumps. `/info` stays open, so `airflash-find` still lists the board.
- Teammates: copy `~/.airflash/token` to the same place, or set `AIRFLASH_TOKEN`. Treat it like a password.
- The token never crosses the network (challenge-response), but traffic is not encrypted: use trusted networks.
- Changed the token → `airflash-install` again. `airflash-info` shows `pairing: on` or `pairing: OFF`.

## Finding the board

- First `--airflash-host` / `AIRFLASH_HOST`, then the board remembered in `build/airflash.json` (matched by MAC).
- Else mDNS (`_airflash._tcp`), else a scan of the laptop's /24. On bigger networks use `--airflash-subnet`.
- The tool never switches to another board on its own: if the remembered one is silent, it waits for it.
- To use another board: `--airflash-host <ip>`, or delete `build/airflash.json`.
- macOS: allow your terminal in System Settings → Privacy & Security → Local Network.

## Crashes and rollback

| What happens | The board | What to do |
|---|---|---|
| New app crashes or resets before confirming itself | rolls back to the updater and stays there | `airflash-flash` explains; `airflash-coredump`, fix, flash (or `airflash-run` to retry) |
| New app not online within 60 s | rolls back, with the Wi-Fi reason below | fix the app's Wi-Fi, flash again |
| Confirmed app crashes 3 times in a row, each within 30 s of boot | parks in the updater | `airflash-info` says so; `airflash-coredump`, fix, flash |
| Confirmed app crashes later | reboots and runs again | crash text in `airflash-monitor`; `airflash-coredump` |

| Wi-Fi reason | Means |
|---|---|
| 201 | network not found: wrong SSID, router off, or 5 GHz-only |
| 2, 15, 202, 204 | wrong password |
| 210, 211 | security mode not accepted (WPA3-only?) |
| 212 | signal too weak |
| 200 | lost the router's signal |

- Crash dumps are standard ESP-IDF ELF core dumps. The board keeps one; it holds the last ~4 KB of logs before the crash.
- `A stack overflow in task <name>`: the task name is the clue (the backtrace isn't). Raise that task's stack.

## Settings

menuconfig → airflash (`CONFIG_` prefix omitted):

| Option | Default | Purpose |
|---|---|---|
| `AIRFLASH_WIFI_SSID` | empty | 2.4 GHz network, only if your app has no Wi-Fi settings |
| `AIRFLASH_WIFI_PASSWORD` | empty | its password |
| `AIRFLASH_WIFI_ENABLE` | off | `airflash_start()` joins Wi-Fi itself; only for apps without networking |
| `AIRFLASH_PAIRING_TOKEN` | empty = generate | token the install writes; 1–63 printable characters, no spaces |
| `AIRFLASH_HOSTNAME` | empty = `airflash-XXXX` | mDNS and DHCP name; XXXX = last 4 hex digits of the MAC |
| `AIRFLASH_HTTP_PORT` | 8080 | control port (HTTP) |
| `AIRFLASH_HTTP_CTRL_PORT` | 32800 | internal UDP port of the HTTP server; must differ from your servers' |
| `AIRFLASH_LOG_PORT` | 3333 | log stream port (TCP) |
| `AIRFLASH_LOG_BUF_SIZE` | 16384 (2048–65536) | log buffer in internal RAM; survives crashes, not power-off |
| `AIRFLASH_AUTO_MARK_VALID` | on | confirm a new app once online; off = call `esp_ota_mark_app_valid_cancel_rollback()` yourself |
| `AIRFLASH_CRASH_LOOP_COUNT` | 3 | crashes in a row before parking in the updater; 0 = off |

Fixed: a new app gets 60 s to get online, a crash counts toward the crash loop within 30 s of boot, each crash dump keeps the last 4 KB of logs, 3 log viewers at a time.

## Resource cost

| | Cost (ESP-IDF 5.4.3, default settings) |
|---|---|
| Static internal RAM | ~23 KB: 16 KB log buffer, 4 KB crash-dump log tail, ~3 KB other |
| Heap at runtime | ~15–17 KB (tasks, HTTP server, mDNS, sockets) |
| Flash | airflash ~10 KB, mDNS ~37 KB, HTTP server ~24 KB (if your app doesn't use it already), core dump ~10 KB |
| Ports (defaults) | 8080 (HTTP), 3333 (TCP), 32800 (UDP, localhost only) |

## Troubleshooting

| Message | Fix |
|---|---|
| `this app has no Wi-Fi settings airflash can use` / `no Wi-Fi set` | set menuconfig → airflash → Wi-Fi name and password, then `airflash-install` |
| `the board can't join Wi-Fi '...': ... (reason N)` | fix the Wi-Fi in menuconfig ([reasons](#crashes-and-rollback)), then `airflash-install` again |
| `... moves or changes size: its data will be erased` / `continue? [y/N]` | `y` if the data can go; else copy it off the board first |
| `not installed: confirming that needs a terminal` | run `idf.py -p PORT airflash-install` in an interactive terminal |
| `... is not answering on .... Check:` | go through the list; `idf.py -p PORT monitor` over USB shows why |
| `this laptop is on ..., but ... was last seen on ...` | connect the laptop to the board's Wi-Fi |
| `no airflash board found on ...` | check power and network, or pass `--airflash-host <ip>` / `--airflash-subnet` |
| `several airflash boards: pick one with --host <ip>` | `--airflash-host <ip>`; it's remembered from then on |
| `... isn't answering (rebooting, crash-looping or off?): waiting for it at ...` | wait; to use one of the listed other boards: `--airflash-host <ip>` or delete `build/airflash.json` |
| `this laptop has no airflash token yet` | copy `~/.airflash/token` from the installing laptop, or `airflash-install` from this one |
| `... was installed from another laptop (or with another token)` | copy that laptop's `~/.airflash/token`, or set `AIRFLASH_TOKEN` |
| `the image changed on the way` / `the upload doesn't match its signature` | flash again; if it repeats, something on the network alters the traffic |
| `... the board's layout has to change — run idf.py -p <port> airflash-install (USB) once` | do that: data partitions changed or the app outgrew `ota_0` |
| `the app expects its partition table at 0x..., the board's is at 0x8000` | menuconfig → Partition Table → Offset of partition table → `0x8000` |
| `the new app's airflash couldn't start (...) and the board rolled back` | one of airflash's ports (default 8080, 3333, 32800) is taken by your app, or heap is short: change the port in menuconfig → airflash, or free heap |
| `the new app could not join Wi-Fi '...' within 60 s and rolled back` | fix the app's Wi-Fi ([reasons](#crashes-and-rollback)), flash again |
| `never called airflash_start() within 60 s` | app's own network code stuck or slow: fix it, or confirm the app yourself sooner (`esp_ota_mark_app_valid_cancel_rollback()`; no rollback then) |
| `the new app did not confirm itself and the board rolled back to the updater` | it crashed: `airflash-coredump`, fix, flash |
| `crashed N times in a row within 30 s of boot: parking in the updater` | `airflash-coredump`, fix, flash (or `airflash-run` to retry) |
| `app partition is too small for binary` (build) | your table's app partition is the limit, not the board's: menuconfig → Partition Table → Single factory app (large), or a custom table |
| `the dump is from another build` | decode it with the build that crashed: `idf.py coredump-info -c build/airflash_coredump.bin` |
| `command "airflash-flash" is not known to idf.py` | symlink `idf_ext.py` into the project; the build prints the `ln -s` line |
| `invalid header: 0xffffffff` (after `erase-flash`) | the flash is empty: `idf.py -p PORT airflash-install` |
| `/reboot-to-updater failed: 404 no updater installed` | `idf.py flash` over USB removed the updater: `airflash-install` again |
| `ERROR: tool riscv32-esp-elf has no installed versions` | run `install.sh esp32s3` in your ESP-IDF folder, then `export.sh` again |
| `crash dumps are off` though `sdkconfig.defaults` turns them on | `sdkconfig.defaults` is read only when `sdkconfig` doesn't exist: use menuconfig, or delete `sdkconfig` |

## Limits

- ESP32-S3 and ESP-IDF 5.2 to 5.5 only (not 6.x yet).
- The laptop must be on the board's network (no guest networks with client isolation).
- Traffic is not encrypted: someone on the network can read the logs.
- ROM and bootloader lines show only over USB.

## Contributing

airflash is updated from time to time. Suggestions and bug reports are welcome: open an
[issue](https://github.com/karan90687/airflash/issues), or send a pull request with the fix.
