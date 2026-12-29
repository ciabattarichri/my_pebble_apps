// Minimal host-side stand-in for <pebble.h>, enough to compile data.c,
// ui_common.c and i18n-dependent code in unit tests.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SECONDS_PER_DAY 86400
#define PERSIST_DATA_MAX_LENGTH 256
#define APP_LOG(level, fmt, ...) ((void)0)

time_t mock_time(time_t *t);
#define time(p) mock_time(p)
time_t time_start_of_today(void);

// ---- persistent storage
int32_t persist_read_int(uint32_t key);
int persist_write_int(uint32_t key, int32_t value);
bool persist_exists(uint32_t key);
int persist_delete(uint32_t key);
int persist_read_data(uint32_t key, void *buf, size_t len);
int persist_write_data(uint32_t key, const void *buf, size_t len);
int persist_write_bool(uint32_t key, bool value);

// ---- AppMessage / dictionaries
typedef enum { APP_MSG_OK = 0, APP_MSG_SEND_TIMEOUT = 2, APP_MSG_BUSY = 64 } AppMessageResult;
typedef struct {
  uint32_t key;
  uint16_t length;
  union {
    uint8_t data[256];
    char cstring[256];
    uint8_t uint8; int8_t int8; int16_t int16; uint32_t uint32; int32_t int32;
  } value[1];
} Tuple;
typedef struct { Tuple tuples[16]; int count; } DictionaryIterator;
Tuple *dict_find(const DictionaryIterator *it, uint32_t key);
int dict_write_uint8(DictionaryIterator *it, uint32_t key, uint8_t v);
int dict_write_uint32(DictionaryIterator *it, uint32_t key, uint32_t v);
int dict_write_data(DictionaryIterator *it, uint32_t key, const uint8_t *data, uint16_t len);
int dict_write_cstring(DictionaryIterator *it, uint32_t key, const char *s);

typedef void (*AppMessageInboxReceived)(DictionaryIterator *it, void *ctx);
typedef void (*AppMessageOutboxSent)(DictionaryIterator *it, void *ctx);
typedef void (*AppMessageOutboxFailed)(DictionaryIterator *it, AppMessageResult r, void *ctx);
void app_message_register_inbox_received(AppMessageInboxReceived cb);
void app_message_register_outbox_sent(AppMessageOutboxSent cb);
void app_message_register_outbox_failed(AppMessageOutboxFailed cb);
AppMessageResult app_message_open(uint32_t in, uint32_t out);
AppMessageResult app_message_outbox_begin(DictionaryIterator **it);
AppMessageResult app_message_outbox_send(void);

typedef struct AppTimer AppTimer;
typedef void (*AppTimerCallback)(void *ctx);
AppTimer *app_timer_register(uint32_t ms, AppTimerCallback cb, void *ctx);

enum { MESSAGE_KEY_Type = 1, MESSAGE_KEY_Id, MESSAGE_KEY_Proj, MESSAGE_KEY_Start, MESSAGE_KEY_End,
       MESSAGE_KEY_Flags, MESSAGE_KEY_ProjIds, MESSAGE_KEY_ProjNames, MESSAGE_KEY_Lang, MESSAGE_KEY_Opts,
       MESSAGE_KEY_ProjRates, MESSAGE_KEY_Currency, MESSAGE_KEY_MonthSecs, MESSAGE_KEY_MonthCents,
       MESSAGE_KEY_MonthDay };
int persist_read_string(uint32_t key, char *buf, size_t len);
int persist_write_string(uint32_t key, const char *s);
