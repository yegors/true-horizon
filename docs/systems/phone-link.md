# Phone link

**Status: Partial: checked on the desktop and on Android emulators, not yet run on a panel or a real phone** · Code: [PhoneLink.h](../../firmware/panel/PhoneLink.h) · [PhoneWire.h](../../firmware/panel/PhoneWire.h) · [PhoneSign.h](../../firmware/panel/PhoneSign.h) · [PhoneRadio.cpp](../../firmware/panel/PhoneRadio.cpp) · [PhoneScreen.h](../../firmware/panel/PhoneScreen.h) · [QrCode.h](../../firmware/panel/QrCode.h) · [phonelink.py](../../tools/phonelink.py) · [the app](../../app/android/README.md) · [the replay tool](../../tools/phone/README.md)<br>
Checks: `PhoneLinkChecks` runs the panel's side on a simulated panel: signing, pairing, the stream and the signature on every datagram of it, every command and every refusal, a pack fetched piece by piece, and the ground chunk by chunk; `GroundChecks` holds the codec the ground is packed with and the phone's cache of it to their checks; `QrChecks` reads the pairing code back; the app's `WireTest` reads the same example packets and checks their signatures and a chunk's, `LinkLivenessTest` sends the app what a forger would, and `PackFetchTest` holds the phone's side of a fetch to its checks; `tools/phonelink.py --check`

The panel tells a phone or tablet what it is showing, and the True Horizon app for Android draws it large, in three dimensions, and sends the pilot's taps back. The panel stays the instrument: every reading, alert, steering cue and route is worked out on the panel, by the code its own screens use. The app holds no second copy of that logic. It reads the [flight display](flight-display.md), [alerting](alerting.md), [guidance](guidance/README.md), [navigation](navigation/README.md) and [engine-out glide](engine-out.md) as messages, and asks for changes through the functions the panel's own keys call.

None of this has run on a panel yet, and the app has run only on emulators. What is checked, and what is not, is under [Gaps and ideas](#gaps-and-ideas).

## What it does

The panel hosts a Wi-Fi network of its own for one phone or tablet. The app joins it and says hello. From then on the panel streams what it shows, and the app may send commands.

**The stream.** Nine messages, each one UDP datagram, and two more for the ground:

| Message | Sent | Carries |
| --- | --- | --- |
| Flight | 50 a second | Attitude and how fast it is moving, heading, speeds, altitude, height, position, the alert on screen and the flight director's cues: everything the flight display reads |
| Nav | 2 a second | The leg, the flight plan, the approach being flown, the nearest aerodrome, airspace ahead |
| Path | 2 a second, and at once when it is rebuilt | The flight director's path to fly |
| AlertDetail | 2 a second, and at once when it changes | The alert and the line under it |
| Words | 2 a second, and at once when it changes, never more than 5 a second | What the panel writes on its flight display beyond the figures, ready to draw: the targets' heads and the TRK head, the navigation bar in every state, the GPS chip, the altimeter card's GPS setting, when each row of the alert list came up, the start-up, and what the view says with no attitude |
| Glide | 1 a second | The engine-out picture: the reach, the best field, the fields on offer |
| Status | 1 a second | The aircraft profile, the settings, the pod, the data on the card |
| Procedure | 1 a second while an approach is flown, every 4 s otherwise | The approach's fixes |
| Pack | Every 4 s for each pack, twice a second for one being fetched | What the card holds that the phone may fetch: the airspace store, the approach pack and the terrain store's runways and obstacles, each with its size and date |
| GroundStore | Every 2 s | The terrain store on the card, and how the panel is serving it to the phone |
| GroundPiece | While the phone wants ground, up to 250 a second with a pack's pieces | A piece of a chunk of the terrain store, packed ([ground](#ground)) |

Every reading carries the panel's own decision on whether it is real. The Flight message has a bit for each in `valid`, set by the same test that puts dashes on the panel's screen, and the app does not show a reading whose bit is clear. The message also gives the age of the attitude, the pod's reply, the pressure, the GPS message, the height and the accelerometer sample at the moment it was sent. [Every field](#messages)

The panel signs what it sends, and the app shows nothing the panel did not sign: a device on the network that takes the panel's address can put no reading, alert or answer of its own on the phone. [How](#signing)

The panel streams only while a phone is listening. With no phone it fills none of the stream's messages and sends none. It still answers what arrives on its port: a Welcome to a hello, a Pong to a ping, an Ack to a command it turns away at the door. One piece of work can outlast the phone, and only on the ground: a pack that was open when the phone went is read through to its end, and stays open for 30 s more ([packs](#packs)).

**Commands.** A command asks for one thing a key on the panel does: set the altimeter, set and clear the flight director's heading, altitude, speed and rate, go direct to a waypoint, fly or stop an approach, go around, declare or end a glide, drive the simulator, change brightness and volume, mark the blackbox. [The list](#cmd). The panel carries each out through the function its own key calls, and answers with what became of it:

| Answer | Meaning |
| --- | --- |
| Done | Carried out. The stream shows the change. |
| Refused | Understood, and not possible now. The answer says why in plain words, and the app shows them: "Flight director is off", "Not in the panel's database", "No approach data on the card", "Outside 25.00 to 35.00". |
| Unknown | No such command. |
| BadSignature | Not signed with this panel's pairing key. |
| BadSession | From a session that has ended. The app says hello again. |
| Stale | Older than a command already taken. |

The rules a command is held to:

- **A waypoint is the panel's own.** Direct-to, glide-to and the simulator's place name a waypoint by its identifier, its kind and where it is. The panel looks it up in its own database and takes it only when it has one of that kind and name within 2 NM of the place given. A plain point (kind 0) is taken as given.
- **An approach is the panel's own.** The command names the aerodrome, the approach's number in the panel's pack and its final course. The panel refuses when its approach of that number has a final course more than 0.5° away: the phone's copy of the pack is from another cycle.
- **The altimeter setting** is taken from 25.00 to 35.00 inHg.
- **The simulator's pause, reset, power, steering and place** are refused while the panel reads its live sensors. Steering asks for a bank within 65° and a pitch within 32°.

**Packs.** The app can fetch the two small files of the panel's card, the airspace store (about 1.4 MB) and the approach pack (about 13 MB), so they need not be carried to the phone by hand. The panel decides: it opens a pack on a signed command, refuses in flight with "Not while flying", and closes one that is open the moment the aircraft flies. The panel signs for the file it offers, its length and SHA-256, and the app fetches nothing on the word of an offer the panel did not sign. The file goes in pieces of 1,024 bytes, after every other message and never more than 250 a second, so the Flight message keeps its rate. Each piece carries a check of its own, and the whole file is checked against the signed SHA-256 before the app uses it. A fetch that is broken off goes on where it stopped. [How](#packs)

"In flight" is the panel's own judgement, from airspeed or, without one, GPS groundspeed: flying from 45 kt, landed below 30 kt, and as it was in between ([Position.h](../../firmware/panel/Position.h)). A panel that knows no speed at all cannot make it. For its first 30 s after starting, such a panel refuses with "Not yet: the panel has just started", since it may have been restarted in the air and the pod and the GPS take that long to come back. A panel that still knows no speed after 30 s is taken to be on a desk, and opens the pack. In the panel's simulator nothing flies and nothing is refused; the phone cannot put a flying panel into its simulator (the command is refused with "Not while flying").

**Ground.** The app draws the outside view from the panel's own terrain store, the 17 GB on the card, and keeps on the phone the part of it it needs. It asks for what it lacks, a chunk at a time and the nearest first, and the panel sends each chunk packed about four times smaller, signed. On the ground it fills the phone around the aircraft, coarse far and fine near, up to what the owner lets it keep; in flight the panel's own ground always comes first, and the card is read for the phone at most once every 1.5 s, and only when the flight display has asked for nothing for half a second. Until a chunk comes, the one above it stands in, so the phone always draws ground where it has any. [How](#ground)

The packs and the ground go from the owner's panel to the owner's paired phone and nowhere else. They are built from data whose licences allow the owner's own use and no passing on ([attributions](../reference/attributions.md)), so the panel sends them only to the phone that holds its pairing key, on the panel's own network, and nothing is published.

One phone at a time: the stream goes to the phone that last said a valid hello.

## On the panel

| To | On the panel |
| --- | --- |
| Pair a phone | **Settings → Phone** shows a QR code. Scan it with the app. The code holds the network's name, its password, the key that signs the phone's commands, and the panel's id. |
| Pair without the camera | The same page shows **Network**, **Password** and **Pairing key** as text to type into the app. The key is 32 hex digits, written in fours on two lines. |
| See whether the phone is connected | The card beside the code names the phone that last said hello, and reads **Connected**; **Joined. Open the app.** when a phone is on the network and the app has not said hello; **No phone connected**; **Scan the code to pair** before any phone has paired; **The app is another version**, in amber, when a phone is on the network and its app speaks another version of the messages than this firmware; **Network starting**; **Network did not start**, in amber; or **Storage unavailable**, in amber, when the pairing could not be saved. |
| See how the link is doing | **LINK** on the same page: Flight messages out and pings in each second, the longest gap between pings in the last 10 s, and commands done and refused since power-on. Refused counts every datagram turned away, so a command sent again counts again. |
| End a pairing | **Forget phone**, then **Confirm forget**. Before any phone has joined the key is **New code**, for a code seen by someone it should not have been. The panel makes a new password and key, stops the stream at once, and starts its network again under the new password. The code on the page changes, and the phone must scan it again. **Cancel**, or any other key, withdraws the confirm. |
| Read the link over USB | `p` ends with one `PANEL PHONE` line, below. `8` opens the page. [Diagnostics](../guides/diagnostics.md#panel-commands) |

The `PANEL PHONE` line of `p`:

| Field | Meaning |
| --- | --- |
| `ap` | 1 when the network is on the air and the panel is listening on its port |
| `stations` | Phones joined to the network |
| `network` | Its name |
| `starts`, `failures` | Times the network has come up, and tries that failed |
| `up_ms` | Time since it last came up; -1 before it has |
| `connected` | 1 while a phone is streamed to |
| `flights_s`, `pings_s` | Flight messages sent and pings heard in the last second |
| `gap_ms` | The longest gap between pings in the last 10 s |
| `commands`, `refused` | Commands done, and datagrams turned away, since power-on |
| `pieces` | Pieces of packs sent to the phone since power-on |
| `other_version` | The version of a hello in the last 10 s that was not this firmware's; 0 when there has been none, or a phone has connected since |
| `sent`, `received`, `unsent` | Datagrams sent, heard, and those the radio would not take |
| `stack_free` | The least the radio task's stack has had to spare, in bytes |
| `internal_free_kb` | Free internal memory now |

Each time the panel starts its network, or tries to, it prints `PANEL PHONE network=<name> started=<1 or 0> at_ms=<panel clock>`.

### In the app

| To | In the app |
| --- | --- |
| Pair | The first start opens **Pair with the panel**. **Use the camera**, point it at the code, and tap **Connect** when the phone asks whether the app may join the panel's network. The phone asks once for each panel. |
| Pair without the camera | **Enter by hand**: the network, the password and the pairing key, typed on the page's own keys. |
| Come back | Nothing. The app keeps the pairing, joins the panel's network again at its next start, and again when the panel comes back in reach. |
| See how the link is doing | **Menu → Settings → Link**: the round trip, Flight messages a second, messages lost in the last minute, the longest gap, and the panel's own frame rate and free memory. **Settings → Display → Delay from the panel** puts the figures on the flight display. |
| Bring in your own data | **Settings → Data**: **Add a file** or **Add a folder** takes a terrain region, the airspace store, the approach pack or the store's runways and obstacles from a cable, a card or any folder the phone can open. The app downloads nothing from the internet. A region is drawn where the phone has none of the panel's own ground. |
| Fetch the packs from the panel | Nothing: on the ground, a few seconds after the panel is connected, the app fetches each pack the panel's card has that differs from the one it last fetched, one at a time: the runways, the airspace store, the obstacles and the approach pack. **Settings → Data** shows, beside what the app has, what the panel's card has: the airspace store with its size and the day it takes effect, the approach pack with its size and cycles, the runways and obstacles with the day their store was built. **Fetch** brings one over by hand; the line above says how far it has come, and then "Airspace fetched from the panel: 1 MB." or why not, in the panel's own words: "The panel said: Not while flying. The airspace store was not fetched." A fetch the app started by itself says nothing when it is refused, and is tried again two minutes later. **Stop** breaks it off and keeps what came; the key then reads **Go on**. **Remove** throws away what was kept. **By themselves** / **By hand** switches the fetching by itself. |
| Have the panel's ground | Nothing: it comes as it is needed. **Settings → Data → Ground on this phone** says how much is here, and whether more is coming and how fast. **Keep 2 GB** sets how much the phone may keep: 512 MB, 1, 2 or 4 GB, or all of the store (about 4 GB). **Clear** lets go of it all; it is asked for again as it is needed. |

## How it works

[PhoneLink.h](../../firmware/panel/PhoneLink.h) is plain C++ with no radio in it, so the panel, the desktop checks and the simulated panel all run the same code. Two tasks share it. The drawing loop fills the messages once a frame and carries out the commands. The radio's task ([PhoneRadio.cpp](../../firmware/panel/PhoneRadio.cpp), core 0, a pass about every 4 ms) takes datagrams in and sends what is due.

### The network

The panel has one radio. It is a station on the sensor pod's network, on channel 6 ([the pod link](sensors.md#the-pod-link)), and it hosts the phone's network beside that, on the same channel.

| Part | What it is |
| --- | --- |
| Name | `TH-Panel-` and the last four digits of the panel's id |
| Security | WPA2, with a 16-character password. The password has no 0, O, 1, l or i, so it can be read aloud and typed. |
| Panel's address | 192.168.5.1. Phones are given addresses in 192.168.5.x. The pod's network is 192.168.4.x, so the panel always knows which of the two a datagram is for. |
| Port | UDP 42086 |
| Phones | Two may join: one phone, and room for it to come back under another address before the radio has let the first go. |

Adding the network changes the radio's mode, and a join to the pod that is under way at that moment is dropped. So the panel adds it only when that costs the pod link nothing: once the pod is answering, or when no pod is paired, or when a paired pod has been silent for 8 s. A start that fails is tried again every 5 s. A network the radio drops and does not bring back in 3 s is started again.

### Pairing

At its first start the panel makes an id (six hex digits), a password and a 16-byte secret from the radio's random number generator, and keeps them in its settings. The id never changes. The code on the Phone page is this text as a QR code (version 5, error correction level M):

~~~text
TH1:<network>;<password>;<secret as 32 hex digits>;<panel id>
~~~

The app keeps the text. The name and password are for joining the network, the secret is for signing, and the id names the panel. **Forget phone** makes a new password and secret, so a phone holding the old ones can neither join nor command.

### Hello and the session

The app sends a signed Hello every 400 ms until the panel answers. The panel checks the signature and answers with a Welcome:

Every Hello carries a random number of the app's own, new each time (`nonce`), and the Welcome carries it back. A Welcome that says Challenge or gives a session is signed with the pairing secret. The app takes a Welcome only when it names the hello the app last said and, for those two, when the signature is the panel's. So a Welcome somebody made up gives the app no session, and neither does the panel's own from an earlier day, sent again: it names another hello.

- **Signed with this panel's secret, for the first time:** the Welcome says Challenge and carries a random number. The app says hello again at once with that number in it. This shows the hello is being said now: one recorded earlier and sent again by someone else on the network carries an old number, or none.
- **Signed, and carrying the number the panel gave within the last 2 s:** the Welcome carries a session, a random number that is never 0. The stream goes to the address and port the hello came from. The panel keeps the phone's name for the Phone page. The number is used once.
- **Not signed with this panel's secret:** the Welcome says BadSignature and its session is 0. Nothing is streamed. The app takes this to mean the panel has forgotten it. This Welcome is not signed: the two share no secret to sign it with.
- **Of another version:** the Welcome says BadVersion. The header, and the numbers of Hello and Welcome, are the same in every version, so each side knows the other for what it is. The panel's Phone page reads **The app is another version** for as long as such hellos keep coming and for 10 s after the last, and the app says "This app and the panel's firmware are different versions. Update the older one."

One number serves every hello that asks within 2 s, so hellos sent again by someone else cannot keep changing it under the phone.

A hello from a phone the panel heard within the last 3 s keeps the session it has. After a longer silence the hello starts a new session: commands still waiting from the old one are dropped, and the command counter starts again.

The app's counter starts from the phone's clock when the app starts and only ever goes up, through every break and every new session. A command sent after a short break is then never lower than one the panel took before it.

### Signing

Everything that is acted on or shown is signed, in both directions. A signature is 8 bytes at the end of the message: the first 8 bytes of the HMAC-SHA-256 of every byte before them, which is the header (type, sequence, size) and all the fields. The side that checks works out the same 8 bytes and compares them without stopping at the first difference, so the time taken says nothing of where they differ. [PhoneSign.h](../../firmware/panel/PhoneSign.h) is SHA-256 and HMAC written out with no library; the app uses Android's own.

| Message | Signed under | And held to |
| --- | --- | --- |
| Hello, Command, Fetch, Want (from the app) | The pairing secret, 16 bytes | The panel's challenge, the session and a counter that only rises ([Hello](#hello-and-the-session), [Commands](#commands)) |
| Welcome | The pairing secret | The `nonce` of the hello it answers |
| Flight, Nav, Path, Glide, Status, AlertDetail, Procedure, Words, Pack, GroundStore | The session's key | The panel's clock in it (`panelMs`): none older than the newest of its type already taken |
| Ack | The session's key | The counter of the command it answers |
| Pong | The session's key | The `nonce` and time of a ping the app sent, once |
| Chunk, GroundPiece | Not signed one by one | A file's pieces to the SHA-256 in its signed Pack; a chunk's to the chunk's own signature ([Ground](#ground)) |
| Ping | Not signed | It asks for the clock and keeps the stream coming, and nothing else |

**The session's key.** When a Welcome gives a session, both sides make the key for it: all 32 bytes of the HMAC-SHA-256, under the pairing secret, of the eight bytes "THS1" and the session's number, little-endian. Everything the panel sends from then on is signed under that key, as the datagram leaves the radio's task. The session is in no message of the stream, and does not need to be: a message recorded in one session carries a tag made under another key than the next session's, and fails there. A session's number is 32 random bits, so a recorded message fits a later session one time in four thousand million.

**What the app does with a tag.** The receiving thread checks it before anything reads the message. One that fails is dropped: it is not shown, it answers no command, and it does not count as hearing the stream, so forgeries cannot hold up a link whose panel has gone. The app counts them (`badTags` in [PanelLink.kt](../../app/android/app/src/main/kotlin/org/truehorizon/app/link/PanelLink.kt)); the count is 0 on a network with nobody else on it. A message that passes is then held to its turn: the panel's clock is inside what is signed, so a signed message recorded earlier in the same session and sent again is older than the one the app holds, and is dropped and counted apart (`outOfTurn`). A Flight message is stamped as it leaves, and must be later than the last; the slower messages are stamped when the panel's frame filled them, and the same stamp is taken again.

**The answers.** An Ack is signed under the key of the session the command named, so a phone told BadSession, whose session the panel no longer has, can still believe it. An Ack that says BadSignature is not signed, and the app does not take it: whoever sent that command does not hold the secret. A Pong carries back the ping's random number and its time, and the app takes one only for a ping it sent in the last two seconds, and only once: the panel tells anyone the time and signs it for whoever asks, so the tag alone would not say the ping was the phone's. With no session the panel has no key, and its Pong goes with an empty tag, which the app drops without counting.

**Why 8 bytes.** A tag cannot be tried anywhere but on the app or the panel themselves: there is nothing to test a guess against without the key, and the key is found only by trying all of a 128-bit secret. A forger has to send a guess as a datagram and be right in one of 2^64. At ten thousand datagrams a second, more than the radio carries, half of them are tried in thirty million years, and every miss is counted. The other 24 bytes of the HMAC would be over a kilobyte a second more on the air and stop no one.

**What it costs the panel.** The key is made once for a session (six blocks of SHA-256) and kept ready with HMAC's two opening blocks already hashed, so a Flight message costs seven blocks in place of nine. On a desktop (Apple M3, the firmware's own code at -O2) one Flight tag takes 1.65 µs, a Words message 3.5 µs, and a whole second of the stream at its busiest (50 Flight, 5 Words, 4 Pong and the rest) 0.13 ms. The panel's ESP32-P4 is taken to be about fifty times slower on this code (a tenth of the clock, a fifth of the work per cycle): about 90 µs for a Flight message and 7 ms in each second, under 1 % of the radio's core. That is an estimate; on the panel it is unmeasured ([gaps](#gaps-and-ideas)). The secret the key was made from is compared each time, so after **Forget phone** nothing more is signed for the phone that was forgotten.

**Who is heard.** The panel takes a ping as the phone's only when it comes from the address and port its stream goes to, the ones the welcomed hello came from. A device on the same network can forge those, so a ping is trusted with nothing but keeping the stream coming: a pack is kept open only by what the phone signs, a command with a new counter or a Fetch with a new counter. The app, for its part, reads only datagrams that come from the panel's address and port, and of those only what the panel signed.

### Commands

A Command carries the session from the Welcome and a counter that goes up by one for each new command. The app sends it at once and again every 120 ms, with the same counter, until an Ack with that counter arrives. It gives up after 2.5 s and tells the pilot "No answer from the panel". One command is in the air at a time; the next waits for the first to be answered.

What the panel does with one, in this order:

| The command | The panel |
| --- | --- |
| Is not signed with the pairing secret | Answers BadSignature |
| Carries another session, or there is none | Answers BadSession |
| Has the counter of the last one taken | Sends that one's answer again if it has been carried out, and nothing if it is still waiting. It is not carried out twice. |
| Has a lower counter | Answers Stale |
| Arrives while 8 are already waiting | Says nothing. The app sends it again. |
| Otherwise | Queues it. The drawing loop carries it out on its next pass, as the panel's own key would, and the Ack goes out ahead of the stream. |

### The stream

Once a frame, after the panel has settled what its screens will show, the drawing loop copies the same values into the messages. The radio's task sends them on a schedule: the Flight message every 20 ms, and each slower message as it falls due.

The drawing loop turns about 17 times a second over terrain, and the horizon on the phone must not wait for it. So the radio's task reads bank, pitch, turn rate and load straight from the cabin's attitude sensor for each Flight message, and applies the panel's own rule for whether there is an attitude: a sample newer than 500 ms. The other readings in the message are the last frame's. Each Flight message gives `bankRate` and `pitchRate`, worked out from one message to the next, so the app can draw between messages.

Each type of message counts its own `sequence`, so the app can tell how many it missed.

**Words.** Where the panel writes a sentence or a head ("Leg lost · wings level", "NAV 236°", "640 FT SHORT", "NO POSITION"), the app is not sent the figures to write its own from: it is sent the panel's words, each with its tone. On the panel each of these is composed by one function and drawn by another, and the link sends what the composing function returns, so there is one copy of the rule and the two screens cannot come to say different things.

| What | Composed by | Drawn by |
| --- | --- | --- |
| The targets' heads | `speedHead`, `headingHead`, `altitudeHead` (FlightScreen.h) | `drawHead` |
| The navigation bar | `navBarWords` (FlightScreen.h), with `positionWords` | `drawNavPanel` |
| The bar while an approach is flown | `approachBarWords` (ApproachScreen.h) | `drawApproachPanel` |
| The view with no attitude | `viewWords` (FlightScreen.h) | `drawFlight` |
| The start-up in the bar | `stepBoot` (BootScreen.h) | `drawBootStatus` |

A tone is a name, not a colour: the app has its own palette for each. Three tones are not one colour, and say so: Reaching (ice turning green by the head's own `speedLit`, `headingLit` or `altitudeLit` in the Flight message), Escape (amber turning red by the Flight message's `boxUrgent`) and Flashing (amber and faint in turn, 350 ms each). The words are composed at most five times a second, and only while a phone is listening; when any of them changes the message goes at once, and otherwise twice a second.

The words of the engine-out notice are not here because the Glide message already carries them whole: `notice`, how long ago it was said (`noticeAge`; the panel shows it for 8 s, and only while no alert is up), and whether it is a caution, which is amber, or news, which is white in a green edge.

### The two clocks

Four times a second the app sends a Ping with its own clock in it and a random number. The panel's Pong sends both back with the panel's clock, signed, and the app takes it only for a ping it sent ([signing](#signing)): a pong made ready beforehand, to tell the app a false time, answers no ping. The round trip is the app's clock now less the time in the Pong. The app takes the panel's clock to have read what the Pong says half a round trip ago. It keeps the last 32 round trips, 8 s of them, and uses the one that took the least time: the less a ping waited on the way, the more exactly it tells the panel's clock.

With the clocks matched the app knows how old a message is: the panel's clock now, less the clock the message was stamped with as it left. The app's latency readout, when it is switched on, shows that age beside the best round trip, the Flight messages a second, the messages missed in the last minute and the longest gap between two in the last 10 s.

### Old data and silence

| When | What happens |
| --- | --- |
| The attitude is older than 250 ms | The app shows no attitude and no outside view: the **ATTITUDE** flag, the panel's caution, with *The panel's attitude is too old to show* under it. The age is the one the message was sent with, plus the time since the message arrived. |
| No Flight message for 1.5 s | Every reading goes. The tapes read **NO DATA** and the display says "No data from the panel". |
| The panel's frame is older than 1 s | The panel's radio goes on sending the attitude while its drawing loop is held up, and every other reading in a Flight message is then the last frame's. The message says when that frame was drawn. Past a second every reading but the attitude goes as above, and the display says "The panel has stopped updating". |
| A Nav, Path, Words or alert-line message is older than 1.5 s, a Glide or Status message older than 3 s, a Procedure message older than 3 s (12 s when it holds no steps) | What it carried is no longer shown: three of its own periods without one. |
| A message is not signed by the panel in this session | It is dropped and counted, whatever it says: nothing made up by another device on the network is shown, and none of it keeps the link up. |
| A Flight message arrives that is no later, by the panel's clock in it, than the last one taken | It is dropped: a late or repeated datagram, or one recorded and sent again, never replaces a newer one. The same holds for each slower message against the last of its type. A panel that restarted gives a new session, and the app begins again with whatever that session sends first. |
| Between two Flight messages | The app carries bank, pitch and heading forward by their rates, for the attitude's age and never for more than 100 ms. |
| No Flight message for 2 s | The app calls the panel lost, answers the commands still waiting with "The panel stopped answering", forgets every message it holds and says hello again every 400 ms. Only the stream counts: the panel tells anyone the time, so an answered ping does not say there is a session. A panel that restarted is greeted again and streams within a few seconds. |
| A new session, or the link lost | Every message held is forgotten, so nothing from before the break is shown after it. |
| The panel hears nothing for 3 s | It stops filling and sending messages. A hello starts a new session. |
| **Forget phone** | The stream stops at once and the old secret signs nothing. |

Anything the panel takes from the phone counts as hearing it: a hello, a ping or a signed command of the session.

### Packs

The airspace store and the approach pack are built on the owner's computer and copied to the panel's card ([the SD card](../guides/the-sd-card.md)). The phone needs the same two files, and can fetch them from the panel.

| Step | What happens |
| --- | --- |
| The panel says what it has | A Pack message for each of the two, every 4 s: none, or its size, and for airspace the days it takes effect and runs out, for approaches its cycles and build date. |
| The app asks | **Fetch** sends the command PackOpen, with a random number of the app's own in it. The panel refuses in flight ("Not while flying"), just after starting with no speed known ("Not yet: the panel has just started"), with no such file ("No airspace store on the card"), or when the card will not be read. One pack is open at a time. |
| The panel reads the file through | 32 KB each pass of its drawing loop, for the file's length and SHA-256. The Pack message says Preparing and how far it has read. A file read through before, and not changed since, is ready at once. A reading broken off, by the phone stopping or another pack being opened, is taken up where it stopped when the same file is opened again. |
| The pack is ready | The Pack message says Ready and carries the hash and the app's number from the PackOpen. Like the rest of the stream it is signed under the session's key. The app takes the offer only when the signature is the panel's and the number is the one it sent, so an offer someone else made up, or one recorded another time, is not taken. The first four bytes of the hash are the file's `tag`: every request and every piece names the file by it, so pieces of two files are never mixed. |
| The app asks for pieces | A signed Fetch names up to 128 pieces: the number of the first, and a bit for each one wanted. It carries a counter that rises with each; the panel takes one only from the phone's own address, and only when its counter is higher than the last, so one recorded and sent again does nothing. It is not answered; the pieces are the answer. |
| The panel sends them | The drawing loop reads the pieces wanted from the card, 8 a pass at most, into a queue of 32. The radio's task sends one Chunk each pass, after the Flight message and everything else that is due, and never sooner than 4 ms after the last: 250 pieces a second at most, about 250 KB. |
| The app checks each piece | Its CRC-32, its length (a piece is 1,024 bytes, and the last what is left) and its tag. A piece that fails is not kept. When the last piece asked for arrives, or none has come for 250 ms, the app asks again from the first piece it still lacks. The pieces are not signed: a piece someone else slipped in passes these checks only to fail the next one. |
| The app checks the whole | When every piece has come, the file is read once more and its SHA-256 compared with the one the panel signed for. Then it is looked at as a file brought in by hand is. Only then does it replace the pack the app had. A file that does not match is thrown away, and fetched once more with the panel reading its file afresh. |
| The end | The app sends PackClose. Without it, the panel closes a pack when the phone has signed nothing for 30 s: no command and no Fetch. Pings do not count. A pack still being read through is first read to its end, whether or not the phone is still there, so the reading is never left half done; then the 30 s run. |

**Broken off.** The app writes the pieces into a file of its own beside its packs, with a note of the file's hash and which pieces have come. When the link drops it waits, opens the pack again when the panel is back, and asks only for what is missing. When the app itself was shut, the key reads **Go on** at its next start. The note is only good for the file with that hash: when the panel's file has changed, the fetch starts from nothing. The pack the app had stays in use until the new one is whole and checked.

**In the app, the disk has a thread of its own.** The Flight messages and the pieces arrive on one thread. It checks each piece and notes it in memory, and hands it to a second thread that does all the writing, the saving of the notes, the syncing to disk and the last check of the whole file. So a slow write, or the sync when a fetch is stopped, never holds a Flight message up. Nothing of it is done on the thread that draws the page either: what the page shows of a part-fetched pack is what the writing thread last found.

**What it may cost.** With no pack open and no phone listening, nothing. In flight, nothing once the panel knows it is flying: it will not open a pack then, and closes an open one in the next pass of its drawing loop. The two cases where the panel cannot know are above: its first 30 s with no speed known, when it refuses, and a panel that never learns a speed, which it takes for a desk. A pack open when its phone goes is read through to its end and closed 30 s later; a card read of 32 KB a pass for at most the length of the file, on the ground. The radio's task signs each Pack message as it goes, as it signs the rest of the stream. On the ground, the card is read in the drawing loop, a few kilobytes a pass, and no file is held open between passes, so a new file sent to the card or the card handed to a computer finds it free. The radio's task never touches the card.

### Ground

The panel's terrain store ([terrain awareness](terrain-awareness.md), [the SD card](../guides/the-sd-card.md)) is 128,711 chunks of 256 by 256 heights over North America, 16.9 GB on the card. The phone never needs it all at once, and never goes without:

| Step | What happens |
| --- | --- |
| The panel says what it has | A GroundStore message every 2 s: the store's `tag` (a CRC-32 of its description and, in a sealed store, its list of files: another store on the card has another), whether it is Ready, its levels and build date, and whether the panel is sparing its card (in flight). |
| The app keeps a store of its own | Under its own folder, one folder for each tag: each chunk as the panel sent it, packed, in a file of its own, and an index of what it holds, water and chunks no store can have included. The ground kept from before is drawn the moment the app starts, before any panel is heard. When the panel's store has another tag, the app turns to it, but lets go of the old one only once a chunk of the new one has passed the panel's signature. The GroundStore that names a store is signed too, since version 5; the app still waits for the chunk, so the ground it kept is given up only for ground it has. Until then the app does not remember the new store as its own. |
| The app asks | A signed Want names up to 16 chunks, most wanted first, and for a chunk part-come only the pieces it lacks (the first, and a bit for each of the next 64). Each Want replaces the last, carries a counter that rises with each, and is sent when the list changes and every second while it has any. What is wanted first: what the outside view, the map and the runways are waiting for now, nearest first; then the ground around the aircraft (in flight, where it will be in two minutes), each level as far out as the others in widths of its own chunks, so the coarse levels reach far and the fine ones near, and only where the level above has land. Each level goes on outward from where it got to, ring by ring, so a long flight does not search the same ground again. When the phone holds what the owner allowed, the finest farthest are let go first (levels 4 to 7, about 60 MB for all of North America, always stay), and from then on only ground nearer than the nearest let go is asked for, so the phone never fetches what it would throw away. That limit is set only by a trim that let something go, and kept for the store across starts; it is lifted when the phone has room again (a larger allowance, or a Clear). A partly drawn tile asks again every 5 s for what it lacks. Across 180° the outside view and the map ask for the chunk on the world that holds the ground there, wrapped by its samples, as the cache reads it: 360° is not a whole number of chunks (1687.5 at level 0). |
| The panel reads and packs | On the card's own task, between the flight display's reads, which always go first: a chunk the display's cache holds is taken from it, and any other is read from the card. In flight, or when the panel cannot tell (packs' rule, above), a chunk is read from the card for the phone at most once every 1.5 s and only when the display has asked the card for nothing for 500 ms, and made at all at most every 250 ms. A chunk that needs the card when the card may not be read does not hold up the next on the list, which the display's cache may have. When the display asks for a chunk while one is being read for the phone, the phone's is put aside, read, and packed at the next turn. The packing runs at the lowest priority on its core, below the attitude sensor, the radios and the display's terrain builder. The chunk is packed ([TerrainCodec.h](../../firmware/panel/TerrainCodec.h)), its heights' CRC-32 taken from a sealed store's own sums (worked out only for a store without them), and its SHA-256 worked out once; it is kept in one of six slots, two ahead of the radio at most. |
| The panel sends | The radio's task sends one piece a pass, taking turns with a pack's pieces, after everything else that is due and never sooner than 4 ms after the last: 250 pieces a second in all. A chunk the store has none of goes as one piece that says Water; one the card could not read, as Failed, which the app asks for again 15 s later and the panel then reads again; one no store can have, as Refused. A chunk sent whole and asked for again is sent again: its pieces were lost. The signature is made as a chunk is sent, under the pairing as it is then: a phone paired afresh is never sent a chunk signed for the one before. |
| The app checks | Each piece's CRC-32, its length and place, and that it is of the store the app has open. When all the pieces of a chunk have come, the panel's signature: a chunk is signed, not each piece. It is the HMAC-SHA-256 under the pairing secret, cut to 8 bytes, of 60 bytes, little-endian: "THG1", the level, the kind and two zero bytes; the row and column (u16); the store's tag, the packed length and the heights' CRC-32 (u32); the SHA-256 of the packed chunk; four zero bytes. Then it is unpacked and its heights' CRC-32 must be the one the panel gave. Only then is it written, under another name and renamed into place, and noted in the index. A chunk that fails any of it is asked for again. A chunk read back from the phone's storage is unpacked and held to its CRC again, and one that fails is forgotten and asked for again. |
| The app draws | From the phone's store, unpacking each chunk as it is read and keeping the last 144 unpacked (18 MB). Where a level's chunk is not here, its samples come from the level above, as the panel's do, and the tile is built again in place when the chunk comes. A tile is split into finer ones only where the finer chunk is here; until then the coarser tile stands. Where nothing is known yet, nothing is drawn. |

**Packed.** Heights are even metres with a water bit, and the ground is smooth: each height is foretold from six of its neighbours already sent, and the difference coded in an adaptive Golomb-Rice code chosen by how busy the ground is around it, with runs where it is flat and the water as runs of its own. Nothing is lost. On the Seattle region it is 3.87 times smaller, about 33 KB a chunk of land, and a chunk of flat ground or open water is a few hundred bytes; the whole store would be about 4 GB. A chunk takes about 0.7 ms to pack or unpack on a computer. The unpacker trusts nothing it is given: it reads no byte past the end, fails on anything this packer could not have made, and every length short of the whole fails.

**What it costs the panel.** Memory: about 1 MB of PSRAM, taken when the phone first asks, and nothing in internal memory. On the ground the card is read for the phone between the display's reads, about seven chunks a second at most, which is what the link can carry. In flight, the card at most once every 1.5 s and only when the display has left it alone for half a second; the packing on the card's core at most four times a second (how long each takes on the panel's core is not yet measured), at the lowest priority there is, so anything else on that core that is ready to run goes first. A chunk the codec cannot make smaller (noise) is given up on as soon as it is no smaller, and sent as it is. Memory that could not be had is tried for again a minute later.

### Without a panel

[SimPanel.h](../../tools/phone/SimPanel.h) is the whole panel as a program: the firmware compiled for a computer, as [the web showcase](../../web/README.md) compiles it, flying its [simulator](simulator.md) with the phone link attached. [PanelServer.h](../../tools/phone/PanelServer.h) puts it on a UDP socket as the radio's task does on the panel. Two things use them:

- **The desktop checks.** `PhoneLinkChecks` is the app's side written out by hand against the simulated panel.
- **The replay tool.** `tools/phone/replay.cpp` runs it on a computer, for an emulator or, when asked, a phone on the same network. [tools/phone](../../tools/phone/README.md)

Off the panel the random numbers are the same every run, so the simulated panel's pairing never changes and is no secret. For that reason the replay tool answers on its own computer only (127.0.0.1) unless it is given another address to listen on, and then it makes a pairing for that run from the system's random numbers and prints it: whatever pack it was given to serve is within reach of the network only for who can read its output.

The simulated panel serves packs as a panel does: the approach pack from its file, and the airspace store from the bytes it was given. With a region loaded it serves the region as its terrain store: its chunks, water where the region has none of its own, Refused outside its boxes, and its runways and obstacles as their packs. The replay tool can lose datagrams, spoil pieces and judge itself in flight, to try what the app does about each.

## Gaps and ideas

The [phone companion proposal](companion.md) covers an iOS client, a read-only display for third-party attitude sources such as Sentry if supported, and local camera and audio experiments. These requests leave the current Android link unchanged.

**The link first ran on a panel on 2026-12-10**, with a phone paired and taking the stream beside the pod's link, for a few minutes on the bench. That first run found three faults, all fixed:

- **The pairing code could not be read.** `QrCode.h` had a helper named `bit`, which `Arduino.h` defines as a macro, so on the panel every format module of the code was dark. `QrChecks` now runs with that macro defined, and the code captured from the panel's screen decodes with the app's reader.
- **The card was never mounted,** and
- **the panel restarted every nine seconds once a phone was streaming.** Both were the radio's share of internal memory: 14 KB was left of it, against the 25 KB this page set as its target. 78 KB is left now, and the panel does not send when it runs short ([performance](../design/performance.md#internal-memory)).

The following is still unmeasured:

- **The pod link beside it,** beyond a first look: with a phone streaming, the `POD link` line read a round trip of 9 ms and no outages over a few minutes on the bench. Not compared with the same panel without the phone's network, and not in a cabin.
- **Internal memory over a long run.** 78 KB of DMA-capable memory was free with the pod and a phone connected and the card's stores loaded, and 57 KB was the largest piece with the simulator over terrain ([performance](../design/performance.md#internal-memory)). Its lowest point over hours, and during a pack fetch, is unmeasured. Proof: `dma_least` in `Q`, and `unsent` in the `PANEL PHONE` line, which counts messages held back for want of it.
- **The panel's frame rate** with a phone streaming, which now includes composing the Words message five times a second. Proof: `PANEL DRAW` with and without.
- **The stream's gaps on the air.** The panel sent 49 Flight messages a second to the phone with none held back; the longest silence between the phone's pings in ten seconds was 273 ms. What the app counted as missed was not read. Proof: `flights_s` and `gap_ms` on the panel, and the app's own count of missed messages.
- **Range**, and how the link does in a metal cabin.
- **The station and the network together,** beyond the bench: the panel's radio is a second chip, an ESP32-C6, that the ESP32-P4 drives over a hosted link. As a station to the pod and an access point to a phone at once it ran for minutes, not hours.
- **A fetch on the panel.** Packs have been fetched from the simulated panel only. On the panel, unmeasured: the frame rate while the card is read for a fetch (proof: `PANEL DRAW` with and without one), the pod link beside 250 pieces a second on the same channel (proof: the `POD link` line's outages and round trip during a fetch), `flights_s` during one, and how long the card takes: the figures below are from a computer's disk.
- **No real phone.** The app has run on Android emulators only: against the simulated panel inside it, and against the replay tool across a network (50 Flight messages a second, none lost, a round trip of 1 to 2 ms). Joining a panel's Wi-Fi, reading a real code with the camera, the phone's permission prompts, pinning, heat and battery handling have not been exercised.

**Packs, as measured** on an emulator fetching from the replay tool across the computer's network. The approach pack is the owner's own, 12.6 MB; the airspace store is one made for the test, of the full store's size and layout, 1.43 MB, since the full store was not on the computer. The emulator's clock runs a little slow, so it counts 53 of the panel's 50 Flight messages a second.

| Run | Airspace, 1.43 MB | Approaches, 12.6 MB | Flight messages while fetching |
| --- | --- | --- | --- |
| Nothing lost | 5.3 to 6.7 s over nine fetches | 47 to 50 s over six with the hash known, 50 to 54 s over three with the file read through first | 53 a second on the emulator's clock, as before the fetch. The panel counted 50 sent in each of 72 s with pieces going, and 48 to 50 in each of 138 s without. |
| 1 datagram in 10 lost each way, 1 piece in 40 spoiled | 8.2 s, 34 pieces refused and fetched again | 74 s, 311 pieces refused and fetched again | 47 a second (the tenth lost); longest wait 142 ms |
| The panel stopped for 10 s part-way | | Went on from 4.2 of 12.6 MB when it came back; the file whole and right | |
| The app shut part-way | | **Go on** at the next start, from 4.6 of 12.6 MB; the file whole and right | |
| The panel's file changed part-way | | Every piece passed its own check, the whole did not match, and it was fetched again: the file the app kept is the changed one, whole | |
| The panel in flight | "The panel said: Not while flying. The airspace store was not fetched." | Stopped as it flew, with what came kept | |

In every run the file the app ended with has the SHA-256 of the file the panel had.

**The same runs after the review's changes** (the signed offer, the writing thread in the app, the Words message in the stream), on the build as it is now. Nothing lost: the airspace store in 5.8, 5.8 and 6.0 s, the approach pack in 50.3 and 51.4 s with the file read through first. One datagram in 10 lost each way and one piece in 40 spoiled: the airspace store in 8.0 and 9.4 s with 33 and 36 pieces refused, the approach pack in 69.8 and 74.7 s with 313 and 318 refused. The app shut part-way went on from 2.1 and from 3.7 of 12.6 MB at its next start. The tool held still for 10 s part-way: the fetch went on by itself when it came back, 58.5 s in all. Stopped with the key at 4.2 MB, and gone on. The panel in flight stopped a fetch with 5 MB kept, and refused the next. Each file ended with the panel's SHA-256. The file changed part-way was not run again. The slowest single write was 144 ms and the slowest save of the notes 35 ms, both on the writing thread. While pieces came in the runs with nothing lost, the longest wait for a Flight message was 59 to 340 ms; in the quiet stretches just before them it was 78 to 507 ms. On this emulator a fetch cannot be told from none.

**The longest wait for a Flight message** is the figure that did not come out clean. With no fetch the emulator showed waits of 109 to 158 ms in stretches of 18 to 66 s, and 191 ms in one of 318 s. During the airspace fetches the longest was 30 to 305 ms, and during the approach pack's 82 to 373 ms: in twelve of seventeen fetches no longer than without one, in five longer. In one fetch with a wait of 264 ms no piece arrived for that long either, and the slowest the app took to check and write a piece was 72 ms, so the wait was not the app's handling of pieces. Whether it was the emulator, the computer's network under it, or the tool sending is not known, and whether a fetch lengthens waits on a phone is unmeasured. A fetch only happens on the ground.

**What the screen checks do and do not show of the words.** `RenderScreens` draws every screen, and they are what proves the panel's picture did not change when composing was split from drawing. The frames it draws reach these: the heading, follow-leg, altitude, approach-path, held-pitch, lost-leg and best-glide cards, the off-altitude amber and both capture lines along a card's foot; the bar with the nearest aerodrome and its GLIDE mark, with no position yet, with a leg (ETA, TURN, THEN, FROM LAST POSITION, dead reckoning, the glide's figure), every position line; every state of the approach strip, the flashing minimums among them; the dark view at start-up, ATTITUDE ALIGNING in a turn and the ATTITUDE flag. They do not reach these, whose drawing is the same lines of code as before but was not compared: both terrain-escape cards and the turn's filling foot line, "No airspeed · by rate", "Add power" and "Reduce power", the capture report, the heading card's "of path" line, the glide card without an airspeed or with its spare figure, and the bar's "WAITING FOR A POSITION", "NO POSITION" beside a leg and "GLIDING". `PhoneLinkChecks` holds the words and tones of each of those to what the panel writes, which checks what the phone is told and not the panel's pixels.

**Known gaps in the design:**

- **The network is briefly up with the radio's defaults.** Starting it at power-on takes two calls: one adds the network to the radio's mode, the next gives it its name and password. Between them the network is open, under a name of the radio's own. The panel is not listening on its port yet, and commands need the secret, so nothing can be asked of it. How long the moment lasts is unmeasured.
- **The gate between the two networks is unproven.** The Arduino core is built with IP forwarding on (`CONFIG_LWIP_IP_FORWARD=y`), and the pod answers a request from any address, so without a gate a joined phone could send the pod a request, a pitot zero among them. [PhoneRadio.cpp](../../firmware/panel/PhoneRadio.cpp) puts a filter on everything that comes in from the phone's network: it passes address lookups and packets for the panel's own address or for everyone, and drops the rest before the panel can pass it on. If the filter cannot be put in place the phone's network is not started. This compiles and has not run on a panel. Proof: from a laptop joined to `TH-Panel-`, a datagram to 192.168.4.1, UDP port 42085, that the pod never counts.
- **The stream is not encrypted.** Anyone holding the network's password can read it: where the aircraft is, what it is doing, the flight plan. It is signed ([signing](#signing)), so such a device can read and cannot change or add.
- **Signing does not stop a device on the network from getting in the way.** It can jam the radio, or flood the phone with datagrams that are each checked and dropped. The app then shows what it shows when the panel goes quiet: an attitude flagged at 250 ms, no data at 1.5 s, the link lost at 2 s. It is never shown a picture that is not the panel's.
- **Two things the app is told are not signed, because they cannot be.** A Welcome that says BadSignature comes from a panel that shares no secret with the phone, and the app shows it as "the panel has forgotten this phone"; a datagram of another version is read no further than its header, and the app shows that the versions differ. A device that forges the panel's address can make the app say either while the app is saying hello; with the link up, the second is not believed. Neither gives a session or shows any data, and the panel's own answer to the next hello puts it right.
- **A message can be sent again inside its own session, and is then dropped by its age.** The panel's clock in it is signed, and the app takes none that is not later than what it holds. Against a later session it rests on the session's number, 32 random bits, being another.
- **What a tag costs the panel is an estimate.** About 90 µs for a Flight message and 7 ms in each second on the ESP32-P4, from 1.65 µs and 0.13 ms on a desktop. Proof: `flights_s` at 50 and `PANEL DRAW` unchanged with a phone streaming on this version, and `stack_free` of the radio's task, which now signs each message on its own stack, still with room to spare.
- **Pieces of a pack are not signed.** A device that forges the panel's address can slip a false piece in. Its own CRC may pass; the whole file then does not give the signed hash, is thrown away and fetched once more, and after a second failure the app says "did not match the panel's file" and changes nothing. So it can stop a fetch, and cannot change what is fetched.
- **A ping can be forged.** It keeps the stream going to the phone's address a little longer after the phone has gone, and nothing else. The Pong it draws is signed, and the app does not take it: it answers no ping the app sent.
- **Packs and the ground go in the clear, as the stream does.** A device holding the network's password can read a pack as it is fetched. The panel sends one only to the phone that said a signed hello, and the network is the owner's own, behind its own password.
- **After Forget phone the old network stays up for a moment.** The stream and the old secret stop at once. The network itself changes its password within a quarter of a second when the pod is answering or none is paired, and up to about 2 s later when a paired pod is silent.
- **The ground has not come over a real link.** It is checked on the simulated panel and on the desktop; how fast chunks come over the panel's Wi-Fi beside the pod, and what the card's reads for the phone cost the display's on a real card, are not measured. Proof: on the bench, `PANEL TERRAIN` and `PANEL PHONE` lines over 10 minutes of streaming on the ground and in a simulated flight, with the display's slow reads no more often than without a phone.
- **A chunk file the phone's index does not name stays on the phone.** If the app is stopped between writing a chunk and noting it, the file is not counted against what the owner allowed until it is fetched again (it is then written over). **Clear**, and a store of another tag, remove the whole folder.
- **Pieces of the ground are not signed one by one.** As with packs: a forged piece passes its CRC and makes the chunk fail its signature, and the chunk is asked for again. It can slow the ground, and cannot change it.
- **A new approach pack on the card is fetched before the panel uses it.** The panel reads a new `approaches.bin` at its next start ([the SD card](../guides/the-sd-card.md)). Until then a fetch sends the new file, under the old one's cycles in the Pack message. The app reads the file it gets, so what it shows is the new pack's.
- **No outside view where the phone has no ground yet.** The panel says where the aircraft is; the ground is drawn from the phone's copy of the panel's store, which comes as it is needed. Where the phone has nothing yet for the place, not even the coarsest level, it shows a plain horizon, not a guess.
- **One phone.** A second phone that says hello takes the stream from the first.
- **Two things the flight display writes are not on the phone in full.** The descent advice under a leg's progress ("DESCEND IN 4:10 TO 1,400") is not sent: the Words message has no field wide enough for it. The altitude card's title while an approach's path is lost, "ALTITUDE · PATH LOST", is longer than the 16 bytes a card's title has, so it is sent as "ALTITUDE" with its status ("No GPS") whole, never cut. Each needs wider messages, which is a new version of the link.

## Decisions

The choices that shape this system, why, and the check that would catch a regression. [How to add one](../design/decisions.md).

| Decision | Reason | What to check |
| --- | --- | --- |
| Send every message as one UDP datagram, with no connection. | An attitude that arrives late is worth nothing, and a connection that sends lost data again would hold every newer message behind it. Each message is whole and the newest replaces the last, so a lost one costs 20 ms. Commands, which must arrive, are sent again until answered. | `PhoneLinkChecks`: the stream's rates, and a command that arrives twice is answered twice and carried out once. |
| Work everything out on the panel. The app holds no copy of the panel's logic, and a command runs the function the panel's own key calls. | Two copies of an alert rule or of a validity test drift apart, and then the two screens disagree in flight. With one, the phone can only be late, never different. | `PhoneLinkChecks` holds the Flight message to what the panel's screens read, field by field, and checks each command against the panel's own state. |
| Write the messages once, in `tools/phonelink.py`, and generate the panel's structures, the app's readers and this page's tables from it. | A structure in C++ and a reader in Kotlin kept by hand go one byte apart unseen. | `tools/phonelink.py --check` in the desktop checks. `PhoneLinkChecks` and the app's `WireTest` read the same example packets in `tests/data/phone` and must write the same text. |
| Sign with HMAC-SHA-256 cut to 8 bytes. | A forger has to guess 64 bits by trying them on the panel or on the app, from inside the network. The panel's radio task takes at most 2,000 datagrams a second, so that is about 150 million years on average; the app, at all the radio carries, thirty million. The other 24 bytes of the HMAC would add to every message and stop no one. | `PhoneLinkChecks`: SHA-256 and HMAC against their published test vectors, and a command signed with a key one bit off is answered BadSignature and not done. `WireTest`: the app signs the example hello and command to the same 8 bytes. |
| Sign the stream too, every message of it, under a key of the session's own. | The phone is looked at in flight. Unsigned, a device that held the network's password and took the panel's address could show the pilot an attitude, an alert or an altimeter setting of its own, and answer the pilot's commands in the panel's name. A key made from the session makes a message of one session worthless in the next with no byte added for it, and made once and kept ready it costs seven blocks of SHA-256 for a Flight message: 1.65 µs on a desktop, about 90 µs on the panel by estimate. | `PhoneLinkChecks`: every datagram the simulated panel sends is held, as it leaves, to a check written out from this page with plain HMAC; a Flight message with any one byte changed, signed without the secret, signed with the pairing secret itself, or of another session fails it; the key made ready gives the plain HMAC at every length; and after Forget phone the old pairing signs nothing. `WireTest`: the same key and tag from the same vector, and every example of the stream taken, and not taken changed, in another session or under another pairing. `LinkLivenessTest`: forged Flight messages are dropped, counted, shown nowhere and do not keep the link up; a forged Ack completes no command. |
| Sign the Welcome with the pairing secret, and have it name its hello. | The Welcome gives the session, and so the key everything after it is held to: forged, it would hand the stream to the forger. The hello's own random number in it means the panel's Welcome from another day answers nothing. | `PhoneLinkChecks`: a Welcome with its session changed, signed with another key, unsigned, or naming another hello is not taken by the app's rule, and one for a wrong secret is unsigned and gives no session. `LinkLivenessTest`: forged welcomes and a forged challenge leave the app saying hello, and it then takes the panel's own. |
| Take a signed message only in its turn, by the panel's clock inside it. | A signature says who made a message, not when. The 16-bit count goes round in 22 minutes; the clock in the message is 32 bits, signed with it, and goes round in 49 days. A message of this session sent again is then never newer than what the app holds. | `LinkLivenessTest`: what is later and what is not, across the clock going round; the panel's own Flight message sent again is not taken twice. |
| Host the phone's network on channel 6, the pod's, and start it only when the pod link is not joining. | The panel has one radio, and it can host a network only on the channel it is already on for the pod. A change of the radio's mode drops a join that is under way. | On the panel: `PANEL PHONE network=... started=1`, and the `POD link` line's joins and outages no higher after it than before. Not yet run. |
| Read the attitude for each Flight message from the sensor, not from the last frame. | The drawing loop turns about 17 times a second over terrain; an attitude that waited for it would be up to 60 ms old before it left. | `PhoneLinkChecks`: a sample 4 ms old goes out with an age of 4 ms, and one 600 ms old goes out with no attitude. |
| Look up every waypoint and approach a command names in the panel's own data. | The phone can then only send the panel somewhere the panel knows, and a phone with older data is told so. | `PhoneLinkChecks`: KBFI at its place is taken; KBFI given at another place is refused with "Not in the panel's database". |
| Send a pack in pieces the phone asks for, last in the radio's pass and never two together. | The flight stream and the pod share the radio with it, and a piece is 50 times the size of what else is sent. At one piece a pass the Flight message is never behind a file. The phone asks, so a lost piece costs one more request and the panel keeps no list of what arrived. | `PhoneLinkChecks`: never more than one piece a pass, a Flight message in every 20 ms through a whole fetch, and a new request replaces the one before. |
| Name a pack by the SHA-256 of the whole file, check each piece by CRC-32, and use nothing until the whole matches. | A piece can be spoiled on the way, and the file can change on the card between two pieces. The CRC catches the first at once; only the hash of the whole catches the second. A fetch broken off can go on only because the hash says the file is still the same one. | `PhoneLinkChecks`: the hash and every piece against the file. `PackFetchTest`: a spoiled piece is not kept, a file whose pieces all pass and whose whole does not match is thrown away, and pieces of another file are not gone on with. The panel's own piece and hash in `tests/data/phone` pass the app's checks. |
| Open no pack in flight, and close an open one as the aircraft flies. Where the panel cannot tell, refuse for its first 30 s. | Reading the card and filling the air with pieces is for the ground. In flight the panel's time and the radio's belong to the instrument and the pod. A panel restarted in the air knows no speed until the pod and the GPS are back, and must not take that for the ground; one on a desk never learns a speed, and must still serve its owner. | `PhoneLinkChecks`: PackOpen in flight is answered "Not while flying", and a pack being fetched is stopped with the same words; with no speed known it is answered "Not yet: the panel has just started" until 30 s after the start, and at once when a speed below flying is known; the simulator is refused from the phone in flight. |
| Send the panel's words, not the figures to write them from. Compose each in one function and draw it in another. | The cards and the bar are sentences with rules behind them: when "Turn left 32°" becomes "On heading", when amber, when the glide's figure takes the leg's place. A second copy of those rules in the app would drift from the panel's, and the two screens would disagree in flight. | `RenderScreens`: all 169 screens are the same byte for byte as before the composing was split from the drawing. `PhoneLinkChecks`: the message carries what the composing functions return, case by case, and goes at once on a change and never more than five times a second. |
| Work out the director's wanted rate of turn once, for the heading strip and for the phone. | The same reason: one rule for the magenta notch, its strength and when it is met. | `RenderScreens`: the 18 screens that show the notch are unchanged. `PhoneLinkChecks`: each case of `turnWanted`, `turnWantedShow` and `Met` to the figures. |
| Sign the panel's offer of a file, with the phone's own number in it. | The app puts what it fetches where the instrument's own readers open it. An offer anyone on the network could make up would let them choose that file. The number is the phone's, random and new for each request, so an offer recorded earlier in the session answers nothing. | `PhoneLinkChecks`: every Pack is signed under the session's key, and the Ready one carries the number; one with a changed hash, of another session or under another secret is not signed by it; a Pack that is not Ready carries no number. `WireTest`: the panel's own signed Pack passes the app's check, and fails it with any one byte changed. |
| Keep a pack open by what the phone signs, and count Fetch messages. | A ping is not signed and anyone on the network can send one. A Fetch is signed, but one recorded and sent again would empty the queue of pieces and hold the pack open. | `PhoneLinkChecks`: 30 s of pings and of one recorded Fetch sent again each second, and the pack is closed; a Fetch from another address, or with a counter already seen, is not taken; pings from another address do not keep the stream coming. |
| Compare the two tasks' clock readings as signed numbers. | The drawing loop reads the clock once a pass; the radio's task reads it for each datagram, so its stamps can be a few milliseconds in the drawing loop's future. Taken as unsigned, such a stamp is 49 days old: the phone "gone", the pack "idle". | `PhoneLinkChecks`: with the phone last heard 7 ms after the drawing loop's clock, the stream is still on and the pack stays open. |
| In the app, write to disk on a thread of its own. | The thread the pieces arrive on is the thread the Flight messages arrive on. A write or a sync that stalls there stalls the attitude. | `PackFetchTest`: a piece taken is not in the file until the writer has run; pieces taken on one thread and written on another make the whole file, and a fetch closed with pieces waiting keeps them. |
| Give each hello a number it must be said again with. | A hello is signed, but a signed hello recorded off the air could be sent again to take the stream. The number shows the hello is said now. It costs one more round trip at the start. | `PhoneLinkChecks`: the welcomed hello sent again is not welcomed, a number said after 2 s is not taken, and many hellos cannot change the number under the phone. |
| Run no data server, and download nothing in the app. | Stores and packs built with NAV CANADA or openAIP data are for the builder's own use and must not be passed on ([attributions](../reference/attributions.md)). The owner's data comes from the owner's computer or the owner's panel. | The app makes no calls to the internet: its only socket is the link's. |
| Send the ground a chunk at a time, packed and signed, as the phone asks for it, and keep it on the phone. | The store is 17 GB, and the phone needs a few hundred MB of it near the aircraft. Packed without loss it is four times smaller, so the link carries seven chunks a second. The phone asks, nearest first, so what the outside view is waiting for comes before anything else, and a lost piece costs one more request. A chunk the phone keeps is what the panel draws from, to the metre. | `PhoneLinkChecks`: chunks in the order asked, each piece's CRC, the signature, the heights unpacked against the panel's, water and refused chunks, a Want sent again or under another key taken for nothing, only the pieces a mask names, nothing of another store, nothing once the store is gone, a Failed chunk read again when asked again, twelve chunks through six slots, a held chunk signed afresh after pairing again, in flight a chunk on the card only not holding up one the display has, and a chunk put aside for the display packed without reading it again. `GroundChecks`: the codec on every kind of ground and on damage, and the cache's reads, levels, budget, the nearest it lacks ring by ring, a torn index, and clearing. `WireTest`: the panel's own signed chunk passes the app's check, and fails it changed. |
| Serve the phone's ground from the card's own task, after the display's reads, and sparingly in flight. | The card has one reader, and the flight display's ground is the instrument's. A chunk read for the phone in the middle of a turn would be a chunk the display waits for. | `PhoneLinkChecks` with the simulated panel; on the panel, `PANEL TERRAIN slow read` lines no more often with a phone than without. Not yet run on a panel. |
| Speak alerts on the panel only. | The panel's voice has the rules for which alert is said, when and how often ([spoken alerts](alerting.md#spoken-alerts)). A second voice a moment behind it would say each alert twice. | The app plays no sound. |
| Draw the outside view from elevation and the panel's own colours, with no imagery. | The two screens must show the same ground. Elevation is data the project may pass on; photographs of the ground carry licences, size and a date. | [Attributions](../reference/attributions.md) lists no imagery, and the app's assets hold none. |

## Limits

- The phone is a second display, not a second instrument. When the panel stops, or has no reading, the app has nothing to show.
- One phone or tablet at a time, on Android 13 or later.
- The panel's network leads nowhere else. A phone joined to it has no internet through it.
- The link is 2.4 GHz Wi-Fi on one channel, shared with the pod. Its range is unmeasured.
- An app and a panel must be of the same message version. This is version 7: version 1 was the first app's (0.1 and 0.2), before the director's turn, the panel's words and the signed pack offer changed the messages. Version 4 was the director's three heads in place of its cards, with the box drawn as the panel draws it (its recovery fade, green and nearness), the speed tape's trend bar, the chips the panel had not sent and the aligning line. Version 5 signs everything the panel sends, which adds 8 bytes to each message of the stream and a number to the Welcome, the Ping and the Pong, and tells the phone the rings from the director's box and the glow on a head (`escapeAge`, `ringKind`, `ringAge`, `ringShow`, `headGlow`, `headGlowAge` in the Flight message). Version 6 sends what is told of airspace cell by cell, as the panel's strip has it, with which airspace it is and where the path goes into it (`airspaceTag` to `airspaceGateFt` in the Nav message, and five more bits in `airspace`), and whether airspace stands in the panel's outside view (`AirspaceView` in the Status message's `settings`), so that the phone's view does as the panel's. Version 7 follows the panel's flight display of 17 December 2026: the GPS chip on the shelf in place of the bar's GPS block (`gpsWords`, `gpsTone`, `gpsFlags` and `gpsCount` in the Words message, and the bar's `Position` and `Fix` retired), the TRK head (`trackHead`), the altimeter card's GPS setting and what qualifies it (`baroGps`, `baroGpsWord`, `baroGpsTone`), when each row of the alert list came up (`chipSince`), the DRIVING chip (`Driving` in the Flight message's `chips`), and whether the OAT cell writes the temperature, and in amber (`Measured` and `Amber` in the Flight message's `airTemp`). The ground and the terrain store's tables came as new messages and new kinds of pack, in the same version: an app without them takes no notice of them, and a panel without them does not answer a Want and refuses the new packs as unknown. When they differ, each says so: an app of one version beside a panel of the other shows that the panel's software is another version, and nothing of its data. They are updated together. New messages and commands, as the packs were, need no new version: each side ignores a type it does not know and answers Unknown to a command it does not know.
- The phone keeps no more of the panel's ground than the owner allows it (2 GB unless told), and in flight it comes at about one chunk in 1.5 s from the card: ground the phone does not have when it takes off comes slowly, coarse first. A chunk the display's own cache holds comes at once.
- The alert log is each side's own. The panel's holds what it told since its power-on; the app's holds what the app saw since it started: the banner's alerts and the alert list's rows, each from when the panel says it came (`alertAge` for the banner, which says "longer" past 65 s, and `chipSince` for a row) and to when the app last saw it. What came and went while no phone was streamed to is in the panel's log only.
- Text in a message has a fixed length. A longer name is cut, at a whole character. In the Words message only `barText`, the plate's words for after a missed approach, can be longer than its field: the panel writes the first two lines of it, and the app is sent its first 119 bytes.

## Messages

Every multi-byte value is little-endian. A message is one UDP datagram: the 8-byte header, then the fields at the offsets given. The tables below are written by `tools/phonelink.py`, with the panel's structures and the app's readers; change a message there and run it.

<!-- phonelink:begin (written by tools/phonelink.py) -->

### The header

Every message starts with these 8 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `magic` | `u16` |  | 0x4854: the bytes T, H |
| 2 | `version` | `u8` |  | This protocol's version |
| 3 | `type` | `u8` | one of [Type](#type) | Which message follows |
| 4 | `sequence` | `u16` |  | Goes up by one for each message of this type |
| 6 | `size` | `u16` | bytes | The whole datagram |

### Flight

Type 1, 356 bytes, 50 a second. Signed. Each reading has a bit in `valid`; a reading whose bit is clear must not be shown.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms | The panel's clock when this was sent |
| 12 | `frameMs` | `u32` | ms | The panel's clock when the slow readings were settled (its last frame) |
| 16 | `valid` | `u32` | bits of [Valid](#valid) | Which readings are real. The panel's own decisions for its dashes |
| 20 | `chips` | `u16` | bits of [Chip](#chip) | The small notices on the outside view, top to bottom in the order of their bits: amber for a fault, ice for SIM and for a mode the pilot chose |
| 22 | `state` | `u16` | bits of [State](#state) |  |
| 24 | `ageAttitude` | `u16` | ms | Age of the attitude when sent. 65535: never |
| 26 | `ageAir` | `u16` | ms | Age of the pod's last reply (airspeed) |
| 28 | `ageAltitude` | `u16` | ms | Age of the pressure the altitude is from |
| 30 | `ageGps` | `u16` | ms | Age of the GPS message |
| 32 | `ageHeight` | `u16` | ms | Age of the height above ground |
| 34 | `ageLoad` | `u16` | ms | Age of the accelerometer sample |
| 36 | `bank` | `f32` | deg | Right wing down positive |
| 40 | `pitch` | `f32` | deg | Nose up positive |
| 44 | `bankRate` | `f32` | deg/s | For drawing between messages. Not a number when not known |
| 48 | `pitchRate` | `f32` | deg/s | For drawing between messages. Not a number when not known |
| 52 | `turnRate` | `f32` | deg/s | Heading rate, right positive |
| 56 | `slipDeg` | `f32` | deg | Positive: the brick sits right of the pointer |
| 60 | `load` | `f32` | g | Load factor |
| 64 | `heading` | `f32` | deg | In the north the display shows |
| 68 | `trueHeading` | `f32` | deg true | For the outside view. The GPS track stands in for an uncalibrated compass |
| 72 | `headingLegend` | `i16` | deg | The whole number written in the heading box |
| 74 | `headingSource` | `u8` | one of [HeadingSource](#headingsource) |  |
| 75 | `loadRange` | `u8` | one of [LoadRange](#loadrange) |  |
| 76 | `turnCueRate` | `f32` | deg/s | The filtered rate the turn cue shows |
| 80 | `turnFigure` | `f32` | deg/s | The figure written beside it |
| 84 | `turnWanted` | `f32` | deg/s | The rate of turn the director asks for. Not a number when it asks for none |
| 88 | `turnPresence` | `u8` | 0..255 | The trend bar's strength |
| 89 | `turnStandardLit` | `u8` | 0..255 | The standard-rate gate's strength |
| 90 | `turnZone` | `u8` | one of [TurnZone](#turnzone) |  |
| 91 | `turnFlags` | `u8` | bits of [TurnFlag](#turnflag) |  |
| 92 | `turnWantedShow` | `u8` | 0..255 | The notch's strength |
| 93 | `airTemp` | `u8` | bits of [AirTemp](#airtemp) | Where the outside air's temperature, and so tasKt, is from. 0 from a panel before it was sent |
| 94 | `outsideAirC10` | `i16` | 0.1 C | The outside air's temperature, still air |
| 96 | `iasKt` | `f32` | kt | Indicated airspeed, as the panel's tape reads it: the pod's, eased over half a second |
| 100 | `tasKt` | `f32` | kt | True airspeed |
| 104 | `altFt` | `f32` | ft | Indicated altitude, at the altimeter setting |
| 108 | `vsFpm` | `f32` | ft/min | Vertical speed |
| 112 | `baro` | `u16` | 0.01 inHg | The altimeter setting |
| 114 | `baroSuggested` | `u16` | 0.01 inHg | What GPS altitude suggests. 0 when none |
| 116 | `altitudeSource` | `u8` | one of [AltitudeSource](#altitudesource) |  |
| 117 | `heightSource` | `u8` | one of [HeightSource](#heightsource) | What the height above ground is from |
| 118 | `refRotate` | `u8` | 0..255 | Strength of the R mark on the speed tape |
| 119 | `refClimb` | `u8` | 0..255 | Strength of the Y mark |
| 120 | `refApproach` | `u8` | 0..255 | Strength of the REF mark |
| 121 | `fixType` | `u8` |  | 0 none, 2 2D, 3 3D |
| 122 | `satellites` | `u8` |  | Satellites used |
| 123 | `placeSource` | `u8` | one of [PlaceSource](#placesource) |  |
| 124 | `heightFt` | `f32` | ft | Height above ground |
| 128 | `iasWord` | `char[10]` |  | Why there is no airspeed (WAIT, POD LOST, INOP ...). LIVE when there is |
| 138 | `heightWord` | `char[10]` |  | Why there is no height (WAIT, NO ECHO, TILT LIM ...) |
| 148 | `latitude` | `i32` | 1e-7 deg | The GPS fix |
| 152 | `longitude` | `i32` | 1e-7 deg | The GPS fix |
| 156 | `placeLatitude` | `i32` | 1e-7 deg | The position everything measures from |
| 160 | `placeLongitude` | `i32` | 1e-7 deg |  |
| 164 | `placeUncertaintyNm` | `f32` | NM | How far off a dead-reckoned position may be |
| 168 | `gpsAltFt` | `f32` | ft | GPS altitude above the geoid |
| 172 | `gsKt` | `f32` | kt | Groundspeed |
| 176 | `track` | `f32` | deg true | GPS track |
| 180 | `courseTrue` | `f32` | deg true | The direction over the ground to steer by |
| 184 | `courseKt` | `f32` | kt | Groundspeed to go with it |
| 188 | `year` | `u16` |  | UTC |
| 190 | `month` | `u8` |  |  |
| 191 | `day` | `u8` |  |  |
| 192 | `hour` | `u8` |  |  |
| 193 | `minute` | `u8` |  |  |
| 194 | `second` | `u8` |  |  |
| 195 | `humidity` | `u8` | % | Relative humidity |
| 196 | `viewLatitude` | `i32` | 1e-7 deg | Where the outside view is drawn from |
| 200 | `viewLongitude` | `i32` | 1e-7 deg |  |
| 204 | `viewAltitudeM` | `f32` | m | Above the geoid. Never barometric |
| 208 | `windNorthKt` | `f32` | kt | The way the wind blows, north part |
| 212 | `windEastKt` | `f32` | kt | East part |
| 216 | `drift` | `f32` | deg | Track minus heading |
| 220 | `bearingView` | `f32` | deg | Where the waypoint is from the nose, right positive |
| 224 | `alertLevel` | `u8` | one of [AlertLevel](#alertlevel) |  |
| 225 | `alertTerrain` | `u8` | one of [AlertTerrain](#alertterrain) |  |
| 226 | `alertCue` | `u8` | one of [AlertCue](#alertcue) | The way out the chevrons point |
| 227 | `alertSerial` | `u8` |  | Goes up by one each time the alert changes |
| 228 | `alertAge` | `u16` | ms | How long this alert has been up. 65535: longer |
| 230 | `fdFlags` | `u16` | bits of [Fd](#fd) |  |
| 232 | `alertText` | `char[24]` |  | The alert's words. Empty when there is none |
| 256 | `fdLateral` | `u8` | one of [Lateral](#lateral) |  |
| 257 | `fdVertical` | `u8` | one of [Vertical](#vertical) |  |
| 258 | `fdEscape` | `u8` | one of [Escape](#escape) |  |
| 259 | `fdEscapeSide` | `i8` |  | -1 left, 1 right |
| 260 | `fdPower` | `u8` | one of [Power](#power) |  |
| 261 | `fdPresence` | `u8` | 0..255 | How strongly the director's marks are drawn |
| 262 | `boxEscape` | `u8` | 0..255 | How far the box has turned to an escape's colour |
| 263 | `boxUrgent` | `u8` | 0..255 | How far that colour has turned red: the escape under PULL UP, not TERRAIN |
| 264 | `headingLit` | `u8` | 0..255 | The heading bug turning green as it is reached |
| 265 | `altitudeLit` | `u8` | 0..255 | The altitude bug turning green as it is reached |
| 266 | `tunnelLit` | `u8` | 0..255 | The path turning green while inside |
| 267 | `tunnelShow` | `u8` | 0..255 | The path's strength |
| 268 | `selectedHeading` | `f32` | deg | In the north the display shows |
| 272 | `selectedAltitude` | `i32` | ft |  |
| 276 | `selectedRate` | `u16` | ft/min |  |
| 278 | `selectedSpeed` | `u16` | kt | Indicated. 0: none selected |
| 280 | `bankTarget` | `f32` | deg | The bank the director asks for |
| 284 | `pitchTarget` | `f32` | deg | The pitch it asks for |
| 288 | `rateTarget` | `f32` | ft/min | Signed |
| 292 | `speedTarget` | `f32` | kt | FLC or glide speed. Not a number otherwise |
| 296 | `headingCorrection` | `f32` | deg |  |
| 300 | `escapeHeading` | `f32` | deg |  |
| 304 | `dockBank` | `f32` | deg | Bank still to make, eased: where the box sits sideways |
| 308 | `dockPitch` | `f32` | deg | Pitch still to make, eased: where the box sits up and down |
| 312 | `heldSeconds` | `f32` | s | How long the marker has been held in the box |
| 316 | `tunnelRightM` | `f32` | m | Right of the path |
| 320 | `tunnelAboveM` | `f32` | m | Above the path |
| 324 | `speedLit` | `u8` | 0..255 | The speed bug turning green as it is reached |
| 325 | `heldLinked` | `u8` | 0..255 | All three targets held at once, nothing wrong: the three heads' labels green with their values. 0 from a panel before it was sent |
| 326 | `heldMoments` | `u8` |  | Goes up by one each time all three are won together: one bloom across the three readings and their heads |
| 327 | `boxUpset` | `u8` | 0..255 | How far the box, its count of seconds and the director's notches on the heading strip and the altitude tape have gone for a recovery from the attitude or the speed (ROLL, PITCH, STALL, OVERSPEED, UNUSUAL ATTITUDE): each is drawn at (1 - boxUpset) of its strength. `turnWantedShow` has it already |
| 328 | `speedTrendKt` | `f32` | kt | Where the airspeed will be in six seconds, less where it is: the speed tape's trend bar, from the pointer to there. Only with Valid.SpeedTrend |
| 332 | `speedTrendTone` | `u8` | one of [Tone](#tone) | The trend bar's: Ink, or Amber when it heads under 1.2 times the stall or over never-exceed |
| 333 | `boxLit` | `u8` | 0..255 | The box turning green as the marker is held in it (BoxLock): its colour, and its snap smaller while Fd.BoxLock is clear |
| 334 | `boxNear` | `u8` | 0..255 | How near the marker is to the box: the box draws in from 27 to 17 panel pixels across its half, its arms lengthen and it brightens as this rises. 255 while locked |
| 336 | `escapeAge` | `u32` | ms | How long the terrain escape has been flown: since it began, or since it became the half turn. Its rings and its chevrons' beat keep time by it (five steps of 130 ms: none, one, two, three, three lit). 4294967295: no escape |
| 340 | `ringAge` | `u16` | ms | How long ago the newest ring left the box. 65535: none |
| 342 | `headGlowAge` | `u16` | ms | How long ago the head named by `headGlow` began to glow: its strength is e^(-age / 500 ms), drawn while over 0.03. 65535: none |
| 344 | `ringKind` | `u8` | one of [Ring](#ring) | The newest ring from the box. NoRing when none is being drawn |
| 345 | `ringShow` | `u8` | 0..255 | The ring's strength, before it fades with its age. Escape: full for the first 1.3 s of the escape, whatever else, then 1 - boxLit, so the rings stop as the marker is held in the box. Green: full |
| 346 | `headGlow` | `u8` | one of [HeadGlow](#headglow) | The head whose target was just set on the panel: by one of its keys, or by an escape that ended and left what was flown selected. A command from the phone starts none |
| 348 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Nav

Type 2, 892 bytes, 2 a second. Signed. Bits in `leg` and `approach` say what is set. Text fields are empty when they do not apply.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `leg` | `u8` | bits of [Leg](#leg) |  |
| 13 | `approach` | `u8` | bits of [Approach](#approach) |  |
| 14 | `airspace` | `u8` | bits of [Airspace](#airspace) |  |
| 15 | `planCount` | `u8` |  | Points in the plan |
| 16 | `planIndex` | `i8` |  | The plan point being flown to, -1 when off the plan |
| 17 | `toKind` | `u8` |  | 0 point, 1 aerodrome, 2 navaid, 3 fix |
| 18 | `approachStep` | `u8` |  | The step of the approach being flown |
| 19 | `airspaceFade` | `u8` | 0..255 | The strength of what is told of airspace |
| 20 | `variation` | `f32` | deg | Magnetic variation here, east positive |
| 24 | `toIdent` | `char[8]` |  | The waypoint flown to |
| 32 | `toName` | `char[28]` |  |  |
| 60 | `toLatitude` | `i32` | 1e-7 deg |  |
| 64 | `toLongitude` | `i32` | 1e-7 deg |  |
| 68 | `fromLatitude` | `i32` | 1e-7 deg | Where the leg starts |
| 72 | `fromLongitude` | `i32` | 1e-7 deg |  |
| 76 | `lengthNm` | `f32` | NM | The leg's length |
| 80 | `nm` | `f32` | NM | Distance to go |
| 84 | `bearing` | `f32` | deg true |  |
| 88 | `turn` | `f32` | deg | Bearing minus track, right positive |
| 92 | `eteMin` | `f32` | min | Not a number below 20 kt |
| 96 | `desiredTrack` | `f32` | deg true |  |
| 100 | `crossTrackNm` | `f32` | NM | Right of course positive |
| 104 | `alongNm` | `f32` | NM | Miles to run |
| 108 | `etaHour` | `u8` |  | UTC |
| 109 | `etaMinute` | `u8` |  |  |
| 112 | `nextIdent` | `char[8]` |  | The waypoint after this one |
| 120 | `plan` | `PlanPoint[12]` |  | The flight plan |
| 312 | `nearestIdent` | `char[8]` |  | The nearest aerodrome |
| 320 | `nearestNm` | `f32` | NM |  |
| 324 | `nearestBearing` | `f32` | deg true |  |
| 328 | `nearestGlideFt` | `f32` | ft | Height to spare gliding there. Not a number when not judged |
| 332 | `approachAirport` | `char[8]` |  |  |
| 340 | `approachName` | `char[48]` |  |  |
| 388 | `approachMinimums` | `char[28]` |  |  |
| 416 | `approachCall` | `char[24]` |  | The callout showing now |
| 440 | `approachToGoNm` | `f32` | NM |  |
| 444 | `approachTargetFt` | `f32` | ft | The altitude to be at |
| 448 | `approachPathFt` | `f32` | ft | The path's altitude here |
| 452 | `approachPathFpm` | `f32` | ft/min |  |
| 456 | `approachThresholdNm` | `f32` | NM |  |
| 460 | `airspaceText` | `char[120]` |  | What is told of airspace, as one sentence: the map's profile, and anything with no room for the strip |
| 580 | `airspaceTag` | `char[32]` |  | The strip, cell by cell, as the panel draws it (AirspaceMap.h). First cell, above: CLASS C, RESTRICTED, INSIDE · RESTRICTED. In the airspace's colour, amber with KeepOut |
| 612 | `airspaceName` | `char[44]` |  | First cell, below: its name, or the ident of one to keep out of. Ink |
| 656 | `airspaceWhenLabel` | `char[28]` |  | Second cell, above: AHEAD · 2.9 NM, CLIMBING · 0.8 NM, DESCENDING · 4.0 NM, NEAREST EDGE. Dim |
| 684 | `airspaceWhen` | `char[20]` |  | Second cell, below: the time to it, 1:30, or the nearest edge, 1.2 NM 045°. Empty: there is no second cell. Ink, amber with KeepOut |
| 704 | `airspaceTop` | `char[16]` |  | Third cell: its ceiling, over a rule. Ink |
| 720 | `airspaceFloor` | `char[16]` |  | Third cell: its floor, under the rule. Ink |
| 736 | `airspaceLastLabel` | `char[12]` |  | Fourth cell, above: TOWER, APPROACH, FREQUENCY, IN USE. Dim |
| 748 | `airspaceLast` | `char[40]` |  | Fourth cell, below: the frequency, or when one to keep out of is in use. Empty: there is no fourth cell. Ink |
| 788 | `airspaceRecord` | `u32` |  | The airspace told of, by its number in the panel's airspace store, which the phone has a copy of. Only with Airspace.Told; the phone checks it against `airspaceName` before it believes its own copy is the same store |
| 792 | `airspaceGateLatitude` | `i32` | 1e-7 deg | Where the path goes into it. Only with Airspace.Gate |
| 796 | `airspaceGateLongitude` | `i32` | 1e-7 deg |  |
| 800 | `airspaceGateFt` | `f32` | ft | The path's indicated altitude there |
| 804 | `positionLine` | `char[40]` |  | How the panel words its position, first line |
| 844 | `positionDetail` | `char[40]` |  | Second line |
| 884 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Path

Type 3, 564 bytes, 2 a second, and at once when it is rebuilt. Signed. `count` is 0 when there is no path. Points are metres from the origin, which is where the aircraft was at `panelMs`.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `bornMs` | `u32` | ms | Changes when the path is rebuilt |
| 16 | `originLatitude` | `i32` | 1e-7 deg |  |
| 20 | `originLongitude` | `i32` | 1e-7 deg |  |
| 24 | `originAltFt` | `f32` | ft | The indicated altitude at the origin |
| 28 | `halfM` | `f32` | m | Half the side of the square to fly through |
| 32 | `gapM` | `f32` | m | Distance between frames |
| 36 | `startM` | `f32` | m | Distance along the path of the first point |
| 40 | `count` | `u8` |  |  |
| 41 | `shape` | `u8` | one of [PathShape](#pathshape) | What the path is drawn as |
| 44 | `points` | `PathPoint[64]` |  |  |
| 556 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Glide

Type 5, 448 bytes, 1 a second. Signed. Bits in `flags` say what is set.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `flags` | `u8` | bits of [GlideFlag](#glideflag) |  |
| 13 | `offerCount` | `u8` |  | Fields offered |
| 14 | `noticeAge` | `u16` | ms | How long ago the notice was said. 65535: long ago |
| 16 | `centreLatitude` | `i32` | 1e-7 deg | What reachNm is measured from |
| 20 | `centreLongitude` | `i32` | 1e-7 deg |  |
| 24 | `best` | `GlideField[1]` |  | The best field |
| 52 | `to` | `GlideField[1]` |  | The field glided to |
| 80 | `notice` | `char[56]` |  | The last line said |
| 136 | `offers` | `GlideField[4]` |  | The fields the Emergency page offers |
| 248 | `reachNm` | `u16[96]` | 0.01 NM | How far the glide reaches along each bearing, every 3.75 degrees from true north |
| 440 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Status

Type 6, 240 bytes, 1 a second. Signed. Bits in `settings` say what is in.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `settings` | `u16` | bits of [Setting](#setting) |  |
| 14 | `simFaults` | `u16` |  | One bit for each of the first 16 simulator faults, by its number (AirFeed.h, simFaultNames) |
| 16 | `profile` | `f32[14]` |  | The aircraft profile, in AircraftProfile's order: stall, caution, never exceed, glide, glide ratio, climb, descent, arrive ft, landing ft, approach, flaps stall, flaps limit, rotate, Vy |
| 72 | `brightness` | `u8` | % |  |
| 73 | `soundLevel` | `u8` |  | 0 off to 3 |
| 74 | `podSensors` | `u8` |  | 1 static, 2 laser, 4 airspeed: reporting now |
| 75 | `checksDone` | `u8` |  | Start-up checks settled, of 9 |
| 76 | `podRttMs` | `u16` | ms |  |
| 78 | `frameRate10` | `u16` | 0.1 fps | The panel's own frame rate |
| 80 | `simThrottle` | `f32` | 0..1 |  |
| 84 | `uptimeS` | `u32` | s |  |
| 88 | `airspaceEffective` | `u32` | yyyymmdd | 0 when there is no airspace store |
| 92 | `airspaceExpires` | `u32` | yyyymmdd |  |
| 96 | `internalFreeKb` | `u16` | KB | The panel's free internal memory |
| 98 | `streamHz` | `u8` |  | Flight messages a second being sent |
| 100 | `panelId` | `char[8]` |  |  |
| 108 | `firmware` | `char[24]` |  | When the firmware was built |
| 132 | `aircraftName` | `char[20]` |  |  |
| 152 | `navdataDate` | `char[12]` |  |  |
| 164 | `approachCycle` | `char[8]` |  |  |
| 172 | `podId` | `char[16]` |  |  |
| 188 | `podWord` | `char[20]` |  | The pod link in a word |
| 208 | `phoneName` | `char[24]` |  | The phone the panel is paired with |
| 232 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### AlertDetail

Type 7, 144 bytes, 2 a second, and at once when it changes. Signed. `level` 0 means no alert.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `level` | `u8` | one of [AlertLevel](#alertlevel) |  |
| 13 | `serial` | `u8` |  | Matches Flight.alertSerial |
| 16 | `text` | `char[24]` |  |  |
| 40 | `detail` | `char[96]` |  | The second line under a caution or an advisory |
| 136 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Procedure

Type 8, 824 bytes, 1 a second while an approach is flown. Signed. `count` is 0 when no approach is flown.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `count` | `u8` |  |  |
| 13 | `step` | `u8` |  | The step being flown |
| 16 | `steps` | `ProcedureStep[40]` |  |  |
| 816 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Words

Type 11, 988 bytes, 2 a second, and at once when anything in it changes (at most 5 a second). Signed. What the panel writes on its flight display beyond the figures, composed by the panel as it draws them itself: the app writes the words in the tones given and composes none. A text is empty when the panel writes nothing there. The special characters are UTF-8: ° · ± and the en dash.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `flags` | `u16` | bits of [WordsFlag](#wordsflag) |  |
| 14 | `serial` | `u8` |  | Goes up by one each time anything after it changes |
| 15 | `barLeft` | `u8` | one of [BarLeft](#barleft) | How the left of the navigation bar is laid out |
| 16 | `barRight` | `u8` | one of [BarRight](#barright) | And its right |
| 17 | `barProgress` | `u8` | 0..255 | Progress: how far along the leg the aircraft is |
| 18 | `barLabelTone` | `u8` | one of [Tone](#tone) |  |
| 19 | `barTitleTone` | `u8` | one of [Tone](#tone) | The arrow's tone too |
| 20 | `barWhereTone` | `u8` | one of [Tone](#tone) |  |
| 21 | `barHeadTone` | `u8` | one of [Tone](#tone) |  |
| 22 | `barLineTone` | `u8` | one of [Tone](#tone) |  |
| 23 | `barDetailTone` | `u8` | one of [Tone](#tone) |  |
| 24 | `barFigureTone` | `u8` | one of [Tone](#tone) | `barFigure` and `barUnit` |
| 25 | `barSideTone` | `u8` | one of [Tone](#tone) | `barSide`. `barSideHead` is Dim |
| 26 | `bootTone` | `u8` | one of [Tone](#tone) | `bootHeadline`. Ice while starting, Green when ready, Amber when something needs a look |
| 27 | `viewTone` | `u8` | one of [Tone](#tone) | `viewLine`. `viewDetail` is Dim |
| 28 | `speedHead` | `Head[1]` |  | The speed column's head: the selected speed. A tap opens the speed sheet |
| 48 | `headingHead` | `Head[1]` |  | The heading strip's left end: the selected heading, or the course of the leg flown. A tap opens the heading sheet |
| 68 | `altitudeHead` | `Head[1]` |  | The altitude column's head: the selected altitude. A tap opens the altitude sheet |
| 88 | `trackHead` | `Head[1]` |  | The heading strip's right end, the heading head's twin: TRK and the GPS track, with a satellite before TRK. No tap. Empty while the panel starts, and while the heading box is itself the GPS track (its GPS tag) |
| 112 | `barLabel` | `char[28]` |  | NEAREST, NEAREST · DR, NEAREST TO LAST POSITION |
| 140 | `barTitle` | `char[24]` |  | The waypoint flown to, the nearest aerodrome, or the approach's step |
| 164 | `barWhere` | `char[56]` |  | 12.4 NM · 152°, WAITING FOR A POSITION, NO POSITION |
| 220 | `barWhen` | `char[16]` |  | ETA 14:32Z, or without a clock TURN 12° L. Ink |
| 236 | `barMark` | `char[8]` |  | GLIDE when the nearest aerodrome is within a glide. Green |
| 244 | `barText` | `char[120]` |  | MissedText: the plate's words for after the coded missed approach. Ink |
| 364 | `barHead` | `char[20]` |  | FROM LAST POSITION, MINIMUMS, MISSED APPROACH, PATH, PATH · ADVISORY, APPROACH |
| 384 | `barLine` | `char[56]` |  | NO POSITION, PAST KBFI, GLIDING, On path, 120 ft high, Climb to 3,000, the minimums, the approach's name |
| 440 | `barDetail` | `char[40]` |  | Figures from the last position, On along its course, 152°, BEST GLIDE 65 KT · 3:20 |
| 480 | `barFigure` | `char[8]` |  | Glide: the feet to spare or short |
| 488 | `barUnit` | `char[12]` |  | FT TO SPARE or FT SHORT |
| 500 | `barSideHead` | `char[12]` |  | ETE, MINIMUMS |
| 512 | `barSide` | `char[28]` |  | The time to the waypoint, the minimums, the altitude to be at |
| 540 | `barThen` | `char[16]` |  | THEN and the waypoint after this one. Dim |
| 556 | `bootHeadline` | `char[24]` |  | Boot: ALIGNING ATTITUDE, STARTING GPS, READY, CHECK SYSTEMS |
| 580 | `bootHint` | `char[64]` |  | Under it, a sentence. Dim |
| 644 | `bootChecks` | `u8[9]` | one of [CheckState](#checkstate) | One for each start-up check, in the Systems page's order |
| 653 | `viewLine` | `char[20]` |  | With no attitude: ATTITUDE ALIGNING while the panel starts or while ViewAligning, else the caution ATTITUDE, which is empty while the ATTITUDE FAIL alert says it. Empty while there is an attitude |
| 673 | `viewDetail` | `char[56]` |  | Under the line: No data from the cabin attitude sensor; aligning, Turning · fly the standby until the horizon returns |
| 729 | `barNearCount` | `u8` |  | How many of `barNear` are set. 0 unless `barLeft` is Nearest |
| 732 | `barNear` | `Nearby[4]` |  | The nearest aerodromes with a runway long enough, nearest first |
| 876 | `gpsTone` | `u8` | one of [Tone](#tone) | The GPS chip's satellite and `gpsWords`: Ink for a fix, Amber when something is wrong, Dim while a receiver on the ground is still searching. Its edge is a faint white hairline for Ink, else this tone's |
| 877 | `gpsFlags` | `u8` | bits of [GpsFlag](#gpsflag) |  |
| 878 | `gpsCount` | `u8` |  | Satellites used, as the chip writes them |
| 879 | `baroGpsTone` | `u8` | one of [Tone](#tone) | `baroGpsWord`'s |
| 880 | `baroGps` | `u16` | 0.01 inHg | The altimeter card's GPS setting (SNS-166): the setting check's offer while it makes one (State.BaroAdvised, and then the figure is in ice), else the card's own, steadied. 0 with no GPS altitude |
| 884 | `gpsWords` | `char[16]` |  | After the satellite: 2D, DR ±0.4 NM, SEARCHING, NO POSITION, NO RECEIVER, NO DATA, SPOOFING, JAMMING. Empty for a 3D fix: the satellite and the count say it |
| 900 | `baroGpsWord` | `char[16]` |  | What qualifies `baroGps`, at its key's top right: DOUBTED or INTERFERENCE, SETTLING, ABOVE 18,000, or how far it may be out (±0.03). Empty while the check offers it |
| 916 | `chipSince` | `u32[16]` | ms | For each bit of the Flight message's `chips`, by its number: the panel's clock when that row of the alert list came up, which the list counts its time from. 0 when it is not up, and for SIM, SIM PAUSED and DRIVING, which are not timed |
| 980 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Pack

Type 9, 152 bytes, every 4 seconds for each pack, and twice a second for one that is open. Signed, as every message of the stream is. `hash`, `tag` and `opener` are set once `state` is Ready: the app fetches only on a Ready Pack that carries the number of its own PackOpen.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `kind` | `u8` | one of [PackKind](#packkind) |  |
| 13 | `state` | `u8` | one of [PackState](#packstate) |  |
| 14 | `chunkBytes` | `u16` | bytes | The size of every piece but the last |
| 16 | `bytes` | `u32` | bytes | The file's length. 0 when there is none |
| 20 | `prepared` | `u32` | bytes | How much of it has been read through, while Preparing |
| 24 | `effective` | `u32` | yyyymmdd | Airspace: the day it takes effect. 0 otherwise |
| 28 | `expires` | `u32` | yyyymmdd | Airspace: the day it runs out. 0 otherwise |
| 32 | `tag` | `u32` |  | The first four bytes of `hash`: every piece and every Fetch names the file by it |
| 36 | `cycle` | `char[8]` |  | Approaches: the FAA cycle |
| 44 | `edition` | `char[8]` |  | Approaches: the NAV CANADA edition |
| 52 | `built` | `char[16]` |  | Approaches: when the pack was built |
| 68 | `hash` | `u8[32]` |  | SHA-256 of the whole file |
| 100 | `note` | `char[40]` |  | Why it was stopped, in plain words |
| 140 | `opener` | `u32` |  | Ready: the `b` of the PackOpen that opened it, so a Ready recorded earlier is not taken for the answer to this one. 0 otherwise |
| 144 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Chunk

Type 10, 1048 bytes, up to 250 a second while pieces are wanted, after every other message. Not signed: the whole file is held to the hash in the signed Pack. A piece whose `crc` does not match its bytes is thrown away and asked for again.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `kind` | `u8` | one of [PackKind](#packkind) |  |
| 10 | `bytes` | `u16` | bytes | How many bytes of `data` are the file's |
| 12 | `tag` | `u32` |  | Pack.tag: which file this is a piece of |
| 16 | `index` | `u32` |  | The piece's number: it starts at index times Pack.chunkBytes |
| 20 | `crc` | `u32` |  | CRC-32 (the zip one) of those bytes |
| 24 | `data` | `u8[1024]` |  |  |

### GroundPiece

Type 12, 1068 bytes, up to 250 a second with pack pieces, while the phone wants chunks, after every other message. Not signed piece by piece: `mac` signs the whole chunk. A piece whose `crc` does not match its bytes is thrown away. A chunk is used only when its pieces are all there, `mac` is the panel's, it unpacks, and its heights give `sum`.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `level` | `u8` |  | As Wanted |
| 9 | `kind` | `u8` | one of [GroundKind](#groundkind) |  |
| 10 | `index` | `u8` |  | This piece's number: it starts at index times 1024 of the packed chunk |
| 11 | `pieces` | `u8` |  | How many pieces the chunk is in. 1 for all but Heights |
| 12 | `row` | `u16` |  |  |
| 14 | `col` | `u16` |  |  |
| 16 | `store` | `u32` |  | GroundStore.tag of the store it is from |
| 20 | `total` | `u32` | bytes | The packed chunk's length. 0 but for Heights |
| 24 | `sum` | `u32` |  | CRC-32 (the zip one) of the chunk's 131,072 bytes of heights, as the store holds them |
| 28 | `bytes` | `u16` | bytes | How many bytes of `data` are the chunk's |
| 32 | `crc` | `u32` |  | CRC-32 of those bytes |
| 36 | `mac` | `u8[8]` |  | The chunk's signature, the same in each of its pieces: the HMAC under the pairing secret of its description and the SHA-256 of the packed chunk (phone-link.md, Ground) |
| 44 | `data` | `u8[1024]` |  |  |

### GroundStore

Type 13, 64 bytes, every 2 seconds while streaming. Signed.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `panelMs` | `u32` | ms |  |
| 12 | `tag` | `u32` |  | Which store: changes when another store is on the card. 0 with none |
| 16 | `state` | `u8` | one of [StoreState](#storestate) |  |
| 17 | `levels` | `u8` |  | How many levels the store has |
| 18 | `flags` | `u8` | bits of [StoreFlag](#storeflag) |  |
| 20 | `base` | `f32` | arcsec | Between level 0's samples |
| 24 | `tiles` | `u32` |  | The DEM tiles it was built from |
| 28 | `built` | `char[16]` |  | When it was built |
| 44 | `everyMs` | `u16` | ms | While Sparing, the least time between two chunks read from the card for the phone |
| 46 | `waiting` | `u16` |  | Chunks the phone has asked for that are not sent yet |
| 48 | `served` | `u32` |  | Chunks sent to the phone since power-on |
| 52 | `cardReads` | `u32` |  | Of them, read from the card for the phone |
| 56 | `mac` | `u8[8]` |  | Signature, under the session's key: the message is dropped without it |

### Ack

Type 16, 64 bytes, once for each command. Signed under the key of the session the command named. One that says BadSignature is not signed: the panel and the sender share no key.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `counter` | `u32` |  | The command's counter |
| 12 | `result` | `u8` | one of [Result](#result) |  |
| 14 | `command` | `u16` | one of [Cmd](#cmd) |  |
| 16 | `note` | `char[40]` |  | Why it was refused, in plain words |
| 56 | `mac` | `u8[8]` |  | Signature, under the key of the session the command named. 0 with BadSignature |

### Pong

Type 17, 28 bytes, once for each ping. Signed.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `appMs` | `u32` | ms | The ping's own time, sent back |
| 12 | `panelMs` | `u32` | ms | The panel's clock when it answered |
| 16 | `nonce` | `u32` |  | The ping's own number, sent back: the app takes a pong only for a ping it sent |
| 20 | `mac` | `u8[8]` |  | Signature, under the session's key. 0 when the panel has no session: such a pong tells the app nothing |

### Welcome

Type 18, 68 bytes, once for each hello. Signed with the pairing secret, since it is what gives the session, and it names the hello it answers.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `session` | `u32` |  | Goes into every command. 0 when the hello was refused |
| 12 | `panelMs` | `u32` | ms |  |
| 16 | `result` | `u8` | one of [Result](#result) |  |
| 20 | `panelId` | `char[8]` |  |  |
| 28 | `firmware` | `char[24]` |  |  |
| 52 | `challenge` | `u32` |  | With Challenge: the number the next hello must carry. 0 otherwise |
| 56 | `nonce` | `u32` |  | The `nonce` of the hello this answers: the app takes a welcome only for the hello it last said. 0 with BadVersion |
| 60 | `mac` | `u8[8]` |  | Signature, under the pairing secret, with Done and Challenge. 0 with BadSignature and BadVersion, which the panel cannot sign for this phone |

### Hello

Type 128, 48 bytes, when the app connects, and each 400 ms until welcomed. Signed.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `nonce` | `u32` |  | A random number, new for each hello and never 0: the welcome carries it back |
| 12 | `challenge` | `u32` |  | 0 in the first hello; then the number the panel's welcome asked for |
| 16 | `phoneName` | `char[24]` |  | Shown on the panel's Phone page |
| 40 | `mac` | `u8[8]` |  | Signature |

### Ping

Type 129, 16 bytes, 4 a second. Not signed: it only asks for the clock and keeps the stream coming.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `appMs` | `u32` | ms | The app's clock |
| 12 | `nonce` | `u32` |  | A random number, new for each ping: the pong carries it back, so a pong made ready beforehand answers nothing |

### Command

Type 130, 76 bytes, when the pilot acts; sent again each 120 ms until answered. Signed. `counter` rises by one for each new command; one sent again keeps its counter.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `session` | `u32` |  | From the welcome |
| 12 | `counter` | `u32` |  |  |
| 16 | `command` | `u16` | one of [Cmd](#cmd) |  |
| 20 | `a` | `i32` |  | See the command |
| 24 | `b` | `i32` |  |  |
| 28 | `x` | `f32` |  |  |
| 32 | `y` | `f32` |  |  |
| 36 | `latitude` | `f64` | deg |  |
| 44 | `longitude` | `f64` | deg |  |
| 52 | `text` | `char[16]` |  |  |
| 68 | `mac` | `u8[8]` |  | Signature |

### Fetch

Type 131, 52 bytes, while a pack is fetched: when the pieces last asked for have come, or 250 ms after the last one came. Signed. Each one replaces the one before. `counter` rises with each: one that does not is an old one sent again, and is not taken.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `session` | `u32` |  | From the welcome |
| 12 | `kind` | `u8` | one of [PackKind](#packkind) |  |
| 16 | `tag` | `u32` |  | Pack.tag |
| 20 | `first` | `u32` |  | The number of the first piece this asks about |
| 24 | `counter` | `u32` |  | Higher than in any Fetch of this session before it |
| 28 | `want` | `u8[16]` |  | 128 bits, lowest first: bit n set means piece first + n is wanted |
| 44 | `mac` | `u8[8]` |  | Signature |

### Want

Type 132, 288 bytes, when the chunks last asked for have come, when what the phone needs first changes, and every second while it wants any. Signed. Each one replaces the one before. `counter` rises with each: one that does not is an old one sent again, and is not taken.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 8 | `session` | `u32` |  | From the welcome |
| 12 | `counter` | `u32` |  | Higher than in any Want of this session before it |
| 16 | `store` | `u32` |  | GroundStore.tag of the store the chunks are wanted from. The panel sends nothing for another |
| 20 | `count` | `u8` |  | How many of `items` are set |
| 24 | `items` | `Wanted[16]` |  | The chunks, the most wanted first |
| 280 | `mac` | `u8[8]` |  | Signature |

### Repeated structures

#### PlanPoint

16 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `ident` | `char[8]` |  | Identifier |
| 8 | `latitude` | `i32` | 1e-7 deg |  |
| 12 | `longitude` | `i32` | 1e-7 deg |  |

#### PathPoint

8 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `east` | `i16` | 0.5 m | East of the origin |
| 2 | `north` | `i16` | 0.5 m | North of the origin (true) |
| 4 | `up` | `i16` | ft | Above the origin's altitude |
| 6 | `track` | `u16` | 0.01 deg | The path's direction here, true |

#### Head

20 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `label` | `char[8]` |  | The small title: SPD, HDG, NAV, ALT, PATH, GLIDE |
| 8 | `value` | `char[10]` |  | What is set: 105, 270°, 2,300. Empty when nothing is: the head writes dashes in Faint |
| 18 | `labelTone` | `u8` | one of [Tone](#tone) |  |
| 19 | `valueTone` | `u8` | one of [Tone](#tone) |  |

#### GlideField

28 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `ident` | `char[8]` |  | Empty when there is none |
| 8 | `latitude` | `i32` | 1e-7 deg |  |
| 12 | `longitude` | `i32` | 1e-7 deg |  |
| 16 | `nm` | `f32` | NM | Distance |
| 20 | `bearing` | `f32` | deg true |  |
| 24 | `spareFt` | `f32` | ft | Height to spare over it. Not a number when not judged |

#### Nearby

36 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `ident` | `char[8]` |  | The aerodrome. Empty past `barNearCount` |
| 8 | `miles` | `char[8]` |  | 9.6, 14: the distance in NM, without the unit |
| 16 | `bearing` | `char[8]` |  | 298° or 298°T |
| 24 | `relative` | `i16` | deg | The bearing less the track, right positive, -180..180; 32767 when there is no track |
| 26 | `glide` | `u8` |  | 1 when the glide model reaches it |
| 28 | `latitude` | `i32` | 1e-7 deg | Where it is, for the app's map |
| 32 | `longitude` | `i32` | 1e-7 deg |  |

#### Wanted

16 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `level` | `u8` |  | 0 to 7: level k has a sample every 3 * 2^k arc-seconds |
| 1 | `first` | `u8` |  | The first piece wanted. 0 for the whole chunk |
| 2 | `row` | `u16` |  | The chunk's row of the level: 256 samples a row, counted from 90° north |
| 4 | `col` | `u16` |  | Its column: 256 samples, counted east from 180° west |
| 8 | `mask` | `u8[8]` |  | 64 bits, lowest first: bit n set means piece first + n is wanted. All 0 for every piece from `first` |

#### ProcedureStep

20 bytes.

| At | Field | Type | Unit | Meaning |
| --- | --- | --- | --- | --- |
| 0 | `latitude` | `i32` | 1e-7 deg |  |
| 4 | `longitude` | `i32` | 1e-7 deg |  |
| 8 | `altitudeFt` | `i16` | ft | -32768 when the step has none |
| 10 | `flags` | `u8` | bits of [ProcedureFlag](#procedureflag) |  |
| 12 | `name` | `char[8]` |  | The fix |

### Named values

#### Type

| Value | Name | Meaning |
| --- | --- | --- |
| 1 | `Flight` | Panel to app, 50 a second: everything the flight display reads |
| 2 | `Nav` | Panel to app, 2 a second: the leg, the plan, the approach, airspace ahead |
| 3 | `Path` | Panel to app, 2 a second and on change: the flight director's path to fly |
| 5 | `Glide` | Panel to app, 1 a second: the engine-out picture |
| 6 | `Status` | Panel to app, 1 a second: aircraft profile, settings, pod, data on the card |
| 7 | `AlertDetail` | Panel to app, 2 a second and on change: the alert and its second line |
| 8 | `Procedure` | Panel to app, 1 a second while an approach is flown: its fixes |
| 9 | `Pack` | Panel to app, every 4 seconds for each pack and twice a second for one being fetched: a file on the card the phone may fetch |
| 10 | `Chunk` | Panel to app, while a pack is fetched: one piece of it |
| 11 | `Words` | Panel to app, 2 a second and on change: what the panel writes on its flight display, ready to draw |
| 12 | `GroundPiece` | Panel to app, while the phone wants terrain: one piece of a chunk of the terrain store, packed (TerrainCodec.h) |
| 13 | `GroundStore` | Panel to app, every 2 seconds: the terrain store on the card, and how the panel is serving it to the phone |
| 16 | `Ack` | Panel to app: the answer to one command |
| 17 | `Pong` | Panel to app: the answer to a ping, for matching the two clocks |
| 18 | `Welcome` | Panel to app: the answer to a hello |
| 128 | `Hello` | App to panel, signed: start streaming to me |
| 129 | `Ping` | App to panel, 4 a second: keep streaming, and tell me your clock |
| 130 | `Command` | App to panel, signed: do one thing |
| 131 | `Fetch` | App to panel, signed: send these pieces of a pack |
| 132 | `Want` | App to panel, signed: send these chunks of the terrain store, in this order |

#### Valid

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Attitude` | Bank and pitch are real |
| 1 | `Heading` | Heading is real |
| 2 | `Ias` | Indicated airspeed |
| 3 | `Tas` | True airspeed |
| 4 | `Gs` | Groundspeed (a GPS fix now) |
| 5 | `Track` | GPS track |
| 6 | `Altitude` | Altitude tape |
| 7 | `Vs` | Vertical speed |
| 8 | `Load` | Load factor |
| 9 | `Slip` | Slip angle |
| 10 | `Turn` | Turn rate |
| 11 | `Position` | A GPS fix now |
| 12 | `Place` | Somewhere to measure from: a fix, the last one, or dead reckoning |
| 13 | `GpsAltitude` | GPS altitude |
| 14 | `Wind` | A learned wind |
| 15 | `Clock` | UTC date and time |
| 16 | `Course` | A direction over the ground to steer by |
| 17 | `Drift` | Track against heading |
| 18 | `View` | The outside view may be drawn from viewLatitude, viewLongitude, viewAltitudeM |
| 19 | `TrueHeading` | trueHeading |
| 20 | `Marker` | The flight path marker is shown |
| 21 | `BearingView` | bearingView: where the waypoint is from the nose |
| 22 | `OutsideAir` | outsideAirC10: the outside air's temperature, from airTemp's source |
| 23 | `Humidity` | humidity: the SHT41's relative humidity |
| 24 | `SpeedTrend` | speedTrendKt: the airspeed's trend is shown on the speed tape |

#### AirTemp

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Sht41` | The outside air is from the pod's SHT41 |
| 1 | `PodBox` | From the pod's BMP585, inside the pod: a stand-in |
| 2 | `Cabin` | From the cabin's pressure sensor: a stand-in |
| 3 | `Corrected` | The stand-in is corrected by what it read beside the SHT41 |
| 4 | `StandIn` | Say the stand-in at the foot of the airspeed tape: OAT POD BOX, OAT CABIN or OAT ISA |
| 5 | `StandardDay` | True airspeed is the standard day's, not from a temperature measured |
| 6 | `Measured` | The OAT cell under the speed column writes `outsideAirC10`: from the SHT41, or from a stand-in once it was compared beside the SHT41, and not the standard day's. Clear: dashes |
| 7 | `Amber` | The OAT cell's figure is in amber: a stand-in's, as the foot of the airspeed tape says |

#### Chip

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `AttDisagree` | ATT DISAGREE |
| 1 | `DeadReckoning` | DR |
| 2 | `NoPosition` | NO POSITION |
| 3 | `GpsInterference` | GPS INTERFERENCE |
| 4 | `Sim` | SIM |
| 5 | `SimPaused` | SIM PAUSED |
| 6 | `TerrainFail` | TERRAIN FAIL |
| 7 | `TerrainNotAvailable` | TERRAIN N/A |
| 8 | `HdgDisagree` | HDG DISAGREE |
| 9 | `HdgGps` | HDG GPS: the compass is left out of the heading |
| 10 | `HdgCompass` | HDG COMPASS: the GPS is left out of the heading |
| 11 | `TerrainInhibit` | TERRAIN INHIBIT, in ice: the pilot's inhibit, a mode chosen |
| 12 | `LandingHere` | LANDING HERE, in ice: the pilot's forced landing, a mode chosen |
| 13 | `Driving` | DRIVING, in ice, at the top right with SIM: the panel is in a car (drivingMode), and shows no wind. Since version 7 |

#### State

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Sim` | The simulator is flying, not the aircraft |
| 1 | `Paused` | The simulator is paused |
| 2 | `Booting` | The panel is still starting |
| 3 | `Flying` | In the air, as the position keeper judges it |
| 4 | `TerrainWarning` | Ground near the aircraft's height is red, not amber |
| 5 | `LaserExpected` | Low enough that the laser should be measuring |
| 6 | `HeightMarked` | The laser's range is over 50 ft more than the height shown |
| 7 | `HeightCloser` | Something is closer than the ground below |
| 8 | `TiltLimited` | Banked or pitched too far for the laser |
| 9 | `CabinStatic` | The cabin sensor stands in for the static port |
| 10 | `AltDisagree` | The two static sensors disagree |
| 11 | `HeadingMagnetic` | A calibrated compass heading |
| 12 | `NorthMagnetic` | Courses and headings are shown magnetic |
| 13 | `VsCaution` | The vertical speed figure is amber |
| 14 | `BaroAdvised` | The panel suggests baroSuggested |
| 15 | `WaitingAltitude` | No altitude yet, still starting (WAIT, not INOP) |

#### HeadingSource

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoHeading` | None |
| 1 | `Magnetic` | Compass |
| 2 | `Estimate` | EST |
| 3 | `Relative` | REL |
| 4 | `Gps` | GPS: magnetic from the GPS track alone, the compass left out or absent |

#### LoadRange

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Normal` |  |
| 1 | `Caution` |  |
| 2 | `Critical` |  |

#### TurnZone

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Below` |  |
| 1 | `Standard` |  |
| 2 | `Brisk` |  |
| 3 | `Steep` |  |
| 4 | `Critical` |  |

#### TurnFlag

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Bar` | The trend bar is wanted |
| 1 | `Written` | The figure is written |
| 2 | `Met` | The turn is on the director's notch |

#### AltitudeSource

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoAltitude` |  |
| 1 | `Static` | The pod's static port |
| 2 | `Cabin` | The cabin sensor |

#### HeightSource

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoHeight` |  |
| 1 | `Laser` |  |
| 2 | `Gps` | GPS over the terrain store |

#### PlaceSource

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoPlace` |  |
| 1 | `Fix` | GPS |
| 2 | `Last` | The last position |
| 3 | `DeadReckoning` |  |

#### Ring

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoRing` | No ring is being drawn |
| 1 | `Escape` | A terrain escape calls: a ring in the escape's colour (boxEscape, boxUrgent) that grows from the box for 700 ms, as the escape begins and every 1.3 s while the marker is out of the box |
| 2 | `Green` | One green ring that grows from the box for 750 ms: a target captured, or an escape flown and over |

#### HeadGlow

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoGlow` |  |
| 1 | `Heading` | The heading strip's head |
| 2 | `Altitude` | The altitude column's head |
| 3 | `Speed` | The speed column's head |

#### AlertLevel

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoAlert` |  |
| 1 | `Advisory` |  |
| 2 | `Caution` |  |
| 3 | `Warning` |  |

#### AlertTerrain

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Clear` |  |
| 1 | `Sink` |  |
| 2 | `Closing` |  |
| 3 | `Pull` |  |

#### AlertCue

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoCue` |  |
| 1 | `Left` |  |
| 2 | `Right` |  |
| 3 | `Up` |  |
| 4 | `Down` |  |

#### Fd

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `On` | The flight director is on |
| 1 | `Valid` | It has an attitude to steer from |
| 2 | `Capturing` | A climb or descent is under way |
| 3 | `LevelChange` | FLC is chosen over a rate |
| 4 | `TunnelShown` | The path to fly is shown |
| 5 | `TunnelInside` | The aircraft is inside it |
| 6 | `BoxLock` | The path marker is in the box |
| 7 | `HeadingLocked` | On the selected heading |
| 8 | `AltitudeLocked` | On the selected altitude |
| 9 | `NavLocked` | On course |
| 10 | `LateralFlashing` | The lateral mode was just lost |
| 11 | `VerticalFlashing` | The vertical mode was just lost |
| 12 | `Escaping` | A terrain escape is commanded |
| 13 | `AltitudeActive` | An altitude change is being tracked |
| 14 | `HeadingActive` | A heading change is being tracked |
| 15 | `SpeedLocked` | On the selected speed |

#### Lateral

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Roll` | ROL |
| 1 | `Heading` | HDG |
| 2 | `Nav` | NAV |
| 3 | `Unset` | Nothing set: no bank asked for |

#### Vertical

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Pitch` | PIT |
| 1 | `VerticalSpeed` | VS |
| 2 | `Altitude` | ALT |
| 3 | `LevelChange` | FLC |
| 4 | `Glide` | GLD |
| 5 | `Glidepath` | PATH |
| 6 | `Unset` | Nothing set: no climb or descent asked for |

#### PathShape

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Tunnel` | Heading and altitude both set: the square tunnel, `halfM` from its middle to each wall |
| 1 | `Curtain` | Only the way to go is set: two walls along the track, standing on the ground and rising out of sight, with no floor or roof. `up` is unused |
| 2 | `Level` | Only the altitude is set: one line at that altitude, straight ahead along the track, `halfM` either side of it. `up` is the altitude, as for the tunnel |

#### Escape

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoEscape` |  |
| 1 | `Climb` |  |
| 2 | `Turn` |  |

#### Power

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Right` |  |
| 1 | `Add` | Add power |
| 2 | `Reduce` | Reduce power |

#### Leg

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Active` | A leg is selected |
| 1 | `Direct` | It is a direct-to |
| 2 | `OriginPending` | Waiting for a position to start from |
| 3 | `Valid` | There is a position to steer from |
| 4 | `Stale` | That is not a fix now |
| 5 | `Reckoned` | Dead reckoning |
| 6 | `NearestKnown` | The nearest aerodrome is known |
| 7 | `Eta` | etaHour and etaMinute are set |

#### Approach

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Flown` | An approach is being flown |
| 1 | `Valid` |  |
| 2 | `OnFinal` |  |
| 3 | `Missed` | Flying the missed approach |
| 4 | `BelowMinimums` |  |
| 5 | `Holding` |  |
| 6 | `PathGuided` | Flown with a vertical path |
| 7 | `BelowPath` |  |

#### Airspace

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Visible` | What is told of airspace is shown: the strip, or the line |
| 1 | `KeepOut` | It is airspace to stay out of: amber |
| 2 | `Close` | The path goes into it within the minute: its edge is firmer, and a bar stands at its left |
| 3 | `Inside` | The aircraft is in it |
| 4 | `Stale` | The airspace store's cycle is over: DATA EXPIRED after `airspaceTag`, in amber |
| 5 | `Gate` | The path goes into it at `airspaceGateLatitude`, `airspaceGateLongitude`, `airspaceGateFt` |
| 6 | `Told` | `airspaceRecord` is the airspace told of. Set while it fades too, and whatever hides the strip |

#### GlideFlag

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Known` | The glide has been worked out |
| 1 | `AnyField` | There is a field to offer |
| 2 | `InReach` | The best field is in reach |
| 3 | `Area` | reachNm is set |
| 4 | `Active` | A glide is declared |
| 5 | `Judged` | The field glided to has been judged |
| 6 | `OnSpeed` | At best glide speed |
| 7 | `NoticeCaution` | The notice is a caution |

#### Setting

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `AutoBrightness` |  |
| 1 | `Telemetry` | The data line |
| 2 | `Ribbon` | Retired: was the course ribbon, gone on 12 December 2026. Never set; not to be used again |
| 3 | `Live` | The aircraft's sensors, not the simulator |
| 4 | `Paused` |  |
| 5 | `TiltSteering` | The simulator is flown by tilting the panel |
| 6 | `Terrain` | The terrain store is in |
| 7 | `Approaches` | The approach pack is in |
| 8 | `AirspaceStore` | The airspace store is in |
| 9 | `PodPaired` |  |
| 10 | `PodFresh` | The pod is answering |
| 11 | `Booting` |  |
| 12 | `SimCrashed` |  |
| 13 | `AirspaceView` | Airspace stands in the panel's outside view, and so in the phone's |

#### Tone

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Ink` | White: what is so |
| 1 | `Dim` | Grey: a label, or a quiet figure |
| 2 | `Faint` | Dark grey: nothing to say |
| 3 | `Ice` | Pale blue: what the pilot asked for, or the panel at work |
| 4 | `Magenta` | Navigation: where to go |
| 5 | `Green` | Achieved, or well |
| 6 | `Amber` | A caution |
| 7 | `Red` | A warning |
| 8 | `Gold` | This aircraft |
| 9 | `Reaching` | Ice turning green as the target is reached: mixed by Flight's `speedLit`, `headingLit` or `altitudeLit`, the head's own |
| 10 | `Escape` | A terrain escape in its alert's colour, amber for the caution and red for the warning: mixed by Flight's `boxUrgent` |
| 11 | `Flashing` | Amber and Faint in turn, 350 ms each: a mode that was just lost |

#### BarLeft

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Blank` | Nothing: the panel is starting (`Boot`), or no Words yet |
| 1 | `Nearest` | No leg. `barLabel` above; the aerodromes of `barNear`, nearest first, as many as fit: each its ident large, with an arrow turned to it beside its miles over its bearing, and GLIDE over it in green when within a glide. `barTitle`, `barWhere` and `barMark` are the first of them as one line |
| 2 | `NoNearest` | No leg and no position yet: `barTitle` over `barWhere` |
| 3 | `Leg` | An arrow in the title's tone, `barTitle` (the waypoint) large beside it; under it `barWhere`, then a dot and `barWhen` when there is one |
| 4 | `LegWaiting` | The arrow and `barTitle`; under it `barWhere` in semibold: no position to measure from |
| 5 | `Step` | An approach: the arrow and `barTitle` (the step flown now) in the title's tone; under it `barWhere` |
| 6 | `MissedText` | The coded missed approach is done: an amber arrow and `barText`, the plate's words, on two lines across the whole bar |

#### BarRight

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Nothing` | Nothing right of the left part |
| 1 | `Position` | Retired in version 7 (17 December 2026): was where the position comes from, against the right edge, now the GPS chip (`gpsWords`). Never sent; not to be used again |
| 2 | `Lines` | After a divider, `barLine` in semibold over `barDetail` |
| 3 | `Glide` | After a divider, `barFigure` large with `barUnit` after it, or `barLine` when there is no figure; under it `barDetail`, small |
| 4 | `Progress` | After a divider: `barHead` above; a line from the aircraft's chevron, `barProgress` of the way along, to the waypoint's dot; over the dot `barSideHead`, under it `barSide`; `barThen` under the line's start |
| 5 | `Minimums` | After a divider, `barHead` over `barLine` in ice, as the MINIMUMS banner is: at the minimums |
| 6 | `Missed` | After a divider, `barHead` over `barLine` |
| 7 | `OnPath` | After a divider, `barHead` over `barLine`; against the right edge `barSideHead` over `barSide` |
| 8 | `Fix` | Retired in version 7 (17 December 2026): was a GPS fix against the right edge, now the GPS chip and the TRK head. Never sent; not to be used again |
| 9 | `Approach` | After a divider, `barHead` over `barLine`; against the right edge, level with the head, `barSide` |

#### CheckState

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Pending` | Not begun |
| 1 | `Working` | Being worked on: pulses |
| 2 | `Passed` |  |
| 3 | `Acquiring` | Well, and still settling: pulses |
| 4 | `Attention` | Amber |
| 5 | `Failed` | Red |

#### WordsFlag

| Bit | Name | Meaning |
| --- | --- | --- |
| 1 | `Boot` | The panel is starting: the bar shows `bootHeadline`, `bootHint` and `bootChecks` in place of navigation |
| 2 | `BootReady` | Every start-up check has settled |
| 3 | `ViewWaiting` | No attitude, and the panel has just started: the outside view is dark and waits, with no caution. `viewLine` is written once the attitude is late |
| 4 | `MinimumsNew` | The minimums were reached in the last 5 s. Still sent; neither screen draws it since the minimums' flashing amber box went |
| 5 | `Recorder` | The recorder has something to say: an amber dot on the Menu key |
| 6 | `Gliding` | The engine is out: a tap on the altitude head opens the emergency page |
| 7 | `ViewAligning` | The attitude is there and still being found, after a restart in a turn: no horizon, `viewLine` in its tone with the working mark, `viewDetail` under it in Dim. Not a failure: no caution |

#### GpsFlag

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Shown` | The GPS chip is drawn, over the bar and left of the height's cell. Not while the panel starts |
| 1 | `Count` | `gpsCount` is written after the words, in Ink |
| 2 | `Sbas` | SBAS after the count, in Dim: the fix is corrected |

#### ProcedureFlag

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Final` | The final approach fix |
| 1 | `MissedPoint` |  |
| 2 | `Missed` | Part of the missed approach |
| 3 | `Hold` |  |

#### Result

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Done` | Carried out |
| 1 | `BadSignature` | Not signed with this panel's pairing secret |
| 2 | `Stale` | Older than a command already taken |
| 3 | `Unknown` | No such command |
| 4 | `Refused` | Understood, and not possible now: see note |
| 5 | `BadSession` | Say hello again |
| 6 | `Challenge` | A hello: say it again with the welcome's `challenge` in it |
| 7 | `BadVersion` | A hello: the app speaks another version of these messages than the panel |

#### Cmd

| Value | Name | Meaning |
| --- | --- | --- |
| 1 | `SetBaro` | a: altimeter setting in hundredths of inHg |
| 3 | `SetHeading` | x: degrees, in the north the display shows. Selects HDG |
| 4 | `SetAltitude` | a: feet |
| 5 | `SetRate` | a: 0 for FLC, else feet a minute |
| 6 | `Pick` | a: one of Pick |
| 7 | `SetSpeed` | a: knots, indicated |
| 8 | `Clear` | a: 0 the heading (the leg itself is kept), 1 the altitude, 2 the speed. That target is unset |
| 10 | `DirectTo` | a: waypoint kind (0 point, 1 aerodrome, 2 navaid, 3 fix); text: identifier; latitude, longitude: where it is |
| 11 | `EndRoute` | Stop flying the leg |
| 20 | `FlyApproach` | text: aerodrome; a: approach number in its block; b: join choice, -1 for the usual one; x: the approach's final course, as a check |
| 21 | `GoAround` |  |
| 22 | `StopApproach` |  |
| 30 | `GlideTo` | text: aerodrome identifier; latitude, longitude: where it is |
| 31 | `EndGlide` |  |
| 40 | `Simulator` | a: 1 simulator, 0 the aircraft's sensors |
| 41 | `SimPause` | a: 1 paused, 0 running |
| 42 | `SimReset` | a: 0 low, 1 high |
| 43 | `SimThrottle` | x: 0 to 1 |
| 44 | `SimSteer` | x: bank asked for, y: pitch asked for, degrees |
| 45 | `SimFault` | a: fault number, b: 1 set, 0 clear |
| 46 | `SimPlace` | Move the simulator. a: 0 jump there, 1 start on the way in to it (aerodromes); b: waypoint kind; text, latitude, longitude: as DirectTo |
| 50 | `Brightness` | a: -1 dimmer, 1 brighter, 0 toggle automatic |
| 51 | `Sound` | a: level 0 to 3 |
| 52 | `ShowTelemetry` | a: 1 or 0 |
| 53 | `ShowRibbon` | Retired: was the course ribbon's switch, gone on 12 December 2026. Ignored; not to be used again |
| 60 | `MarkLog` | Put a mark in the blackbox |
| 70 | `PackOpen` | a: one of PackKind. b: a number of the phone's own choosing, new for each PackOpen, which the panel's signed Pack carries back in `opener`; its lowest bit set asks for the file to be read through again though its hash is known. Get that file of the card ready to fetch. Sent again for a pack that is open, it changes `opener` and nothing else. Refused while flying |
| 71 | `PackClose` | a: one of PackKind. The fetch is over |

#### PackKind

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Airspace` | The airspace store, airspace/airspace.bin |
| 1 | `Approaches` | The approach pack, approach/approaches.bin |
| 2 | `Runways` | The card's runways, navdata/runways.bin (terrain/ on older cards) |
| 3 | `Obstacles` | The card's obstacles, obstacles/obstacles.bin (terrain/ on older cards) |

#### GroundKind

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Heights` | The chunk's heights follow, packed, in `pieces` pieces |
| 1 | `Water` | The store has none there: open water at sea level, as the panel takes it. One piece, no data |
| 2 | `Failed` | The card could not give it now. Ask again later. One piece, no data |
| 3 | `Refused` | Not a chunk of this store (a level or place it cannot have). One piece, no data |

#### StoreState

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NoStore` | No card, or no terrain store on it: there is no ground to send |
| 1 | `Starting` | The card is not read yet |
| 2 | `Ready` | Chunks may be asked for |
| 3 | `Faulty` | The store failed its checks (TERRAIN FAIL): nothing is sent from it |

#### StoreFlag

| Bit | Name | Meaning |
| --- | --- | --- |
| 0 | `Sealed` | Every chunk carries the store's own CRC-32, which `sum` is |
| 1 | `Sparing` | In flight, or perhaps in flight: the card is read for the phone at most once every `everyMs`, and only while the flight display needs nothing from it |

#### PackState

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Absent` | The card has no such file |
| 1 | `Present` | On the card, and not open |
| 2 | `Preparing` | Open: the panel is reading it through for its length and hash |
| 3 | `Ready` | Open: pieces may be asked for |
| 4 | `Stopped` | The panel closed it: see note |

#### Pick

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `Left90` |  |
| 1 | `Right90` |  |
| 2 | `Reverse` |  |
| 3 | `Waypoint` | Direct to the leg's waypoint |
| 4 | `FollowLeg` |  |
| 5 | `Hold` | Hold this heading |
| 6 | `Level` | Level here |
| 7 | `Down1000` |  |
| 8 | `Down500` |  |
| 9 | `Up500` |  |
| 10 | `Up1000` |  |
| 11 | `Vfr` | The next VFR cruising altitude |
| 12 | `SpeedHere` | The present airspeed |
| 13 | `SpeedClimb` | The profile's cruise climb speed, FLC's going up |
| 14 | `SpeedGlide` | Best glide |
| 15 | `SpeedApproach` | The final approach speed |
| 16 | `SpeedDescent` | The profile's descent speed, FLC's going down |
| 17 | `SpeedBestRate` | VY, best rate of climb |

<!-- phonelink:end -->
