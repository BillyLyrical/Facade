#ifndef WAXEYE_WIDGETS_H
#define WAXEYE_WIDGETS_H

#include "waxeye.h"

/* window.c */
void waxeye_create_window(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len);

/* box.c */
void waxeye_create_box(uint16_t sid, uint32_t nid,
                       const void *val, uint16_t len);

/* label.c */
void waxeye_create_label(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len);

/* button.c */
void waxeye_create_button(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len);

/* entry.c */
void waxeye_create_entry(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len);

/* textarea.c */
void waxeye_create_textarea(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);

/* checkbox.c */
void waxeye_create_checkbox(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);

/* radio.c */
void waxeye_create_radio(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len);

/* combobox.c */
void waxeye_create_combobox(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);

/* progressbar.c */
void waxeye_create_progressbar(uint16_t sid, uint32_t nid,
                               const void *val, uint16_t len);

/* slider.c */
void waxeye_create_slider(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len);

/* stepper.c */
void waxeye_create_stepper(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len);

/* spacer.c */
void waxeye_create_hspacer(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len);
void waxeye_create_vspacer(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len);

/* separator.c */
void waxeye_create_separator(uint16_t sid, uint32_t nid,
                             const void *val, uint16_t len);

/* link.c */
void waxeye_create_link(uint16_t sid, uint32_t nid,
                        const void *val, uint16_t len);

/* image.c */
void waxeye_create_image(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len);

/* scrolled.c */
void waxeye_create_scrolled(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);

/* notebook.c */
void waxeye_create_notebook(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);

/* grid.c */
void waxeye_create_grid(uint16_t sid, uint32_t nid,
                        const void *val, uint16_t len);

/* menubar.c */
void waxeye_create_menubar(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len);

/* menu.c */
void waxeye_create_menu(uint16_t sid, uint32_t nid,
                        const void *val, uint16_t len);

/* menuitem.c */
void waxeye_create_menuitem(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);

/* toolbar.c */
void waxeye_create_toolbar(uint16_t sid, uint32_t nid,
                           const void *val, uint16_t len);
void waxeye_create_toolitem(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);
void waxeye_prop_toolitem(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);

/* statusbar.c */
void waxeye_create_statusbar(uint16_t sid, uint32_t nid,
                             const void *val, uint16_t len);

/* Property apply — one per widget type */
void waxeye_prop_window(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len);
void waxeye_prop_box(uint16_t sid, uint32_t nid, int32_t key,
                     uint8_t type, const void *val, uint16_t len);
void waxeye_prop_label(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len);
void waxeye_prop_button(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len);
void waxeye_prop_entry(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len);
void waxeye_prop_textarea(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);
void waxeye_prop_checkbox(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);
void waxeye_prop_radio(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len);
void waxeye_prop_combobox(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);
void waxeye_prop_progressbar(uint16_t sid, uint32_t nid, int32_t key,
                             uint8_t type, const void *val, uint16_t len);
void waxeye_prop_slider(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len);
void waxeye_prop_stepper(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len);
void waxeye_prop_scrolled(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);
void waxeye_prop_notebook(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);
void waxeye_prop_grid(uint16_t sid, uint32_t nid, int32_t key,
                      uint8_t type, const void *val, uint16_t len);
void waxeye_prop_menubar(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len);
void waxeye_prop_menu(uint16_t sid, uint32_t nid, int32_t key,
                      uint8_t type, const void *val, uint16_t len);
void waxeye_prop_menuitem(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);
void waxeye_prop_toolbar(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len);
void waxeye_prop_statusbar(uint16_t sid, uint32_t nid, int32_t key,
                           uint8_t type, const void *val, uint16_t len);
void waxeye_prop_image(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len);
void waxeye_prop_separator(uint16_t sid, uint32_t nid, int32_t key,
                           uint8_t type, const void *val, uint16_t len);
void waxeye_prop_link(uint16_t sid, uint32_t nid, int32_t key,
                      uint8_t type, const void *val, uint16_t len);
void waxeye_prop_hspacer(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len);
void waxeye_prop_vspacer(uint16_t sid, uint32_t nid, int32_t key,
                         uint8_t type, const void *val, uint16_t len);

/* filepicker.c */
void waxeye_create_filepicker(uint16_t sid, uint32_t nid,
                              const void *val, uint16_t len);
void waxeye_prop_filepicker(uint16_t sid, uint32_t nid, int32_t key,
                            uint8_t type, const void *val, uint16_t len);

/* dialog.c */
void waxeye_create_dialog(uint16_t sid, uint32_t nid,
                          const void *val, uint16_t len);
void waxeye_prop_dialog(uint16_t sid, uint32_t nid, int32_t key,
                        uint8_t type, const void *val, uint16_t len);

/* emoji.c */
void waxeye_create_emoji(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len);
void waxeye_prop_emoji(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len);

/* title.c */
void waxeye_create_title(uint16_t sid, uint32_t nid,
                         const void *val, uint16_t len);
void waxeye_prop_title(uint16_t sid, uint32_t nid, int32_t key,
                       uint8_t type, const void *val, uint16_t len);

/* expander.c */
void waxeye_create_expander(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);
void waxeye_prop_expander(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);

/* markdown.c */
void waxeye_create_markdown(uint16_t sid, uint32_t nid,
                            const void *val, uint16_t len);
void waxeye_prop_markdown(uint16_t sid, uint32_t nid, int32_t key,
                          uint8_t type, const void *val, uint16_t len);

#endif
