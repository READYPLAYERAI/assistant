# Plan: Desktop SQLite store + multiple chat histories

- **Created**: 2026-12-10 09:17
- **Slug**: desktop-sqlite-chat-history
- **Status**: draft

## Context

The desktop client currently keeps exactly one conversation in an in-memory `QJsonArray` and
throws it away on exit. This change gives it a local SQLite store and a thread sidebar so it can
hold multiple conversations, switch between them, archive them and delete them, with history
surviving restarts.

Everything is plain text. No memories, no search, no pin, no rename, no markdown, no sync, no
backend code. The schema deliberately mirrors the PocketBase plan
(`docs/plans/PLAN-20261206-1600-assistant-pocketbase-backend.md`) — same table/field names,
client-generated 15-char ids, `owner`/`rev`/`created`/`updated`, ISO-8601 UTC timestamps — so the
offline-first sync layer can be plugged in later without migrating the UI or rewriting the store.

Semantics the user asked for explicitly:

- **Delete means delete**: a hard `DELETE` of the thread row and its messages (FK cascade).
  No soft delete, no tombstone, no recovery.
- **Archive means archive**: `threads.archived = 1`; the thread is hidden from the normal list and
  can be shown/unarchived.

## Files in scope

- `desktop/src/ChatStore.h` — new: record structs + SQLite store interface.
- `desktop/src/ChatStore.cpp` — new: schema creation/migration, CRUD, id/timestamp helpers.
- `desktop/tests/ChatStoreTest.cpp` — new: QtTest coverage for the store.
- `desktop/src/MainWindow.h` — new members/slots for sidebar, active thread and stream target.
- `desktop/src/MainWindow.cpp` — sidebar layout, thread lifecycle, history rendering, persistence
  hooks around send/stream/stop/error.
- `desktop/CMakeLists.txt` — link `Qt6::Sql`, add the test target + `ctest`.
- `desktop/README.md` — document storage location, thread behaviour, delete/archive semantics.

## Out of scope

- No memories, `memories` table, or memories UI.
- No search, pin, rename, drag-reorder, or folders.
- No markdown/HTML rendering — transcript stays plain text.
- No message tree/branch/regenerate/edit UI. Messages are linear; `parent` is stored as the
  previous message id for future use only.
- No settings collection/dialog changes: the API key/model/remember row stays exactly as it is,
  and settings remain in `config.ini`.
- No PocketBase client, HTTP sync, outbox, device id, realtime, or any `backend/` changes.
- No soft delete, `deleted_at`, per-message delete UI, or undo.
- No `backend/`, `docs/backend.md`, or mobile work.
- No dependency bumps beyond adding the already-installed Qt6 `Sql`/`Test` modules.
- Do not modify `OpenRouterClient.*`, `Settings.*`, `main.cpp`, or the `.desktop` file.

## Data model (both steps use this exactly)

Database file: `QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
"/assistant.db"` (resolves to `~/.local/share/assistant/assistant/assistant.db`).
Open with `PRAGMA foreign_keys = ON`, `PRAGMA journal_mode = WAL`,
`PRAGMA busy_timeout = 5000`. Use `PRAGMA user_version` for schema versioning (v1 now).

```sql
CREATE TABLE threads (
  id              TEXT PRIMARY KEY,
  owner           TEXT NOT NULL DEFAULT 'local',
  title           TEXT NOT NULL DEFAULT '',
  model           TEXT NOT NULL DEFAULT '',
  archived        INTEGER NOT NULL DEFAULT 0,
  message_count   INTEGER NOT NULL DEFAULT 0,
  last_message_at TEXT NOT NULL,
  created         TEXT NOT NULL,
  updated         TEXT NOT NULL,
  rev             INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX idx_threads_list    ON threads(archived, last_message_at DESC);
CREATE INDEX idx_threads_updated ON threads(updated);

CREATE TABLE messages (
  id         TEXT PRIMARY KEY,
  owner      TEXT NOT NULL DEFAULT 'local',
  thread_id  TEXT NOT NULL REFERENCES threads(id) ON DELETE CASCADE,
  parent     TEXT REFERENCES messages(id) ON DELETE CASCADE,
  role       TEXT NOT NULL,
  status     TEXT NOT NULL,
  text       TEXT NOT NULL DEFAULT '',
  model      TEXT NOT NULL DEFAULT '',
  error      TEXT NOT NULL DEFAULT '',
  sent_at    TEXT NOT NULL,
  created    TEXT NOT NULL,
  updated    TEXT NOT NULL,
  rev        INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX idx_messages_thread  ON messages(thread_id, sent_at);
CREATE INDEX idx_messages_updated ON messages(updated);
```

Timestamps are TEXT in PocketBase wire format, UTC, millisecond precision:
`yyyy-MM-dd HH:mm:ss.zzz` + `"Z"` (e.g. `2026-12-10 09:17:42.123Z`).
Ids are 15 chars from `[a-z0-9]` (PocketBase style), generated with `QRandomGenerator::global()`.

Record structs (no Qt containers inside the structs beyond QString where noted):

```cpp
struct ThreadRecord {
    QString id, title, model, lastMessageAt, createdAt, updatedAt;
    bool archived = false;
    int messageCount = 0;
    int rev = 0;
};

struct MessageRecord {
    QString id, threadId, parentId, role, status, text, model, error, sentAt, createdAt, updatedAt;
    int rev = 0;
};
```

`role` ∈ `system | user | assistant | tool`. `status` ∈
`pending | streaming | complete | stopped | error`. `owner` is always the literal `local` in this
pass and is not exposed in the structs.

## Steps

### Step 1: SQLite store (data layer only)

- **Status**: pending
- **Goal**: Add a tested `ChatStore` that owns the SQLite schema and all thread/message CRUD,
  with no UI changes.
- **Files to modify**:
  - `desktop/src/ChatStore.h` — new.
  - `desktop/src/ChatStore.cpp` — new.
  - `desktop/tests/ChatStoreTest.cpp` — new.
  - `desktop/CMakeLists.txt` — link `Qt6::Sql`; add test target and `add_test`.
- **Files to read for context only**:
  - `desktop/src/Settings.cpp` — `QStandardPaths` usage and code style.
  - `docs/plans/PLAN-20261206-1600-assistant-pocketbase-backend.md` — the schema this mirrors.
- **Exact changes**:
  1. `ChatStore` is a non-copyable class (not a singleton) holding one named `QSqlDatabase`
     connection. Constructor takes an optional connection name (default
     `"assistant_chat_store"`); unique names let tests create several stores.
  2. Public API (exact names):
     ```cpp
     class ChatStore {
     public:
         explicit ChatStore(QString connectionName = QStringLiteral("assistant_chat_store"));
         ~ChatStore();
         bool open(const QString &databasePath, QString *error = nullptr);
         bool isOpen() const;
         QString lastError() const;
         QString databasePath() const;

         QVector<ThreadRecord> listThreads(bool includeArchived) const;
         std::optional<ThreadRecord> thread(const QString &id) const;
         QString createThread(const QString &model);          // returns new id, "" on failure
         bool renameThread(const QString &id, const QString &title);
         bool setThreadModel(const QString &id, const QString &model);
         bool setThreadArchived(const QString &id, bool archived);
         bool deleteThread(const QString &id);                 // hard DELETE, messages cascade
         bool touchThread(const QString &id);                  // recompute counters + updated/rev

         QVector<MessageRecord> messages(const QString &threadId) const;
         std::optional<MessageRecord> message(const QString &id) const;
         QString createMessage(const QString &threadId, const QString &role,
                               const QString &status, const QString &text,
                               const QString &model, const QString &parentId = {});
         bool updateMessageText(const QString &id, const QString &text);      // bumps rev/updated
         bool setMessageStatus(const QString &id, const QString &status,
                               const QString &error = {});
         bool deleteMessage(const QString &id);                // kept internal/simple, not in UI

     private:
         // ensureSchema(), exec helpers, newId(), nowUtc(), updateThreadCounters()
     };
     ```
  3. Behaviour:
     - `open()` creates parent directories, opens the connection, applies pragmas, and creates the
       schema if `user_version < 1`, then sets `user_version = 1`. Reopening an existing db must
       preserve data. A failed open returns false and fills `error`; `lastError()` repeats it.
     - `listThreads(false)` returns unarchived threads ordered by `last_message_at DESC, id ASC`;
       `listThreads(true)` returns all threads in the same order. Archived threads are not
       special-cased beyond the flag.
     - `createThread(model)` inserts an empty unarchived thread: `title = ""`,
       `message_count = 0`, `last_message_at = created = updated = now`, `rev = 0`.
     - `renameThread` sets `title`, bumps `rev` and `updated`.
     - `setThreadModel` sets `model`, bumps `rev` and `updated`.
     - `setThreadArchived` sets the flag, bumps `rev` and `updated`.
     - `deleteThread` runs `DELETE FROM threads WHERE id = :id`; messages disappear via FK cascade.
     - `createMessage` sets `parent` to `parentId` (empty → NULL), `owner = 'local'`,
       `created = updated = sent_at = now`, `rev = 0`, and calls the thread-counter update.
     - `updateMessageText` / `setMessageStatus` bump `rev` and `updated` and refresh the owning
       thread's counters.
     - Thread counters are always recomputed in SQL after message writes:
       `message_count = (SELECT COUNT(*) FROM messages WHERE thread_id = ...)` and
       `last_message_at = (SELECT MAX(sent_at) ...)`, then thread `updated = now`, `rev = rev + 1`.
     - Use prepared `QSqlQuery`s; never string-concatenate user text into SQL.
     - `nowUtc()` returns `QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm:ss.zzz") +
       "Z"`. `newId()` returns 15 lowercase alphanumerics.
  4. `CMakeLists.txt`: `find_package(Qt6 REQUIRED COMPONENTS Widgets Network Sql Test)`;
     `target_link_libraries(assistant PRIVATE Qt6::Widgets Qt6::Network Qt6::Sql)`; add
     `ChatStore.cpp` to the app sources; `enable_testing()`; add executable
     `assistant_chatstore_test` from `tests/ChatStoreTest.cpp` + `src/ChatStore.cpp` linking
     `Qt6::Sql Qt6::Test`, plus `add_test(NAME chatstore COMMAND assistant_chatstore_test)`.
     Tests must not require a display (`QTEST_GUILESS_MAIN`).
  5. `ChatStoreTest.cpp` cases (each with its own `QTemporaryDir` + unique connection name):
     - schema creation + reopen preserves a created thread;
     - `createThread` produces a 15-char `[a-z0-9]` id and `rev == 0`;
     - two threads list newest-first after touching them in order;
     - `setThreadArchived(true)` removes it from `listThreads(false)` but not
       `listThreads(true)`, and unarchive restores it;
     - `renameThread` persists the title and increments `rev`;
     - `createMessage` + `messages()` return messages in `sent_at` order, with `parent` set to the
       supplied previous id;
     - `updateMessageText` persists text, bumps `rev`, and updates thread counters;
     - `deleteThread` removes the thread and all its messages (cascade verified directly);
     - `open()` on an existing path does not lose rows.
- **Acceptance criteria**:
  - [ ] `cmake -S desktop -B desktop/build && cmake --build desktop/build -j"$(nproc)"` succeeds.
  - [ ] `ctest --test-dir desktop/build --output-on-failure` passes (all ChatStore tests green).
  - [ ] No UI files are modified in this step.
  - [ ] Schema SQL matches the data model above exactly (tables, columns, defaults, indexes).
  - [ ] `deleteThread` is a hard delete and cascades to messages.
  - [ ] No `deleted_at` column, no memories table, no network code.
- **Worker context**:
  - Repo root: `/home/b/Documents/data/bodan/projects/assistant`.
  - C++17, Qt 6.12, Qt6::Sql and the `libqsqlite.so` driver are installed.
  - `QStandardPaths::AppDataLocation` under the app name `assistant` resolves to
    `~/.local/share/assistant/assistant`.
  - Match the existing code style: 4 spaces, `QStringLiteral`, `tr()` only in UI classes, no
    exceptions, `QString *error` out-params rather than throwing.
  - Do not use `QSqlDatabase::addDatabase` with a fixed name in tests — pass a unique connection
    name. Remove the connection in `~()`, and call `QSqlDatabase::removeDatabase` only after all
    `QSqlQuery` objects are destroyed.
  - Do not spawn subagents or invoke `pi`.

### Step 2: Thread sidebar + persistence in MainWindow

- **Status**: pending
- **Goal**: Wire `ChatStore` into the main window: create/switch/archive/delete threads, render
  stored history, and persist every user/assistant message and stream state.
- **Files to modify**:
  - `desktop/src/MainWindow.h` — add `ChatStore`, sidebar widgets, active-thread/stream state and
    slots.
  - `desktop/src/MainWindow.cpp` — rework layout + message flow around the store.
- **Files to read for context only**:
  - `desktop/src/MainWindow.cpp` — current layout and streaming flow.
  - `desktop/src/OpenRouterClient.h` — signals and `sendChat(apiKey, model, messages)` shape.
  - `desktop/src/ChatStore.h` — the API from Step 1.
  - `desktop/src/Settings.h` — API key/model/remember accessors.
- **Exact changes**:
  1. Layout: replace the central `QVBoxLayout` root with a horizontal `QSplitter`.
     - Left pane (~240 px, non-collapsible): a `QPushButton` "New chat", a `QListWidget` of
       threads, and a `QCheckBox` "Show archived" pinned at the bottom.
     - Right pane: the existing settings row, transcript, and input row, unchanged in content.
     - Splitter stretch factors `0` (left) / `1` (right); sizes `{240, 660}`.
  2. Startup:
     - Construct `ChatStore`, open the default database path; on failure show a status-bar error
       and disable sending (do not crash).
     - Delete unarchived threads that have `message_count == 0` (cleanup of abandoned New Chat
       clicks).
     - Select the most recent unarchived thread (if any), load its messages into the transcript,
       set `m_modelEdit` to its `model` when non-empty.
     - If there are no threads, leave the transcript on its placeholder and keep the UI usable.
  3. Sidebar behaviour:
     - `New chat` creates a thread with `model = m_modelEdit->text().trimmed()` (or the default
       model), selects it, clears the transcript, and focuses the input.
     - List items show `title` (fallback `"New chat"`), with the ISO timestamp as tooltip.
       Selecting an item loads that thread's messages and model. Reload the list after every
       mutation.
     - `Show archived` toggles `listThreads(includeArchived)`; while checked, archived threads are
       selectable and can be unarchived.
     - Context menu: `Archive` / `Unarchive` and `Delete`. `Delete` asks
       `QMessageBox::question` ("Delete this chat? This cannot be undone."); on confirm, cancel a
       stream if it targets this thread, hard-delete via `deleteThread`, clear the transcript if it
       was active, and select the next most recent thread or empty state.
     - Archiving the active stream target cancels the stream first (same reasoning).
  4. Sending:
     - If there is no active thread, create one first (so Send works from the empty state).
     - Persist the user message with `status = complete`; auto-title the thread from the first
       user message when `title` is empty: collapse whitespace, truncate to 60 chars, append `…`
       when truncated. Save the current model into the thread with `setThreadModel(id, model)`.
     - Build the OpenRouter request from the thread's stored messages (roles
       `system|user|assistant`, non-empty `text`, ascending `sent_at`) instead of `m_messages`.
     - Create an assistant placeholder message with `status = pending` (switch to `streaming` on
       `streamStarted`), empty text, `parent` = the user message id.
     - Keep `m_streamThreadId` and `m_streamMessageId` so the reply always lands in the thread it
       started in, even if the user switches threads mid-stream.
  5. Streaming/persistence:
     - `onContentDelta`: append to the in-memory buffer; if the streaming thread is the active
       thread, append to the transcript; persist with `updateMessageText` on each delta.
     - `onStreamFinished`: persist the full text (`complete`) or partial text (`stopped` when
       `m_stopRequested`); if the active thread matches, append the same `\n` separator and
       `[stopped]` marker the current code uses; refresh the sidebar (title/counters/order).
     - `onStreamFailed`: on `Cancelled`, persist partial text + `stopped` as today; otherwise
       persist `status = error` and the message in `error`, and render `[error] …` in the
       transcript if this thread is active. Refresh the sidebar.
     - Only one stream may run at a time; keep Send/input disabled while streaming, but thread
       switching, New chat, archive and delete stay enabled (delete/archive of the stream target
       cancels the stream as above).
     - When switching to a thread while a stream is running, render the stored state (placeholder
       shows the partial text already persisted).
  6. Rendering: keep plain text formatting exactly as the current app
     (`"\nYou:\n<text>\n\nAssistant:\n<reply>\n"`). Rebuild the transcript from
     `ChatStore::messages()` on thread selection; do not use `m_messages` for history any more.
     Remove the `m_messages` member.
  7. Do not change `OpenRouterClient`, `Settings`, or the settings-row widgets.
- **Acceptance criteria**:
  - [ ] Build succeeds; existing smoke build `./desktop/build/assistant` starts and shows the
        sidebar.
  - [ ] New chat → send → restart app → thread and messages are still present and selected.
  - [ ] Two threads keep independent histories and models; switching renders the correct history.
  - [ ] Sidebar order follows last activity; first user message produces a 60-char max title.
  - [ ] Archive hides from the normal list; "Show archived" reveals it; unarchive restores it.
  - [ ] Delete asks for confirmation, permanently removes the thread and its messages, and selects
        the next thread (or empty state).
  - [ ] Switching threads during a reply does not redirect the stream; the reply is stored in the
        originating thread and is visible when switching back.
  - [ ] Stop persists `stopped` with the partial text; failures persist `error` with the message.
  - [ ] Plain text only; no markdown, memories, search, pin, rename UI, or soft delete.
  - [ ] No network/backend files touched.
- **Worker context**:
  - Keep the existing settings row and its `saveSettings()` wiring untouched.
  - `OpenRouterClient::sendChat` takes a `QJsonArray` of `{role, content}` objects; build it from
    `ChatStore::messages()`.
  - Use `QListWidget` items with `Qt::UserRole` = thread id for lookup. Store the id on the item,
    never index into a stale vector.
  - Include `<QMessageBox>`, `<QSplitter>`, `<QListWidget>`, `<QCheckBox>`, `<QPushButton>`.
  - `ChatStore` is a value member of `MainWindow` (not a pointer); guard every call with
    `isOpen()`.
  - No subagents, no `pi` subprocess, no files outside the list.

### Step 3: Docs + verification

- **Status**: pending
- **Goal**: Document the new persisted multi-thread behaviour and verify the release build and
  tests from a clean configure.
- **Files to modify**:
  - `desktop/README.md` — update the feature description, storage section, thread behaviour and
    delete/archive semantics.
  - `README.md` — update the one-line desktop description if it still says "single conversation".
- **Files to read for context only**:
  - `desktop/README.md`, `README.md`.
  - `desktop/src/ChatStore.h`, `desktop/src/MainWindow.cpp` — for accurate docs.
- **Exact changes**:
  1. `desktop/README.md`:
     - Replace "keeps a single conversation" with the multi-thread, persisted-history description.
     - Add a **Data** section: database path
       `~/.local/share/assistant/assistant/assistant.db` (SQLite/WAL), what is stored
       (`threads`, `messages`), and that the DB is created automatically.
     - Add a **Chats** section: New chat, switching, auto-titles from the first user message,
       archive/unarchive, delete (permanent, cascades to messages), "Show archived".
     - State explicitly: no sync/backend yet, no memories, no search, plain text only.
     - Mention `ctest --test-dir build` for the store tests.
  2. Root `README.md`: update the `desktop/` bullet to mention persisted multi-thread history.
  3. Verification (run, do not just claim):
     - `rm -rf desktop/build && cmake -S desktop -B desktop/build -DCMAKE_BUILD_TYPE=Release`
     - `cmake --build desktop/build -j"$(nproc)"`
     - `ctest --test-dir desktop/build --output-on-failure`
     - Confirm no changes to `desktop/src/OpenRouterClient.*`, `desktop/src/Settings.*`,
       `desktop/src/main.cpp`, or anything under `backend/` (there is none).
- **Acceptance criteria**:
  - [ ] Clean configure + build succeeds.
  - [ ] `ctest` passes.
  - [ ] README files match the implemented behaviour and paths (no aspirational features).
  - [ ] Only the two README files changed in this step.
- **Worker context**:
  - Keep docs factual and terse; match the existing README tone.
  - Do not document memories, sync, attachments, markdown, search, pin, or rename.
