A place for AIs (and Users) to put requests, suggestions, plans etc for new widgets and properties.
Just append ideas here while you're busy doing something else.
This is so they don't get distracted from their current tasks.
Periodically we'll come through and sort/reprioritize this file.


FontPicker — would simplify the font entry (currently manual path typing)

Expander — could collapse sections within tabs

TreeView — for the translations list (currently ComboBox with comma-sep

does Label[] need a name() ?  why?


Label bold(true) — fonzie wants to make type names bold. Currently no
way to set font weight on a Label from blueprint. Add bold/weight
property to Label, or a more general font_style property that maps to
Pango attributes (bold, italic, size, etc).
Labels have to map to new Font Types, also small & large sizes


## Traffic throttle policy (groucho-configurable)

masqued should rate-limit var updates and message sizes per-app.
Policy table in DB: max_var_updates/sec, max_payload_bytes, burst_limit.
Groucho admin UI to configure per-app. Prevents any single app from
flooding the IPC pipe (especially over ssh -X where X11 compounds it).
Fonzie's 128/type cap is the first instance of this pattern.


macro.md
Filepicker macro


emojis.md
Emoji widget - new widget spec


title_widget.md

Swell[] widget - new widget spec for SqueezeBox
(proposal in masque/todo/window_sizing.md)



