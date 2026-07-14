/* Automatically generated from spec — DO NOT EDIT */
#ifndef MASQUE_OPCODES_H
#define MASQUE_OPCODES_H

#include <stdint.h>

/* Widget opcodes — positive: runtime (Facade sees), negative: parser directives */
#define WIDGET_BLUEPRINT                 -1
#define WIDGET_MACRO                     -2
#define WIDGET_TRANSLATE                 -3
#define WIDGET_LAYOUT                    -4
#define WIDGET_UNRESOLVED                -5
#define WIDGET_END                       0
#define WIDGET_ERROR                     1
#define WIDGET_APP                       2
#define WIDGET_WINDOW                    3
#define WIDGET_VAR                       4
#define WIDGET_BOX                       5
#define WIDGET_LABEL                     6
#define WIDGET_SCROLLEDVIEWPORT          7
#define WIDGET_NOTEBOOK                  8
#define WIDGET_HSPACER                   9
#define WIDGET_VSPACER                   10
#define WIDGET_IMAGE                     11
#define WIDGET_SEPARATOR                 12
#define WIDGET_LINK                      13
#define WIDGET_ENTRY                     14
#define WIDGET_TEXTAREA                  15
#define WIDGET_STEPPER                   16
#define WIDGET_SLIDER                    17
#define WIDGET_BUTTON                    18
#define WIDGET_CHECKBOX                  19
#define WIDGET_RADIO                     20
#define WIDGET_COMBOBOX                  21
#define WIDGET_PROGRESSBAR               22
#define WIDGET_MENUBAR                   23
#define WIDGET_MENU                      24
#define WIDGET_MENUITEM                  25
#define WIDGET_TOOLBAR                   26
#define WIDGET_TOOLITEM                  27
#define WIDGET_STATUSBAR                 28
#define WIDGET_GRID                      29
#define WIDGET_FILEPICKER                30
#define WIDGET_DIALOG                    31
#define WIDGET_EMOJI                     32
#define WIDGET_TITLE                     33
#define WIDGET_EXPANDER                  34
#define WIDGET_MARKDOWN                  35

/* Property opcodes — positive: runtime, negative: metadata (parser only) */
#define PROP_VERSION                     -1
#define PROP_AUTHOR                      -2
#define PROP_LANGUAGE                    -3
#define PROP_URL                         -5
#define PROP_SOURCE                      -6
#define PROP_DATE                        -7
#define PROP_DESCRIPTION                 -8
#define PROP_TRANSLATE_KEY               -9
#define PROP_PARAMS                      -10
#define PROP_END                         0
#define PROP_NAME                        1
#define PROP_TEXT                        2
#define PROP_ALT_TEXT                    3
#define PROP_TITLE                       4
#define PROP_TYPE                        5
#define PROP_WIDTH                       6
#define PROP_HEIGHT                      7
#define PROP_RESIZABLE                   8
#define PROP_BIND                        9
#define PROP_DEFAULT                     10
#define PROP_ORIENTATION                 11
#define PROP_ALIGN                       12
#define PROP_HINT                        13
#define PROP_WRAP                        14
#define PROP_TOOLTIP                     15
#define PROP_ONCLICK                     16
#define PROP_PLACEHOLDER                 17
#define PROP_PASSWORD                    18
#define PROP_NUMERIC                     19
#define PROP_ONCHANGE                    20
#define PROP_TARGET_URL                  21
#define PROP_CHECKED                     22
#define PROP_MIN                         43
#define PROP_VALUE                       23
#define PROP_MAX                         44
#define PROP_OPTIONS                     24
#define PROP_ROW_SPACING                 25
#define PROP_STEP                        45
#define PROP_COL_SPACING                 26
#define PROP_ICON                        27
#define PROP_DATASOURCE                  28
#define PROP_ROW                         29
#define PROP_COL                         30
#define PROP_ROWSPAN                     31
#define PROP_COLSPAN                     32
#define PROP_SIGNAL                      33
#define PROP_URI                         34
#define PROP_SCALING                     35
#define PROP_MODE                        36
#define PROP_H_SCROLL                    37
#define PROP_V_SCROLL                    38
#define PROP_EXPANDABLE                  39
#define PROP_TAB_POSITION                40
#define PROP_SELECTED                    41
#define PROP_MARGIN                      42
#define PROP_FILTER                      46
#define PROP_SEND_MODE                   47
#define PROP_BOLD                        48
#define PROP_ITALIC                      49
#define PROP_STRIKETHROUGH               50
#define PROP_MUTED                       51
#define PROP_HEFT                        52
#define PROP_ROWS                        53
#define PROP_EDITABLE                    54
#define PROP_CHAR                        55
#define PROP_SIZE                        56
#define PROP_COLOUR                      57
#define PROP_UNDERLINE                   58
#define PROP_HIGHLIGHT                   59
#define PROP_FONT                        60
#define PROP_STYLE                       61
#define PROP_BG_COLOUR                   62
#define PROP_EFFECT                      63
#define PROP_SPEED                       64
#define PROP_EXPANDED                    65

/* Value type tags — signed int8. Positive: literal, negative: Var binding */
#define TAG_END          0
#define TAG_STRING       1
#define TAG_INT          2
#define TAG_FLOAT        3
#define TAG_BOOL         4
#define TAG_BIND_STRING -1
#define TAG_BIND_INT    -2
#define TAG_BIND_FLOAT  -3
#define TAG_BIND_BOOL   -4

#endif /* MASQUE_OPCODES_H */
