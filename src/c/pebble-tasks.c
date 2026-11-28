#include <pebble.h>

// 3 Tasks - main screen.
//
// Shows up to three tasks, one beside each of the watch's three right-hand
// buttons. A strip above the tasks shows the time and the date; a strip below
// them shows how many more tasks are waiting.
//
// Pressing the button beside a task asks "Done?". Pressing the same button
// again removes the task; any other button (or waiting a few seconds) cancels.
//
// The task list comes from the phone: you type it into the settings page in
// the Pebble phone app. The watch keeps its own copy, so it works with the
// phone out of range, and tells the phone which tasks you have completed.

// ---------------------------------------------------------------------------
// Limits (must match the phone code in src/pkjs/index.js)
// ---------------------------------------------------------------------------

#define MAX_TASKS 100        // most tasks the watch holds at once
#define TASK_TEXT_SIZE 201   // longest task: 200 bytes plus an end marker

// One on/off flag per task, packed 8 to a byte.
#define FLAG_BYTES ((MAX_TASKS + 7) / 8)

// Where things are kept in the watch's permanent storage.
#define KEY_VERSION 1        // version number of the list
#define KEY_TOTAL 2          // how many tasks the list had when it arrived
#define KEY_ALIVE 3          // flags: which tasks are still to do
#define KEY_PENDING 4        // flags: completed, but the phone doesn't know yet
#define KEY_TASK_BASE 100    // task number N is stored under 100 + N

// Sizes of the message buffers between watch and phone, in bytes.
#define INBOX_SIZE 1200
#define OUTBOX_SIZE 512

// How long "Done?" waits for the second press before cancelling itself.
#define CONFIRM_TIMEOUT_MS 3000

// Marks that no row is currently asking "Done?".
#define NO_ROW (-1)

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

// The standard action bar places its three icons level with the watch's three
// physical buttons: centred on the screen and, on Pebble Time 2, 60 pixels
// apart. The block of rows is centred on the screen too, so the middle tick is
// exactly level with the middle row. A row plus the line under it is 58
// pixels, a little less than 60, which leaves taller strips above and below
// the rows; the price is that the top and bottom ticks sit 2 pixels off the
// exact middle of their rows.

#define VISIBLE_ROWS 3        // tasks shown at once, one per button
#define ROW_HEIGHT 56         // height of one white row
#define ROW_GAP 2             // black line between two rows
#define TEXT_PADDING_X 7      // space between a row's edge and its text
#define TEXT_MAX_LINES 2      // longer tasks are cut off with "..."

// The time uses the 24-point bold system font, the same as the tasks. Its
// digits are 14 pixels tall and start 10 pixels below the top of their text
// box. (For the larger 28-point bold font these three are 34, 18 and 10.)
#define STRIP_TEXT_BOX_HEIGHT 30
#define STRIP_DIGIT_HEIGHT 14
#define STRIP_DIGIT_TOP 10
#define TIME_DATE_GAP 6       // space between the time and the date's slash

// The date and the counter use the smaller 24-point regular system font. Its
// capitals and digits are 14 pixels tall and start 10 pixels below the top of
// their text box.
#define SMALL_TEXT_BOX_HEIGHT 30
#define SMALL_CAP_HEIGHT 14
#define SMALL_CAP_TOP 10

// The two lines of the "no tasks" message are 42 pixels tall in total and
// start 10 pixels below the top of their text box.
#define EMPTY_TEXT_BOX_HEIGHT 60
#define EMPTY_TEXT_HEIGHT 42
#define EMPTY_TEXT_TOP 10

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

static Window *s_window;
static ActionBarLayer *s_action_bar;
static Layer *s_rows_layer;
static TextLayer *s_time_layer;
static TextLayer *s_date_layer;
static TextLayer *s_counter_layer;
static TextLayer *s_empty_layer;
static GBitmap *s_icon_check;
static GBitmap *s_icon_dismiss;

// The list as it arrived from the phone. Each task keeps the number it had in
// that list (0, 1, 2 ...), which is how the phone knows which one is meant.
static char s_texts[MAX_TASKS][TASK_TEXT_SIZE];
static int32_t s_version;            // 0 = no complete list yet
static int32_t s_incoming_version;   // list currently being received
static int s_total;
static uint8_t s_alive[FLAG_BYTES];
static uint8_t s_pending[FLAG_BYTES];

// The tasks still to do, in order: s_order[0] is the number of the task in the
// first row, and so on. The first three are on screen; the rest are waiting.
static uint8_t s_order[MAX_TASKS];
static int s_task_count;

// Talking to the phone.
static bool s_outbox_busy;           // a message is on its way
static bool s_send_again;            // send once more when that one is done
static uint8_t s_sent[FLAG_BYTES];   // the completed tasks that message named

// The row currently asking "Done?" (0, 1 or 2), or NO_ROW.
static int s_confirm_row = NO_ROW;
static AppTimer *s_confirm_timer;

static char s_time_text[12];
static char s_date_text[20];
static char s_counter_text[20];

// The buttons, top to bottom, matching rows 0, 1 and 2.
static const ButtonId ROW_BUTTONS[VISIBLE_ROWS] = {
  BUTTON_ID_UP, BUTTON_ID_SELECT, BUTTON_ID_DOWN,
};

// ---------------------------------------------------------------------------
// Task list helpers
// ---------------------------------------------------------------------------

static bool prv_flag_get(const uint8_t *flags, int n) {
  return (flags[n / 8] >> (n % 8)) & 1;
}

static void prv_flag_set(uint8_t *flags, int n, bool on) {
  if (on) {
    flags[n / 8] |= (uint8_t)(1 << (n % 8));
  } else {
    flags[n / 8] &= (uint8_t)~(1 << (n % 8));
  }
}

// Works out which tasks are still to do, in order.
static void prv_rebuild_order(void) {
  s_task_count = 0;
  for (int id = 0; id < s_total; id++) {
    if (prv_flag_get(s_alive, id)) {
      s_order[s_task_count++] = (uint8_t)id;
    }
  }
}

// Saves which tasks are done and which of those the phone still has to hear
// about. Called after every change so nothing is lost if the app closes.
static void prv_save_flags(void) {
  persist_write_data(KEY_ALIVE, s_alive, sizeof(s_alive));
  persist_write_data(KEY_PENDING, s_pending, sizeof(s_pending));
}

// Reads the list back from permanent storage when the app starts.
static void prv_load_tasks(void) {
  s_version = persist_read_int(KEY_VERSION);
  s_total = persist_read_int(KEY_TOTAL);
  if (s_total < 0 || s_total > MAX_TASKS) {
    s_total = 0;
  }
  if (persist_exists(KEY_ALIVE)) {
    persist_read_data(KEY_ALIVE, s_alive, sizeof(s_alive));
  }
  if (persist_exists(KEY_PENDING)) {
    persist_read_data(KEY_PENDING, s_pending, sizeof(s_pending));
  }
  for (int id = 0; id < s_total; id++) {
    if (!prv_flag_get(s_alive, id)) {
      continue;
    }
    if (persist_read_string(KEY_TASK_BASE + id, s_texts[id],
                            TASK_TEXT_SIZE) <= 0) {
      prv_flag_set(s_alive, id, false);  // its text is missing: drop it
    }
  }
  prv_rebuild_order();
}

static int prv_task_count(void) {
  return s_task_count;
}

// The text of the task at a position in the to-do order (0 = first row).
static const char *prv_task_text(int position) {
  return s_texts[s_order[position]];
}

// Marks the task at a position as done. Every task after it moves up one
// place, so the next waiting task slides into the last row on screen. The
// task is also noted as "phone still has to hear about this".
static void prv_remove_task(int position) {
  const int id = s_order[position];
  prv_flag_set(s_alive, id, false);
  prv_flag_set(s_pending, id, true);
  prv_save_flags();
  prv_rebuild_order();
}

// Number of tasks on screen right now (0 to 3).
static int prv_visible_count(void) {
  const int count = prv_task_count();
  return count < VISIBLE_ROWS ? count : VISIBLE_ROWS;
}

// Number of tasks waiting off screen.
static int prv_waiting_count(void) {
  return prv_task_count() - prv_visible_count();
}

// ---------------------------------------------------------------------------
// Drawing the task rows
// ---------------------------------------------------------------------------

static void prv_rows_update_proc(Layer *layer, GContext *ctx) {
  const GRect bounds = layer_get_bounds(layer);
  // The 24-point bold system font, one size below the time's.
  const GFont font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const int row_height =
      (bounds.size.h - ROW_GAP * (VISIBLE_ROWS - 1)) / VISIBLE_ROWS;
  const int text_width = bounds.size.w - TEXT_PADDING_X * 2;

  // Height of one line of text, used to allow exactly two lines per task.
  const int line_height = graphics_text_layout_get_content_size(
      "Ag", font, GRect(0, 0, text_width, 100),
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft).h;
  const int max_text_height = line_height * TEXT_MAX_LINES;

  const int visible = prv_visible_count();
  for (int row = 0; row < visible; row++) {
    const GRect row_rect =
        GRect(0, row * (row_height + ROW_GAP), bounds.size.w, row_height);

    // A normal row is white with black text. The row asking "Done?" is the
    // opposite: left black, with white text.
    const bool confirming = (row == s_confirm_row);
    if (!confirming) {
      graphics_context_set_fill_color(ctx, GColorWhite);
      graphics_fill_rect(ctx, row_rect, 0, GCornerNone);
    }

    // Text, vertically centred, cut off with "..." after two lines.
    const char *text = confirming ? "Done?" : prv_task_text(row);
    const GRect measure_box = GRect(0, 0, text_width, max_text_height);
    const int text_height = graphics_text_layout_get_content_size(
        text, font, measure_box, GTextOverflowModeTrailingEllipsis,
        GTextAlignmentLeft).h;

    // System fonts sit a few pixels low in their box; nudge up to compensate.
    const int font_top_offset = 5;
    const GRect text_box = GRect(
        row_rect.origin.x + TEXT_PADDING_X,
        row_rect.origin.y + (row_height - text_height) / 2 - font_top_offset,
        text_width, max_text_height + font_top_offset);

    graphics_context_set_text_color(ctx,
                                    confirming ? GColorWhite : GColorBlack);
    graphics_draw_text(ctx, text, font, text_box,
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                       NULL);
  }
}

// ---------------------------------------------------------------------------
// Keeping the screen in step with the task list and the clock
// ---------------------------------------------------------------------------

static void prv_update_time(void) {
  // Time: uses the watch's own 12h / 24h setting.
  clock_copy_time_string(s_time_text, sizeof(s_time_text));
  text_layer_set_text(s_time_layer, s_time_text);

  // Date: a slash, the short weekday in capitals, then the day of the month -
  // "/ SAT 28".
  const time_t now = time(NULL);
  const struct tm *today = localtime(&now);
  char weekday[12];
  strftime(weekday, sizeof(weekday), "%a", today);
  for (char *c = weekday; *c != '\0'; c++) {
    if (*c >= 'a' && *c <= 'z') {
      *c = *c - 'a' + 'A';
    }
  }
  snprintf(s_date_text, sizeof(s_date_text), "/ %s %d", weekday,
           today->tm_mday);
  text_layer_set_text(s_date_layer, s_date_text);

  // The date starts just after the time. The time's width changes with its
  // digits, so measure it and move the date each time.
  const GRect time_frame = layer_get_frame(text_layer_get_layer(s_time_layer));
  const GSize time_size = graphics_text_layout_get_content_size(
      s_time_text, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD), time_frame,
      GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  GRect date_frame = layer_get_frame(text_layer_get_layer(s_date_layer));
  const int strip_right = time_frame.origin.x + time_frame.size.w;
  date_frame.origin.x = time_frame.origin.x + time_size.w + TIME_DATE_GAP;
  date_frame.size.w = strip_right - date_frame.origin.x;
  layer_set_frame(text_layer_get_layer(s_date_layer), date_frame);
}

static void prv_refresh(void) {
  if (!s_rows_layer) {
    return;  // the screen has not been built yet
  }
  const int visible = prv_visible_count();
  const int waiting = prv_waiting_count();

  // Icons beside the buttons.
  // - Normally: a tick beside every row that holds a task, nothing beside
  //   empty rows.
  // - While a row asks "Done?": a tick beside that row and a cross beside the
  //   other two buttons, because either of those now cancels.
  for (int row = 0; row < VISIBLE_ROWS; row++) {
    const ButtonId button = ROW_BUTTONS[row];
    if (s_confirm_row != NO_ROW) {
      action_bar_layer_set_icon(
          s_action_bar, button,
          row == s_confirm_row ? s_icon_check : s_icon_dismiss);
    } else if (row < visible) {
      action_bar_layer_set_icon(s_action_bar, button, s_icon_check);
    } else {
      action_bar_layer_clear_icon(s_action_bar, button);
    }
  }

  // "+10 tasks" (or "+1 task") for waiting tasks; hidden when none wait.
  if (waiting > 0) {
    snprintf(s_counter_text, sizeof(s_counter_text), "+%d %s", waiting,
             waiting == 1 ? "task" : "tasks");
    text_layer_set_text(s_counter_layer, s_counter_text);
  }
  layer_set_hidden(text_layer_get_layer(s_counter_layer), waiting <= 0);

  // Message shown only when there are no tasks at all.
  layer_set_hidden(text_layer_get_layer(s_empty_layer), visible > 0);

  layer_mark_dirty(s_rows_layer);
}

static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  prv_update_time();
}

// ---------------------------------------------------------------------------
// Buttons: completing a task
// ---------------------------------------------------------------------------

static void prv_send_state(void);  // defined further down

// Leaves the "Done?" state without removing anything.
static void prv_cancel_confirm(void) {
  if (s_confirm_timer) {
    app_timer_cancel(s_confirm_timer);
    s_confirm_timer = NULL;
  }
  s_confirm_row = NO_ROW;
  prv_refresh();
}

// Called when "Done?" has waited long enough without a second press.
static void prv_confirm_timeout(void *data) {
  s_confirm_timer = NULL;  // the timer has already finished
  prv_cancel_confirm();
}

// Called when the top, middle or bottom button is pressed.
static void prv_row_button_handler(ClickRecognizerRef recognizer,
                                   void *context) {
  const ButtonId button = click_recognizer_get_button_id(recognizer);
  int row = NO_ROW;
  for (int i = 0; i < VISIBLE_ROWS; i++) {
    if (ROW_BUTTONS[i] == button) {
      row = i;
    }
  }
  if (row == NO_ROW) {
    return;
  }

  if (s_confirm_row == NO_ROW) {
    // First press: ask "Done?" - but only if there is a task beside it.
    if (row < prv_visible_count()) {
      s_confirm_row = row;
      s_confirm_timer =
          app_timer_register(CONFIRM_TIMEOUT_MS, prv_confirm_timeout, NULL);
      prv_refresh();
    }
  } else if (row == s_confirm_row) {
    // Same button again: the task is done. Remove it and tell the phone.
    prv_remove_task(row);
    prv_cancel_confirm();
    prv_send_state();
  } else {
    // A different button: cancel.
    prv_cancel_confirm();
  }
}

// Called when the Back button is pressed.
static void prv_back_button_handler(ClickRecognizerRef recognizer,
                                    void *context) {
  if (s_confirm_row != NO_ROW) {
    prv_cancel_confirm();        // first Back: cancel "Done?"
  } else {
    window_stack_pop(true);      // otherwise: leave the app
  }
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_row_button_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_row_button_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_row_button_handler);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_back_button_handler);
}

// ---------------------------------------------------------------------------
// Talking to the phone
// ---------------------------------------------------------------------------

// Tells the phone which version of the list the watch has and which tasks
// have been completed that the phone has not heard about yet. If the phone is
// out of range the message simply fails; the completed tasks stay noted and
// are sent again next time.
static void prv_send_state(void) {
  if (s_outbox_busy) {
    s_send_again = true;
    return;
  }
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) {
    return;
  }

  // The completed tasks as text, for example "3,7,12".
  static char ids[MAX_TASKS * 3 + 1];
  size_t used = 0;
  ids[0] = '\0';
  for (int id = 0; id < s_total; id++) {
    if (prv_flag_get(s_pending, id)) {
      used += snprintf(ids + used, sizeof(ids) - used, used ? ",%d" : "%d", id);
    }
  }

  dict_write_int32(iter, MESSAGE_KEY_WATCH_VERSION, s_version);
  dict_write_cstring(iter, MESSAGE_KEY_DONE_IDS, ids);
  memcpy(s_sent, s_pending, sizeof(s_sent));
  if (app_message_outbox_send() == APP_MSG_OK) {
    s_outbox_busy = true;
  }
}

// The phone received the message: those completed tasks no longer need
// reporting.
static void prv_outbox_sent(DictionaryIterator *iter, void *context) {
  s_outbox_busy = false;
  for (int id = 0; id < MAX_TASKS; id++) {
    if (prv_flag_get(s_sent, id)) {
      prv_flag_set(s_pending, id, false);
    }
  }
  persist_write_data(KEY_PENDING, s_pending, sizeof(s_pending));
  if (s_send_again) {
    s_send_again = false;
    prv_send_state();
  }
}

// The message did not get through. Keep everything; try again later.
static void prv_outbox_failed(DictionaryIterator *iter, AppMessageResult reason,
                              void *context) {
  s_outbox_busy = false;
  if (s_send_again) {
    s_send_again = false;
    prv_send_state();
  }
}

// A piece of a new list has arrived from the phone. Long lists come in
// several pieces; "first" is the number of the first task in this piece.
static void prv_receive_list_piece(int32_t version, int total, int first,
                                   const char *text) {
  if (total > MAX_TASKS) {
    total = MAX_TASKS;
  }

  if (first == 0) {
    // The start of a new list: forget the old one. The version stays 0 until
    // the last piece is in, so a list cut off halfway is asked for again.
    s_incoming_version = version;
    s_version = 0;
    persist_write_int(KEY_VERSION, 0);
    s_total = total;
    persist_write_int(KEY_TOTAL, s_total);
    memset(s_alive, 0, sizeof(s_alive));
    memset(s_pending, 0, sizeof(s_pending));
  } else if (version != s_incoming_version || first < 0) {
    return;  // a piece of some other list: ignore it
  }

  // The piece holds one task per line.
  int id = first;
  const char *start = text;
  while (id < s_total && total > 0) {
    const char *end = strchr(start, '\n');
    size_t length = end ? (size_t)(end - start) : strlen(start);
    if (length >= TASK_TEXT_SIZE) {
      length = TASK_TEXT_SIZE - 1;
    }
    memcpy(s_texts[id], start, length);
    s_texts[id][length] = '\0';
    persist_write_string(KEY_TASK_BASE + id, s_texts[id]);
    prv_flag_set(s_alive, id, true);
    id++;
    if (!end) {
      break;
    }
    start = end + 1;
  }

  if (id >= s_total) {
    // That was the last piece: the list is complete.
    s_version = version;
    persist_write_int(KEY_VERSION, s_version);
  }
  prv_save_flags();
  prv_rebuild_order();
  prv_cancel_confirm();  // also redraws the screen
}

// A message arrived from the phone.
static void prv_inbox_received(DictionaryIterator *iter, void *context) {
  // "Hello": the phone side has started. Report what the watch has.
  if (dict_find(iter, MESSAGE_KEY_JS_READY)) {
    prv_send_state();
  }

  // A piece of a new list.
  Tuple *version = dict_find(iter, MESSAGE_KEY_LIST_VERSION);
  Tuple *total = dict_find(iter, MESSAGE_KEY_LIST_TOTAL);
  Tuple *first = dict_find(iter, MESSAGE_KEY_CHUNK_FIRST);
  Tuple *text = dict_find(iter, MESSAGE_KEY_CHUNK_TEXT);
  if (version && total && first && text) {
    prv_receive_list_piece(version->value->int32, (int)total->value->int32,
                           (int)first->value->int32, text->value->cstring);
  }
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_WARNING, "Message from phone dropped: %d", (int)reason);
}

// The phone came back into range: report anything completed meanwhile.
static void prv_phone_connection_changed(bool connected) {
  if (connected) {
    prv_send_state();
  }
}

static void prv_messaging_init(void) {
  // Handlers must be in place before messaging is switched on.
  app_message_register_inbox_received(prv_inbox_received);
  app_message_register_inbox_dropped(prv_inbox_dropped);
  app_message_register_outbox_sent(prv_outbox_sent);
  app_message_register_outbox_failed(prv_outbox_failed);
  app_message_open(INBOX_SIZE, OUTBOX_SIZE);

  connection_service_subscribe((ConnectionHandlers) {
    .pebble_app_connection_handler = prv_phone_connection_changed,
  });
}

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

// Where to put a strip's text box so its digits are vertically centred in a
// strip that starts at strip_top and is strip_height tall.
static int prv_strip_text_y(int strip_top, int strip_height) {
  return strip_top + (strip_height - STRIP_DIGIT_HEIGHT) / 2 - STRIP_DIGIT_TOP;
}

static void prv_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  const GRect bounds = layer_get_bounds(window_layer);
  const int content_width = bounds.size.w - ACTION_BAR_WIDTH;

  // The block of rows, centred on the screen (see the Layout notes above).
  const int rows_height =
      VISIBLE_ROWS * ROW_HEIGHT + (VISIBLE_ROWS - 1) * ROW_GAP;
  const int rows_top = (bounds.size.h - rows_height) / 2;
  const int rows_bottom = rows_top + rows_height;

  // Standard Pebble action bar: the black strip of icons beside the buttons.
  s_icon_check = gbitmap_create_with_resource(RESOURCE_ID_ICON_CHECK);
  s_icon_dismiss = gbitmap_create_with_resource(RESOURCE_ID_ICON_DISMISS);
  s_action_bar = action_bar_layer_create();
  action_bar_layer_set_click_config_provider(s_action_bar,
                                             prv_click_config_provider);
  action_bar_layer_add_to_window(s_action_bar, window);

  // The three task rows, from the left edge to the action bar.
  s_rows_layer = layer_create(GRect(0, rows_top, content_width, rows_height));
  layer_set_update_proc(s_rows_layer, prv_rows_update_proc);
  layer_add_child(window_layer, s_rows_layer);

  // Message for when there are no tasks, centred on the whole screen.
  s_empty_layer = text_layer_create(
      GRect(0, (bounds.size.h - EMPTY_TEXT_HEIGHT) / 2 - EMPTY_TEXT_TOP,
            bounds.size.w, EMPTY_TEXT_BOX_HEIGHT));
  // The line break is placed by hand so "phone." is not left alone on a line.
  text_layer_set_text(s_empty_layer, "Add tasks from\nyour phone.");
  text_layer_set_font(s_empty_layer,
                      fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(s_empty_layer, GTextAlignmentCenter);
  text_layer_set_text_color(s_empty_layer, GColorWhite);
  text_layer_set_background_color(s_empty_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_empty_layer));

  const GFont time_font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  const GFont small_font = fonts_get_system_font(FONT_KEY_GOTHIC_24);
  const int strip_text_width = bounds.size.w - TEXT_PADDING_X * 2;

  // Strip above the rows: the time on the left in bold, lined up with the
  // task text, followed by the date in the regular weight.
  const int time_y = prv_strip_text_y(0, rows_top);
  s_time_layer = text_layer_create(
      GRect(TEXT_PADDING_X, time_y, strip_text_width, STRIP_TEXT_BOX_HEIGHT));
  text_layer_set_font(s_time_layer, time_font);
  text_layer_set_text_alignment(s_time_layer, GTextAlignmentLeft);
  text_layer_set_text_color(s_time_layer, GColorWhite);
  text_layer_set_background_color(s_time_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_time_layer));

  // The date stands on the same baseline as the time: the bottom of its
  // letters is level with the bottom of the time's digits.
  const int time_baseline_y = time_y + STRIP_DIGIT_TOP + STRIP_DIGIT_HEIGHT;
  s_date_layer = text_layer_create(
      GRect(TEXT_PADDING_X,
            time_baseline_y - SMALL_CAP_HEIGHT - SMALL_CAP_TOP,
            strip_text_width, SMALL_TEXT_BOX_HEIGHT));
  text_layer_set_font(s_date_layer, small_font);
  text_layer_set_text_alignment(s_date_layer, GTextAlignmentLeft);
  text_layer_set_text_color(s_date_layer, GColorWhite);
  text_layer_set_background_color(s_date_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_date_layer));

  // Strip below the rows: how many more tasks are waiting, on the left, lined
  // up with the time and the task text.
  const int bottom_strip_height = bounds.size.h - rows_bottom;
  s_counter_layer = text_layer_create(
      GRect(TEXT_PADDING_X,
            rows_bottom + (bottom_strip_height - SMALL_CAP_HEIGHT) / 2
                - SMALL_CAP_TOP,
            strip_text_width, SMALL_TEXT_BOX_HEIGHT));
  text_layer_set_font(s_counter_layer, small_font);
  text_layer_set_text_alignment(s_counter_layer, GTextAlignmentLeft);
  text_layer_set_text_color(s_counter_layer, GColorWhite);
  text_layer_set_background_color(s_counter_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_counter_layer));

  prv_update_time();
  prv_refresh();
}

static void prv_window_unload(Window *window) {
  if (s_confirm_timer) {
    app_timer_cancel(s_confirm_timer);
    s_confirm_timer = NULL;
  }
  text_layer_destroy(s_counter_layer);
  text_layer_destroy(s_date_layer);
  text_layer_destroy(s_time_layer);
  text_layer_destroy(s_empty_layer);
  layer_destroy(s_rows_layer);
  s_rows_layer = NULL;
  action_bar_layer_destroy(s_action_bar);
  gbitmap_destroy(s_icon_check);
  gbitmap_destroy(s_icon_dismiss);
}

// ---------------------------------------------------------------------------
// App start and stop
// ---------------------------------------------------------------------------

static void prv_init(void) {
  prv_load_tasks();
  prv_messaging_init();

  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);

  // Update the time once a minute (not every second, to save battery).
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
}

static void prv_deinit(void) {
  connection_service_unsubscribe();
  tick_timer_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  prv_init();
  app_event_loop();
  prv_deinit();
}
