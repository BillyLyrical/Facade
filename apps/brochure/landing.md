# After the tour

Hi. You just walked the whole ladder.

A blueprint is text. A Face is a renderer. The broker is the session.
CSS is face policy. Strings are data. The wire is tiny.

Cool, huh?

This window is a real Facade app — **brochure** — written in Go against
the same bind wire as countdown and hello. It is showing you the Facade
doc tree. Pick anything in the list above. The markdown is just a file.

## What you just proved

| Beat | What crossed the wire |
|------|------------------------|
| squiz | one blueprint, one face, no daemon |
| CSS skins | stylesheet bytes, not a repaint tunnel |
| facaded | REGISTER / NEW_SURFACE / vars / signals |
| visage | same app, new Face, count keeps running |
| i18n | a string table, not a code rewrite |
| this | structure over QUIC + PSK |

Silent motion — dragging, scrolling, this window moving — never crosses
the wire. Only final state does.

## The network chapter

Right now brochure is:

```text
  brochure (Go app)
      │ local UDS bind
      ▼
  facaded A ── QUIC + PSK ── facaded B
                                │ local UDS face
                                ▼
                             the window you are reading
```

App on A. Window via B. Two brokers. Real TLS 1.3. Shared PSK.
No pixels tunneled, no VNC, no X11 forwarding.

On two machines the same recipe is just IPs instead of one box:

```bash
tools/deploy.sh user@host
# then: facade/doc/demo_peer.md
```

You already did the hard part on this machine.

## If you have an agent

- **facade-acme** — load / reload a blueprint, set vars, fire signals, screenshot
- **facade-ctl** — take the seat, drive by name, release. Not by coordinates.

Why not xdotool? Because xdotool fights pixels. Facade hands you named
vars and named signals. The UI is a file. The logic is anything that
speaks the wire.

## Your turn

```bash
# smallest app
apps/hello/hello

# the tour
apps/demonstrator/run.sh

# the peer spine (LAN QUIC)
./test/quic/test_net.sh

# agent handles
facade-ctl sessions
facade-acme load …
```

Docs worth reading from the list above:

1. **blueprint** — the tree, `Var`, `onclick`, `@keys`
2. **writing_apps** — bind an app in C / Perl / Go / Python
3. **network** — topology, auth scaffold, the N0–N7 build plan
4. **demo_peer** — the one-pager for the wire demo
5. **facade_ctl** / **facade_acme** — the LLM handles

## Honest limits

- One seat per surface.
- Local UDS has no peer-cred — any local client can TAKE.
- flintlock ignores CSS. That asymmetry is the point.
- acme is a local bind app, not a remote control protocol.
- Peer auth is demo PSK + deny-by-default. Multi-user identity is a
  committee problem, not a demo claim.

X11 ships pixels. Facade ships structure.

Dead Ahead.
