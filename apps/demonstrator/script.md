# Demonstrator script

The tour is self-guided: human clicks Next, the guide narrates and
starts processes, nothing else on screen is synthetic. This file is
the script of record — window copy, terminal wire-show, human action,
guide action. `demonstrator.py` implements it; when they disagree,
this file wins and the code follows.

**Design rule #1.** The human drives every app. The guide owns its own
bind seat and the countdown *process* only. No synthetic clicks, no
seat-taking.

**Two channels.** The window demonstrates. The terminal logs the
underneath — commands, packs, wire. Short window, honest terminal.

**Register.** Hi, welcome / Cool, huh? / Dead Ahead. Not brochure
voice. Not AI speak. Unix devs who read HN. Say what is not proven.

**Screenshots are out.** The demo does not care about screenshots.

**Live-edit of blueprints is out** as a beat. They can, if they want;
it needs docs and they can fuck it up. It breaks the flow.

---

## Phase A — squiz: no daemon

One-shot harness. No facaded, no DB. Window demonstrates; terminal
logs the underneath.

### A1 · Welcome

| | |
|---|---|
| **Window** | Hi, welcome to the Facade demo |
| | Click [Next] |
| **Terminal** | *(quiet)* |
| **Human** | Click Next. |
| **Guide** | Nothing. |

### A2 · This window is an app

| | |
|---|---|
| **Window** | This window is the demonstrator app. |
| | You can read its blueprint in |
| | `apps/demonstrator/demonstrator.face` |
| | You can edit it. |
| **Terminal** | print the path (and the file if we want) |
| **Human** | Read. Next. |
| **Guide** | Nothing. |

### A3 · squiz

| | |
|---|---|
| **Window** | This demo runs in "squiz", Facade's simple test harness. |
| | One blueprint. One face. No daemon. |
| **Terminal** | `$ squiz -f veneer -b demonstrator.face -l demonstrator.py` |
| | `one-shot harness — one blueprint, one face, one logic, private socket` |
| | `not the product; the thing you use to poke Facade before you commit` |
| | `to a session. (facaded is the session later.)` |
| **Human** | Next. |
| **Guide** | Nothing. |

### A4 · veneer / Face

| | |
|---|---|
| **Window** | This app is rendered in "veneer", a GTK Face. |
| | A Face is a Facade renderer. |
| **Terminal** | `faces/veneer/veneer` |
| **Human** | Next. |
| **Guide** | Nothing. |

### A5 · CSS

| | |
|---|---|
| **Window** | Facade doesn't style like HTML, but some Faces accept CSS. |
| | The next screen hot-reloads CSS. |
| **Terminal** | `faces/veneer/gtk-*.css` |
| **Human** | Next. |
| **Guide** | Nothing. |

### A6 · Skin flick

| | |
|---|---|
| **Window** | Cool, huh? |
| **Terminal** | `  [HH:MM:SS] gtk-aqua.css` *(one line every 2s)* |
| **Human** | Watch. Next when done. |
| **Guide** | Overwrite `live.css` every 2s with the next skin; strictly bump mtime. Loop until Next. Opening skin is `gtk-bluepencil.css` (draft); A6 is the dull→technicolor reveal. |

### A7 · Skin holds

| | |
|---|---|
| **Window** | That was CSS. Same tree, new skin. |
| **Terminal** | `skin flick: stopped — window stays on <last>.css` |
| **Human** | Next. |
| **Guide** | Stop writing. Do not revert the file. Window keeps the last skin. |

### A7b · One CSS, whole desktop

| | |
|---|---|
| **Window** | If you configured your desktop to use one Face (like veneer) |
| | for all your apps, then one CSS file change could restyle the |
| | whole desktop. |
| | Every minute, a process could slowly evolve that file and |
| | update it every minute, forever. Just saying. |
| **Terminal** | `one Face + one CSS file → whole desktop` |
| | `a process could evolve it every minute, forever` |
| **Human** | Next. |
| **Guide** | Nothing. Let it hang in the air. |

### A8 · facaded

| | |
|---|---|
| **Window** | That was squiz — a harness, not the OS. |
| | Next closes it and starts facaded, a real session. |
| **Terminal** | `^C squiz (narrator will rebirth on facaded)` |
| | `$ facaded --config …/config` |
| | guide rebinds |
| **Human** | Next. |
| **Guide** | Stop both squiz, start sandbox facaded, reconnect guide, restart countdown. **User does not start facaded.** |

---

## Phase B — facaded: the session

The demonstrator itself is now running in facaded. Same narrator
window, new substrate. Guide owns processes; human drives apps.

### B1 · now in facaded

| | |
|---|---|
| **Window** | This is the same demonstrator app. |
| | It is running in facaded now. |
| **Terminal** | `facaded --home test/demonstrator/tmp` |
| | `REGISTER demonstrator → session 1` |
| | *(show that it is a session, not a one-shot squiz)* |
| **Human** | Next. |
| **Guide** | Already restarted narrator under sandbox facaded (A9). Nothing else. |

### B2 · countdown — how to play

| | |
|---|---|
| **Window** | Here is Countdown. |
| | Start, Stop, Reset, Toggle. |
| | Toggle turns one window into two. |
| **Terminal** | `REGISTER countdown → session 2` |
| | `$ countdown --blueprint countdown.face` |
| **Human** | Play: Start / Stop / Reset. Toggle View (1↔2). Count never stops. |
| **Guide** | Bring up countdown against facaded. Never its seat. |

### B3 · visage — different Faces

| | |
|---|---|
| **Window** | Same app. Three Faces. |
| | Run Countdown in a different Face. |
| **Terminal** | `CMD_SWITCH_FACE  veneer → flint   (count=42)` |
| | `CMD_SWITCH_FACE  flint → dandy    (count=41)` |
| | `CMD_SWITCH_FACE  dandy → veneer   (count=40)` |
| **Human** | Pick veneer / flint / dandy. Count keeps running. |
| **Guide** | Bring up visage. Human chooses the face. Never the countdown seat. |

### B4 · i18n

Languages live in the **broker DB** (not squiz files). Line grows;
the [Next] button is the demo — it changes with the language, ending
on Pirate's **Dead Ahead**.

| | |
|---|---|
| **Window** | see step-through |
| **Terminal** | `CMD_IMPORT_I18N` + `CMD_SET_LANGUAGE` + reload |
| **Human** | Click Next through English → French → Russian → Pirate. |
| **Guide** | Each click: import pack, set language, reload surface. Last: "Cool." |

```
Languages are stored in .i18n files we have "English"                                     [Next]
Languages are stored in .i18n files we have "English", "French"                           [Suivant]
Languages are stored in .i18n files we have "English", "French", "Russian"                [Вперёд]
Languages are stored in .i18n files we have "English", "French", "Russian", and "Pirate"  [Dead Ahead]
Cool.                                                                                     [Next]
```

### B5 · i18n files are text

| | |
|---|---|
| **Window** | i18n files are text. |
| | they are stored in `~/.facade/i18n/` |
| | they are easy to edit |
| **Terminal** | show `arr.i18n` |
| **Human** | Next. |
| **Guide** | Soft invite. Files are the write path; lookup is the broker DB. |

### B6 · networked Facade

| | |
|---|---|
| **Window** | Facade can cross a machine. |
| | Next: two brokers, one app, real wire. |
| **Terminal** | `QUIC + PSK  —  not a tunnel for pixels` |
| **Human** | Next. |
| **Guide** | Nothing. The door into stage C. |

---

## Phase C — network

One box, two brokers, real QUIC + PSK. The guide prints commands and
narrates. **The human starts broker B and brochure — or skips.** The
guide never starts, stops, or drives either one.

Honest non-claim: co-located, same desktop. Prove topology via
`facade-ctl sessions` on A vs B and the `peer://` URI — not “window on
another machine.”

### C1 · Network, simulated

| | |
|---|---|
| **Window** | Two brokers, one box. Real QUIC + PSK. |
| | App on A. Window via B. |
| | Run the commands below — or Next to skip. |
| **Terminal** | `QUIC + PSK  —  not a tunnel for pixels` |
| | `$ test/demonstrator/tmp/start_peer.sh` |
| | *(or the two commands the script prints: facaded B, then brochure)* |
| | `  peer = quic://<lan-ip>:4433   share = brochure` |
| | `  share→peer  →  B spawns veneer  →  brochure window` |
| **Human** | Run the commands in another terminal (or skip). Browse the docs. Next when done. |
| **Guide** | Write B sandbox + certs + `start_peer.sh`. Print the commands. Never start them. Never take brochure's seat. |

If there is no non-loopback IP: say so honestly and skip to C2. Loopback
is a test, not the LAN proof.

### C2 · Do it for real

| | |
|---|---|
| **Window** | You already did the hard part on this machine. |
| | `tools/deploy.sh user@host` |
| | then `facade/doc/demo_peer.md` |
| **Terminal** | `$ tools/deploy.sh user@host` |
| | `  same configs, each host's own IP` |
| | `  PEER=quic://other:4433 N4_REMOTE=1` |
| **Human** | Read. Next. |
| **Guide** | Nothing. |

### C3 · Close

| | |
|---|---|
| **Window** | X11 ships pixels. Facade ships structure. |
| | Your turn — the tour is yours now. |
| **Terminal** | `apps/demonstrator/run.sh`  — this tour |
| | `apps/brochure/brochure`      — the doc display |
| | `./test/quic/test_net.sh`     — the peer spine |
| | `facade-ctl sessions`         — agent handle |
| **Human** | Quit when ready. |
| **Guide** | Nothing. |

---

## Cut / later extras (not this run)

These were in earlier drafts. Out of the main spine so B gets us to
networks fast. Put back only if we miss them.

- B3 Skin under facaded (`CMD_SET_STYLE`) — A6 already proved CSS
- B4 i18n live under facaded — A8 already proved labels flip
- B5 LLMs can write a Face
- B6 acme & ctl (print-only)
- B7 Your language + the wire is tiny
- B8 Honest limits
- plan.md extras: drag-me, kill-the-renderer, layout trio, polyglot
  counters, click→paint latency, real hex dump

---

## Wire-show rules

1. Window demonstrates. Terminal logs the underneath.
2. Print JSON compact (`separators=(',', ':')`) — one line per message.
3. Prefix: `→` app-to-broker, `←` broker-to-app, `$` copyable commands.
4. Never dump a flood. One line per event.
5. Paths as the user will type them.

## Process rules

1. Guide starts/stops processes. Never clicks. Never takes a seat.
2. `start_new_session=True` on every child (XFCE force-quit isolation).
3. Stop = SIGTERM to the process group, then SIGKILL. No orphans.
4. Never touch the user's live `~/bin/facaded` or unrelated windows.
5. Close-path bugs are demo blockers. Fix the product; do not paper
   over in the guide.

## Decisions (do not re-litigate)

| # | Decision |
|---|----------|
| 1 | No live-edit blueprint beat. A2 states "you can edit it" and stops. |
| 2 | i18n is **B4** (facaded/broker DB), not squiz: Next flicks language names + button label; Pirate ends on "Dead Ahead". |
| 3 | B5 is the soft invite (text / `~/.facade/i18n/` / easy to edit). Lookup is broker DB. |
| 4 | After A7 (skin holds), explain facaded (A8). User does not start facaded. |
| 5 | Phase B: facaded-self → countdown → visage → i18n → networked Facade → **C**. |
| 6 | Skin flick: 2s per skin, loops until Next, **last skin stays**. |
| 7 | Script is source of truth; `demonstrator.py` follows. |
| 8 | B3–B8 / sales pages cut from this run (see extras). |

## Open script questions

1. ~~C1 hands-on vs scripted~~ — **decided:** hands-on. Guide prints
   commands; human starts broker B + brochure, or skips. Guide never
   controls brochure (the companion app).
2. ~~Network beat flavor~~ — **decided:** printed commands + short copy.
   Companion = `apps/brochure` (Go markdown, doc tree + landing).
3. ~~Extras after C~~ — **stay cut** (decision 8).
