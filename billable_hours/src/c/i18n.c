#include "i18n.h"

#define P_LANG 5  // persist key (see data.c for the others)

static const char *const EN[T_COUNT] = {
  [T_PROJECTS] = "Projects",
  [T_MORE] = "More",
  [T_NO_PROJECTS] = "No projects",
  [T_SETUP_ON_PHONE] = "Set up on the phone",
  [T_TODAY_FMT] = "Today %s",
  [T_RUNNING_TODAY_FMT] = "Running · today %s",
  [T_SINCE_FMT] = "since %s · today %s",
  [T_RECENT_SESSIONS] = "Recent sessions",
  [T_FIX_OR_DELETE] = "Fix or delete",
  [T_HOURS_FMT] = "%s h",
  [T_PHONE] = "Phone",
  [T_SYNCED] = "Synced",
  [T_SENDING_FMT] = "Sending %d...",
  [T_OFFLINE] = "Offline",
  [T_OFFLINE_PENDING_FMT] = "Offline · %d to send",
  [T_STOP_NOW] = "Stop now",
  [T_STOP_AT] = "Stopped at...",
  [T_EDIT_START] = "Edit start",
  [T_EDIT_END] = "Edit end",
  [T_CANCEL_TIMER] = "Discard timer",
  [T_START_NOW] = "Start now",
  [T_STARTED_AT] = "Started at...",
  [T_DELETE] = "Delete",
  [T_TITLE_STOPPED_AT] = "Stopped at",
  [T_TITLE_STARTED_AT] = "Started at",
  [T_TITLE_START] = "Start",
  [T_TITLE_END] = "End",
  [T_NO_SESSIONS] = "No sessions",
  [T_OLDER_ON_PHONE] = "Older ones are on the phone",
  [T_TODAY] = "Today",
  [T_YESTERDAY] = "Yesterday",
  [T_REMOVED] = "(removed)",
  [T_IDLE_FMT] = "Idle · today %s",
  [T_ADJUSTED_FMT] = "Adjusted to\n%s %s",
  [T_SUMMARY] = "Summary",
  [T_SUMMARY_SUB] = "Hours and amounts",
  [T_THIS_MONTH] = "This month",
  [T_THIS_PERIOD] = "This period",
  [T_CREATE] = "Create...",
  [T_TITLE_NEW_START] = "Session start",
  [T_TITLE_NEW_END] = "Session end",
  [T_Q_ADD] = "Add a session for",
  [T_OVERLAP] = "Overlaps another session: not added",
  [T_Q_START] = "Start",
  [T_Q_SWITCH] = "Switch to",
  [T_STOPS_FMT] = "Stops %s",
};

static const char *const IT[T_COUNT] = {
  [T_PROJECTS] = "Progetti",
  [T_MORE] = "Altro",
  [T_NO_PROJECTS] = "Nessun progetto",
  [T_SETUP_ON_PHONE] = "Configura dal telefono",
  [T_TODAY_FMT] = "Oggi %s",
  [T_RUNNING_TODAY_FMT] = "In corso · oggi %s",
  [T_SINCE_FMT] = "dalle %s · oggi %s",
  [T_RECENT_SESSIONS] = "Sessioni recenti",
  [T_FIX_OR_DELETE] = "Correggi o elimina",
  [T_HOURS_FMT] = "%s ore",
  [T_PHONE] = "Telefono",
  [T_SYNCED] = "Sincronizzato",
  [T_SENDING_FMT] = "Invio %d...",
  [T_OFFLINE] = "Offline",
  [T_OFFLINE_PENDING_FMT] = "Offline · %d da inviare",
  [T_STOP_NOW] = "Ferma ora",
  [T_STOP_AT] = "Fermato alle...",
  [T_EDIT_START] = "Modifica inizio",
  [T_EDIT_END] = "Modifica fine",
  [T_CANCEL_TIMER] = "Annulla timer",
  [T_START_NOW] = "Avvia ora",
  [T_STARTED_AT] = "Avviato alle...",
  [T_DELETE] = "Elimina",
  [T_TITLE_STOPPED_AT] = "Fermato alle",
  [T_TITLE_STARTED_AT] = "Iniziato alle",
  [T_TITLE_START] = "Inizio",
  [T_TITLE_END] = "Fine",
  [T_NO_SESSIONS] = "Nessuna sessione",
  [T_OLDER_ON_PHONE] = "Le vecchie sono sul telefono",
  [T_TODAY] = "Oggi",
  [T_YESTERDAY] = "Ieri",
  [T_REMOVED] = "(rimosso)",
  [T_IDLE_FMT] = "Fermo · oggi %s",
  [T_ADJUSTED_FMT] = "Corretto a\n%s %s",
  [T_SUMMARY] = "Riepilogo",
  [T_SUMMARY_SUB] = "Ore e importi",
  [T_THIS_MONTH] = "Questo mese",
  [T_THIS_PERIOD] = "Periodo attuale",
  [T_CREATE] = "Crea...",
  [T_TITLE_NEW_START] = "Inizio sessione",
  [T_TITLE_NEW_END] = "Fine sessione",
  [T_Q_ADD] = "Aggiungere una sessione a",
  [T_OVERLAP] = "Si sovrappone a un'altra sessione: non aggiunta",
  [T_Q_START] = "Avviare",
  [T_Q_SWITCH] = "Passare a",
  [T_STOPS_FMT] = "Ferma %s",
};

static const char *const DAYS_EN[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *const DAYS_IT[7] = { "Dom", "Lun", "Mar", "Mer", "Gio", "Ven", "Sab" };

static bool s_italian;

static void apply(LangSetting setting) {
  if (setting == LANG_AUTO) {
    s_italian = strncmp(i18n_get_system_locale(), "it", 2) == 0;
  } else {
    s_italian = setting == LANG_IT;
  }
}

void i18n_init(void) {
  apply(persist_exists(P_LANG) ? (LangSetting)persist_read_int(P_LANG) : LANG_AUTO);
}

void i18n_set(LangSetting setting) {
  persist_write_int(P_LANG, setting);
  apply(setting);
}

const char *tr(TextId id) {
  return (s_italian ? IT : EN)[id];
}

bool i18n_is_italian(void) { return s_italian; }

const char *tr_weekday(int wday) {
  return (s_italian ? DAYS_IT : DAYS_EN)[wday % 7];
}
