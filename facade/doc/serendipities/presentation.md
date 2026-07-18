# Local Presentation Serendipities

The tree is a declarative description of the UI. It doesn't say
how to render, what language to use, what theme to apply, or how
to validate input. It says what widgets exist and what data they
bind to. Everything else is interpretation, and interpretation
is local.

Everything that can be derived from the tree and the user's
preferences happens on the client. The server only handles what
requires authority — state mutation, auth, business logic.

## Stylesheets stay local

Same pattern as i18n. The server sends the tree, the user applies
their own styles. Dark mode, high contrast, large fonts — all local
preferences.

The user overrides styles the same way they override language:

```ini
; ~/.facade/styles/home.example.com/lights.css
Window { background: #1a1a1a; }
Label { color: #e0e0e0; font-size: 18px; }
```

The face applies the user's stylesheet after receiving the tree.
The server doesn't need to know the user's theme.

## Validation stays local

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

## Debug overlays are local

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

## Loading states are local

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

## Accessibility is local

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

## Device adaptation is local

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

## Recording and replay is local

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

## Optimistic updates are local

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

## Network adaptation is local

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

## Offline mode is local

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

## The principle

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
