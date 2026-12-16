# Browsing — face:// Like http://

> Status: Proposal
> Date: 2026-07-13
> Builds on: `../doc/network.md`, `sasquatch.md`, `../doc/network.md`

## The idea

`face://user@host:port/service` is a URI. You use it like `http://`.
You don't own the remote server. You don't have shell. You show up
with a face, the server serves you a UI.

This is the user-facing layer. `../doc/network.md` handles transport.
`sasquatch.md` handles the remote server. This document covers
how the user experiences remote services.

## Local vs Remote

**Local (native GUI, you own the machine):**
```
App → facaded → Face
```

**Remote (web, you don't own the machine):**
```
Face → facaded → QUIC → sasquatch → App
```

Users use both. Like native apps and web apps.

## The user has control

Unlike a web browser, the user isn't a passive viewer.

| Web browser | face:// |
|-------------|-----------|
| Server decides the UI | User can cache blueprints locally |
| CSS is server's | User can override styles |
| JS runs your code | No code runs — blueprints are declarative |
| You're a viewer | You're a participant — signals flow back |
| Reload to refresh | State pushes in real-time |
| Tab closes, state gone | App keeps running, reconnect later |

The user can:
- **Cache** the blueprint locally. Next connect is instant.
- **Customize** the blueprint. Swap widgets, change layout.
- **Control** which face renders it. Phone, laptop, TV.
- **Override** styles. Remote sends facade-kv, user prefers CSS.

The remote server serves the service. The local user controls the
presentation.

## How it works

```
User's machine                          Remote server (sasquatch)
┌─────────────┐                         ┌──────────────────┐
│  face     │── QUIC ────────────────→│  sasquatch       │
│  (rapture)  │←─ widget tree ─────────│  service registry│
│             │── signals/vars ────────→│  app instances   │
│  facaded    │                         │                  │
│  (proxy)    │                         └──────────────────┘
│  local      │
│  blueprint  │
│  cache      │
│  overrides  │
└─────────────┘
```

### Connect

```bash
rapture face://alice@server.example.com:54321/lights
```

1. Parse URI → host, port, user, service
2. Face connects to local facaded (UDS)
3. facaded connects to sasquatch (QUIC)
4. Auth handshake (PSK, token, or none — server decides)
5. Send service request: "I want `lights`"
6. sasquatch looks up service, spawns app
7. sasquatch sends widget tree to facaded → face
8. Face renders. Done.

### Cached blueprint

If the user has a cached copy of the blueprint:

1. Connect as before
2. Face sends: "I have blueprint `lights=v3.2`, checksum `abc123`"
3. Server checks: same version?
   - Yes → send "use cached" (0 bytes transferred)
   - No → send new tree
4. Face renders from cache or new tree

Blueprints change rarely. Vars change constantly. Cache the tree,
stream the vars.

### User overrides

Local config can override remote blueprints:

```ini
; ~/.facade/overrides/server.example.com/lights.ini
[blueprint]
override = Label[ text("My Custom Label") ]

[style]
dialect = CSS
file = ~/.facade/styles/dark.css
```

The face applies overrides after receiving the remote tree. The
remote app never knows.

### Local i18n

The server sends raw @keys. The face translates locally using the
user's language preference. The user controls the language, not the
server.

```
Server (sasquatch)                    Client (face)
┌──────────────────┐               ┌──────────────────┐
│ App sends tree   │               │ Face receives  │
│ with @keys       │──── tree ────→│ tree with @keys  │
│                  │               │                  │
│ No translation.  │               │ Local i18n:      │
│ Raw @hello,      │               │ @hello → "Bonjour"│
│ @cancel, etc.    │               │ (user's language) │
└──────────────────┘               └──────────────────┘
```

| Server-side i18n | Local i18n |
|-----------------|------------|
| Server decides language | User decides language |
| One language per tree | Same tree, any language |
| Server must know user's lang | Face knows user's lang |
| Translation DB on server | Translation cache on client |
| Changing lang = re-fetch tree | Changing lang = re-render locally |

#### How it works

1. Server sends raw tree with `@hello`, `@cancel`, etc.
2. Face has local i18n data (cached from previous sessions)
3. Face translates @keys using user's language preference
4. User changes language → face re-translates instantly, no server
   round-trip
5. Same tree renders in any language

#### Translation data sync

The face needs the translation data (the `.i18n` entries) to
translate @keys locally. How does it get them?

**On first connect:** The server sends the translation data alongside
the tree. Either bundled in the NEW_SURFACE message (like stylesheets)
or as a separate message.

```
Server → NEW_SURFACE(surface_id=1, tree=..., translations=...)
```

The translation payload:

```
[uint8 lang_count]
  [uint16 lang_code_len] [char[] lang_code]   ; e.g. "fr"
  [uint16 entry_count]
    [uint16 key_len] [char[] key]             ; e.g. "hello"
    [uint16 val_len] [char[] val]             ; e.g. "Bonjour"
  ... more entries ...
... more languages ...
```

The face stores this in a local cache file:

```
~/.facade/i18n/server.example.com/lights/
  en.i18n
  fr.i18n
  de.i18n
```

**On reconnect:** The face sends its cached translation version
(checksum or version number). The server compares:

```
Face → FACE_HELLO(..., i18n_version="abc123")
Server → if same: skip translation transfer
         if different: send updated translations
```

Same pattern as cached blueprints. Translation data changes rarely.
Most reconnects transfer zero translation bytes.

**On language change:** The user switches language in the face's
settings. If the face has that language cached, it re-translates
the tree instantly. If not, it requests the translations from the
server:

```
Face → MSG_REQUEST_TRANSLATIONS(lang="de")
Server → translations for "de"
Face → re-translates tree, re-renders
```

#### The user controls language

The face has a language selector. Not the app. Not the server.
The user picks their language, the face applies it.

```
Face settings:
  Language: [fr ▼]
  Fallback: [en, en-US]
```

The fallback chain: if `@hello` has no French translation, try
English, then US English. Standard i18n fallback.

#### Why this is better

- **User control** — language is a user preference, not a server decision
- **Instant switching** — change language, re-render, no network round-trip
- **Offline** — cached translations work without a connection
- **Shared trees** — one tree serves all languages. Server doesn't
  need per-language versions
- **Bandwidth** — translation data is transferred once, cached forever.
  Tree doesn't change when language changes
- **Consistency** — same @keys across all services. User learns the
  keys once, sees them everywhere

#### What the server provides

The server provides:
1. The raw tree with @keys (not translated)
2. The translation data (.i18n entries) for all languages
3. The translation version (for cache invalidation)

The server does NOT:
- Translate the tree
- Know the user's language
- Track language preferences
- Store per-user language settings

The server is a data provider. The face is the presenter.

### Local presentation

The i18n insight generalizes. The tree is a declarative description
of the UI. The face interprets it. The interpretation is local.

Everything that can be derived from the tree and the user's
preferences happens on the client. The server only handles what
requires authority — state mutation, auth, business logic.

#### Stylesheets stay local

Same pattern as i18n. The server sends the tree, the user applies
their own styles. Dark mode, high contrast, large fonts — all local
preferences.

The user overrides styles the same way they override language:

```ini
; ~/.facade/styles/server.example.com/lights.css
Window { background: #1a1a1a; }
Label { color: #e0e0e0; font-size: 18px; }
```

The face applies the user's stylesheet after receiving the tree.
The server doesn't need to know the user's theme.

#### Validation stays local

The face can validate user input before sending signals. The tree
defines widget types — the face knows an Entry expects an int, a
ComboBox has specific options. It validates locally.

```
User types "abc" in an int Entry
  → face rejects immediately (red border, shake animation)
  → signal never sent to server
  → server never sees invalid data
```

Like client-side form validation. The server is the authority, but
the face catches obvious errors before they travel.

#### Debug overlays are local

The face can draw widget boundaries, show signal flow, display
var values, highlight bindings. All derived from the tree structure.

```
┌─Window─────────────────────────┐
│ ┌─Box────────────────────────┐ │
│ │ ┌─Label──────┐ ┌─Button─┐ │ │
│ │ │ "Count: 5" │ │ "+1"   │ │ │
│ │ └────────────┘ └────────┘ │ │
│ └────────────────────────────┘ │
│ signal: click → increment      │
│ var: count = 5                 │
└────────────────────────────────┘
```

The server doesn't know. The developer turns on debug mode in their
local face. Like browser dev tools. No server-side debugging
infrastructure needed.

#### Loading states are local

The face can show spinners, skeleton screens, progress bars while
waiting for var updates. The tree defines the structure, the face
fills in the loading state.

```
First connect: tree arrives, vars haven't loaded yet
  → face shows skeleton placeholders
  → var updates arrive → face fills in real values
  → no server round-trip for "is it loading yet?"
```

The face knows it's waiting (no var value yet for a binding). It
renders the loading state automatically.

#### Accessibility is local

Screen reader hints, keyboard navigation, focus order — all derived
from the tree structure. The face adapts to the user's accessibility
needs.

```
Same tree, different users:
  User A: standard rendering
  User B: high contrast + large fonts (accessibility settings)
  User C: screen reader annotations (widget roles, labels)
```

The server doesn't need to know. The tree carries enough structure
for the face to generate accessible output. Local adaptation.

#### Device adaptation is local

Phone gets a simplified layout. Desktop gets the full layout. TV gets
large fonts. Same blueprint, same tree, different rendering.

```
Same tree:
  Phone:   Box wraps, buttons stack vertically, fonts scale
  Desktop: Box flows horizontally, full layout
  TV:      Large fonts, high contrast, simplified navigation
```

The face knows its screen size and capabilities. It adapts the
tree's layout without changing the tree.

#### Recording and replay is local

The face can record all var updates and signals. Replay them later
for debugging, testing, or demos.

```
Recording:
  t=0.0s: var(count, 0)
  t=1.2s: signal(click) → var(count, 1)
  t=2.5s: signal(click) → var(count, 2)
  t=3.0s: signal(set_label, "Two")

Replay:
  → face plays back the sequence
  → developer sees exactly what the user saw
  → bug reproduction without server access
```

Like a macro recorder. The server doesn't know or care.

#### Optimistic updates are local

User clicks "increment" — the face updates the count immediately,
before the server confirms. If the server rejects, the face rolls
back.

```
User clicks "+1"
  → face: count = 6 (immediate, optimistic)
  → signal sent to server
  → server confirms: var(count, 6)
  → face: no change (already showing 6)

  OR

  → server rejects: var(count, 5) (rollback)
  → face: count = 5 (rolls back optimistic update)
```

Instant feedback, eventual consistency. Like how modern web
frameworks handle mutations.

#### Network adaptation is local

On a slow link, the face batches signals, debounces rapid updates,
compresses messages. On a fast link, it sends everything immediately.

```
Slow link (Bluetooth):
  User clicks "+1" 10 times rapidly
  → face debounces: sends one signal(count, 10) after 200ms
  → 10 signals reduced to 1

Fast link (QUIC):
  User clicks "+1" 10 times
  → face sends all 10 signals immediately
  → server processes all 10
```

The face knows its network conditions. It adapts without the
server needing to know.

#### Offline mode is local

Cached tree + cached vars = the face can render the last-known
state without a connection.

```
User opens app offline:
  → face loads cached tree
  → face loads cached var values
  → UI renders (read-only, last known state)
  → user can view but not interact

Connection resumes:
  → var cache replays
  → face shows current state
  → user can interact again
```

Like service workers for the web, but built into the model. The
tree is already cached. The vars are already cached. Offline is
a natural consequence.

### The principle

The server is a data provider. The face is the presenter. This
is the same insight as i18n, generalized.

The tree is a declarative description of the UI. It doesn't say
how to render, what language to use, what theme to apply, or how
to validate input. It says what widgets exist and what data they
bind to. Everything else is interpretation, and interpretation
is local.

This is what makes face:// different from the web. The web mixes
data and presentation (HTML + CSS + JS). Facade separates them
completely. The tree is pure structure. The face is pure
presentation. Neither knows about the other's implementation.

## Auth

The server (sasquatch) decides what's required per service. The URI
carries identity hints. See `../doc/network.md` for transport-level auth.

| Scenario | Auth | URI |
|----------|------|-----|
| Public service | None | `face://home:54321/weather` |
| Home network | PSK in config | `face://alice@home:54321/lights` |
| Shared service | Token | `face://token@office:54321/dashboard` |
| Production | mTLS cert | `face://alice@cloud:54321/app` |

If auth fails, the server sends ERROR. The face shows an error
screen. Same as any other error — the UI protocol doesn't change.

## Service modes

Services are configured in sasquatch via directory-based config.
See `sasquatch.md` for the server architecture.

| Mode | What happens | Use case |
|------|-------------|----------|
| static | Server serves blueprint directly, no app | Weather, status boards |
| light | One app, many users, each gets a surface | Dashboards, shared tools |
| heavy | One app per user, full isolation | Personal editors, games |

The user doesn't choose the mode. The service config does. The user
just connects to a URI and gets a UI.

## The URI is the identity

`face://alice@server:54321/lights` is:
- A connection target (where to connect)
- An identity (who you are)
- A service reference (what you want)
- A state anchor (reconnect to the same thing)

Like a URL, but stateful. The service keeps running when you
disconnect. Your next connect picks up where you left off.

```
face://alice@server:54321/lights
  → connect, authenticate
  → service running? yes → replay state, show current UI
  → service running? no  → start service, show initial UI
  → alice pokes at it
  → alice disconnects, service keeps running
  → alice reconnects later, same state
```

## URIs in blueprints

Services can link to other services:

```
Link[
    text("Open lights")
    target_url("face://alice@server:54321/lights")
]
```

Or accept URIs as input:

```
Entry[
    placeholder("face://user@host:port/service")
    Var[ bind("connect_uri") ]
    onchange("connect")
]
```

Dashboards compose widgets from multiple remote services.

## Use cases

### Home automation

```bash
rapture face://user@hub.local:54321/lights
rapture face://user@hub.local:54321/thermostat
```

One hub, many services. Each is a face:// URI. Open on any device.

### Remote build machine

```bash
rapture face://dev@buildserver:54321/monitor
```

Build monitor UI on your laptop. Close laptop, go home, reconnect —
same state.

### Shared dashboard

```bash
rapture face://dashboard.local:54321/status
```

No auth. Shared session. Team sees the same screen.

### Hardware as a service

```bash
rapture face://synth.local:54321/panel
```

The synth IS the server. One blueprint, every screen. No app store,
no drivers, no platform-specific code.

### Third-party services

Flight company runs sasquatch on a server. Users connect via face://
URIs. No browser, no HTML, no JavaScript. Native UI on the user's
machine.

## The face's --connect flag

```bash
rapture --connect face://alice@server:54321/lights
```

This replaces the normal "connect to local facaded, wait for spawn"
flow. Instead:

1. Parse URI
2. Open QUIC to `server:54321`
3. Auth as `alice`
4. Request service `lights`
5. Receive widget tree
6. Render

The face doesn't know it's remote. Same API, same callbacks.

## What needs to be built

| Piece | Effort | Depends on |
|-------|--------|-----------|
| URI parser | Small | — |
| Service registry (directory-based config) | Small | `sasquatch.md` |
| `HELLO(flags=REMOTE)` wire protocol | Small | — |
| `--connect face://` on faces | Medium | `../doc/network.md` |
| Cached blueprint negotiation | Medium | — |
| User blueprint overrides | Medium | — |
| Access control (per-service allow/deny) | Medium | `sasquatch.md` |
| Direct handoff (app ↔ face after tree) | Large | `../doc/network.md` data-path gates |
| Groucho service management panel | Medium | `sasquatch.md` |
| mTLS auth | Large | `../doc/network.md` auth committee |
