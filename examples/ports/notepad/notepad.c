/* notepad: a small Notepad-like text editor on libnativegui: "Archivo" menu (new,
 * open, save, quit), Ctrl+N/O/S, arrows, Home/End, PageUp/PageDown, and an
 * "unsaved changes" prompt. Uses the native dialogs (Win32) or the
 * built-in libnativegui ones (X11). UTF-8 files. Font: $NUI_FONT or a monospace
 * system font. */
#include "nui.h"
#include "../port_font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Dynamic line structure
typedef struct {
    wchar_t* chars;
    int length;
    int capacity;
} Line;

// Global editor state
Line* doc_lines = NULL;
int doc_line_count = 0;
int doc_line_capacity = 0;

int cursor_line = 0;
int cursor_col = 0;

int scroll_y = 0; // line scroll
int scroll_x = 0; // char scroll

char current_filepath[512] = {0};
int is_dirty = 0;

int mouse_x = 0;
int mouse_y = 0;

int file_menu_open = 0;
int hovered_menu_idx = -1; // -1 = none, 0 = Nuevo, 1 = Abrir, 2 = Guardar, 3 = Salir

NuiFont* editor_font = NULL;

// Initialize a line
void line_init(Line* l) {
    l->capacity = 16;
    l->chars = (wchar_t*)malloc(l->capacity * sizeof(wchar_t));
    l->chars[0] = L'\0';
    l->length = 0;
}

void line_free(Line* l) {
    if (l->chars) free(l->chars);
    l->chars = NULL;
    l->length = 0;
    l->capacity = 0;
}

// Add a line at index
void doc_insert_line(int index) {
    if (doc_line_count >= doc_line_capacity) {
        doc_line_capacity = doc_line_capacity == 0 ? 16 : doc_line_capacity * 2;
        doc_lines = (Line*)realloc(doc_lines, doc_line_capacity * sizeof(Line));
    }
    for (int i = doc_line_count; i > index; i--) {
        doc_lines[i] = doc_lines[i - 1];
    }
    line_init(&doc_lines[index]);
    doc_line_count++;
}

// Remove a line at index
void doc_remove_line(int index) {
    if (index < 0 || index >= doc_line_count) return;
    line_free(&doc_lines[index]);
    for (int i = index; i < doc_line_count - 1; i++) {
        doc_lines[i] = doc_lines[i + 1];
    }
    doc_line_count--;
    if (doc_line_count == 0) {
        doc_insert_line(0);
    }
}

// Insert character in line
void line_insert_char(Line* l, int col, wchar_t ch) {
    if (col < 0 || col > l->length) return;
    if (l->length + 1 >= l->capacity) {
        l->capacity *= 2;
        l->chars = (wchar_t*)realloc(l->chars, l->capacity * sizeof(wchar_t));
    }
    for (int i = l->length; i >= col; i--) {
        l->chars[i + 1] = l->chars[i];
    }
    l->chars[col] = ch;
    l->length++;
    l->chars[l->length] = L'\0';
}

// Remove character in line
void line_delete_char(Line* l, int col) {
    if (col < 0 || col >= l->length) return;
    for (int i = col; i < l->length; i++) {
        l->chars[i] = l->chars[i + 1];
    }
    l->length--;
    l->chars[l->length] = L'\0';
}

// Reset document to empty state
void doc_reset() {
    for (int i = 0; i < doc_line_count; i++) {
        line_free(&doc_lines[i]);
    }
    if (doc_lines) free(doc_lines);
    doc_lines = NULL;
    doc_line_count = 0;
    doc_line_capacity = 0;
    
    doc_insert_line(0);
    cursor_line = 0;
    cursor_col = 0;
    scroll_y = 0;
    scroll_x = 0;
    current_filepath[0] = '\0';
    is_dirty = 0;
}

// Load a text file
int doc_load(const char* filepath) {
    FILE* f = fopen(filepath, "r");
    if (!f) return 0;
    
    // Clear current doc
    for (int i = 0; i < doc_line_count; i++) {
        line_free(&doc_lines[i]);
    }
    doc_line_count = 0;
    
    char buffer[4096];
    while (fgets(buffer, sizeof(buffer), f)) {
        // Remove trailing newlines
        int len = (int)strlen(buffer);
        while (len > 0 && (buffer[len - 1] == '\n' || buffer[len - 1] == '\r')) {
            buffer[len - 1] = '\0';
            len--;
        }
        
        doc_insert_line(doc_line_count);
        Line* current = &doc_lines[doc_line_count - 1];
        
        // Convert UTF-8 buffer to wide string (never more wide chars than
        // bytes; nui_wsi_utf8_to_wide returns the count with the terminator)
        int wcap = len + 1;
        if (current->capacity < wcap) {
            current->capacity = wcap + 16;
            current->chars = (wchar_t*)realloc(current->chars, current->capacity * sizeof(wchar_t));
        }
        int wlen = nui_wsi_utf8_to_wide(buffer, current->chars, current->capacity);
        current->length = wlen > 0 ? wlen - 1 : 0; // excluding null terminator
        current->chars[current->length] = L'\0';
    }
    
    fclose(f);
    
    if (doc_line_count == 0) {
        doc_insert_line(0);
    }
    
    strncpy(current_filepath, filepath, sizeof(current_filepath) - 1);
    cursor_line = 0;
    cursor_col = 0;
    scroll_y = 0;
    scroll_x = 0;
    is_dirty = 0;
    return 1;
}

// Save document to file
int doc_save(const char* filepath) {
    FILE* f = fopen(filepath, "w");
    if (!f) return 0;
    
    for (int i = 0; i < doc_line_count; i++) {
        Line* l = &doc_lines[i];
        
        // Convert wchar_t to UTF-8 (at most 4 bytes per wchar_t)
        int cap = l->length * 4 + 1;
        char* utf8_str = (char*)malloc(cap);
        if (utf8_str) {
            if (nui_wsi_wide_to_utf8(l->chars, utf8_str, cap) > 0) fputs(utf8_str, f);
            free(utf8_str);
        }
        
        if (i < doc_line_count - 1) {
            fputs("\n", f);
        }
    }
    
    fclose(f);
    strncpy(current_filepath, filepath, sizeof(current_filepath) - 1);
    is_dirty = 0;
    return 1;
}

// Render the application interface
void draw_editor(NuiWindow* win) {
    int w, h;
    nui_wsi_get_window_size(win, &w, &h);
    
    // 1. Clear background of text area (Dark Gray)
    nui_gfx_clear(win, 0x1E1E1E);
    
    // 2. Draw text lines
    int visible_lines = (h - 30 - 22) / 24; // Line height is roughly 24 pixels
    for (int i = 0; i < visible_lines; i++) {
        int doc_idx = scroll_y + i;
        if (doc_idx >= doc_line_count) break;
        
        Line* l = &doc_lines[doc_idx];
        int draw_y = 30 + i * 24 + 2;
        
        // Draw the text
        if (l->length > scroll_x) {
            nui_gfx_draw_text(win, editor_font, 10, draw_y, l->chars + scroll_x, 0xD4D4D4);
        }
        
        // Draw cursor if it's on this line
        if (doc_idx == cursor_line) {
            int cursor_char_offset = cursor_col - scroll_x;
            if (cursor_char_offset >= 0) {
                // Measure substring to position cursor exactly
                int offset_x = 0;
                if (cursor_char_offset > 0 && cursor_char_offset <= l->length) {
                    wchar_t* sub = (wchar_t*)malloc((cursor_char_offset + 1) * sizeof(wchar_t));
                    wcsncpy(sub, l->chars + scroll_x, cursor_char_offset);
                    sub[cursor_char_offset] = L'\0';
                    nui_gfx_measure_text(editor_font, sub, &offset_x, NULL);
                    free(sub);
                }
                
                // Draw cursor as a thin vertical line (Soft Blue)
                nui_gfx_fill_rect(win, 10 + offset_x, draw_y, 2, 20, 0x569CD6);
            }
        }
    }
    
    // 3. Draw Menu Bar (overwrites text spilling upwards)
    nui_gfx_fill_rect(win, 0, 0, w, 30, 0x252526);
    nui_gfx_draw_line(win, 0, 29, w, 29, 0x3E3E3F);
    
    // Menu item "Archivo"
    int file_menu_hovered = (mouse_x >= 0 && mouse_x < 80 && mouse_y >= 0 && mouse_y < 30);
    if (file_menu_hovered || file_menu_open) {
        nui_gfx_fill_rect(win, 0, 0, 80, 29, 0x3C3C3C);
    }
    int m_tw = 0, m_th = 0;
    nui_gfx_measure_text(editor_font, L"Archivo", &m_tw, &m_th);
    nui_gfx_draw_text(win, editor_font, (80 - m_tw) / 2, (29 - m_th) / 2, L"Archivo", 0xFFFFFF);
    
    // 4. Draw Status Bar (overwrites text spilling downwards)
    nui_gfx_fill_rect(win, 0, h - 22, w, 22, 0x007ACC);
    
    // Status text
    wchar_t status_text[256];
    const char* filename = strrchr(current_filepath, '\\');
    if (!filename) filename = strrchr(current_filepath, '/');
    if (!filename) filename = current_filepath[0] ? current_filepath : "Sin título";
    else filename++; // skip slash
    
    wchar_t wfilename[128];
    nui_wsi_utf8_to_wide(filename, wfilename, 128);
    
    swprintf(status_text, 256, L"%ls%ls  |  Lín: %d, Col: %d", wfilename, is_dirty ? L" *" : L"", cursor_line + 1, cursor_col);
    int s_tw = 0, s_th = 0;
    nui_gfx_measure_text(editor_font, status_text, &s_tw, &s_th);
    nui_gfx_draw_text(win, editor_font, 10, (h - 22) + (22 - s_th) / 2, status_text, 0xFFFFFF);
    
    // 5. Draw Dropdown Menu if open
    if (file_menu_open) {
        // Dropdown box background (Dark slate)
        nui_gfx_fill_rect(win, 0, 30, 150, 120, 0x252526);
        nui_gfx_draw_rect(win, 0, 30, 150, 120, 0x3E3E3F);
        
        const wchar_t* items[] = { L"Nuevo", L"Abrir...", L"Guardar", L"Salir" };
        for (int i = 0; i < 4; i++) {
            int item_y = 30 + i * 30;
            int is_hovered = (mouse_x >= 0 && mouse_x < 150 && mouse_y >= item_y && mouse_y < item_y + 30);
            if (is_hovered) {
                nui_gfx_fill_rect(win, 1, item_y, 148, 29, 0x007ACC); // Highlight blue
                hovered_menu_idx = i;
            }
            int i_tw = 0, i_th = 0;
            nui_gfx_measure_text(editor_font, items[i], &i_tw, &i_th);
            nui_gfx_draw_text(win, editor_font, 15, item_y + (30 - i_th) / 2, items[i], 0xFFFFFF);
        }
    }
}

static int window_height(NuiWindow* win) {
    int w, h;
    nui_wsi_get_window_size(win, &w, &h);
    return h;
}

// Text lines that fit between the menu bar (30) and the status bar (22).
static int visible_line_count(NuiWindow* win) {
    int n = (window_height(win) - 30 - 22) / 24;
    return n > 1 ? n : 1;
}

// Ask to save if document is modified
// Returns: 0 = cancel operation, 1 = proceed without saving, 2 = saved and proceed
int ask_save_if_dirty(NuiWindow* win) {
    if (!is_dirty) return 1;
    
    const wchar_t* buttons[] = { L"Guardar", L"No guardar", L"Cancelar" };
    int choice = nui_wsi_show_message_box(win, "Notepad", L"¿Desea guardar los cambios?", buttons, 3);
    
    if (choice == 2) {
        return 0; // Cancel
    }
    if (choice == 1) {
        return 1; // No guardar (proceed)
    }
    
    // Guardar
    if (current_filepath[0] == '\0') {
        char* path = nui_wsi_show_save_file_dialog(win, "Guardar archivo", "Archivos de texto (*.txt)|*.txt|Todos los archivos (*.*)|*.*");
        if (path) {
            doc_save(path);
            nui_wsi_free(path);
            return 2;
        } else {
            return 0; // User cancelled save dialog -> cancel operation
        }
    } else {
        doc_save(current_filepath);
        return 2;
    }
}

int main(int argc, char** argv) {
    NuiWindow* win = nui_wsi_create_window("Notepad clone (libnativegui)", 800, 600);
    if (!win) {
        return 1;
    }
    
    editor_font = port_load_font(NULL, 16.0f, PORT_FONT_MONO);
    if (!editor_font) {
        nui_wsi_destroy_window(win);
        return 1;
    }
    
    doc_reset();
    nui_wsi_show_window(win, 1);
    
    // Initial draw
    draw_editor(win);
    nui_wsi_present(win);
    
    NuiEvent event;
    int running = 1;
    
    while (running && nui_evt_wait(&event)) {
        int needs_redraw = 0;
        
        switch (event.type) {
            case NUI_EVT_TYPE_QUIT: {
                if (ask_save_if_dirty(win)) {
                    running = 0;
                }
                break;
            }
            
            case NUI_EVT_TYPE_WINDOW_EXPOSE:
            case NUI_EVT_TYPE_WINDOW_RESIZE: {
                needs_redraw = 1;
                break;
            }
            
            case NUI_EVT_TYPE_MOUSE_MOTION: {
                mouse_x = event.mouse_motion.x;
                mouse_y = event.mouse_motion.y;
                
                // If dropdown is open, update hover highlight
                if (file_menu_open) {
                    hovered_menu_idx = -1;
                    if (mouse_x >= 0 && mouse_x < 150 && mouse_y >= 30 && mouse_y < 150) {
                        hovered_menu_idx = (mouse_y - 30) / 30;
                    }
                    needs_redraw = 1;
                }
                
                // Hover highlight on menu bar itself
                if (mouse_y < 30) {
                    needs_redraw = 1;
                }
                break;
            }
            
            case NUI_EVT_TYPE_MOUSE_BUTTON_DOWN: {
                if (event.mouse_button.button == 1) { // Left click
                    int x = event.mouse_button.x;
                    int y = event.mouse_button.y;
                    
                    if (file_menu_open) {
                        // Check if click was inside dropdown
                        if (x >= 0 && x < 150 && y >= 30 && y < 150) {
                            int item = (y - 30) / 30;
                            if (item == 0) { // Nuevo
                                if (ask_save_if_dirty(win)) {
                                    doc_reset();
                                }
                            } else if (item == 1) { // Abrir
                                if (ask_save_if_dirty(win)) {
                                    char* path = nui_wsi_show_open_file_dialog(win, "Abrir archivo", "Archivos de texto (*.txt)|*.txt|Todos los archivos (*.*)|*.*");
                                    if (path) {
                                        doc_load(path);
                                        nui_wsi_free(path);
                                    }
                                }
                            } else if (item == 2) { // Guardar
                                if (current_filepath[0] == '\0') {
                                    char* path = nui_wsi_show_save_file_dialog(win, "Guardar archivo", "Archivos de texto (*.txt)|*.txt|Todos los archivos (*.*)|*.*");
                                    if (path) {
                                        doc_save(path);
                                        nui_wsi_free(path);
                                    }
                                } else {
                                    doc_save(current_filepath);
                                }
                            } else if (item == 3) { // Salir
                                if (ask_save_if_dirty(win)) {
                                    running = 0;
                                }
                            }
                        }
                        file_menu_open = 0;
                        needs_redraw = 1;
                    } else {
                        // Check if clicked "Archivo" menu
                        if (x >= 0 && x < 80 && y >= 0 && y < 30) {
                            file_menu_open = 1;
                            hovered_menu_idx = -1;
                            needs_redraw = 1;
                        } else {
                            // Clicked in text area -> set cursor position
                            if (y >= 30 && y < window_height(win) - 22) {
                                int click_line = scroll_y + (y - 30) / 24;
                                if (click_line < doc_line_count) {
                                    cursor_line = click_line;
                                    Line* l = &doc_lines[cursor_line];
                                    
                                    // Estimate column by measuring text advances
                                    int click_x = x - 10 + scroll_x; // roughly
                                    int best_col = 0;
                                    int min_dist = 99999;
                                    for (int col = 0; col <= l->length; col++) {
                                        int width_to_col = 0;
                                        if (col > 0) {
                                            wchar_t* sub = (wchar_t*)malloc((col + 1) * sizeof(wchar_t));
                                            wcsncpy(sub, l->chars, col);
                                            sub[col] = L'\0';
                                            nui_gfx_measure_text(editor_font, sub, &width_to_col, NULL);
                                            free(sub);
                                        }
                                        int dist = abs(width_to_col - click_x);
                                        if (dist < min_dist) {
                                            min_dist = dist;
                                            best_col = col;
                                        }
                                    }
                                    cursor_col = best_col;
                                    needs_redraw = 1;
                                }
                            }
                        }
                    }
                }
                break;
            }
            
            case NUI_EVT_TYPE_TEXT_INPUT: {
                if (file_menu_open) break;
                
                wchar_t ch = event.text.character;
                // Avoid capturing control characters here (like tab/enter/backspace/escape) which are handled by KEY_DOWN
                if (ch >= 32 && ch != 127) {
                    line_insert_char(&doc_lines[cursor_line], cursor_col, ch);
                    cursor_col++;
                    is_dirty = 1;
                    needs_redraw = 1;
                    
                    // Horizontal scroll tracking
                    int w, h;
                    nui_wsi_get_window_size(win, &w, &h);
                    int text_w = 0;
                    nui_gfx_measure_text(editor_font, doc_lines[cursor_line].chars, &text_w, NULL);
                    // If cursor goes off screen, scroll
                    int cursor_pos_x = 0;
                    if (cursor_col > 0) {
                        wchar_t* sub = (wchar_t*)malloc((cursor_col + 1) * sizeof(wchar_t));
                        wcsncpy(sub, doc_lines[cursor_line].chars, cursor_col);
                        sub[cursor_col] = L'\0';
                        nui_gfx_measure_text(editor_font, sub, &cursor_pos_x, NULL);
                        free(sub);
                    }
                    if (cursor_pos_x - (scroll_x * 8) > w - 40) { // simple estimation
                        scroll_x += 5;
                    }
                }
                break;
            }
            
            case NUI_EVT_TYPE_KEY_DOWN: {
                if (file_menu_open) {
                    if (event.key.keycode == NUI_EVT_KEY_ESCAPE) {
                        file_menu_open = 0;
                        needs_redraw = 1;
                    }
                    break;
                }
                
                int key = event.key.keycode;
                int mods = event.key.mod;
                
                if (mods & NUI_EVT_MOD_CTRL) {
                    // Control shortcuts
                    if (key == 'N' || key == 'n') {
                        if (ask_save_if_dirty(win)) doc_reset();
                        needs_redraw = 1;
                    } else if (key == 'O' || key == 'o') {
                        if (ask_save_if_dirty(win)) {
                            char* path = nui_wsi_show_open_file_dialog(win, "Abrir archivo", "Archivos de texto (*.txt)|*.txt|Todos los archivos (*.*)|*.*");
                            if (path) {
                                doc_load(path);
                                nui_wsi_free(path);
                            }
                        }
                        needs_redraw = 1;
                    } else if (key == 'S' || key == 's') {
                        if (current_filepath[0] == '\0') {
                            char* path = nui_wsi_show_save_file_dialog(win, "Guardar archivo", "Archivos de texto (*.txt)|*.txt|Todos los archivos (*.*)|*.*");
                            if (path) {
                                doc_save(path);
                                nui_wsi_free(path);
                            }
                        } else {
                            doc_save(current_filepath);
                        }
                        needs_redraw = 1;
                    }
                    break;
                }
                
                if (key == NUI_EVT_KEY_LEFT) {
                    if (cursor_col > 0) {
                        cursor_col--;
                    } else if (cursor_line > 0) {
                        cursor_line--;
                        cursor_col = doc_lines[cursor_line].length;
                    }
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_RIGHT) {
                    if (cursor_col < doc_lines[cursor_line].length) {
                        cursor_col++;
                    } else if (cursor_line < doc_line_count - 1) {
                        cursor_line++;
                        cursor_col = 0;
                    }
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_UP) {
                    if (cursor_line > 0) {
                        cursor_line--;
                        if (cursor_col > doc_lines[cursor_line].length) {
                            cursor_col = doc_lines[cursor_line].length;
                        }
                    }
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_DOWN) {
                    if (cursor_line < doc_line_count - 1) {
                        cursor_line++;
                        if (cursor_col > doc_lines[cursor_line].length) {
                            cursor_col = doc_lines[cursor_line].length;
                        }
                    }
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_HOME) {
                    cursor_col = 0;
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_END) {
                    cursor_col = doc_lines[cursor_line].length;
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_ENTER) {
                    // Split line
                    doc_insert_line(cursor_line + 1); // may move doc_lines (realloc)
                    Line* cur = &doc_lines[cursor_line];
                    Line* next = &doc_lines[cursor_line + 1];
                    
                    int split_len = cur->length - cursor_col;
                    if (split_len > 0) {
                        if (next->capacity < split_len + 1) {
                            next->capacity = split_len + 16;
                            next->chars = (wchar_t*)realloc(next->chars, next->capacity * sizeof(wchar_t));
                        }
                        wcsncpy(next->chars, cur->chars + cursor_col, split_len);
                        next->length = split_len;
                        next->chars[split_len] = L'\0';
                        
                        cur->length = cursor_col;
                        cur->chars[cursor_col] = L'\0';
                    }
                    
                    cursor_line++;
                    cursor_col = 0;
                    is_dirty = 1;
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_BACKSPACE) {
                    Line* cur = &doc_lines[cursor_line];
                    if (cursor_col > 0) {
                        line_delete_char(cur, cursor_col - 1);
                        cursor_col--;
                        is_dirty = 1;
                        needs_redraw = 1;
                    } else if (cursor_line > 0) {
                        // Merge current line into previous
                        Line* prev = &doc_lines[cursor_line - 1];
                        int old_prev_len = prev->length;
                        
                        // Resize prev if needed
                        int needed_cap = prev->length + cur->length + 1;
                        if (prev->capacity < needed_cap) {
                            prev->capacity = needed_cap + 16;
                            prev->chars = (wchar_t*)realloc(prev->chars, prev->capacity * sizeof(wchar_t));
                        }
                        
                        wcsncpy(prev->chars + prev->length, cur->chars, cur->length);
                        prev->length += cur->length;
                        prev->chars[prev->length] = L'\0';
                        
                        cursor_line--;
                        cursor_col = old_prev_len;
                        
                        doc_remove_line(cursor_line + 1);
                        is_dirty = 1;
                        needs_redraw = 1;
                    }
                } else if (key == NUI_EVT_KEY_DELETE) {
                    Line* cur = &doc_lines[cursor_line];
                    if (cursor_col < cur->length) {
                        line_delete_char(cur, cursor_col);
                        is_dirty = 1;
                        needs_redraw = 1;
                    } else if (cursor_line < doc_line_count - 1) {
                        // Merge next line into current
                        Line* next = &doc_lines[cursor_line + 1];
                        int needed_cap = cur->length + next->length + 1;
                        if (cur->capacity < needed_cap) {
                            cur->capacity = needed_cap + 16;
                            cur->chars = (wchar_t*)realloc(cur->chars, cur->capacity * sizeof(wchar_t));
                        }
                        wcsncpy(cur->chars + cur->length, next->chars, next->length);
                        cur->length += next->length;
                        cur->chars[cur->length] = L'\0';
                        
                        doc_remove_line(cursor_line + 1);
                        is_dirty = 1;
                        needs_redraw = 1;
                    }
                } else if (key == NUI_EVT_KEY_PAGEUP) {
                    int visible_lines = visible_line_count(win);
                    cursor_line -= visible_lines;
                    if (cursor_line < 0) cursor_line = 0;
                    cursor_col = doc_lines[cursor_line].length < cursor_col ? doc_lines[cursor_line].length : cursor_col;
                    needs_redraw = 1;
                } else if (key == NUI_EVT_KEY_PAGEDOWN) {
                    int visible_lines = visible_line_count(win);
                    cursor_line += visible_lines;
                    if (cursor_line >= doc_line_count) cursor_line = doc_line_count - 1;
                    cursor_col = doc_lines[cursor_line].length < cursor_col ? doc_lines[cursor_line].length : cursor_col;
                    needs_redraw = 1;
                }
                
                // Keep scroll in sync with cursor
                int visible_lines = visible_line_count(win);
                if (cursor_line < scroll_y) {
                    scroll_y = cursor_line;
                } else if (cursor_line >= scroll_y + visible_lines) {
                    scroll_y = cursor_line - visible_lines + 1;
                }
                
                if (cursor_col < scroll_x) {
                    scroll_x = cursor_col;
                } else if (cursor_col > scroll_x + 80) { // arbitrary char limit scroll
                    scroll_x = cursor_col - 80;
                }
                break;
            }
        }
        
        if (needs_redraw) {
            draw_editor(win);
            nui_wsi_present(win);
        }
    }
    
    nui_gfx_free_font(editor_font);
    nui_wsi_destroy_window(win);
    
    // Free global doc memory
    for (int i = 0; i < doc_line_count; i++) {
        line_free(&doc_lines[i]);
    }
    if (doc_lines) free(doc_lines);
    
    return 0;
}
