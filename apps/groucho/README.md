# groucho

Facade **admin** app: faces, blueprints, language, prefs, translations —
rendered by whatever face you prefer.

## Build / run

```sh
tools/update.sh          # builds and installs groucho among the usual set
# or:
make -C apps/groucho install

# config must list it as admin (~/.facade/config):
#   [prefs]
#   admin = groucho

groucho                  # facaded running
```

## What it’s for

- **Setup** — scan faces in `~/bin`, set default face, register apps
- **Language** — per-user language pack chain (≤6)
- **Fonts** — global font types + default path/size
- **Faces** — list/add/remove, default, hot-swap (`CMD_SWITCH_FACE`)
- **Apps** — blueprints + logic registrations (app → blueprint → face)
- **App Config** — per-app font, stylesheet (`CMD_SET_STYLE`), i18n (no language)
- **Translations** — view/add entries; personal overrides

groucho does not own UI chrome: it sends a blueprint; the face draws it;
signals come back and become admin wire commands.

## Related

- First-run batch/wizard split: [`INSTALL`](../../INSTALL) · [`facade/doc/install.md`](../../facade/doc/install.md)
- Design notes for agents: [`plan.md`](plan.md)
