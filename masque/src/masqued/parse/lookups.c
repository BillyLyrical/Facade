/* Automatically generated from spec — DO NOT EDIT */
#include <string.h>
#include <stdint.h>
#include "opcodes.h"

int32_t masque_lookup_widget(const char *str, size_t len) {
    switch (len) {
        case 3:
            if (strncmp(str, "App", 3) == 0) return WIDGET_APP;
            if (strncmp(str, "Box", 3) == 0) return WIDGET_BOX;
            if (strncmp(str, "END", 3) == 0) return WIDGET_END;
            if (strncmp(str, "Var", 3) == 0) return WIDGET_VAR;
        break;

        case 4:
            if (strncmp(str, "Grid", 4) == 0) return WIDGET_GRID;
            if (strncmp(str, "Link", 4) == 0) return WIDGET_LINK;
            if (strncmp(str, "Menu", 4) == 0) return WIDGET_MENU;
        break;

        case 5:
            if (strncmp(str, "Emoji", 5) == 0) return WIDGET_EMOJI;
            if (strncmp(str, "Entry", 5) == 0) return WIDGET_ENTRY;
            if (strncmp(str, "Error", 5) == 0) return WIDGET_ERROR;
            if (strncmp(str, "Image", 5) == 0) return WIDGET_IMAGE;
            if (strncmp(str, "Label", 5) == 0) return WIDGET_LABEL;
            if (strncmp(str, "Macro", 5) == 0) return WIDGET_MACRO;
            if (strncmp(str, "Radio", 5) == 0) return WIDGET_RADIO;
            if (strncmp(str, "Title", 5) == 0) return WIDGET_TITLE;
        break;

        case 6:
            if (strncmp(str, "Button", 6) == 0) return WIDGET_BUTTON;
            if (strncmp(str, "Dialog", 6) == 0) return WIDGET_DIALOG;
            if (strncmp(str, "Layout", 6) == 0) return WIDGET_LAYOUT;
            if (strncmp(str, "Slider", 6) == 0) return WIDGET_SLIDER;
            if (strncmp(str, "Window", 6) == 0) return WIDGET_WINDOW;
        break;

        case 7:
            if (strncmp(str, "HSpacer", 7) == 0) return WIDGET_HSPACER;
            if (strncmp(str, "MenuBar", 7) == 0) return WIDGET_MENUBAR;
            if (strncmp(str, "Stepper", 7) == 0) return WIDGET_STEPPER;
            if (strncmp(str, "Toolbar", 7) == 0) return WIDGET_TOOLBAR;
            if (strncmp(str, "VSpacer", 7) == 0) return WIDGET_VSPACER;
        break;

        case 8:
            if (strncmp(str, "Checkbox", 8) == 0) return WIDGET_CHECKBOX;
            if (strncmp(str, "ComboBox", 8) == 0) return WIDGET_COMBOBOX;
            if (strncmp(str, "Expander", 8) == 0) return WIDGET_EXPANDER;
            if (strncmp(str, "Markdown", 8) == 0) return WIDGET_MARKDOWN;
            if (strncmp(str, "MenuItem", 8) == 0) return WIDGET_MENUITEM;
            if (strncmp(str, "Notebook", 8) == 0) return WIDGET_NOTEBOOK;
            if (strncmp(str, "TextArea", 8) == 0) return WIDGET_TEXTAREA;
            if (strncmp(str, "ToolItem", 8) == 0) return WIDGET_TOOLITEM;
        break;

        case 9:
            if (strncmp(str, "Blueprint", 9) == 0) return WIDGET_BLUEPRINT;
            if (strncmp(str, "Separator", 9) == 0) return WIDGET_SEPARATOR;
            if (strncmp(str, "StatusBar", 9) == 0) return WIDGET_STATUSBAR;
            if (strncmp(str, "Translate", 9) == 0) return WIDGET_TRANSLATE;
        break;

        case 10:
            if (strncmp(str, "FilePicker", 10) == 0) return WIDGET_FILEPICKER;
            if (strncmp(str, "Unresolved", 10) == 0) return WIDGET_UNRESOLVED;
        break;

        case 11:
            if (strncmp(str, "ProgressBar", 11) == 0) return WIDGET_PROGRESSBAR;
        break;

        case 16:
            if (strncmp(str, "ScrolledViewport", 16) == 0) return WIDGET_SCROLLEDVIEWPORT;
        break;
        default: break;
    }
    return 0;
}

int32_t masque_lookup_property(const char *str, size_t len) {
    switch (len) {
        case 3:
            if (strncmp(str, "col", 3) == 0) return PROP_COL;
            if (strncmp(str, "end", 3) == 0) return PROP_END;
            if (strncmp(str, "max", 3) == 0) return PROP_MAX;
            if (strncmp(str, "min", 3) == 0) return PROP_MIN;
            if (strncmp(str, "row", 3) == 0) return PROP_ROW;
            if (strncmp(str, "uri", 3) == 0) return PROP_URI;
            if (strncmp(str, "url", 3) == 0) return PROP_URL;
        break;

        case 4:
            if (strncmp(str, "bind", 4) == 0) return PROP_BIND;
            if (strncmp(str, "bold", 4) == 0) return PROP_BOLD;
            if (strncmp(str, "char", 4) == 0) return PROP_CHAR;
            if (strncmp(str, "date", 4) == 0) return PROP_DATE;
            if (strncmp(str, "font", 4) == 0) return PROP_FONT;
            if (strncmp(str, "heft", 4) == 0) return PROP_HEFT;
            if (strncmp(str, "hint", 4) == 0) return PROP_HINT;
            if (strncmp(str, "icon", 4) == 0) return PROP_ICON;
            if (strncmp(str, "mode", 4) == 0) return PROP_MODE;
            if (strncmp(str, "name", 4) == 0) return PROP_NAME;
            if (strncmp(str, "rows", 4) == 0) return PROP_ROWS;
            if (strncmp(str, "size", 4) == 0) return PROP_SIZE;
            if (strncmp(str, "step", 4) == 0) return PROP_STEP;
            if (strncmp(str, "text", 4) == 0) return PROP_TEXT;
            if (strncmp(str, "type", 4) == 0) return PROP_TYPE;
            if (strncmp(str, "wrap", 4) == 0) return PROP_WRAP;
        break;

        case 5:
            if (strncmp(str, "align", 5) == 0) return PROP_ALIGN;
            if (strncmp(str, "muted", 5) == 0) return PROP_MUTED;
            if (strncmp(str, "speed", 5) == 0) return PROP_SPEED;
            if (strncmp(str, "style", 5) == 0) return PROP_STYLE;
            if (strncmp(str, "title", 5) == 0) return PROP_TITLE;
            if (strncmp(str, "value", 5) == 0) return PROP_VALUE;
            if (strncmp(str, "width", 5) == 0) return PROP_WIDTH;
        break;

        case 6:
            if (strncmp(str, "author", 6) == 0) return PROP_AUTHOR;
            if (strncmp(str, "colour", 6) == 0) return PROP_COLOUR;
            if (strncmp(str, "effect", 6) == 0) return PROP_EFFECT;
            if (strncmp(str, "filter", 6) == 0) return PROP_FILTER;
            if (strncmp(str, "height", 6) == 0) return PROP_HEIGHT;
            if (strncmp(str, "italic", 6) == 0) return PROP_ITALIC;
            if (strncmp(str, "margin", 6) == 0) return PROP_MARGIN;
            if (strncmp(str, "params", 6) == 0) return PROP_PARAMS;
            if (strncmp(str, "signal", 6) == 0) return PROP_SIGNAL;
            if (strncmp(str, "source", 6) == 0) return PROP_SOURCE;
        break;

        case 7:
            if (strncmp(str, "checked", 7) == 0) return PROP_CHECKED;
            if (strncmp(str, "colspan", 7) == 0) return PROP_COLSPAN;
            if (strncmp(str, "default", 7) == 0) return PROP_DEFAULT;
            if (strncmp(str, "numeric", 7) == 0) return PROP_NUMERIC;
            if (strncmp(str, "onclick", 7) == 0) return PROP_ONCLICK;
            if (strncmp(str, "options", 7) == 0) return PROP_OPTIONS;
            if (strncmp(str, "rowspan", 7) == 0) return PROP_ROWSPAN;
            if (strncmp(str, "scaling", 7) == 0) return PROP_SCALING;
            if (strncmp(str, "tooltip", 7) == 0) return PROP_TOOLTIP;
            if (strncmp(str, "version", 7) == 0) return PROP_VERSION;
        break;

        case 8:
            if (strncmp(str, "alt_text", 8) == 0) return PROP_ALT_TEXT;
            if (strncmp(str, "editable", 8) == 0) return PROP_EDITABLE;
            if (strncmp(str, "expanded", 8) == 0) return PROP_EXPANDED;
            if (strncmp(str, "h_scroll", 8) == 0) return PROP_H_SCROLL;
            if (strncmp(str, "language", 8) == 0) return PROP_LANGUAGE;
            if (strncmp(str, "onchange", 8) == 0) return PROP_ONCHANGE;
            if (strncmp(str, "password", 8) == 0) return PROP_PASSWORD;
            if (strncmp(str, "selected", 8) == 0) return PROP_SELECTED;
            if (strncmp(str, "v_scroll", 8) == 0) return PROP_V_SCROLL;
        break;

        case 9:
            if (strncmp(str, "bg_colour", 9) == 0) return PROP_BG_COLOUR;
            if (strncmp(str, "highlight", 9) == 0) return PROP_HIGHLIGHT;
            if (strncmp(str, "resizable", 9) == 0) return PROP_RESIZABLE;
            if (strncmp(str, "send_mode", 9) == 0) return PROP_SEND_MODE;
            if (strncmp(str, "underline", 9) == 0) return PROP_UNDERLINE;
        break;

        case 10:
            if (strncmp(str, "datasource", 10) == 0) return PROP_DATASOURCE;
            if (strncmp(str, "expandable", 10) == 0) return PROP_EXPANDABLE;
            if (strncmp(str, "target_url", 10) == 0) return PROP_TARGET_URL;
        break;

        case 11:
            if (strncmp(str, "col_spacing", 11) == 0) return PROP_COL_SPACING;
            if (strncmp(str, "description", 11) == 0) return PROP_DESCRIPTION;
            if (strncmp(str, "orientation", 11) == 0) return PROP_ORIENTATION;
            if (strncmp(str, "placeholder", 11) == 0) return PROP_PLACEHOLDER;
            if (strncmp(str, "row_spacing", 11) == 0) return PROP_ROW_SPACING;
        break;

        case 12:
            if (strncmp(str, "tab_position", 12) == 0) return PROP_TAB_POSITION;
        break;

        case 13:
            if (strncmp(str, "strikethrough", 13) == 0) return PROP_STRIKETHROUGH;
            if (strncmp(str, "translate_key", 13) == 0) return PROP_TRANSLATE_KEY;
        break;
        default: break;
    }
    return 0;
}
