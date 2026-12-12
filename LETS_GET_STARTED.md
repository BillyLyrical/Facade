# Let's Get Started

New-dev walkthrough: install deps → build everything → run **hello** under **squiz**.

Paths below assume you are in the Facade repo root (this directory):

```bash
cd ~/dev/Facade/facade
```

Sibling checkouts live one level up (`../nng`, `../clay`, `../raylib`, `../picoquic`) — `config.mk` finds them automatically.

---

## 1. Install dependencies

### System packages (Debian/Ubuntu)

```bash
sudo apt install \
  build-essential pkg-config cmake \
  libsqlite3-dev libssl-dev \
  libgtk-3-dev libcmark-dev
```

| Package | Needed for |
|---------|------------|
| `build-essential`, `pkg-config`, `cmake` | compiling Facade + nng |
| `libsqlite3-dev` | facaded database |
| `libssl-dev` | TLS/QUIC (facaded) |
| `libgtk-3-dev`, `libcmark-dev` | veneer (GTK3 face) |

Optional: `libmagickwand-dev` (fonzie), wxWidgets (waxeye — not required for hello).

Full package notes: [`facade/doc/install.md`](facade/doc/install.md).

### Vendored libraries (sibling trees)

Required for almost everything:

```bash
# NNG — IPC transport (sibling ../nng); stages the built libs into facade/lib
make nng
# equivalent:
#   cd ../nng && mkdir -p build && cd build \
#     && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j"$(nproc)"
#   cp -a ../nng/build/libnng.so* facade/lib/
```

Optional (already present in a full checkout):

- `../picoquic` — QUIC transport  
- `../clay` + `../raylib` — rapture face  

Hello + veneer only need **nng** + system packages above.

---

## 2. Build everything

One-shot (creates `~/.facade`, builds core + faces + apps, installs to `~/bin` and `~/.facade/lib`, restarts facaded):

```bash
tools/setup.sh    # first time only — dirs, config, DB, systemd user unit
tools/update.sh   # rebuild + install + restart
```

Manual order if you prefer step-by-step:

```bash
make -C facade/src/com        # libipc.a
make -C facade/src/bind       # libfacade-bind.so
make -C facade/src/face       # libfacade-face.so
make -C facade/src/broker     # facaded
make -C facade/src/squiz      # squiz
make -C faces/veneer          # veneer (GTK3)
make -C apps/hello            # hello
make -C apps/countdown        # optional demo
```

Install for use outside the tree:

```bash
mkdir -p ~/bin ~/.facade/lib
cp facade/lib/libfacade-bind.so facade/lib/libfacade-face.so ~/.facade/lib/
cp facade/src/broker/facaded facade/src/squiz/squiz ~/bin/
cp faces/veneer/veneer ~/bin/
cp apps/hello/hello ~/bin/
```

`tools/update.sh` does the above for the usual set (after fixing any stale paths — broker lives under `facade/src/broker/`).

**Library path** (facade + nng libs all live in `facade/lib` — needed when running from the tree without rpath into `~/.facade/lib`):

```bash
export LD_LIBRARY_PATH="$PWD/facade/lib:${LD_LIBRARY_PATH}"
```

---

## 3. Run hello in squiz

**squiz** is a single-app broker: no config, no DB — face + blueprint + logic only. You do **not** need facaded running.

Use **absolute paths** (`posix_spawn` will not resolve relative ones):

```bash
cd ~/dev/Facade/facade
export LD_LIBRARY_PATH="$PWD/facade/lib:${LD_LIBRARY_PATH}"

./facade/src/squiz/squiz \
  -f "$PWD/faces/veneer/veneer" \
  -b "$PWD/apps/hello/hello.face" \
  -l "$PWD/apps/hello/hello" \
  -- --blueprint "$PWD/apps/hello/hello.face"
```

| Flag | Meaning |
|------|---------|
| `-f` | face binary (veneer) |
| `-b` | blueprint squiz parses and sends to the face |
| `-l` | logic binary (hello) |
| `-- …` | argv for hello — pass `--blueprint` so it registers the same tree |

What should happen:

1. squiz spawns veneer and sends the widget tree  
2. squiz spawns hello; hello connects via `FACADE_BROKER_URI` (set by squiz)  
3. A **Hello Facade** window appears  
4. **Greet** updates the label; **Quit** (or closing the window) tears everything down  

Logs: `$FACADE_HOME/log/hello.log` (default `~/.facade/log/hello.log`) and squiz stderr.

Preview only (no logic — just the window):

```bash
./facade/src/squiz/squiz \
  -f "$PWD/faces/veneer/veneer" \
  -b "$PWD/apps/hello/hello.face" \
  -t 5000
```

---

## Next steps

| Goal | Where |
|------|--------|
| Full broker + multi-app | `tools/update.sh`, then `hello` (no squiz) |
| How apps work | [`apps/plan.md`](apps/plan.md), [`apps/hello/plan.md`](apps/hello/plan.md) |
| Architecture / wire | [`facade/doc/ai_intro.md`](facade/doc/ai_intro.md) |
| Tools (logs, tests, i18n) | [`tools/about.md`](tools/about.md) |
| V4 lifecycle test regime | [`HANDOFF.md`](HANDOFF.md) |
| Unit tests | `tools/test.sh` · lifecycle: `make -C test/lifecycle test` |

Daily driver once facaded is in play: `tools/update.sh` then `tools/logs.sh facaded`.
