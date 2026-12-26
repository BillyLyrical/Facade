# Two-Account SSH Test Harness (Install + Demonstrator + QUIC Peer)

Practical walkthrough for verifying three Priority 1 & 2 gates on a single Linux host when a second physical machine is unavailable:

1. **Clean-machine install** — fresh clone/build + `tools/update.sh` per [`install.md`](install.md).
2. **Local Demonstrator tour (A1–A9 / B1–B6 / C1–C3)** — [`apps/demonstrator/run.sh`](../apps/demonstrator/run.sh) end-to-end.
3. **Cross-user QUIC network demo** — app on user **A**, native window rendered inside user **B**'s `ssh -X` display via broker↔broker QUIC + PSK.

Related: [`demo_peer.md`](demo_peer.md) (peer one-pager), [`network.md`](network.md) (topology & non-claims), [`config.md`](config.md) (INI keys), [`../apps/demonstrator/script.md`](../apps/demonstrator/script.md) (tour script of record).

---

## Host gotchas to watch first

- **Home directory permissions (`0700`):** If the primary developer account's `$HOME` is mode `0700` (e.g. `/home/clam`), the test accounts cannot read repos under it directly — clone from git or stage sources with `sudo -u`.
- **SSH X11 forwarding + `systemd --user`:** `facaded.service` passes `DISPLAY WAYLAND_DISPLAY XDG_RUNTIME_DIR`, and `systemd --user` does **not** inherit an SSH session's `DISPLAY` automatically. Import `DISPLAY` (and `XDG_RUNTIME_DIR`) into the user manager before starting `facaded`. If `XAUTHORITY` points outside `~/.Xauthority`, start `facaded` directly via `~/.facade/facaderade restart` inside the SSH session so it inherits `XAUTHORITY` too.
- **Loopback placeholder vs LAN IP:** `quic://localhost:4443` is used below as a copy-pasteable default so testers do not accidentally type another host's IP. It still requires `quic_psk` for `PEER HELLO`, and port `4443` avoids colliding with the primary user's `facaded` or `test/quic/test_net.sh` (which uses `4433`). **Also repeat Part 2 using this machine's real LAN IP** (`ip -4 -o addr show scope global`) to exercise the non-loopback LAN path, since `localhost`/`127.0.0.1` stays on loopback.
- **Go app (`apps/brochure`):** Not built by `tools/update.sh`; build it separately with `make -C apps/brochure`.

---

## Step 0 — Create the two test accounts

From an admin shell:

```bash
sudo useradd -m -s /bin/bash facedemoA
sudo useradd -m -s /bin/bash facedemoB
sudo passwd facedemoA
sudo passwd facedemoB
```

Verify `X11Forwarding yes` in `/etc/ssh/sshd_config`.

## Step 1 — Open two `ssh -X` sessions

Use two terminals (replace `facedemoA`/`facedemoB` with your chosen usernames):

**Terminal 1 — User A (install, demonstrator, and app host):**
```bash
ssh -X facedemoA@localhost
echo "DISPLAY=$DISPLAY XAUTHORITY=${XAUTHORITY:-~/.Xauthority}"
```

**Terminal 2 — User B (face / display host):**
```bash
ssh -X facedemoB@localhost
echo "DISPLAY=$DISPLAY XAUTHORITY=${XAUTHORITY:-~/.Xauthority}"
```

If GTK3 rejects X11 auth under `ssh -X`, reconnect with `ssh -Y`.

---

## Part 1 — Clean-machine install + Demonstrator tour (User A)

### 1.1 Stage sources

If `nng` (private remote) or `picoquic` (for QUIC) are already on the host under a `0700` home, copy them into `facedemoA`'s home (omit `nng/build` if you want to test compiling NNG from scratch):

```bash
sudo -u facedemoA mkdir -p /home/facedemoA/dev/Facade
sudo -u facedemoA cp -a /home/clam/dev/Facade/nng /home/facedemoA/dev/Facade/nng
sudo -u facedemoA cp -a /home/clam/dev/Facade/picoquic /home/facedemoA/dev/Facade/picoquic
```

Then clone `facade` as **`facedemoA`** in Terminal 1:

```bash
cd ~/dev/Facade
git clone git@psycho:~/facade.git facade
# or: git clone https://github.com/BillyLyrical/Facade.git facade
# or local copy without remote SSH keys (run as root, then chown):
#   sudo git clone /home/clam/dev/Facade/Facade /home/facedemoA/dev/Facade/Facade
#   sudo chown -R facedemoA:facedemoA /home/facedemoA/dev/Facade/Facade
```

### 1.2 Build & install per `INSTALL`

In **Terminal 1 (`facedemoA`)**:

```bash
cd ~/dev/Facade/Facade

# Build NNG (required)
make nng

# Build picoquic if ../picoquic/build/libpicoquic-core.a is missing
if [ ! -f ../picoquic/build/libpicoquic-core.a ]; then
    cmake -S ../picoquic -B ../picoquic/build -DCMAKE_BUILD_TYPE=Release
    make -C ../picoquic/build -j"$(nproc)"
fi

# Build all faces/apps, install to ~/bin & ~/.facade, seed DB/config, start facaded
tools/update.sh

# Build brochure (Go companion app)
make -C apps/brochure

# Verify facaded is running and linked with QUIC
systemctl --user status facaded
nm ~/bin/facaded | grep quic_server_ops
```

### 1.3 Run the local Demonstrator tour (A1–A9 → B1–B6 → C1–C3)

In **Terminal 1 (`facedemoA`)**:

```bash
cd ~/dev/Facade/Facade
apps/demonstrator/run.sh
```

Optional follow-up passes:
- `DEMO_WALK=1 apps/demonstrator/run.sh` — verify debug walk mode
- `apps/demonstrator/run.sh --face flintlock` — verify FLTK face

Walk every beat:
- **A1–A9 (`squiz`):** Welcome → Blueprint → `squiz` → `veneer` → CSS → Skin flick (2s flick, holds last skin) → rebirth onto sandbox `facaded`.
- **B1–B6 (`facaded`):** Play **Countdown** (Start/Stop/Reset/Toggle), swap **Faces** in **visage** (`veneer` ↔ `flintlock` ↔ `dandy`), step through **i18n** (English → French → Russian → Pirate `Dead Ahead`).
- **C1–C3:** At **C1**, run the printed `test/demonstrator/tmp/start_peer.sh` + `brochure` command in a second `facedemoA` terminal and verify `facade-ctl sessions` on both brokers, then Next → Quit.

---

## Part 2 — Cross-user QUIC network demo (App on A, Window on B)

### 2.1 Provision User B

Either repeat Part 1's clone + `tools/update.sh` inside `facedemoB` (Terminal 2) for a second full install test, **or** copy the installed artifacts from `facedemoA` as root:

```bash
# From admin shell — copy binaries, versioned libs, face packages, seeded DB/apps, and systemd unit:
sudo -u facedemoB mkdir -p \
    /home/facedemoB/bin \
    /home/facedemoB/.facade/lib \
    /home/facedemoB/.facade/faces \
    /home/facedemoB/.config/systemd/user
sudo cp -a /home/facedemoA/bin/* /home/facedemoB/bin/
sudo cp -a /home/facedemoA/.facade/lib/* /home/facedemoB/.facade/lib/
sudo cp -a /home/facedemoA/.facade/apps /home/facedemoA/.facade/db \
           /home/facedemoA/.facade/faces /home/facedemoB/.facade/
# ~/bin/<face> is a symlink into the package dir — repoint at B's copy
sudo -u facedemoB sh -c 'for d in /home/facedemoB/.facade/faces/*/; do
    f=${d%/}; n=${f##*/}; ln -sf "$f/$n" /home/facedemoB/bin/"$n"; done'
sudo cp -a /home/clam/dev/Facade/Facade/facade/facaded.service \
           /home/facedemoB/.config/systemd/user/
sudo chown -R facedemoB:facedemoB \
    /home/facedemoB/bin /home/facedemoB/.facade /home/facedemoB/.config
```

### 2.2 Generate QUIC certs on User B

In **Terminal 2 (`facedemoB`)**:

```bash
mkdir -p ~/.facade/certs
openssl req -x509 -newkey rsa:2048 -nodes -sha256 -days 365 \
    -keyout ~/.facade/certs/key.pem \
    -out ~/.facade/certs/cert.pem \
    -subj "/CN=facade-demo" \
    -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
```

### 2.3 Configure broker B (listen side)

Create `~/.facade/config` on **`facedemoB`** (if you ran `tools/update.sh` in `facedemoB`, keep its generated `[broker]`/`[face]` sections and append the blocks below):

```ini
[broker]
listen = unix:///home/facedemoB/.facade/sock/facaded.sock
face_listen = unix:///home/facedemoB/.facade/sock/face.sock
db_path = /home/facedemoB/.facade/db/facade.db
blueprint_dir = /home/facedemoB/.facade/apps

[face]
default = /home/facedemoB/bin/veneer

[transport]
quic_listen = quic://localhost:4443
quic_cert   = /home/facedemoB/.facade/certs/cert.pem
quic_key    = /home/facedemoB/.facade/certs/key.pem
quic_psk    = demo-test-psk

[peers]
share = *
```

*(Replace `/home/facedemoB` with `facedemoB`'s actual `$HOME`. Set `share = hello, brochure` instead of `*` to test a narrower allowlist.)*

### 2.4 Configure broker A (dial side)

On **`facedemoA`**, append to `~/.facade/config` (which `tools/update.sh` already generated):

```ini
[transport]
quic_psk = demo-test-psk

[peers]
peer  = quic://localhost:4443
share = hello, brochure
```

> **Also test with this host's LAN IP:** Once the `localhost` pass works, find this machine's non-loopback IP (`ip -4 -o addr show scope global`), replace `localhost` with `<LAN_IP>` in both `quic_listen` (B) and `peer` (A), and restart both brokers. Because `quic_transport.c` resolves non-IPv4 strings like `localhost` to `127.0.0.1`, this second pass is what proves traffic leaves loopback over the real LAN interface (matching `test/quic/test_net.sh`).

### 2.5 Start broker B first, then broker A

**Terminal 2 (`facedemoB` — display host):**
```bash
mkdir -p ~/.facade/{sock,log}
systemctl --user daemon-reload
systemctl --user import-environment DISPLAY XDG_RUNTIME_DIR
systemctl --user restart facaded
sleep 1
tail -10 ~/.facade/log/facaded.log
# Expect: QUIC listener started on quic://localhost:4443
```

**Terminal 1 (`facedemoA` — app host):**
```bash
systemctl --user import-environment DISPLAY XDG_RUNTIME_DIR
systemctl --user restart facaded
sleep 2
tail -10 ~/.facade/log/facaded.log
# Expect: OK_HELLO from peer
```

Confirm `PEER: inbound authenticated` in `~/.facade/log/facaded.log` on `facedemoB`.

*(If `XAUTHORITY` is not the default `~/.Xauthority`, stop systemd's instance with `systemctl --user stop facaded` on Terminal 2 and start `~/.facade/facaderade start` directly in the SSH shell instead.)*

### 2.6 Launch apps on A → watch windows appear in B's `ssh -X` session

In **Terminal 1 (`facedemoA`)**:

```bash
# 1. Smoke test (hello):
~/bin/hello --blueprint ~/dev/Facade/Facade/apps/hello/hello.face

# 2. Companion app (brochure markdown reader):
FACADE_BROKER_URI="unix://$HOME/.facade/sock/facaded.sock" \
    ~/dev/Facade/Facade/apps/brochure/brochure \
    --docs ~/dev/Facade/Facade/facade/doc
```

Both windows must appear on **`facedemoB`'s X11 display**, not `facedemoA`'s.

### 2.7 Verification checks

- **Broker topology on A (`facedemoA`):**
  ```bash
  ~/bin/facade-ctl --facaded-socket "unix://$HOME/.facade/sock/face.sock" sessions
  ```
  `hello` and `brochure` show **`peer://`** URIs (not local `unix:///tmp/...`).
- **Face process on B (`facedemoB`):**
  ```bash
  ~/bin/facade-ctl --facaded-socket "unix://$HOME/.facade/sock/face.sock" sessions
  pgrep -u facedemoB -a veneer
  ```
  Confirms `veneer` runs under `facedemoB` hosting the remote sessions.
- **Peer redial mid-tour:** Stop `facaded` on `facedemoB`, wait 3 seconds, restart it; verify `facedemoA`'s `facaded.log` redials on a 2s cadence and reconnects automatically.
- **Deny-by-default (`share`):** Run `~/bin/countdown` on `facedemoA` — since `countdown` is not in `share`, it renders locally on `facedemoA` instead of crossing to `facedemoB`.

---

## Cleanup

```bash
# As each test user:
systemctl --user stop facaded

# From admin shell (optional removal):
sudo userdel -r facedemoA
sudo userdel -r facedemoB
```
