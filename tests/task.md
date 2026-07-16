# Task: Fix countdown toggle (hot reload + multi-surface close)

## Current Status: Parser bug in multi-window blueprints

The parser has a serious bug handling multiple Window widgets. This blocks the
countdown toggle feature.

## The parser bug (BLOCKING)

### Symptom
`countdown2.masque` has 2 Windows. Emitter produces only 308 bytes (12 nodes)
with the second Window having `children=0`. Second Window's children (Box, Title,
Label) exist as nodes 8,9,11 but aren't attached.

### Emitter trace (no App[] wrapper)
```
Emit [0]  widget=3  (APP)     children=2   ← root is APP somehow
Emit [1]  widget=5  (Window1) children=2
Emit [2]  widget=5  (Box)     children=4
Emit [3-6] widget=18 (Buttons) children=0
Emit [7]  widget=6  (Label)   children=0
Emit [10] widget=33 (Window2) children=0  ← BUG: should have Box,Title,Label
```

### Emitter trace (with App[] wrapper)
```
Emit [0] widget=3  (APP)     children=1   ← only 1 child!
Emit [1] widget=5  (Window1) children=4   ← wrong: 4 children (should be Box+Label)
Emit [2] widget=33 (Window2) children=0
...
```

With App[] wrapper: APP has 1 child (not 2), Window1 has 4 children
(should be 2), Window2 has 0 children. Total 4 windows shown.

### Root cause hypothesis

The parser (`parser.c:128-179`) has two issues:

1. **Without App[]**: First widget becomes root. Siblings added as children of
   FIRST widget via `root->child_count++` (line 157). But the compact children
   array (lines 160-178) renumbers in node order. If Window1's children are at
   positions 0,1 and Window2's children are at positions 2,3,4 — but Window2's
   `child_start` and `child_count` are set INSIDE `parse_widget` before the
   top-level parser adds Window2 as a sibling. The compact pass then overwrites
   Window2's child pointers because it iterates nodes 0..N in order and Window2
   (node 10) gets compacted AFTER its children were already written.

2. **With App[]**: `parse_widget` for App creates App node, then parses Window1
   as child. Window1's `parse_widget` internally calls `tree_add_child_idx`
   which consumes positions from the shared children array. Then the top-level
   parser also calls `tree_add_child_idx` for siblings. The shared `child_count`
   counter gets corrupted — Window1's internal children and App's children
   overlap in the array.

### Key files

| File | Issue |
|------|-------|
| `masque/src/masqued/parse/parser.c:128-179` | Top-level parse + compact |
| `masque/src/masqued/parse/widget_parse.c:59-150` | Widget parse + child assign |
| `masque/src/masqued/parse/emitter.c:193-236` | Emitter (looks correct) |
| `facades/veneer/main.c:84-95` | on_done rebuild |
| `facades/veneer/main.c:267-303` | ipc_poll timeout |
| `apps/countdown/countdown.c:91-101` | on_signal guard |
| `apps/countdown/countdown.c:137-144` | on_last_surface |
| `masque/src/bind/bind_recv.c:143-151` | face disconnect fix |

### What needs fixing

The parser needs to properly build a tree where:
- App[] is the root with N Window children
- Each Window has its own children (Box, Title, Label, etc.)
- The compact children array pass must not corrupt child pointers

The compact pass (lines 160-178) iterates nodes 0..N and renumbers children.
But Window2 (node 10) has child_start/child_count set by parse_widget BEFORE
the compact pass runs. The compact pass sees child_count=0 for Window2 and
skips it — but the children were written to the OLD positions which get
overwritten by earlier nodes' compaction.

### Next steps

1. Fix the parser so child_start/child_count survive the compact pass
2. OR: don't use shared child_count in parse_widget — defer child assignment
   until after all widgets are parsed
3. Test with countdown2.masque (2 windows) and countdown.masque (1 window)
4. Test toggle: Single→2-window→Single
5. Test close: closing all windows exits app
6. Clean up debug logging before commit
