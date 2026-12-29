#include <pebble.h>

#define MAX_NOTES 10
#define NOTE_TEXT_LEN 128

#define STORAGE_KEY_NUM_NOTES 100
#define STORAGE_KEY_NOTES_BASE 101
#define STORAGE_KEY_QUICK_PIN 120

// Payload note: "timestamp\x1ftesto\x1e..." (10 cifre + separatori + testo)
#define NOTES_PAYLOAD_LEN (MAX_NOTES * (NOTE_TEXT_LEN + 14))
#define APP_MSG_BUFFER_LEN (NOTES_PAYLOAD_LEN + 128)

#define NOTE_SEP '\x1e'
#define FIELD_SEP '\x1f'

#define COLOR_ACCENT GColorCobaltBlue
#define COLOR_ACCENT_TEXT GColorWhite
#define COLOR_MUTED PBL_IF_COLOR_ELSE(GColorLightGray, GColorWhite)

#if defined(PBL_TOUCH)
#define HINT_DEFAULT "Tap / SELECT: options"
#else
#define HINT_DEFAULT "SELECT: options"
#endif


// ============================================================
// TEXT SIZE (Settings > Display > Text Size)
// ============================================================
//
// Dimensioni dei font Gothic per ogni PreferredContentSize.
// Medium corrisponde al layout originale dell'app.
//

typedef struct {
    int list_text;     // anteprima nota nella lista
    int list_date;     // data sotto l'anteprima
    int new_note;      // "New Note" (bold)
    int list_row_h;
    int detail_text;   // testo nota (bold, si riduce se non entra)
    int info;          // data / istruzioni nel dettaglio
    int menu_text;     // voci dei menu (bold)
    int menu_sub;      // sottotitoli dei menu
    int menu_header;   // titolo dei menu (bold)
    int menu_row_h;
    int header_h;
} TextStyle;

static const TextStyle STYLES[NumPreferredContentSizes] = {
    //  list  date  new  row  detail info  menu  sub  head  mrow  hrow
    {   18,   14,   24,  38,  18,    14,   18,   14,  14,   40,   18 },  // Small
    {   24,   18,   28,  44,  24,    18,   24,   18,  18,   48,   24 },  // Medium
    {   28,   18,   28,  54,  28,    18,   28,   18,  18,   56,   26 },  // Large
    {   28,   24,   28,  62,  28,    24,   28,   24,  24,   64,   30 },  // Extra large
};

static const TextStyle *s_style = &STYLES[PreferredContentSizeMedium];


static GFont gothic(int size, bool bold) {
    switch (size) {
        case 14: return fonts_get_system_font(bold ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_14);
        case 18: return fonts_get_system_font(bold ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_18);
        case 24: return fonts_get_system_font(bold ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_24);
        default: return fonts_get_system_font(bold ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_28);
    }
}


// Y della prima riga di un blocco "titolo + sottotitolo" centrato
// in una cella alta row_h (compensa lo spazio sopra i glifi Gothic).
static int two_line_top(int row_h, int title, int sub) {
    return (row_h - (title + sub)) / 2 - title / 8;
}


// Y di una singola riga centrata in una cella alta row_h.
static int one_line_top(int row_h, int size) {
    return (row_h - size) / 2 - size * 2 / 9;
}


// ============================================================
// COMANDI APPMESSAGE (devono coincidere con src/pkjs/index.js)
// ============================================================

enum {
    CMD_REQUEST_NOTES = 1,  // phone -> watch: mandami le note
    CMD_NOTES         = 2,  // watch -> phone: elenco note
    CMD_SET_NOTES     = 3,  // phone -> watch: sostituisci le note
    CMD_PIN           = 4,  // watch -> phone: crea pin timeline
    CMD_PIN_RESULT    = 5,  // phone -> watch: esito pin
    CMD_UNPIN         = 6   // watch -> phone: rimuovi pin
};


// ============================================================
// DATI
// ============================================================

typedef struct {
    char text[NOTE_TEXT_LEN];
    time_t timestamp;
} Note;

static Note s_notes[MAX_NOTES];
static int s_num_notes = 0;

static char s_payload[NOTES_PAYLOAD_LEN];


// ============================================================
// FINESTRE / UI
// ============================================================

static Window *s_main_window;
static MenuLayer *s_menu_layer;

static Window *s_detail_window;
static TextLayer *s_text_layer;
static TextLayer *s_time_layer;
static TextLayer *s_instruction_layer;
static AppTimer *s_hint_timer;


// ============================================================
// DETTATURA
// ============================================================

static DictationSession *s_dictation_session;
static char s_dictation_buffer[NOTE_TEXT_LEN];


// ============================================================
// STATO
// ============================================================

static int s_current_index = -1;

// Flusso timeline
static int s_pin_day = 0;
static int s_pin_hour = 9;
static int s_pin_minute = 0;

// Coda uscita AppMessage
typedef enum { OUT_NONE, OUT_SYNC, OUT_PIN, OUT_UNPIN } OutKind;

static OutKind s_inflight = OUT_NONE;
static bool s_sync_pending = false;

static bool s_pin_pending = false;
static struct {
    char text[NOTE_TEXT_LEN];
    time_t note_time;
    int day, hour, minute;
    bool all_day;
} s_pin_req;

// Quick Launch: dopo la dettatura chiede quando mettere la nota in timeline
// (impostazione scelta dal telefono).
static bool s_quick_pin = false;

typedef enum {
    QUICK_OFF,       // flusso normale
    QUICK_CHOOSING,  // menu giorno / orario aperti
    QUICK_SENDING    // pin inviato, in attesa dell'esito
} QuickState;

static QuickState s_quick_state = QUICK_OFF;
static bool s_quick_launch = false;  // dettatura avviata da Quick Launch

static time_t s_unpin_queue[MAX_NOTES];
static int s_unpin_count = 0;


// ============================================================
// FORWARD DECLARATIONS
// ============================================================

static void outbox_pump(void);
static void open_action_menu(void);

static void dictation_callback(
    DictationSession *session,
    DictationSessionStatus status,
    char *transcription,
    void *context
);


// ============================================================
// PERSISTENZA
// ============================================================

static void save_notes(void) {
    persist_write_int(STORAGE_KEY_NUM_NOTES, s_num_notes);

    for (int i = 0; i < MAX_NOTES; i++) {
        if (i < s_num_notes) {
            persist_write_data(STORAGE_KEY_NOTES_BASE + i, &s_notes[i], sizeof(Note));
        } else {
            Note empty_note = { .text = "", .timestamp = 0 };
            persist_write_data(STORAGE_KEY_NOTES_BASE + i, &empty_note, sizeof(Note));
        }
    }
}


static void load_settings(void) {
    s_quick_pin = persist_read_bool(STORAGE_KEY_QUICK_PIN);
}


static void apply_settings(DictionaryIterator *iter) {
    Tuple *t = dict_find(iter, MESSAGE_KEY_QuickPin);
    if (!t) {
        return;
    }
    bool value = t->value->int32 == 1;
    if (value != s_quick_pin) {
        s_quick_pin = value;
        persist_write_bool(STORAGE_KEY_QUICK_PIN, value);
    }
}


static void load_notes(void) {
    if (!persist_exists(STORAGE_KEY_NUM_NOTES)) {
        s_num_notes = 0;
        return;
    }

    s_num_notes = persist_read_int(STORAGE_KEY_NUM_NOTES);

    if (s_num_notes < 0) s_num_notes = 0;
    if (s_num_notes > MAX_NOTES) s_num_notes = MAX_NOTES;

    for (int i = 0; i < s_num_notes; i++) {
        persist_read_data(STORAGE_KEY_NOTES_BASE + i, &s_notes[i], sizeof(Note));
    }
}


// ============================================================
// SYNC CON IL TELEFONO
// ============================================================

static void request_sync(void) {
    s_sync_pending = true;
    outbox_pump();
}


static void request_unpin(time_t note_time) {
    if (note_time == 0 || s_unpin_count >= MAX_NOTES) {
        return;
    }
    s_unpin_queue[s_unpin_count++] = note_time;
    outbox_pump();
}


// Serializza le note in s_payload.
static void build_notes_payload(void) {
    int pos = 0;
    s_payload[0] = '\0';

    for (int i = 0; i < s_num_notes; i++) {
        int written = snprintf(
            s_payload + pos,
            sizeof(s_payload) - pos,
            "%s%ld%c%s",
            i > 0 ? "\x1e" : "",
            (long)s_notes[i].timestamp,
            FIELD_SEP,
            s_notes[i].text
        );

        if (written < 0 || pos + written >= (int)sizeof(s_payload)) {
            break;
        }
        pos += written;
    }
}


// Sostituisce le note con quelle ricevute dal telefono.
static void apply_notes_payload(const char *payload) {
    int count = 0;
    const char *p = payload;

    while (*p && count < MAX_NOTES) {

        // timestamp
        time_t ts = 0;
        while (*p >= '0' && *p <= '9') {
            ts = ts * 10 + (*p - '0');
            p++;
        }
        if (*p == FIELD_SEP) {
            p++;
        }

        // testo
        int len = 0;
        while (*p && *p != NOTE_SEP) {
            if (len < NOTE_TEXT_LEN - 1) {
                s_notes[count].text[len++] = *p;
            }
            p++;
        }
        s_notes[count].text[len] = '\0';
        s_notes[count].timestamp = ts;

        if (len > 0) {
            count++;
        }

        if (*p == NOTE_SEP) {
            p++;
        }
    }

    for (int i = count; i < MAX_NOTES; i++) {
        memset(&s_notes[i], 0, sizeof(Note));
    }

    s_num_notes = count;
    save_notes();

    // Le note sono cambiate: torna alla lista.
    s_quick_state = QUICK_OFF;
    while (window_stack_get_top_window() != s_main_window &&
           window_stack_contains_window(s_main_window)) {
        window_stack_pop(false);
    }
    s_current_index = -1;

    if (s_menu_layer) {
        menu_layer_reload_data(s_menu_layer);
    }
}


// ============================================================
// STATUS NEL DETTAGLIO
// ============================================================

static void hint_reset_cb(void *data) {
    s_hint_timer = NULL;
    if (s_instruction_layer) {
        text_layer_set_text(s_instruction_layer, HINT_DEFAULT);
    }
}


static void show_status(const char *text, bool temporary) {
    if (s_hint_timer) {
        app_timer_cancel(s_hint_timer);
        s_hint_timer = NULL;
    }
    if (s_instruction_layer) {
        text_layer_set_text(s_instruction_layer, text);
    }
    if (temporary) {
        s_hint_timer = app_timer_register(3000, hint_reset_cb, NULL);
    }
}


static void quick_close_cb(void *data) {
    window_stack_pop_all(true);
}


static void pin_finished(bool ok) {
    bool quick = s_quick_state == QUICK_SENDING;
    s_quick_state = QUICK_OFF;

    if (ok) {
        vibes_short_pulse();
        show_status("Added to timeline", true);
        if (quick) {
            // Lascia leggere l'esito, poi chiude l'app.
            app_timer_register(1200, quick_close_cb, NULL);
        }
    } else {
        // Anche da Quick Launch l'app resta aperta sulla nota, per riprovare.
        vibes_double_pulse();
        show_status("Timeline failed", true);
    }
}


// ============================================================
// APPMESSAGE
// ============================================================

static void outbox_pump(void) {
    if (s_inflight != OUT_NONE) {
        return;
    }

    OutKind kind;
    if (s_pin_pending) {
        kind = OUT_PIN;
    } else if (s_unpin_count > 0) {
        kind = OUT_UNPIN;
    } else if (s_sync_pending) {
        kind = OUT_SYNC;
    } else {
        return;
    }

    DictionaryIterator *iter;
    AppMessageResult res = app_message_outbox_begin(&iter);

    if (res == APP_MSG_BUSY) {
        // Riproveremo al prossimo sent/failed.
        return;
    }

    if (res == APP_MSG_OK) {
        switch (kind) {
            case OUT_PIN:
                dict_write_int32(iter, MESSAGE_KEY_Cmd, CMD_PIN);
                dict_write_cstring(iter, MESSAGE_KEY_Text, s_pin_req.text);
                dict_write_int32(iter, MESSAGE_KEY_NoteTime, (int32_t)s_pin_req.note_time);
                dict_write_int32(iter, MESSAGE_KEY_DayOffset, s_pin_req.day);
                dict_write_int32(iter, MESSAGE_KEY_Hour, s_pin_req.hour);
                dict_write_int32(iter, MESSAGE_KEY_Minute, s_pin_req.minute);
                dict_write_int32(iter, MESSAGE_KEY_AllDay, s_pin_req.all_day ? 1 : 0);
                break;

            case OUT_UNPIN:
                dict_write_int32(iter, MESSAGE_KEY_Cmd, CMD_UNPIN);
                dict_write_int32(iter, MESSAGE_KEY_NoteTime, (int32_t)s_unpin_queue[0]);
                break;

            default:
                build_notes_payload();
                dict_write_int32(iter, MESSAGE_KEY_Cmd, CMD_NOTES);
                dict_write_cstring(iter, MESSAGE_KEY_Notes, s_payload);
                break;
        }

        res = app_message_outbox_send();
    }

    if (res == APP_MSG_OK) {
        s_inflight = kind;
        return;
    }

    // Telefono non raggiungibile: non insistere.
    APP_LOG(APP_LOG_LEVEL_WARNING, "Outbox error %d", (int)res);

    switch (kind) {
        case OUT_PIN:
            s_pin_pending = false;
            pin_finished(false);
            break;
        case OUT_UNPIN:
            s_unpin_count = 0;
            break;
        default:
            // Lo sync resta pendente: verra' inviato quando
            // il telefono ci richiede le note.
            break;
    }
}


static void outbox_sent_handler(DictionaryIterator *iter, void *context) {
    switch (s_inflight) {
        case OUT_PIN:
            // Aspettiamo CMD_PIN_RESULT dal telefono.
            s_pin_pending = false;
            break;
        case OUT_UNPIN:
            s_unpin_count--;
            memmove(s_unpin_queue, s_unpin_queue + 1, s_unpin_count * sizeof(time_t));
            break;
        case OUT_SYNC:
            s_sync_pending = false;
            break;
        default:
            break;
    }
    s_inflight = OUT_NONE;
    outbox_pump();
}


static void outbox_failed_handler(DictionaryIterator *iter, AppMessageResult reason, void *context) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "Outbox failed %d", (int)reason);

    OutKind failed = s_inflight;
    s_inflight = OUT_NONE;

    switch (failed) {
        case OUT_PIN:
            s_pin_pending = false;
            pin_finished(false);
            break;
        case OUT_UNPIN:
            s_unpin_count = 0;
            break;
        default:
            // Sync: riprova quando il telefono richiede le note.
            return;
    }
    outbox_pump();
}


static void inbox_received_handler(DictionaryIterator *iter, void *context) {
    Tuple *cmd_t = dict_find(iter, MESSAGE_KEY_Cmd);
    if (!cmd_t) {
        return;
    }

    apply_settings(iter);

    switch (cmd_t->value->int32) {

        case CMD_REQUEST_NOTES:
            request_sync();
            break;

        case CMD_SET_NOTES: {
            Tuple *notes_t = dict_find(iter, MESSAGE_KEY_Notes);
            apply_notes_payload(notes_t ? notes_t->value->cstring : "");
            vibes_short_pulse();
            break;
        }

        case CMD_PIN_RESULT: {
            Tuple *status_t = dict_find(iter, MESSAGE_KEY_Status);
            pin_finished(status_t && status_t->value->int32 == 1);
            break;
        }

        default:
            break;
    }
}


// ============================================================
// LOGICA NOTE
// ============================================================

// Restituisce l'indice della nota, o -1 se non e' stata salvata.
static int add_note(const char *text) {

    if (s_num_notes >= MAX_NOTES) {
        return -1;
    }

    if (text == NULL || strlen(text) == 0) {
        return -1;
    }

    // Evita duplicati consecutivi.
    if (s_num_notes > 0 &&
        strcmp(s_notes[s_num_notes - 1].text, text) == 0) {
        return s_num_notes - 1;
    }

    strncpy(s_notes[s_num_notes].text, text, NOTE_TEXT_LEN - 1);
    s_notes[s_num_notes].text[NOTE_TEXT_LEN - 1] = '\0';
    s_notes[s_num_notes].timestamp = time(NULL);

    s_num_notes++;

    save_notes();
    request_sync();

    if (s_menu_layer) {
        menu_layer_reload_data(s_menu_layer);
    }

    return s_num_notes - 1;
}


static void delete_note(int index) {

    if (index < 0 || index >= s_num_notes) {
        return;
    }

    time_t note_time = s_notes[index].timestamp;

    // Sposta tutte le note successive di una posizione verso l'alto.
    for (int i = index; i < s_num_notes - 1; i++) {
        s_notes[i] = s_notes[i + 1];
    }

    memset(&s_notes[s_num_notes - 1], 0, sizeof(Note));

    s_num_notes--;

    save_notes();
    request_unpin(note_time);
    request_sync();

    if (s_menu_layer) {
        menu_layer_reload_data(s_menu_layer);
    }
}


// ============================================================
// DETTAGLIO - AGGIORNAMENTO
// ============================================================

static void update_detail_window(void) {

    if (s_current_index < 0 || s_current_index >= s_num_notes) {
        return;
    }

    if (s_text_layer) {
        const char *text = s_notes[s_current_index].text;

        // Usa la dimensione scelta in Text Size; se la nota non entra
        // scende alla dimensione successiva (minimo Gothic 18, o 14 con
        // Text Size "Small"). Se non entra comunque: ellissi finale.
        static const int sizes[] = { 28, 24, 18, 14 };
        int min_size = s_style->detail_text < 18 ? 14 : 18;
        GRect frame = layer_get_frame(text_layer_get_layer(s_text_layer));
        GFont font = gothic(min_size, true);
        bool fits = false;

        for (unsigned i = 0; i < ARRAY_LENGTH(sizes); i++) {
            if (sizes[i] > s_style->detail_text || sizes[i] < min_size) {
                continue;
            }
            GFont candidate = gothic(sizes[i], true);
            GSize size = graphics_text_layout_get_content_size(
                text, candidate, GRect(0, 0, frame.size.w, 2000),
                GTextOverflowModeWordWrap, GTextAlignmentCenter);
            if (size.h <= frame.size.h) {
                font = candidate;
                fits = true;
                break;
            }
        }

        text_layer_set_font(s_text_layer, font);
        text_layer_set_overflow_mode(s_text_layer,
            fits ? GTextOverflowModeWordWrap : GTextOverflowModeTrailingEllipsis);
        text_layer_set_text(s_text_layer, text);
    }

    if (s_time_layer) {
        static char time_buffer[32];

        if (s_notes[s_current_index].timestamp != 0) {
            struct tm *time_info = localtime(&s_notes[s_current_index].timestamp);
            strftime(time_buffer, sizeof(time_buffer), "%d %b, %H:%M", time_info);
            text_layer_set_text(s_time_layer, time_buffer);
        } else {
            text_layer_set_text(s_time_layer, "");
        }
    }
}


#if defined(PBL_TOUCH)

// ============================================================
// NAVIGAZIONE TRA NOTE
// ============================================================

static void next_note(void) {
    if (s_current_index < s_num_notes - 1) {
        s_current_index++;
        update_detail_window();
    }
}


static void previous_note(void) {
    if (s_current_index > 0) {
        s_current_index--;
        update_detail_window();
    }
}

#endif


// ============================================================
// MENU DI SCELTA GENERICO (stile watchapp)
// ============================================================
//
// Header nero, riga selezionata blu cobalto con testo bianco,
// righe normali bianche con testo nero.
//

typedef void (*ChoiceCallback)(int index);

typedef struct {
    MenuLayer *menu;
    TextLayer *hint_layer;
    const char *title;
    const char *hint;      // striscia fissa in basso (NULL = nessuna)
    int count;
    const char **labels;
    const char **sublabels;
    ChoiceCallback callback;
} ChoiceMenu;


static uint16_t choice_get_num_rows(MenuLayer *menu, uint16_t section, void *data) {
    return ((ChoiceMenu *)data)->count;
}


static int16_t choice_get_cell_height(MenuLayer *menu, MenuIndex *idx, void *data) {
    int h = s_style->menu_row_h;
    return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(menu, idx) ? h + 8 : h - 4, h);
}


static int16_t choice_get_header_height(MenuLayer *menu, uint16_t section, void *data) {
    return PBL_IF_ROUND_ELSE(0, s_style->header_h);
}


static void choice_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *data) {
    ChoiceMenu *cm = data;
    GRect b = layer_get_bounds(cell);

    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, b, 0, GCornerNone);

    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(
        ctx,
        cm->title,
        gothic(s_style->menu_header, true),
        GRect(4, (b.size.h - s_style->menu_header) / 2 - s_style->menu_header / 4,
              b.size.w - 8, s_style->menu_header + 6),
        GTextOverflowModeTrailingEllipsis,
        GTextAlignmentCenter,
        NULL
    );
}


static void choice_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
    ChoiceMenu *cm = data;
    GRect b = layer_get_bounds(cell);
    bool hl = menu_cell_layer_is_highlighted(cell);

    graphics_context_set_fill_color(ctx, hl ? COLOR_ACCENT : GColorWhite);
    graphics_fill_rect(ctx, b, 0, GCornerNone);

    const char *sub = cm->sublabels ? cm->sublabels[idx->row] : NULL;
    bool has_sub = sub && sub[0];

    GTextAlignment align = PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft);
    int margin = 8;
    int title = s_style->menu_text;
    int subsz = s_style->menu_sub;
    int title_y = has_sub ? two_line_top(b.size.h, title, subsz) : one_line_top(b.size.h, title);

    graphics_context_set_text_color(ctx, hl ? COLOR_ACCENT_TEXT : GColorBlack);
    graphics_draw_text(
        ctx,
        cm->labels[idx->row],
        gothic(title, true),
        GRect(margin, title_y, b.size.w - margin * 2, title + 6),
        GTextOverflowModeTrailingEllipsis,
        align,
        NULL
    );

    if (has_sub) {
        graphics_context_set_text_color(ctx, hl ? COLOR_MUTED : GColorDarkGray);
        graphics_draw_text(
            ctx,
            sub,
            gothic(subsz, false),
            GRect(margin, title_y + title + 2, b.size.w - margin * 2, subsz + 4),
            GTextOverflowModeTrailingEllipsis,
            align,
            NULL
        );
    }
}


// La callback viene eseguita fuori dal click handler del MenuLayer,
// perche' puo' chiudere (e distruggere) la finestra del menu stesso.
static ChoiceCallback s_choice_cb;
static int s_choice_index;

static void choice_deferred(void *data) {
    if (s_choice_cb) {
        ChoiceCallback cb = s_choice_cb;
        s_choice_cb = NULL;
        cb(s_choice_index);
    }
}


static void choice_select(MenuLayer *menu, MenuIndex *idx, void *data) {
    if (s_choice_cb) {
        return;  // selezione gia' in corso
    }
    s_choice_cb = ((ChoiceMenu *)data)->callback;
    s_choice_index = idx->row;
    app_timer_register(0, choice_deferred, NULL);
}


static void choice_window_load(Window *window) {
    ChoiceMenu *cm = window_get_user_data(window);
    Layer *root = window_get_root_layer(window);

    GRect bounds = layer_get_bounds(root);

    if (cm->hint) {
        // Sui rotondi la striscia e' piu' alta: il testo resta dove
        // lo schermo e' abbastanza largo.
        int size = s_style->menu_header;
        if (bounds.size.w < 200 && size > 18) {
            size = 18;
        }
        int h = size + PBL_IF_ROUND_ELSE(22, 8);
        bounds.size.h -= h;

        cm->hint_layer = text_layer_create(GRect(0, bounds.size.h, bounds.size.w, h));
        text_layer_set_background_color(cm->hint_layer, GColorBlack);
        text_layer_set_text_color(cm->hint_layer, GColorWhite);
        text_layer_set_text_alignment(cm->hint_layer, GTextAlignmentCenter);
        text_layer_set_font(cm->hint_layer, gothic(size, false));
        text_layer_set_text(cm->hint_layer, cm->hint);
        layer_add_child(root, text_layer_get_layer(cm->hint_layer));
    }

    cm->menu = menu_layer_create(bounds);

    menu_layer_set_normal_colors(cm->menu, GColorWhite, GColorBlack);
    menu_layer_set_highlight_colors(cm->menu, COLOR_ACCENT, COLOR_ACCENT_TEXT);

    menu_layer_set_callbacks(cm->menu, cm, (MenuLayerCallbacks) {
        .get_num_rows = choice_get_num_rows,
        .get_cell_height = choice_get_cell_height,
        .get_header_height = choice_get_header_height,
        .draw_header = choice_draw_header,
        .draw_row = choice_draw_row,
        .select_click = choice_select
    });

    menu_layer_set_click_config_onto_window(cm->menu, window);
    layer_add_child(root, menu_layer_get_layer(cm->menu));
}


static void choice_window_unload(Window *window) {
    ChoiceMenu *cm = window_get_user_data(window);
    menu_layer_destroy(cm->menu);
    if (cm->hint_layer) {
        text_layer_destroy(cm->hint_layer);
    }
    free(cm);
    window_destroy(window);
}


static void choice_menu_push(
    const char *title,
    int count,
    const char **labels,
    const char **sublabels,
    const char *hint,
    ChoiceCallback callback
) {
    ChoiceMenu *cm = malloc(sizeof(ChoiceMenu));
    if (!cm) {
        return;
    }

    *cm = (ChoiceMenu) {
        .title = title,
        .hint = hint,
        .count = count,
        .labels = labels,
        .sublabels = sublabels,
        .callback = callback
    };

    Window *window = window_create();
    window_set_user_data(window, cm);
    window_set_window_handlers(window, (WindowHandlers) {
        .load = choice_window_load,
        .unload = choice_window_unload
    });
    window_stack_push(window, true);
}


// Torna alla finestra di dettaglio chiudendo i menu sopra.
static void pop_to_detail(void) {
    while (window_stack_get_top_window() != s_detail_window &&
           window_stack_contains_window(s_detail_window)) {
        window_stack_pop(false);
    }
}


// ============================================================
// TIMELINE - INVIO RICHIESTA
// ============================================================

static void send_pin_request(bool all_day) {
    if (s_quick_state == QUICK_CHOOSING) {
        s_quick_state = QUICK_SENDING;
    }
    pop_to_detail();

    if (s_current_index < 0 || s_current_index >= s_num_notes) {
        return;
    }

    Note *note = &s_notes[s_current_index];

    strncpy(s_pin_req.text, note->text, NOTE_TEXT_LEN - 1);
    s_pin_req.text[NOTE_TEXT_LEN - 1] = '\0';
    s_pin_req.note_time = note->timestamp;
    s_pin_req.day = s_pin_day;
    s_pin_req.hour = s_pin_hour;
    s_pin_req.minute = s_pin_minute;
    s_pin_req.all_day = all_day;
    s_pin_pending = true;

    show_status("Sending to timeline...", false);
    outbox_pump();
}


// ============================================================
// TIMELINE - SELETTORE ORARIO
// ============================================================

static Layer *s_picker_layer;
static bool s_picker_on_minutes = false;


static void picker_update_proc(Layer *layer, GContext *ctx) {
    GRect b = layer_get_bounds(layer);

    graphics_context_set_fill_color(ctx, COLOR_ACCENT);
    graphics_fill_rect(ctx, b, 0, GCornerNone);

    // Titolo
    graphics_context_set_text_color(ctx, COLOR_MUTED);
    graphics_draw_text(
        ctx,
        "Time",
        gothic(s_style->menu_header, true),
        GRect(0, PBL_IF_ROUND_ELSE(24, 10), b.size.w, s_style->menu_header + 6),
        GTextOverflowModeFill,
        GTextAlignmentCenter,
        NULL
    );

    // Campi HH : MM
    GFont font = fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD);
    int field_w = 62;
    int field_h = 50;
    int colon_w = 12;
    int total_w = field_w * 2 + colon_w;
    int x = (b.size.w - total_w) / 2;
    int y = (b.size.h - field_h) / 2;

    char hh[4], mm[4];
    snprintf(hh, sizeof(hh), "%02d", s_pin_hour);
    snprintf(mm, sizeof(mm), "%02d", s_pin_minute);

    GRect hour_rect = GRect(x, y, field_w, field_h);
    GRect min_rect = GRect(x + field_w + colon_w, y, field_w, field_h);
    GRect sel_rect = s_picker_on_minutes ? min_rect : hour_rect;

    graphics_context_set_fill_color(ctx, GColorWhite);
    graphics_fill_rect(ctx, sel_rect, 6, GCornersAll);

    graphics_context_set_text_color(ctx, s_picker_on_minutes ? GColorWhite : COLOR_ACCENT);
    graphics_draw_text(ctx, hh, font, GRect(hour_rect.origin.x, y - 2, field_w, field_h),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);

    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, ":", font, GRect(x + field_w, y - 4, colon_w, field_h),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);

    graphics_context_set_text_color(ctx, s_picker_on_minutes ? COLOR_ACCENT : GColorWhite);
    graphics_draw_text(ctx, mm, font, GRect(min_rect.origin.x, y - 2, field_w, field_h),
                       GTextOverflowModeFill, GTextAlignmentCenter, NULL);

    // Istruzioni (su schermi stretti al massimo Gothic 18)
    int hint = s_style->info;
    if (b.size.w < 180 && hint > 18) {
        hint = 18;
    }
    graphics_context_set_text_color(ctx, COLOR_MUTED);
    graphics_draw_text(
        ctx,
        s_picker_on_minutes ? "SELECT: add pin" : "SELECT: minutes",
        gothic(hint, false),
        GRect(0, b.size.h - PBL_IF_ROUND_ELSE(32, 16) - hint, b.size.w, hint + 6),
        GTextOverflowModeFill,
        GTextAlignmentCenter,
        NULL
    );
}


static void picker_change(int delta) {
    if (s_picker_on_minutes) {
        s_pin_minute = (s_pin_minute + delta * 5 + 60) % 60;
    } else {
        s_pin_hour = (s_pin_hour + delta + 24) % 24;
    }
    layer_mark_dirty(s_picker_layer);
}


static void picker_up_handler(ClickRecognizerRef r, void *ctx) { picker_change(1); }
static void picker_down_handler(ClickRecognizerRef r, void *ctx) { picker_change(-1); }


static void picker_confirm_deferred(void *data) {
    send_pin_request(false);
}


static void picker_select_handler(ClickRecognizerRef r, void *ctx) {
    if (!s_picker_on_minutes) {
        s_picker_on_minutes = true;
        layer_mark_dirty(s_picker_layer);
        return;
    }
    // Fuori dal click handler: la finestra del picker verra' distrutta.
    app_timer_register(0, picker_confirm_deferred, NULL);
}


static void picker_back_handler(ClickRecognizerRef r, void *ctx) {
    if (s_picker_on_minutes) {
        s_picker_on_minutes = false;
        layer_mark_dirty(s_picker_layer);
        return;
    }
    window_stack_pop(true);
}


static void picker_click_config(void *context) {
    window_single_repeating_click_subscribe(BUTTON_ID_UP, 150, picker_up_handler);
    window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 150, picker_down_handler);
    window_single_click_subscribe(BUTTON_ID_SELECT, picker_select_handler);
    window_single_click_subscribe(BUTTON_ID_BACK, picker_back_handler);
}


static void picker_window_load(Window *window) {
    Layer *root = window_get_root_layer(window);
    s_picker_layer = layer_create(layer_get_bounds(root));
    layer_set_update_proc(s_picker_layer, picker_update_proc);
    layer_add_child(root, s_picker_layer);
}


static void picker_window_unload(Window *window) {
    layer_destroy(s_picker_layer);
    s_picker_layer = NULL;
    window_destroy(window);
}


static void open_time_picker(void) {
    // Default: prossima ora piena.
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    s_pin_hour = (t->tm_hour + 1) % 24;
    s_pin_minute = 0;
    s_picker_on_minutes = false;

    Window *window = window_create();
    window_set_background_color(window, COLOR_ACCENT);
    window_set_click_config_provider(window, picker_click_config);
    window_set_window_handlers(window, (WindowHandlers) {
        .load = picker_window_load,
        .unload = picker_window_unload
    });
    window_stack_push(window, true);
}


// ============================================================
// TIMELINE - MENU GIORNO / ORARIO
// ============================================================

static const char *s_when_labels[] = { "All day", "Pick a time" };

static void when_menu_callback(int index) {
    if (index == 0) {
        send_pin_request(true);
    } else {
        open_time_picker();
    }
}


static const char *s_day_labels[] = { "Today", "Tomorrow", "In 2 days" };
static char s_day_sub_buf[3][24];
static const char *s_day_sublabels[] = { s_day_sub_buf[0], s_day_sub_buf[1], s_day_sub_buf[2] };

static void day_menu_callback(int index) {
    s_pin_day = index;
    choice_menu_push("Time", 2, s_when_labels, NULL, NULL, when_menu_callback);
}


static void open_day_menu(const char *hint) {
    time_t now = time(NULL);
    for (int i = 0; i < 3; i++) {
        time_t day = now + i * SECONDS_PER_DAY;
        strftime(s_day_sub_buf[i], sizeof(s_day_sub_buf[i]), "%a %d %b", localtime(&day));
    }
    choice_menu_push("Add to timeline", 3, s_day_labels, s_day_sublabels, hint, day_menu_callback);
}


// ============================================================
// MENU AZIONI NOTA
// ============================================================

static const char *s_action_labels[] = { "Timeline...", "Delete" };

static void action_menu_callback(int index) {
    if (index == 0) {
        open_day_menu(NULL);
        return;
    }

    // Delete
    int to_delete = s_current_index;
    s_current_index = -1;

    // Chiude menu azioni e dettaglio.
    while (window_stack_get_top_window() != s_main_window &&
           window_stack_contains_window(s_main_window)) {
        window_stack_pop(false);
    }

    delete_note(to_delete);
}


static void open_action_menu(void) {
    if (s_current_index < 0 || s_current_index >= s_num_notes) {
        return;
    }
    choice_menu_push("Note", 2, s_action_labels, NULL, NULL, action_menu_callback);
}


// ============================================================
// DISEGNO RIGHE MENU PRINCIPALE
// ============================================================

static void draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *context) {
    GRect bounds = layer_get_bounds(cell);
    bool is_highlighted = menu_cell_layer_is_highlighted(cell);
    int center_y = bounds.size.h / 2;

    // ========================================================
    // NEW NOTE
    // ========================================================

    if (idx->row == 0) {

        graphics_context_set_fill_color(ctx, COLOR_ACCENT);
        graphics_fill_rect(ctx, bounds, 0, GCornerNone);

        int size = s_style->new_note;
        GFont font = gothic(size, true);

        // Sui rotondi icona + testo sono centrati.
        int cx = 16;
#if defined(PBL_ROUND)
        GSize text_size = graphics_text_layout_get_content_size(
            "New Note", font, GRect(0, 0, bounds.size.w, size + 6),
            GTextOverflowModeFill, GTextAlignmentLeft);
        cx = (bounds.size.w - (text_size.w + 27)) / 2 + 8;
#endif

        // Cerchio +
        graphics_context_set_fill_color(ctx, GColorWhite);
        graphics_fill_circle(ctx, GPoint(cx, center_y), 8);

        // Segno +
        graphics_context_set_stroke_color(ctx, COLOR_ACCENT);
        graphics_context_set_stroke_width(ctx, 2);
        graphics_draw_line(ctx, GPoint(cx, center_y - 4), GPoint(cx, center_y + 4));
        graphics_draw_line(ctx, GPoint(cx - 4, center_y), GPoint(cx + 4, center_y));

        // Testo
        graphics_context_set_text_color(ctx, GColorWhite);
        graphics_draw_text(
            ctx,
            "New Note",
            font,
            GRect(cx + 19, one_line_top(bounds.size.h, size), bounds.size.w - cx - 19, size + 6),
            GTextOverflowModeFill,
            GTextAlignmentLeft,
            NULL
        );
        return;
    }

    // ========================================================
    // NOTA
    // ========================================================

    graphics_context_set_fill_color(ctx, is_highlighted ? GColorBlack : GColorWhite);
    graphics_fill_rect(ctx, bounds, 0, GCornerNone);

    int text_size = s_style->list_text;
    int date_size = s_style->list_date;
    int text_y = two_line_top(bounds.size.h, text_size, date_size);

    graphics_context_set_text_color(ctx, is_highlighted ? GColorWhite : GColorBlack);
    graphics_draw_text(
        ctx,
        s_notes[idx->row - 1].text,
        gothic(text_size, false),
        GRect(8, text_y, bounds.size.w - 16, text_size - 2),
        GTextOverflowModeTrailingEllipsis,
        PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft),
        NULL
    );

    static char date_buffer[32];
    time_t memo_time = s_notes[idx->row - 1].timestamp;

    if (memo_time != 0) {
        strftime(date_buffer, sizeof(date_buffer), "%d %b, %H:%M", localtime(&memo_time));
    } else {
        snprintf(date_buffer, sizeof(date_buffer), "No date");
    }

    graphics_context_set_text_color(ctx, is_highlighted ? GColorLightGray : GColorDarkGray);
    graphics_draw_text(
        ctx,
        date_buffer,
        gothic(date_size, false),
        GRect(8, text_y + text_size + 2, bounds.size.w - 16, date_size - 2),
        GTextOverflowModeFill,
        PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft),
        NULL
    );
}


static int16_t get_cell_height(MenuLayer *menu_layer, MenuIndex *idx, void *context) {
    return s_style->list_row_h;
}


static uint16_t get_num_rows(MenuLayer *menu_layer, uint16_t section, void *context) {
    // Riga 0 = New Note, righe successive = note
    return s_num_notes + 1;
}


// ============================================================
// TOUCH DETTAGLIO
// ============================================================

#if defined(PBL_TOUCH)

static void detail_tap_handler(const Recognizer *recognizer, RecognizerEvent event) {
    if (event != RecognizerEvent_Completed) {
        return;
    }
    // TAP SUL DETTAGLIO = MENU AZIONI
    open_action_menu();
}


static void detail_swipe_handler(const Recognizer *recognizer, RecognizerEvent event) {
    if (event != RecognizerEvent_Completed) {
        return;
    }

    SwipeDirection direction = swipe_recognizer_get_direction(recognizer);

    if (direction == SwipeDirection_Left) {
        next_note();          // nota successiva
    } else if (direction == SwipeDirection_Right) {
        previous_note();      // nota precedente
    }
}

#endif


// ============================================================
// SCHERMATA DETTAGLIO
// ============================================================

// Da Quick Launch: se si torna al dettaglio senza aver scelto un giorno
// (tasto Indietro nel menu) la nota resta salvata e l'app si chiude.
static void detail_window_appear(Window *window) {
    if (s_quick_state == QUICK_CHOOSING) {
        s_quick_state = QUICK_OFF;
        app_timer_register(0, quick_close_cb, NULL);
    }
}


static void detail_window_load(Window *window) {
    Layer *window_layer = window_get_root_layer(window);
    GRect bounds = layer_get_bounds(window_layer);

    window_set_background_color(window, COLOR_ACCENT);

    // Sugli schermi rotondi il testo resta lontano dal bordo curvo.
    int margin = PBL_IF_ROUND_ELSE(24, 6);
    int top = PBL_IF_ROUND_ELSE(30, 15);
    int width = bounds.size.w - (margin * 2);

    // ISTRUZIONI / STATUS
    int inst_h = s_style->info + 6;
    int inst_y = bounds.size.h - inst_h - PBL_IF_ROUND_ELSE(18, 10);

    s_instruction_layer = text_layer_create(GRect(0, inst_y, bounds.size.w, inst_h));
    text_layer_set_background_color(s_instruction_layer, GColorClear);
    text_layer_set_text_color(s_instruction_layer, COLOR_MUTED);
    text_layer_set_text(s_instruction_layer, HINT_DEFAULT);
    text_layer_set_font(s_instruction_layer, gothic(s_style->info, false));
    text_layer_set_text_alignment(s_instruction_layer, GTextAlignmentCenter);
    layer_add_child(window_layer, text_layer_get_layer(s_instruction_layer));

    // DATA / ORA
    int time_h = s_style->info + 2;
    int time_y = inst_y - time_h - 2;

    s_time_layer = text_layer_create(GRect(0, time_y, bounds.size.w, time_h));
    text_layer_set_background_color(s_time_layer, GColorClear);
    text_layer_set_text_color(s_time_layer, COLOR_MUTED);
    text_layer_set_text_alignment(s_time_layer, GTextAlignmentCenter);
    text_layer_set_font(s_time_layer, gothic(s_style->info, false));
    layer_add_child(window_layer, text_layer_get_layer(s_time_layer));

    // TESTO NOTA
    int text_h = time_y - top - 5;

    s_text_layer = text_layer_create(GRect(margin, top, width, text_h));
    text_layer_set_background_color(s_text_layer, GColorClear);
    text_layer_set_text_color(s_text_layer, GColorWhite);
    text_layer_set_text_alignment(s_text_layer, GTextAlignmentCenter);
    text_layer_set_overflow_mode(s_text_layer, GTextOverflowModeWordWrap);
    layer_add_child(window_layer, text_layer_get_layer(s_text_layer));

    update_detail_window();

#if defined(PBL_TOUCH)
    // Impedisce al touch bridge di trasformare
    // automaticamente i nostri gesture in click.
    window_set_touch_bridge_disabled(window, true);

    Recognizer *tap = tap_recognizer_create(detail_tap_handler, NULL);
    window_attach_recognizer(window, tap);

    Recognizer *swipe = swipe_recognizer_create(
        detail_swipe_handler,
        NULL,
        SwipeDirection_Left | SwipeDirection_Right
    );
    window_attach_recognizer(window, swipe);
#endif
}


static void detail_window_unload(Window *window) {
    if (s_hint_timer) {
        app_timer_cancel(s_hint_timer);
        s_hint_timer = NULL;
    }

    text_layer_destroy(s_text_layer);
    s_text_layer = NULL;

    text_layer_destroy(s_time_layer);
    s_time_layer = NULL;

    text_layer_destroy(s_instruction_layer);
    s_instruction_layer = NULL;
}


// SELECT nel dettaglio = menu azioni
static void detail_select_handler(ClickRecognizerRef recognizer, void *context) {
    open_action_menu();
}


static void detail_click_config_provider(void *context) {
    window_single_click_subscribe(BUTTON_ID_SELECT, detail_select_handler);
}


static void open_note(int index) {
    if (index < 0 || index >= s_num_notes) {
        return;
    }
    s_current_index = index;
    window_stack_push(s_detail_window, true);
}


// ============================================================
// DETTATURA
// ============================================================

static void start_dictation(void) {
    s_dictation_session = dictation_session_create(
        sizeof(s_dictation_buffer),
        dictation_callback,
        NULL
    );

    if (s_dictation_session) {
        dictation_session_start(s_dictation_session);
    }
}


// Quick Launch con timeline: apre la nota appena dettata e subito
// il menu del giorno, lo stesso di "Timeline..." nelle opzioni.
static void quick_pin_start(void *data) {
    s_current_index = (int)(intptr_t)data;
    window_stack_push(s_detail_window, false);
    open_day_menu("Back: just save");
    if (window_stack_get_top_window() != s_detail_window) {
        s_quick_state = QUICK_CHOOSING;
    }
}


static void dictation_callback(
    DictationSession *session,
    DictationSessionStatus status,
    char *transcription,
    void *context
) {
    int index = -1;
    if (status == DictationSessionStatusSuccess) {
        index = add_note(transcription);
    }

    dictation_session_destroy(session);
    s_dictation_session = NULL;

    // Se siamo arrivati qui tramite Quick Launch,
    // chiudiamo l'app dopo la dettatura (o dopo la scelta per la timeline).
    // Vale solo per la prima nota: se l'app resta aperta si usa normalmente.
    if (s_quick_launch) {
        s_quick_launch = false;
        if (s_quick_pin && index >= 0) {
            app_timer_register(0, quick_pin_start, (void *)(intptr_t)index);
            return;
        }
        window_stack_pop_all(true);
    }
}


// ============================================================
// SELECT DEL MENU
// ============================================================

static void select_click(MenuLayer *menu_layer, MenuIndex *idx, void *context) {
    if (idx->row == 0) {
        // Non permettere nuove note oltre MAX_NOTES.
        if (s_num_notes >= MAX_NOTES) {
            vibes_double_pulse();
            return;
        }
        start_dictation();
        return;
    }

    open_note(idx->row - 1);
}


// ============================================================
// INIT / DEINIT
// ============================================================

static void init(void) {

    load_notes();
    load_settings();

    // Rispetta Settings > Display > Text Size.
    PreferredContentSize content_size = preferred_content_size();
    if (content_size < NumPreferredContentSizes) {
        s_style = &STYLES[content_size];
    }

    // Comunicazione con il telefono (sync note + timeline).
    app_message_register_inbox_received(inbox_received_handler);
    app_message_register_outbox_sent(outbox_sent_handler);
    app_message_register_outbox_failed(outbox_failed_handler);
    app_message_open(APP_MSG_BUFFER_LEN, APP_MSG_BUFFER_LEN);

    // Sul Pebble Time 2: TAP -> SELECT, SWIPE UP/DOWN -> UP/DOWN.
#if defined(PBL_TOUCH)
    app_touch_navigation_enable(true);
#endif

    // MAIN WINDOW
    s_main_window = window_create();

    GRect bounds = layer_get_bounds(window_get_root_layer(s_main_window));
    s_menu_layer = menu_layer_create(bounds);

    menu_layer_set_callbacks(s_menu_layer, NULL, (MenuLayerCallbacks) {
        .get_num_rows = get_num_rows,
        .get_cell_height = get_cell_height,
        .draw_row = draw_row,
        .select_click = select_click
    });

    menu_layer_set_click_config_onto_window(s_menu_layer, s_main_window);
    layer_add_child(window_get_root_layer(s_main_window), menu_layer_get_layer(s_menu_layer));

    // DETAIL WINDOW (creata una volta, riusata)
    s_detail_window = window_create();
    window_set_window_handlers(s_detail_window, (WindowHandlers) {
        .load = detail_window_load,
        .appear = detail_window_appear,
        .unload = detail_window_unload
    });
    window_set_click_config_provider(s_detail_window, detail_click_config_provider);

    window_stack_push(s_main_window, true);

    // QUICK LAUNCH
    if (launch_reason() == APP_LAUNCH_QUICK_LAUNCH) {
        if (s_num_notes >= MAX_NOTES) {
            // Lista piena: avvisa e mostra le note invece di far dettare
            // una nota che non potrebbe essere salvata.
            vibes_double_pulse();
        } else {
            s_quick_launch = true;
            start_dictation();
        }
    }
}


static void deinit(void) {
    if (s_dictation_session) {
        dictation_session_destroy(s_dictation_session);
        s_dictation_session = NULL;
    }

    window_destroy(s_detail_window);
    s_detail_window = NULL;

    menu_layer_destroy(s_menu_layer);
    s_menu_layer = NULL;

    window_destroy(s_main_window);
    s_main_window = NULL;
}


int main(void) {
    init();
    app_event_loop();
    deinit();
}
