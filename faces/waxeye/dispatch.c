#include "waxeye.h"
#include "dispatch.h"
#include "widgets.h"

waxeye_create_fn waxeye_create_table[WAXEYE_OPCODE_COUNT];
waxeye_prop_fn   waxeye_prop_table[WAXEYE_OPCODE_COUNT];

void waxeye_dispatch_init(void) {
	for (int i = 0; i < WAXEYE_OPCODE_COUNT; i++) {
		waxeye_create_table[i] = NULL;
		waxeye_prop_table[i] = NULL;
	}

	waxeye_create_table[WIDGET_WINDOW]    = waxeye_create_window;
	waxeye_create_table[WIDGET_BOX]       = waxeye_create_box;
	waxeye_create_table[WIDGET_LABEL]     = waxeye_create_label;
	waxeye_create_table[WIDGET_BUTTON]    = waxeye_create_button;
	waxeye_create_table[WIDGET_ENTRY]     = waxeye_create_entry;
	waxeye_create_table[WIDGET_TEXTAREA]  = waxeye_create_textarea;
	waxeye_create_table[WIDGET_CHECKBOX]  = waxeye_create_checkbox;
	waxeye_create_table[WIDGET_RADIO]     = waxeye_create_radio;
	waxeye_create_table[WIDGET_COMBOBOX]  = waxeye_create_combobox;
	waxeye_create_table[WIDGET_PROGRESSBAR] = waxeye_create_progressbar;
	waxeye_create_table[WIDGET_SLIDER]    = waxeye_create_slider;
	waxeye_create_table[WIDGET_STEPPER]   = waxeye_create_stepper;
	waxeye_create_table[WIDGET_HSPACER]   = waxeye_create_hspacer;
	waxeye_create_table[WIDGET_VSPACER]   = waxeye_create_vspacer;
	waxeye_create_table[WIDGET_SEPARATOR] = waxeye_create_separator;
	waxeye_create_table[WIDGET_LINK]      = waxeye_create_link;
	waxeye_create_table[WIDGET_IMAGE]     = waxeye_create_image;
	waxeye_create_table[WIDGET_SCROLLEDVIEWPORT] = waxeye_create_scrolled;
	waxeye_create_table[WIDGET_NOTEBOOK]  = waxeye_create_notebook;
	waxeye_create_table[WIDGET_GRID]      = waxeye_create_grid;
	waxeye_create_table[WIDGET_MENUBAR]   = waxeye_create_menubar;
	waxeye_create_table[WIDGET_MENU]      = waxeye_create_menu;
	waxeye_create_table[WIDGET_MENUITEM]  = waxeye_create_menuitem;
	waxeye_create_table[WIDGET_TOOLBAR]   = waxeye_create_toolbar;
	waxeye_create_table[WIDGET_TOOLITEM]  = waxeye_create_toolitem;
	waxeye_create_table[WIDGET_STATUSBAR] = waxeye_create_statusbar;
	waxeye_create_table[WIDGET_FILEPICKER] = waxeye_create_filepicker;
	waxeye_create_table[WIDGET_DIALOG]   = waxeye_create_dialog;
	waxeye_create_table[WIDGET_EMOJI]    = waxeye_create_emoji;
	waxeye_create_table[WIDGET_TITLE]    = waxeye_create_title;
	waxeye_create_table[WIDGET_EXPANDER] = waxeye_create_expander;
	waxeye_create_table[WIDGET_MARKDOWN] = waxeye_create_markdown;

	waxeye_prop_table[WIDGET_WINDOW]    = waxeye_prop_window;
	waxeye_prop_table[WIDGET_BOX]       = waxeye_prop_box;
	waxeye_prop_table[WIDGET_LABEL]     = waxeye_prop_label;
	waxeye_prop_table[WIDGET_BUTTON]    = waxeye_prop_button;
	waxeye_prop_table[WIDGET_ENTRY]     = waxeye_prop_entry;
	waxeye_prop_table[WIDGET_TEXTAREA]  = waxeye_prop_textarea;
	waxeye_prop_table[WIDGET_CHECKBOX]  = waxeye_prop_checkbox;
	waxeye_prop_table[WIDGET_RADIO]     = waxeye_prop_radio;
	waxeye_prop_table[WIDGET_COMBOBOX]  = waxeye_prop_combobox;
	waxeye_prop_table[WIDGET_PROGRESSBAR] = waxeye_prop_progressbar;
	waxeye_prop_table[WIDGET_SLIDER]    = waxeye_prop_slider;
	waxeye_prop_table[WIDGET_STEPPER]   = waxeye_prop_stepper;
	waxeye_prop_table[WIDGET_HSPACER]   = waxeye_prop_hspacer;
	waxeye_prop_table[WIDGET_VSPACER]   = waxeye_prop_vspacer;
	waxeye_prop_table[WIDGET_SEPARATOR] = waxeye_prop_separator;
	waxeye_prop_table[WIDGET_LINK]      = waxeye_prop_link;
	waxeye_prop_table[WIDGET_IMAGE]     = waxeye_prop_image;
	waxeye_prop_table[WIDGET_SCROLLEDVIEWPORT] = waxeye_prop_scrolled;
	waxeye_prop_table[WIDGET_NOTEBOOK]  = waxeye_prop_notebook;
	waxeye_prop_table[WIDGET_GRID]      = waxeye_prop_grid;
	waxeye_prop_table[WIDGET_MENUBAR]   = waxeye_prop_menubar;
	waxeye_prop_table[WIDGET_MENU]      = waxeye_prop_menu;
	waxeye_prop_table[WIDGET_MENUITEM]  = waxeye_prop_menuitem;
	waxeye_prop_table[WIDGET_TOOLBAR]   = waxeye_prop_toolbar;
	waxeye_prop_table[WIDGET_TOOLITEM]  = waxeye_prop_toolitem;
	waxeye_prop_table[WIDGET_STATUSBAR] = waxeye_prop_statusbar;
	waxeye_prop_table[WIDGET_FILEPICKER] = waxeye_prop_filepicker;
	waxeye_prop_table[WIDGET_DIALOG]   = waxeye_prop_dialog;
	waxeye_prop_table[WIDGET_EMOJI]    = waxeye_prop_emoji;
	waxeye_prop_table[WIDGET_TITLE]    = waxeye_prop_title;
	waxeye_prop_table[WIDGET_EXPANDER] = waxeye_prop_expander;
	waxeye_prop_table[WIDGET_MARKDOWN] = waxeye_prop_markdown;
}
