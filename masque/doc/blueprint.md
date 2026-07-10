# Masque Blueprint Format

A Blueprint is a human-readable, UTF-8 text file with the `.masque` extension. It describes the structure, layout, and data bindings of a GUI.

## Design Principles

- **Purely declarative** — no code, no logic, no Turing-complete expressions
- **Secure by design** — worst-case GUI is BIG, never MALICIOUS
- **Renderer-agnostic** — same descriptor works with any Facade
- **User-editable** — plain text, versionable with Git/Fossil

## Grammar

LL(1) — the parser only needs the first character to decide what comes next:

| First char | Meaning |
|------------|---------|
| Uppercase | Widget name → followed by `[` |
| Lowercase | Property name → followed by `(` |
| `#` | Comment (skip to end of line) |
| `]` | End of widget |

## Widgets

Widgets begin with an **uppercase letter** and use **square brackets** `[ ]`:

```
WidgetName[
  property("value")
  ChildWidget[
    property("value")
  ]
]
```

Widgets can contain:
- **Properties** (lowercase, parenthesised)
- **Child widgets** (uppercase, bracketed)
- **Both**, in any order

## Properties

Properties begin with a **lowercase letter** and use **parentheses** `( )`:

```
property_name("value")
property_name(42)
property_name(true)
```

A property has a **name** and a **value**. Values may be:
- **Quoted strings**: `text("Hello")`
- **Integers**: `width(400)`
- **Floats**: `value(3.14)`
- **Booleans**: `password(true)` or `checked(false)`

## Comments

Lines starting with `#` are comments. Inline comments are also supported:

```
# This is a comment
Window[
  title("App")  # inline comment
]
```

## Case Sensitivity

| Element | Convention | Examples |
|---------|------------|----------|
| Widget names | PascalCase | `Window`, `Box`, `Label`, `Button` |
| Property keys | lowercase, hyphens allowed | `text`, `orientation`, `max-length` |
| Symbol values | lowercase | `"vertical"`, `"password"` |

## Common Widgets

| Widget | Purpose |
|--------|---------|
| `Window` | Top-level display surface |
| `Box` | Layout container (horizontal/vertical) |
| `Label` | Read-only text display |
| `Button` | Clickable trigger |
| `Entry` | Single-line text input |
| `FilePicker` | Native file open/save dialog |
| `Separator` | Visual divider |
| `Link` | Clickable text with URL |
| `Checkbox` | Binary toggle |
| `Slider` | Continuous value input |
| `Image` | Image display |
| `Grid` | Two-dimensional layout |
| `Dialog` | Sub-window / modal panel |

## Common Properties

| Property | Types | Description |
|----------|-------|-------------|
| `text` | string | Display text |
| `title` | string | Window title |
| `width`, `height` | integer | Dimensions in pixels |
| `orientation` | string | `"horizontal"` or `"vertical"` |
| `onclick`, `onchange` | string | Event slot name |
| `placeholder` | string | Ghost text for empty inputs |
| `hint` | string | Facade-specific styling tokens |
| `send-mode` | string | Entry send trigger: `"change"` (every keystroke, default), `"enter"` (on Enter key), `"submit"` (Enter or focus loss) |

## Data Binding — Var Widget

`Var` is a **special non-rendering widget** (opcode 4) that creates a binding between a Facade property and a Logic variable. It never renders — it only declares a data connection.

> **WARNING: `bind()` is NOT a property of widgets like Label, Entry, or Button.**
> `bind` only exists on the `Var` widget. To bind a property, you must use
> `Var[ bind("name") ]` as a child widget. Writing `Label[ text("0") bind("counter") ]`
> is **invalid syntax** — the parser will reject it as an unknown property.

### Syntax

```
Var[ bind("variable_name") ]
Var[ bind("variable_name") default("fallback") ]
```

### Var Properties

| Property | Type | Description |
|----------|------|-------------|
| `bind` | string | Variable name in Logic |
| `default` | any | Fallback when Logic has no initial value |

### Examples

Bind a Label's text to a Logic variable:

```
Label[
  text("0")
  Var[ bind("counter") ]
]
```

With a default value:

```
Label[
  text("0")
  Var[ bind("counter") default("0") ]
]
```

Bind an Entry's value:

```
Entry[
  placeholder("Search...")
  Var[ bind("query") default("") ]
]
```

Bind a Slider:

```
Slider[
  min(0)
  max(100)
  value(50)
  Var[ bind("volume") default(50) ]
]
```

### Binding vs Signal

| Mechanism | Direction | Purpose |
|-----------|-----------|---------|
| `Var[ bind("name") ]` | Logic → Facade | Push data to update widget state |
| `onclick`/`onchange` | Facade → Logic | Notify Logic of user interaction |

Both can coexist on the same widget:

```
Entry[
  placeholder("Search...")
  Var[ bind("query") ]
  onchange("on_search")
]
```

### How It Works

1. Facade receives the widget tree with Var bindings
2. Facade registers each Var as a binding: `(var_name, node_id, prop_key)`
3. When Logic pushes a variable update, Facade looks up the binding and updates the property
4. When the user interacts (button click, entry change), Facade sends a signal back to Logic

## i18n — Internationalisation

Two ways to write translatable text:

### Literal strings (casual)

Write naturally in your language:

```
Button[ text("Annuler") ]
Label[ text("Quitter") ]
```

### Key references (professional)

Use `@key` with a `Translate` block:

```
Blueprint[
  language("fr")

  Window[
    Button[ text(@cancel) ]
    Label[ text(@exit) ]
  ]

  Translate[
    @cancel("Annuler")
    @exit("Quitter")
    @ok("D'accord")
  ]
]
```

### Fallback chain

```
@contextual_key → @global_key → literal string
```

1. Look up `@cancel` in the Blueprint's Translate block
2. Not found? Look up `@global_cancel` in the Broker's table
3. Not found? Use the literal string as written

## Examples

### Minimal

```
Window[
  title("Hello")
  width(400)
  height(200)
  Label[ text("Hello, World!") ]
]
```

### Counter App

```
Window[
  title("Counter")
  width(300)
  height(150)

  Box[
    orientation("vertical")

    Label[
      text("Count: 0")
      Var[ bind("count") ]
    ]

    Box[
      orientation("horizontal")
      Button[ text("+1") onclick("increment") ]
      Button[ text("+10") onclick("increment10") ]
      Button[ text("Reset") onclick("reset") ]
    ]
  ]
]
```

### Login Form

```
Window[
  title("Sign In")
  width(400)
  height(300)

  Box[
    orientation("vertical")

    Label[ text("Welcome back!") ]

    Entry[
      placeholder("Email")
      Var[ bind("email") ]
    ]
    Entry[
      placeholder("Password")
      password(true)
      Var[ bind("password") ]
    ]

    Box[
      orientation("horizontal")
      Button[ text("Cancel") onclick("cancel") ]
      Button[ text("Sign In") onclick("submit") ]
    ]
  ]
]
```

### Settings Panel

```
Window[
  title("Settings")
  width(500)
  height(400)

  Box[
    orientation("vertical")

    Checkbox[
      text("Dark mode")
      Var[ bind("dark_mode") ]
    ]

    Slider[
      min(0)
      max(100)
      value(50)
      Var[ bind("volume") ]
    ]

    Entry[
      placeholder("Username")
      Var[ bind("username") ]
    ]

    Button[ text("Save") onclick("save") ]
  ]
]
```
