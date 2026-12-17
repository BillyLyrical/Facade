# veneer

Default **GTK3** face — native widgets, retained mode.

## Build / run

```sh
sudo apt install libgtk-3-dev libcmark-dev
make -C faces/veneer
make -C faces/veneer install   # → ~/bin/veneer

# under squiz (no facaded):
squiz -f "$PWD/faces/veneer/veneer" -b apps/hello/hello.face -l apps/hello/hello \
      -- --blueprint "$PWD/apps/hello/hello.face"

# or as facaded’s default face (see facade/doc/install.md face registry)
```

## Role

One process per session; receives widget trees over the FACE socket and
creates GTK windows. Apps talk to it directly after handoff.

Design notes for agents: [`plan.md`](plan.md)
