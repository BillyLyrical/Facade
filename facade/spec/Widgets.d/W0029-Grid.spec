Widget(
	id(29)
	name(Grid)
	properties(row_spacing col_spacing hint alt_text row col rowspan colspan)
)
------------------------------------------------------------------------

### About

Two-dimensional layout. Children placed by row/column metadata. Supports spanning.

### Properties

- row_spacing: Pixels between rows. Default 4.
- col_spacing: Pixels between columns. Default 4.
- hint: Cosmetic tokens. "borderless", "compact".
- alt_text: Accessibility.

Child properties (set on each child inside Grid):

- row: Row index (zero-based).
- col: Column index (zero-based).
- rowspan: Number of rows to span. Default 1.
- colspan: Number of columns to span. Default 1.

### Syntax Example

Grid(row_spacing(4) col_spacing(4))[
    Label(text("Name") row(0) col(0))
    Entry(row(0) col(1))
    Label(text("Email") row(1) col(0))
    Entry(row(1) col(1))
]
