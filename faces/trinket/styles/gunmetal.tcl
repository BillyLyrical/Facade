# gunmetal.tcl - Dark industrial "Gunmetal" ttk theme (derived from clam)

namespace eval ttk::theme::gunmetal {
    # Core palette
    variable colors
    array set colors {
        -bg          "#2b3036"
        -bg_dark     "#202429"
        -bg_light    "#383f47"
        -bg_hover    "#454e59"
        -bg_pressed  "#1b1f24"
        -fg          "#dce1e7"
        -fg_dim      "#88929e"
        -accent      "#5c8ab8"
        -accent_hi   "#72a0cc"
        -border      "#181b20"
        -border_hi   "#525b66"
        -trough      "#1f2328"
        -select_bg   "#4a6f96"
        -select_fg   "#f0f4f8"
        -danger      "#a84a4a"
        -danger_hi   "#c25959"
    }

    ttk::style theme create gunmetal -parent clam -settings {
        # Base defaults
        ttk::style configure . \
            -background      $colors(-bg) \
            -foreground      $colors(-fg) \
            -fieldbackground $colors(-bg_dark) \
            -troughcolor     $colors(-trough) \
            -selectbackground $colors(-select_bg) \
            -selectforeground $colors(-select_fg) \
            -bordercolor     $colors(-border) \
            -darkcolor       $colors(-border) \
            -lightcolor      $colors(-border_hi) \
            -focuscolor      $colors(-accent) \
            -insertcolor     $colors(-fg) \
            -relief          flat \
            -font            TkDefaultFont

        ttk::style map . \
            -foreground [list disabled $colors(-fg_dim)] \
            -background [list disabled $colors(-bg)]

        # Frames and labelframes
        ttk::style configure TFrame \
            -background $colors(-bg)

        ttk::style configure TLabelframe \
            -background  $colors(-bg) \
            -bordercolor $colors(-border_hi) \
            -borderwidth 1 \
            -relief      solid

        ttk::style configure TLabelframe.Label \
            -background $colors(-bg) \
            -foreground $colors(-accent_hi)

        # Labels
        ttk::style configure TLabel \
            -background $colors(-bg) \
            -foreground $colors(-fg)

        # Buttons
        ttk::style configure TButton \
            -background  $colors(-bg_light) \
            -foreground  $colors(-fg) \
            -bordercolor $colors(-border) \
            -lightcolor  $colors(-border_hi) \
            -darkcolor   $colors(-border) \
            -padding     {10 5} \
            -relief      raised \
            -anchor      center

        ttk::style map TButton \
            -background [list \
                pressed  $colors(-bg_pressed) \
                active   $colors(-bg_hover) \
                disabled $colors(-bg_dark)] \
            -foreground [list disabled $colors(-fg_dim)] \
            -relief     [list pressed sunken]

        # Optional semantic variants for Facade roles
        ttk::style configure Accent.TButton \
            -background $colors(-accent) \
            -foreground $colors(-select_fg)
        ttk::style map Accent.TButton \
            -background [list \
                pressed  "#3f6185" \
                active   $colors(-accent_hi) \
                disabled $colors(-bg_dark)]

        ttk::style configure Danger.TButton \
            -background $colors(-danger) \
            -foreground $colors(-select_fg)
        ttk::style map Danger.TButton \
            -background [list \
                pressed  "#803636" \
                active   $colors(-danger_hi) \
                disabled $colors(-bg_dark)]

        # Checkbuttons and radiobuttons
        ttk::style configure TCheckbutton \
            -background     $colors(-bg) \
            -foreground     $colors(-fg) \
            -indicatorcolor $colors(-bg_dark) \
            -indicatormargin {0 2 6 2}

        ttk::style map TCheckbutton \
            -background     [list active $colors(-bg_light)] \
            -indicatorcolor [list \
                selected $colors(-accent) \
                pressed  $colors(-accent_hi) \
                disabled $colors(-bg)] \
            -foreground     [list disabled $colors(-fg_dim)]

        ttk::style configure TRadiobutton \
            -background     $colors(-bg) \
            -foreground     $colors(-fg) \
            -indicatorcolor $colors(-bg_dark) \
            -indicatormargin {0 2 6 2}

        ttk::style map TRadiobutton \
            -background     [list active $colors(-bg_light)] \
            -indicatorcolor [list \
                selected $colors(-accent) \
                pressed  $colors(-accent_hi) \
                disabled $colors(-bg)] \
            -foreground     [list disabled $colors(-fg_dim)]

        # Entries and comboboxes
        ttk::style configure TEntry \
            -fieldbackground $colors(-bg_dark) \
            -foreground      $colors(-fg) \
            -insertcolor     $colors(-fg) \
            -bordercolor     $colors(-border_hi) \
            -padding         {5 4}

        ttk::style map TEntry \
            -fieldbackground [list disabled $colors(-bg) readonly $colors(-bg)] \
            -bordercolor     [list focus $colors(-accent)] \
            -foreground      [list disabled $colors(-fg_dim)]

        ttk::style configure TCombobox \
            -fieldbackground $colors(-bg_dark) \
            -background      $colors(-bg_light) \
            -foreground      $colors(-fg) \
            -arrowcolor      $colors(-fg) \
            -bordercolor     $colors(-border_hi) \
            -padding         {5 4}

        ttk::style map TCombobox \
            -fieldbackground [list readonly $colors(-bg_dark) disabled $colors(-bg)] \
            -background      [list active $colors(-bg_hover)] \
            -bordercolor     [list focus $colors(-accent)]

        # Notebook (tabs)
        ttk::style configure TNotebook \
            -background  $colors(-bg) \
            -bordercolor $colors(-border) \
            -tabmargins  {2 4 2 0}

        ttk::style configure TNotebook.Tab \
            -background  $colors(-bg_dark) \
            -foreground  $colors(-fg_dim) \
            -padding     {10 4} \
            -bordercolor $colors(-border)

        ttk::style map TNotebook.Tab \
            -background [list selected $colors(-bg) active $colors(-bg_light)] \
            -foreground [list selected $colors(-fg) active $colors(-fg)] \
            -expand     [list selected {1 1 1 0}]

        # Scrollbars and progressbar
        ttk::style configure TScrollbar \
            -background  $colors(-bg_light) \
            -troughcolor $colors(-trough) \
            -arrowcolor  $colors(-fg) \
            -bordercolor $colors(-border)

        ttk::style map TScrollbar \
            -background [list pressed $colors(-accent) active $colors(-bg_hover)]

        ttk::style configure Horizontal.TProgressbar \
            -background  $colors(-accent) \
            -troughcolor $colors(-trough) \
            -bordercolor $colors(-border)

        # Treeview
        ttk::style configure Treeview \
            -background      $colors(-bg_dark) \
            -fieldbackground $colors(-bg_dark) \
            -foreground      $colors(-fg) \
            -bordercolor     $colors(-border) \
            -rowheight       24

        ttk::style map Treeview \
            -background [list selected $colors(-select_bg)] \
            -foreground [list selected $colors(-select_fg)]

        ttk::style configure Treeview.Heading \
            -background  $colors(-bg_light) \
            -foreground  $colors(-fg) \
            -bordercolor $colors(-border) \
            -padding     {6 4}

        ttk::style map Treeview.Heading \
            -background [list active $colors(-bg_hover)]
    }
}

package provide ttk::theme::gunmetal 1.0