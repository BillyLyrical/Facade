# Facade ABI and Versioning Policy

Facade ships three core libraries — `libfacade-bind`, `libfacade-face`,
`libfacade-broker` — plus the wire protocol they speak. This document is the
contract for how all of them evolve without breaking binaries built against
earlier versions.

The audience: maintainers, third-party broker authors, and anyone linking
`-lfacade-*`.

---

## 1. One version axis: the spec-revision year

Every version carrier in Facade uses the same number: the **year of the spec
revision the binary was built against**, written with **four digits**
(`2025`, `2026`, `2075` — we learned from Y2K).

This is a spec year, not a calendar year. It behaves like the C standards
(C99, C11, C23):

- A year is used only when the spec (or an ABI-affecting API) actually changes.
- If the spec freezes in `2032` at 1024 widgets, every release through `2074`
  keeps building and shipping as spec year `2032`.
- When new widgets land in `2075`, the ecosystem moves to `2075`.

Nothing bumps because a calendar flipped.

| Layer | Carrier | Meaning |
|---|---|---|
| Spec | `W<NNNN>-<Name>.spec` filenames | Opcode identity — assigned once, forever |
| Library | SONAME `libfacade-*.so.YYYY` | Load-time ABI contract |
| Wire | `spec_year` in HELLO | What a peer understands at runtime |

"**What spec year are you?**" is the only compatibility question anyone asks.

---

## 2. Spec rules (the foundation)

1. **Widget and property opcodes never renumber.** The `NNNN` in the spec
   filename *is* the ID. Changing a number is forbidden, not discouraged.
2. **Never reuse a retired ID.** Removed widgets/properties are tombstoned;
   their numbers stay burned.
3. **Append only.** New capabilities get new IDs. The wire is additive across
   seasons; a peer with an older spec year simply doesn't know the new IDs —
   which is safe precisely because the old IDs never moved.

A solid published spec is therefore not documentation — it is load-bearing
ABI for every binary ever built against it.

---

## 3. Library rules (SONAME = spec year)

1. **SONAME carries the spec year**: `libfacade-broker.so.2025`,
   `libfacade-face.so.2026`, … Built with
   `-Wl,-soname,libfacade-broker.so.YYYY`.
2. **SONAME bumps only when the ABI breaks** — which, per §2, tracks spec
   revisions. A frozen spec means a frozen SONAME, for as long as it lasts.
3. **Old SONAME files stay on disk.** A binary linked against `.so.2032`
   loads `.so.2032` forever; the linker never substitutes a newer year.
   Multiple years coexist in one directory (this is how
   `~/.facade/lib` carries `2025` and `2026` side by side).
4. **Dev symlink**: `libfacade-broker.so → libfacade-broker.so.YYYY` lives in
   the build tree (`facade/lib/`) for `-l` at build time only; it is not a
   runtime contract and is not installed into `$FACADE_HOME/lib/`.
5. **Within a spec year, the ABI is frozen.** Callback signatures, function
   signatures, struct layouts — nothing changes until the next spec year.
6. **Emergency mid-year break**: if an ABI break is unavoidable within a
   year (it shouldn't happen), use a suffixed SONAME (`.so.2025.1`) and treat
   it as a release-manager event. Do not build machinery for this.

### What ships in `$FACADE_HOME/lib`

The runtime home carries **every library we build and version with the
tree** — not only the three `libfacade-*.so.YYYY`:

| Shipped here | Why |
|---|---|
| `libfacade-{broker,face,bind}.so.YYYY` | Our SONAME contract (above) |
| `libnng.so*` | Vendored; no distro package matches what we link |
| picoquic / picotls (when `HAVE_QUIC`) | Same — engine behind `quic://`, ships beside us |

`tools/update.sh` copies this set from `facade/lib/` into `$FACADE_HOME/lib/`;
`tools/deploy.sh` rsyncs the same set to a remote home and runs an `ldd`
gate so a missing `.so` fails the deploy instead of surfacing as a mystery
crash mid-demo. Binaries rpath `$FACADE_HOME/lib` first, in-tree `facade/lib`
second (deploy target has no repo; dev runs before `update.sh`).

**Do not haul OS-owned stacks into this directory** — GTK3/pango/cmark
(veneer), `libsqlite3`, `libcrypto`. Their dependency closure does not
terminate (glib → gio, pango → freetype/fontconfig/harfbuzz), and a stale
vendored `libcrypto.so.3` would silently shadow the patched system one for
facaded alone. A host that can draw a face window already has GTK; a host
missing sqlite3/libcrypto has a packaging problem, not a bundling one.

### Pre-beta

Until the Facade-Spec-2026 season publishes, the spec year is **`2025`**
(all three libs ship as `.so.2025`). The first bump to `.so.2026` is a free
rehearsal of the whole mechanism.

---

## 4. API rules (per spec year)

These hold for all three core libs; the header comments are the contract.

1. **Opaque handles only.** `facade_bind_t`, `facade_face_conn_t`,
   `facade_broker_t` are incomplete types in public headers. Layout is an
   implementation detail.
2. **`FACADE_API` + `-fvisibility=hidden`.** The exported surface is
   deliberate. Definition of done for any lib: `nm -D` shows only the
   intended `facade_*` symbols — internal helpers (emitter, parser) are not
   API and must never be exported "just in case".
3. **Callbacks are frozen for the year.** A signature change is an ABI break.
   Extend by *new* registration functions, not by editing existing ones.
   Registration structs that may grow carry `size_t cb_size` (caller passes
   `sizeof`) so the library can detect the caller's age.
4. **Pointer lifetimes are documented, not implied.** Every callback states
   whether its pointers are valid only for the duration of the call, or are
   owned by the caller. (Both bugs this project has shipped — a shared
   static staging buffer, a stack context stored on a GTK handler — were
   lifetime violations no type system catches.)
5. **Instance-based, no globals.** All state hangs off the connection or
   broker handle. No function-level statics, no singletons. "One broker per
   host per socket" is a deployment rule, not a reason to hardcode state —
   squiz embedding, tests, and every future feature depend on this.
6. **Single-threaded pump.** The library never spawns threads and is not
   thread-safe. You own the poll loop (`fd()` + `drain()`), same as
   bind/face today. Thread-safety, if ever needed, is a new API in a new
   spec year — not a changed guarantee. Bind/face seat contracts (send-safe
   vs poll owner) live in [`concurrency.md`](concurrency.md).
7. **Re-entrancy is not promised.** Don't call back into the library from
   inside a callback except through documented re-entry points
   ([`concurrency.md`](concurrency.md) C2).

---

## 5. Wire rules (HELLO `spec_year`)

1. **HELLO carries `spec_year`** — four digits, from both sides (app and
   face declare what they speak; the broker answers with its own).
2. **The broker gates emission.** A face advertising `2025` never receives
   `2026+` widget IDs. The broker routes to a newer face, or fails the
   session with a clear "spec year" error. It never guesses.
3. **Unknown IDs are hard errors, everywhere.** An old peer receiving an ID
   it doesn't know must refuse loudly — never skip, never render-as-anything.
   Additive opcodes are only safe if receivers don't improvise.
4. **Parse-time year checks are broker-side.** A `2027` blueprint against a
   `2025` broker fails at parse with a spec-year message, before anything
   hits the wire.
5. **Library version never crosses the wire.** SONAME versions processes;
   `spec_year` versions conversations. The two are related (both derive from
   the spec year) but independent — do not conflate them.

---

## 6. Upgrade story (one broker, mixed-year peers)

The broker is upgraded in place (one per user per host per socket). During
and after an upgrade, peers of older spec years may still be running. That
is a supported state, not an accident:

- additive opcodes + never-renumber means old peers keep working;
- HELLO `spec_year` means the broker knows exactly what each peer speaks;
- SONAME retention means each process keeps the library it was built with.

The practical support policy: **the broker serves the current spec year and
all earlier years it can address by ID.** When a year becomes unsupportable,
that's a spec decision (chair's call), enforced by refusing HELLO — not by
silently misparsing.

---

## 7. Checklist for a new spec year

- [ ] Spec files appended (`W<NNNN>` / `P<NNNN>`); no existing number moved
- [ ] `opcodes.h` / lookups regenerated from spec
- [ ] SONAME bumped to `.so.YYYY` in all three lib Makefiles
- [ ] Callback/API changes reviewed against §4 (all breaks intentional)
- [ ] HELLO `spec_year` default updated
- [ ] Old SONAME artifacts retained for previously shipped years
- [ ] `nm -D` surface review per lib
- [ ] Lifecycle suite green (`make -C test/lifecycle test`)
