# tools/phone

The panel as a program, for working on the [phone link](../../docs/systems/phone-link.md) and the [app](../../app/android/README.md) without a panel.

| File | What it is |
| --- | --- |
| `SimPanel.h` | The panel's firmware compiled for a computer, as `web/WebPanel.cpp` compiles it, flying its simulator with the phone link attached. `tests/PhoneLinkChecks.cpp` and `replay.cpp` include it, and the app's native library includes it for the panel's readers alone (terrain regions, the navigation database, the approach pack): the app never flies it. |
| `GroundCache.h` | The phone's copy of the panel's terrain store: the chunks the panel sent, packed on the phone's storage, unpacked as they are drawn, the levels above standing in for what has not come. The app's native library includes it; `tests/GroundChecks.cpp` holds it to its checks. |
| `PanelServer.h` | The simulated panel on a UDP socket: what `firmware/panel/PhoneRadio.cpp` does on the panel. POSIX sockets. |
| `replay.cpp` | A program around the two: the simulated panel on this computer, for an emulator to connect to, or, when asked, on its network for a phone. |

## replay

`tests/run.sh` builds it as `.build/replay` with the desktop checks. By itself, from the project root:

~~~text
g++ -std=c++17 -O1 -UNDEBUG -I tests/host -I firmware/libraries/PodLink/src -o .build/replay tools/phone/replay.cpp
.build/replay
~~~

It runs on Linux, macOS and WSL. It does not build for Windows itself: `PanelServer.h` uses POSIX sockets.

| Argument | Does |
| --- | --- |
| `--port <n>` | The UDP port. 42086, the panel's, when not given. |
| `--region <file>` | A terrain region to fly over, in the layout `web/refresh/region.py` writes, not gzipped. The regions in `web/data` are gzipped: `gunzip -c web/data/terrain.bin > .build/terrain.bin` |
| `--airspace <file>` | An airspace store, such as `web/data/airspace.bin` |
| `--approaches <folder>` | The folder that holds `approach/approaches.bin`, such as `tests/data` |
| `--at <latitude>,<longitude>,<feet>,<true heading>` | Where the simulator starts, in flight. Over Seattle at 5,500 ft when not given. Its clock starts in the early afternoon there. |
| `--listen <address>` | The address of this computer to answer on. Without it, 127.0.0.1: this computer only. Any other address, such as the computer's own on the network a phone is on, or `0.0.0.0` for every network, puts the tool within reach of other computers. It then makes a pairing for that run from the system's random numbers and prints it. |
| `--seconds <n>` | Stops after that long. Otherwise it runs until Ctrl+C. |
| `--drop <percent>` | Loses about that many of every hundred datagrams, in and out, to try what the app does about it. |
| `--corrupt <n>` | Changes one bit of every nth piece of a pack or of the ground as it leaves, after its check was worked out. |
| `--flying` | Judges commands as an aircraft's own panel in flight does, while the simulator goes on flying: no pack is opened. |
| `--flying-after <seconds>` | The same from that long after the start: a pack being fetched is stopped. |
| `--hands` | Flies the flight director: the simulator is asked for the bank and the pitch the box asks for, with full power in a terrain escape. Set a target or an approach from the app and it is flown, so the path, the tunnel and an escape can be watched without a hand on the simulator. |

With no region the simulator flies over flat ground, as a panel with no card does. With one, the simulated panel serves it to the app as a panel serves its card's terrain store: the region's chunks as the app asks for them, packed and signed, water where the region has none, the levels outside its boxes refused, and its runways and obstacles as packs. So an emulator shows the app fetching its ground and its packs by itself, as it does from a panel.

The airspace store and the approach pack it is given are also what the app can fetch from it (**Settings → Data**), as from a panel's card: the store from memory, the pack from its file. Use files of your own: a pack built with NAV CANADA or openAIP data stays on your own computer and phone. That is why the tool answers on its own computer only unless told otherwise: the simulated panel's usual pairing is the same in every copy of this repository, and with it anyone on the network could fetch what the tool was given. Asked to listen wider, it never uses that pairing.

It prints the pairing text first, then one line a second:

~~~text
REPLAY port=42086 this computer only at=47.6200,-122.2600,5500,152
REPLAY pairing=TH1:TH-Panel-5581;6ahupm4cfasyzr2g;4be57ec1a0ff26a7e9ba8a624280278f;325581
PANEL PHONE connected=0 flights_s=0 pings_s=0 gap_ms=0 commands=0 refused=0 sent=0 pieces=0 chunks=0 dropped=0 phone=-
~~~

The pairing text is what the code on a panel's Phone page holds. Type it into the app, or turn it into a QR code and scan it. Off the panel the random numbers are the same every run, so this pairing never changes and is no secret. With `--listen` it is another each run, and the line `REPLAY a pairing made for this run: only who has it can connect` follows it; a tool stopped and started again then has to be paired with again, as a panel after **Forget phone**.

| Field | Meaning |
| --- | --- |
| `connected` | 1 while a phone is streamed to |
| `flights_s`, `pings_s` | Flight messages sent and pings heard in the last second |
| `gap_ms` | The longest gap between pings in the last 10 s |
| `commands`, `refused` | Commands done, and datagrams turned away |
| `sent` | Messages sent |
| `pieces` | Pieces of packs sent |
| `chunks` | Chunks of ground sent whole, water and refused ones included |
| `dropped` | Datagrams lost on purpose by `--drop` |
| `phone` | The name the phone gave in its hello |

The panel's loop runs every 8 ms, and the link takes in and sends every 4 ms, as the panel's radio task does.

The app talks to a panel at 192.168.5.1, on the panel's own network. For replay it has to be given this computer's address instead, and there is no `TH-Panel-` network to join. No page of the app asks for an address. A start from the computer gives it one, with the pairing the tool prints.

| The app runs on | Start replay with | The address to give the app |
| --- | --- | --- |
| An Android emulator on the same system as replay | nothing more | 10.0.2.2, which is the emulator's name for its host's 127.0.0.1 |
| An emulator on Windows, with replay inside WSL | `--listen <the WSL address>` (`hostname -I` inside WSL) | That address. 10.0.2.2 is Windows' own 127.0.0.1, which does not pass UDP on to WSL. |
| A phone on the computer's network | `--listen <the computer's address on that network>` | That address |

~~~text
adb shell "am start -n org.truehorizon.app/.MainActivity --es panel '<the pairing text>' --es address <this computer's address>"
~~~

Only a debug build of the app takes this start (`./gradlew :app:installDebug`). The released app ignores what a start asks for: any other app on the phone could send the same, and nothing but its owner's own touches may point it at a panel.

Checked with a UDP script on the same computer: a hello signed with another key is refused, a signed hello is welcomed, 150 Flight messages arrive in 3 s with the slower ones, a signed command is done and shows in the stream, a bad signature, a value out of range and an old counter are each refused, and the stream stops 3 s after the last ping. The app on an emulator connects to it this way and flies from it: 50 Flight messages a second, none lost. It fetches both packs from it (replay inside WSL with `--listen`, the emulator on Windows), with nothing lost and with `--drop 10 --corrupt 40`, across the tool held still for 10 s part-way, and is refused under `--flying`; the times are in [the phone link's page](../../docs/systems/phone-link.md#gaps-and-ideas). Not tried: a phone.
