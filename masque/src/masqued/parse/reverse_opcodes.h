/* Automatically generated from spec — DO NOT EDIT */
/* Regenerate: cd masque && perl tools/compile_spec.pl */
#ifndef MASQUE_REVERSE_OPCODES_H
#define MASQUE_REVERSE_OPCODES_H

#include "opcodes.h"

static inline const char *widget_name(int32_t opcode) {
    switch (opcode) {
        case WIDGET_UNRESOLVED:               return "Unresolved";
        case WIDGET_LAYOUT:                   return "Layout";
        case WIDGET_TRANSLATE:                return "Translate";
        case WIDGET_MACRO:                    return "Macro";
        case WIDGET_BLUEPRINT:                return "Blueprint";
        case WIDGET_END:                      return "END";
        case WIDGET_ERROR:                    return "Error";
        case WIDGET_APP:                      return "App";
        case WIDGET_WINDOW:                   return "Window";
        case WIDGET_VAR:                      return "Var";
        case WIDGET_BOX:                      return "Box";
        case WIDGET_LABEL:                    return "Label";
        case WIDGET_SCROLLEDVIEWPORT:         return "ScrolledViewport";
        case WIDGET_NOTEBOOK:                 return "Notebook";
        case WIDGET_HSPACER:                  return "HSpacer";
        case WIDGET_VSPACER:                  return "VSpacer";
        case WIDGET_IMAGE:                    return "Image";
        case WIDGET_SEPARATOR:                return "Separator";
        case WIDGET_LINK:                     return "Link";
        case WIDGET_ENTRY:                    return "Entry";
        case WIDGET_TEXTAREA:                 return "TextArea";
        case WIDGET_STEPPER:                  return "Stepper";
        case WIDGET_SLIDER:                   return "Slider";
        case WIDGET_BUTTON:                   return "Button";
        case WIDGET_CHECKBOX:                 return "Checkbox";
        case WIDGET_RADIO:                    return "Radio";
        case WIDGET_COMBOBOX:                 return "ComboBox";
        case WIDGET_PROGRESSBAR:              return "ProgressBar";
        case WIDGET_MENUBAR:                  return "MenuBar";
        case WIDGET_MENU:                     return "Menu";
        case WIDGET_MENUITEM:                 return "MenuItem";
        case WIDGET_TOOLBAR:                  return "Toolbar";
        case WIDGET_TOOLITEM:                 return "ToolItem";
        case WIDGET_STATUSBAR:                return "StatusBar";
        case WIDGET_GRID:                     return "Grid";
        case WIDGET_FILEPICKER:               return "FilePicker";
        case WIDGET_DIALOG:                   return "Dialog";
        case WIDGET_EMOJI:                    return "Emoji";
        case WIDGET_TITLE:                    return "Title";
        case WIDGET_EXPANDER:                 return "Expander";
        case WIDGET_MARKDOWN:                 return "Markdown";
        default:                        return "Unknown";
    }
}

static inline const char *property_name(int32_t opcode) {
    switch (opcode) {
        case PROP_PARAMS:                     return "params";
        case PROP_TRANSLATE_KEY:              return "translate_key";
        case PROP_DESCRIPTION:                return "description";
        case PROP_DATE:                       return "date";
        case PROP_SOURCE:                     return "source";
        case PROP_URL:                        return "url";
        case PROP_LANGUAGE:                   return "language";
        case PROP_AUTHOR:                     return "author";
        case PROP_VERSION:                    return "version";
        case PROP_END:                        return "end";
        case PROP_NAME:                       return "name";
        case PROP_TEXT:                       return "text";
        case PROP_ALT_TEXT:                   return "alt_text";
        case PROP_TITLE:                      return "title";
        case PROP_TYPE:                       return "type";
        case PROP_WIDTH:                      return "width";
        case PROP_HEIGHT:                     return "height";
        case PROP_RESIZABLE:                  return "resizable";
        case PROP_BIND:                       return "bind";
        case PROP_DEFAULT:                    return "default";
        case PROP_ORIENTATION:                return "orientation";
        case PROP_ALIGN:                      return "align";
        case PROP_HINT:                       return "hint";
        case PROP_WRAP:                       return "wrap";
        case PROP_TOOLTIP:                    return "tooltip";
        case PROP_ONCLICK:                    return "onclick";
        case PROP_PLACEHOLDER:                return "placeholder";
        case PROP_PASSWORD:                   return "password";
        case PROP_NUMERIC:                    return "numeric";
        case PROP_ONCHANGE:                   return "onchange";
        case PROP_TARGET_URL:                 return "target_url";
        case PROP_CHECKED:                    return "checked";
        case PROP_VALUE:                      return "value";
        case PROP_OPTIONS:                    return "options";
        case PROP_ROW_SPACING:                return "row_spacing";
        case PROP_COL_SPACING:                return "col_spacing";
        case PROP_ICON:                       return "icon";
        case PROP_DATASOURCE:                 return "datasource";
        case PROP_ROW:                        return "row";
        case PROP_COL:                        return "col";
        case PROP_ROWSPAN:                    return "rowspan";
        case PROP_COLSPAN:                    return "colspan";
        case PROP_SIGNAL:                     return "signal";
        case PROP_URI:                        return "uri";
        case PROP_SCALING:                    return "scaling";
        case PROP_MODE:                       return "mode";
        case PROP_H_SCROLL:                   return "h_scroll";
        case PROP_V_SCROLL:                   return "v_scroll";
        case PROP_EXPANDABLE:                 return "expandable";
        case PROP_TAB_POSITION:               return "tab_position";
        case PROP_SELECTED:                   return "selected";
        case PROP_MARGIN:                     return "margin";
        case PROP_MIN:                        return "min";
        case PROP_MAX:                        return "max";
        case PROP_STEP:                       return "step";
        case PROP_FILTER:                     return "filter";
        case PROP_SEND_MODE:                  return "send_mode";
        case PROP_BOLD:                       return "bold";
        case PROP_ITALIC:                     return "italic";
        case PROP_STRIKETHROUGH:              return "strikethrough";
        case PROP_MUTED:                      return "muted";
        case PROP_HEFT:                       return "heft";
        case PROP_ROWS:                       return "rows";
        case PROP_EDITABLE:                   return "editable";
        case PROP_CHAR:                       return "char";
        case PROP_SIZE:                       return "size";
        case PROP_COLOUR:                     return "colour";
        case PROP_UNDERLINE:                  return "underline";
        case PROP_HIGHLIGHT:                  return "highlight";
        case PROP_FONT:                       return "font";
        case PROP_STYLE:                      return "style";
        case PROP_BG_COLOUR:                  return "bg_colour";
        case PROP_EFFECT:                     return "effect";
        case PROP_SPEED:                      return "speed";
        case PROP_EXPANDED:                   return "expanded";
        default:                        return "unknown";
    }
}

#endif /* MASQUE_REVERSE_OPCODES_H */
