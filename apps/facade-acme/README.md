# facade-acme

LLM-puppetable **blueprint host**: supply a `.face` over stdio JSON-lines;
the human picks the face; acme never switches faces.

## Build

```sh
sudo apt install libjansson-dev    # app-local only
make -C apps/facade-acme install
```

## Control (one JSON object per line)

| cmd | Purpose |
|-----|---------|
| `load` / `reload` | register or reload blueprint (`bp` or `path`) |
| `set` / `get` | push / read vars |
| `state`, `signals`, `surfaces` | inspect |
| `wait`, `screenshot`, `quit` | pump, inline PNG (`png_b64`), exit |

Product scope: [`facade/doc/facade_acme.md`](../../facade/doc/facade_acme.md)
Agent advice: [`ai-acme-advice.md`](ai-acme-advice.md)
Design notes: [`plan.md`](plan.md)

**Non-goals:** admin, face switch, remote QUIC, multi-user.
