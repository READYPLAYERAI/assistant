# Plan: Assistant PocketBase backend (Phase A — schema + harness)

- **Created**: 2026-12-06 16:00
- **Revised**: 2026-12-06 16:20 (v2, after design review)
- **Slug**: assistant-pocketbase-backend
- **Status**: draft (awaiting approval)

## Revision notes (v2) — what changed and why

All items below were agreed with the user in review. Rules marked **[VERIFIED]** were
probed against the real `pocketbase` 0.40.4 binary in a throwaway data dir.

1. **`rev` is now server-enforced** (was advisory). `updateRule` gains
   `&& @request.body.rev > rev`. PB rules cannot do `rev + 1` (`+` is a syntax
   error) **[VERIFIED]**, so the rule is monotonic: a client must send a `rev`
   strictly greater than the stored one. Stale writes are rejected.
   Client-side checks alone cannot catch a concurrent write from another device.
2. **Threads and messages are now deletable** (hard delete, owner-scoped
   `deleteRule`) in addition to soft delete and `archived`. Soft delete stays the
   default "delete" (sync-safe); hard delete is the explicit purge path.
   Consequence: hard deletes are invisible to delta pull, so the sync protocol
   gains an **id-sweep reconciliation** (see docs section).
3. **PB-side record mutation eliminated.** PB *does* rewrite referencing rows when
   a record targeted by a `cascadeDelete: false` relation is deleted: the relation
   field is cleared **and `updated` is bumped, but `rev` is not** **[VERIFIED]**.
   Fix: (a) `devices` becomes soft-delete-only (`deleteRule: null`), (b)
   `messages.parent` becomes `cascadeDelete: true` (delete = delete subtree, no
   clearing), (c) **`threads.active_leaf` is dropped** — active leaf is per-device
   UI state, stored locally. No relation target can now be hard-deleted without
   cascading, so PB never rewrites a surviving row.
4. `LWW` explained in the docs (last-writer-wins); with (1) in place, updates are
   no longer blind LWW.
5. **API keys are enforced client-only by removing the `settings` collection from
   PocketBase entirely.** Server-side "don't sync this row" is not expressible, so
   the only real enforcement is to keep settings out of PB. App/device prefs live
   in the local SQLite mirror; secrets in the OS keychain. This also removes the
   second hard-deletable collection.
6. **Cross-thread / cross-owner `parent` is now rejected by the create rule**
   (`parent.thread = thread`) **[VERIFIED]**, including bogus parent ids. A
   `:isset` guard is required because a body that omits `parent` otherwise fails
   rule evaluation with `invalid key path` **[VERIFIED]**.
7. **Attachments are dropped for Phase A** — text only. No `attachments`
   collection, no file fields, no upload paths.
8. **Size caps added** to every unbounded text/json field (see schema). PB rejects
   oversize payloads with 400 **[VERIFIED]**.
9. **Delta pull is now exact keyset pagination**, not a `cursor - 5s` heuristic:
   `filter=(updated > "{cursor}" && updated <= "{upper}")`, `sort=updated,id`,
   `perPage=500`, paged with an `(updated,id)` tiebreak, `cursor = upper` after a
   clean page-through **[VERIFIED: the query and the tiebreak page both work]**.
10. Binary checksum / vendoring hardening: deferred (user decision, out of scope).
11. Backups: documented as a runbook section in `docs/backend.md` only; the user
    owns creating the actual backup job.

### CRITICAL correction found while probing (was wrong in v1)

**`created` and `updated` are NOT automatic.** They are ordinary `autodate` fields
that the dashboard adds to a collection template. A collection built with
`new Collection({ fields: [...] })` has **no `created`/`updated`** unless they are
declared. v1 said "do not declare them" — that would have produced a schema with
no `updated` field, making delta pull impossible (`invalid left operand "updated"
- unknown field "updated"`) and every `(owner, updated)` index would fail.
**[VERIFIED]** Every base collection in these migrations must declare:

```js
{ name: "created", type: "autodate", onCreate: true, onUpdate: false },
{ name: "updated", type: "autodate", onCreate: true, onUpdate: true },
```

## Context

The assistant repo currently has a single in-memory conversation in the Qt desktop
client. We are adding a PocketBase-backed sync layer so threads and messages can be
shared between clients (desktop now, mobile later). Decisions already made with the
user:

- **Single user** (one account in PocketBase's built-in `users` collection), but
  every row still carries an `owner` relation so the rules are owner-scoped.
- **Offline-first**: clients keep a local SQLite mirror and push/pull deltas.
  PocketBase is the source of truth; records use client-generated ids.
- **Per-device API keys**: OpenRouter keys never go through PocketBase. There is no
  `settings` collection in PB at all — keys and prefs are client-only.
- **No gateway**: clients keep calling OpenRouter directly.
- **PocketBase is dumb storage**: no `pb_hooks/`, no server-side business logic. PB
  stores rows and enforces declarative access rules. All application logic
  (titles, counters, tree navigation, soft-delete policy) is on the device.
- **Version pin**: PocketBase **0.40.4** everywhere. The VPS already runs 0.40.4; do
  not upgrade it. `/usr/bin/pocketbase` is 0.42.0 and must NOT be used. Vendor the
  0.40.4 binary from `../kst-pocketbase/pocketbase/pocketbase` into `backend/bin/`.

What PB still enforces declaratively (and therefore what the schema relies on):

- `owner` is `required: true` and the **client sends it**; the create rule checks
  `@request.body.owner = @request.auth.id`.
- `rev` is a client-set integer, `0` on create, strictly increasing on update; the
  update rule rejects `rev <= rev`, giving real optimistic concurrency.
- `messages.parent` must belong to the same thread (create rule).
- Field caps: `text.max` (characters) and `json.maxSize` (bytes) reject oversize
  payloads with 400.
- Cascade deletes: deleting a thread deletes its messages; deleting a message
  deletes its reply subtree.
- `sent_at`, `deleted_at`, `last_message_at`, `message_count` are client-managed
  values that PB only stores.

What is still a client convention (documented, not enforceable):

- Message immutability (`thread`, `role`, `sent_at`, `parent` never change after
  create).
- `last_message_at` / `message_count` correctness under concurrent appends
  (recomputed by the client on connect).
- Choosing soft delete vs hard delete.

This plan covers **Phase A only**: the backend directory, migrations, local dev
harness, a smoke test, and the design doc. It does not touch the desktop client
(Phase B) and does not deploy to the VPS.

## Files in scope

- `backend/.gitignore` — new: ignore `bin/`, `pb_data/`, `pb_public/`.
- `backend/scripts/dev.sh` — new: resolve pinned binary and run `serve`.
- `backend/scripts/setup.sh` — new: resolve binary, migrate, create superuser.
- `backend/scripts/smoke.sh` — new: self-contained API smoke test on port 18090.
- `backend/pb_migrations/1796536901_created_devices_threads.js` — new.
- `backend/pb_migrations/1796536902_created_messages.js` — new.
- `backend/pb_migrations/1796536903_added_message_tree.js` — new.
- `backend/pb_migrations/1796536904_created_memories.js` — new.
- `backend/README.md` — new: how to run locally, version pin, schema summary.
- `docs/backend.md` — new: architecture, data model, sync protocol, phasing.
- `README.md` — modify: add `backend/` and `docs/backend.md` to Contents.

## Out of scope

- **No `pb_hooks/` directory, no JS hooks, no server-side business logic.**
- **No `attachments` collection and no file uploads** (text only for Phase A).
- **No `settings` collection** — settings/keys are client-only by design.
- No changes to `desktop/` (no Qt, CMake or client code).
- No VPS deployment, systemd units, Caddy config or DNS.
- No PocketBase version upgrade, locally or on the VPS.
- No LLM gateway / server-side inference.
- No embeddings/vector search implementation (store the capped `embedding` JSON
  field only).
- No realtime client code (the schema must support it; do not build it here).
- No backup automation (documented runbook only).
- No binary checksum verification / vendoring hardening.
- Do not modify `../kst-pocketbase/` (read-only reference).

## Verified PocketBase 0.40.4 API notes (probed locally — trust these)

Probe setup: migrations + `serve --dev` + a Python API client against a temp data
dir. Everything below was observed, not assumed.

- Binary for local dev: `../kst-pocketbase/pocketbase/pocketbase` (v0.40.4).
- Migrations: `migrate((app) => { ... }, (app) => { ... })`, files named
  `<unix>_<name>.js`, applied in filename order.
  **Do not `return true`** — PB fails with `could not convert true to error`.
  Return nothing, or `return app.save(...)`.
- `new Collection({ type: "base", name, fields: [...], indexes: [...],
  listRule, viewRule, createRule, updateRule, deleteRule })` works with minimal
  plain field objects.
- **`created`/`updated` must be declared explicitly** as `autodate` fields (see
  correction above). Do not assume they exist.
- Add a field to an existing collection:
  `const c = app.findCollectionByNameOrId("messages");
   c.fields.add(new RelationField({ name: "parent", collectionId: c.id,
   maxSelect: 1, cascadeDelete: true }));
   app.save(c);`
  Remove on down: `c.fields.removeByName("parent"); app.save(c);`.
- Rules are filters. **Arithmetic is not supported**: `rev + 1` fails with
  `unexpected character '+'`. Use `@request.body.rev > rev` for monotonic CAS.
- `@request.body.<field>:isset = false` works and short-circuits, but the
  `:isset` check must be the **first** operand; a rule that references
  `@request.body.parent` when the key is absent otherwise logs
  `invalid key path - missing key "parent"` (PB then treats it as false).
- Nested relation access in rules works on create: `parent.thread = thread`
  resolves via a LEFT JOIN and correctly rejects cross-thread and bogus parent
  ids with HTTP 400 `create rule failure: sql: no rows in result set`.
- A **rule-denied PATCH returns HTTP 404** (`resource wasn't found`), not 403. A
  client must treat 404 on PATCH as "conflict or gone" and re-fetch to decide.
- A rule-denied create returns HTTP 400.
- `text.max` is enforced in **characters**; `json.maxSize` in **bytes**; both
  reject with 400.
- Deleting a record targeted by a `cascadeDelete: false` relation **clears the
  relation on referencing rows and bumps their `updated`**, without bumping
  `rev`. This is why `devices` must never be hard-deleted and `parent` cascades.
- Deleting a thread with `messages.thread` `cascadeDelete: true` deletes its
  messages (no clearing, no `updated` bump).
- List with a denied rule returns HTTP 200 and an empty `items` array (not 403).
- Keyset pagination works: `filter=(updated > "X" && updated <= "Y")`,
  `sort=updated,id`, and a `(updated > "T" || (updated = "T" && id > "I"))`
  tiebreak advances correctly.
- Accepted date format: `"2026-12-06 00:00:00.000Z"`.
- CLI: `pocketbase migrate up --dir <data> --migrationsDir <mig>`,
  `pocketbase superuser upsert <email> <password> --dir <data>`,
  `pocketbase serve --http=127.0.0.1:8090 --dir <data> --migrationsDir <mig> --dev`.

## Steps

### Step 1: Scaffold the backend harness

- **Status**: pending
- **Goal**: Create `backend/` with gitignore, dev/setup scripts and README so a
  fresh checkout can run the pinned PocketBase with migrations.
- **Files to modify**:
  - `backend/.gitignore` — new.
  - `backend/scripts/dev.sh` — new, executable.
  - `backend/scripts/setup.sh` — new, executable.
  - `backend/README.md` — new.
- **Files to read for context only**:
  - `README.md` — repo layout.
  - `desktop/README.md` — doc style.
  - `../kst-pocketbase/pocketbase/README.md` — PB run conventions.
- **Exact changes**:
  1. `backend/.gitignore` containing `bin/`, `pb_data/`, `pb_public/`.
  2. `backend/scripts/dev.sh`:
     - `set -euo pipefail`, resolve `BACKEND_DIR` from the script location.
     - Ensure `backend/bin/pocketbase` exists and is executable:
       - If `backend/bin/pocketbase` already exists, use it.
       - Else if `../kst-pocketbase/pocketbase/pocketbase` exists, `cp` it and
         `chmod +x`.
       - Else download
         `https://github.com/pocketbase/pocketbase/releases/download/v0.40.4/pocketbase_0.40.4_linux_amd64.zip`
         to a temp dir and unzip (use `unzip` if present, else
         `python3 -m zipfile -e`).
     - Print the version and assert it is `0.40.4`; exit non-zero otherwise.
     - `exec` `bin/pocketbase serve --http=127.0.0.1:8090 --dir="$BACKEND_DIR/pb_data" --migrationsDir="$BACKEND_DIR/pb_migrations" --dev`.
       Do **not** pass `--hooksDir`; there is no hooks directory.
  3. `backend/scripts/setup.sh`:
     - Same binary resolution as `dev.sh` (factor into a shared
       `backend/scripts/_pb.sh` sourced by both if cleaner).
     - Run `migrate up`.
     - Run `superuser upsert "${PB_ADMIN_EMAIL:-admin@local.test}" "${PB_ADMIN_PASSWORD:-secret12345}"`.
     - Print the next steps (start `dev.sh`, create the single user via the
       dashboard at `http://127.0.0.1:8090/_/`).
  4. `backend/README.md`: purpose, pinned version warning (do not use
     `/usr/bin/pocketbase` 0.42.0), commands (`scripts/setup.sh`,
     `scripts/dev.sh`, `scripts/smoke.sh`), where `pb_data` lives, a short
     collection table (`devices`, `threads`, `messages`, `memories` — no
     attachments, no settings), and explicit notes: "PocketBase is dumb storage:
     no hooks, all logic is client-side", "API keys never touch PocketBase",
     "`rev` is enforced by the update rule".
- **Acceptance criteria**:
  - [ ] `bash -n backend/scripts/dev.sh` and `bash -n backend/scripts/setup.sh` pass.
  - [ ] Scripts are executable (`test -x`).
  - [ ] `dev.sh` fails loudly if the binary is not 0.40.4.
  - [ ] No `--hooksDir` flag anywhere.
  - [ ] `backend/bin/` and `backend/pb_data/` are gitignored.
  - [ ] README does not claim features that do not exist yet (no attachments,
        no settings collection, no gateway).
- **Worker context**:
  - Repo root is `/home/b/Documents/data/bodan/projects/assistant`.
  - `../kst-pocketbase/pocketbase/pocketbase` is a known-good 0.40.4 binary.
  - Do not modify anything under `../kst-pocketbase/`.
  - Scripts are bash; no external deps beyond `cp`, `chmod`, `curl`, `unzip`
    or `python3`.

### Step 2: Schema migrations (devices, threads, messages, tree, memories)

- **Status**: pending
- **Goal**: Create four migrations that build the sync schema with owner-scoped
  rules, server-enforced `rev`, same-thread parents, soft delete, size caps and
  indexes.
- **Files to modify**:
  - `backend/pb_migrations/1796536901_created_devices_threads.js` — new.
  - `backend/pb_migrations/1796536902_created_messages.js` — new.
  - `backend/pb_migrations/1796536903_added_message_tree.js` — new.
  - `backend/pb_migrations/1796536904_created_memories.js` — new.
- **Files to read for context only**:
  - `../kst-pocketbase/pocketbase/pb_migrations/1790897108_created_spike_parent.js`
    — migration idiom.
- **Exact changes**:

  Shared rule strings (define once per migration file):

  ```js
  const own    = '@request.auth.id != "" && owner = @request.auth.id';
  const create = '@request.auth.id != "" && @request.body.owner = @request.auth.id'
               + ' && (@request.body.rev:isset = false || @request.body.rev = 0)';
  const update = own + ' && @request.body.rev > rev';
  ```

  Every base collection must declare these two fields (see correction above):

  ```js
  { name: "created", type: "autodate", onCreate: true, onUpdate: false },
  { name: "updated", type: "autodate", onCreate: true, onUpdate: true },
  ```

  1. **`1796536901_created_devices_threads.js`**
     - `devices` — **soft delete only, never hard-deleted**:
       - `owner` relation → users, maxSelect 1, cascadeDelete true, required true.
       - `name` text max 100.
       - `platform` select maxSelect 1, values `["linux","android","ios","macos","windows","web"]`.
       - `app_version` text max 40.
       - `last_seen_at` date.
       - `deleted_at` date.
       - `rev` number onlyInt.
       - Rules: list/view/update as above, create as above, **deleteRule null**.
       - Index: `CREATE INDEX \`idx_devices_owner\` ON \`devices\` (\`owner\`)`.
     - `threads` — archive + soft delete + hard delete:
       - `owner` relation → users, maxSelect 1, cascadeDelete true, required true.
       - `title` text max 500.
       - `model` text max 200.
       - `system_prompt` text max 65536.
       - `pinned` bool.
       - `archived` bool.
       - `last_message_at` date.
       - `message_count` number onlyInt.
       - `metadata` json maxSize 16384.
       - `deleted_at` date.
       - `rev` number onlyInt.
       - Rules: list/view/update as above, create as above,
         **deleteRule `own`** (hard delete cascades messages).
       - Indexes:
         `idx_threads_owner_updated (owner, updated)`,
         `idx_threads_owner_archived_last (owner, archived, last_message_at)`,
         `idx_threads_owner_deleted (owner, deleted_at)`.
     - Down: delete `threads`, then `devices`.
  2. **`1796536902_created_messages.js`**
     - `messages`:
       - `owner` relation → users, maxSelect 1, cascadeDelete true, required true.
       - `thread` relation → threads, maxSelect 1, cascadeDelete true, required true.
       - `device` relation → devices, maxSelect 1, cascadeDelete false.
       - `role` select maxSelect 1 required, values `["system","user","assistant","tool"]`.
       - `status` select maxSelect 1 required, values `["pending","streaming","complete","stopped","error"]`.
       - `text` text max 262144.
       - `parts` json maxSize 1048576.
       - `model` text max 200.
       - `provider` text max 50.
       - `params` json maxSize 16384.
       - `usage` json maxSize 8192.
       - `error` text max 2000.
       - `sent_at` date required true.
       - `deleted_at` date.
       - `rev` number onlyInt.
       - Rules: list/view/update as above, create as above,
         **deleteRule `own`** (hard delete removes the reply subtree).
       - Indexes:
         `idx_messages_thread_sent (thread, sent_at)`,
         `idx_messages_thread_deleted (thread, deleted_at)`,
         `idx_messages_owner_updated (owner, updated)`.
     - Down: delete `messages`.
  3. **`1796536903_added_message_tree.js`**
     - Add to `messages`: `parent` relation → messages.id, maxSelect 1,
       **cascadeDelete: true** (deleting a message deletes its subtree; this
       avoids PB clearing the field on surviving rows).
     - In the same migration, extend `messages.createRule` to enforce the tree:

       ```js
       m.createRule = create +
         ' && (@request.body.parent:isset = false' +
         ' || @request.body.parent = ""' +
         ' || parent.thread = thread)';
       ```

       The `:isset` operand must come first (see verified notes).
     - Add index `idx_messages_parent` on `messages (parent)`.
     - **Do not** add `threads.active_leaf` — active leaf is client-side state.
     - Down: restore the previous `messages.createRule`, remove the `parent`
       field and the index (`fields.removeByName`).
  4. **`1796536904_created_memories.js`**
     - `memories`:
       - `owner` relation → users, maxSelect 1, cascadeDelete true, required true.
       - `kind` select maxSelect 1 required, values `["fact","preference","instruction","event"]`.
       - `text` text max 8192 required true.
       - `source_thread` relation → threads, maxSelect 1, cascadeDelete false.
       - `source_message` relation → messages, maxSelect 1, cascadeDelete false.
       - `tags` json maxSize 4096.
       - `embedding` json maxSize 262144.
       - `confidence` number.
       - `pinned` bool.
       - `status` select maxSelect 1 required, values `["active","archived"]`.
       - `last_used_at` date.
       - `deleted_at` date.
       - `rev` number onlyInt.
       - Rules: list/view/update as above, create as above,
         **deleteRule `own`**.
       - Indexes: `idx_memories_owner_status (owner, status)`,
         `idx_memories_owner_updated (owner, updated)`.
     - Down: delete `memories`.
     - **No `attachments` collection. No `settings` collection.**
- **Acceptance criteria**:
  - [ ] `migrate up` applies all four with no errors.
  - [ ] `migrate down 4` cleanly reverts all four (run then re-up).
  - [ ] Every base collection has `created` and `updated` autodate fields
        (check `GET /api/collections` or `sqlite3 pb_data/data.db ".schema threads"`).
  - [ ] Every collection has `owner` and `rev`; threads/messages/memories also
        have `deleted_at`; devices have `deleted_at` too.
  - [ ] `devices` has `deleteRule: null`; threads/messages/memories have
        owner-scoped `deleteRule`.
  - [ ] `owner` is `required` on every collection.
  - [ ] `messages.sent_at` is required.
  - [ ] `messages.parent` is `cascadeDelete: true`.
  - [ ] There is no `active_leaf` field, no `attachments` collection and no
        `settings` collection.
  - [ ] All listed indexes exist in `sqlite3 pb_data/data.db ".indexes"`.
  - [ ] There is no `backend/pb_hooks/` directory.
- **Worker context**:
  - Use the verified API notes above. Minimal plain field objects are fine.
  - Migration filenames are fixed; do not rename them.
  - **Do not declare `created`/`updated` as anything other than the autodate
    fields shown** — omitting them breaks delta pull.
  - Use backticks inside double-quoted JS strings for index SQL, e.g.
    `"CREATE INDEX \`idx_x\` ON \`x\` (\`a\`)"`.
  - Do not `return true` from a migration callback.
  - Down migrations must be real, not empty.
  - Do not add any hook file or server-side logic.

### Step 3: Apply locally and run the smoke test

- **Status**: pending
- **Goal**: Prove the migrations and access rules work end to end against a
  throwaway data directory, with the client supplying `owner`/`rev`.
- **Files to modify**:
  - `backend/scripts/smoke.sh` — new, executable.
- **Files to read for context only**:
  - `backend/scripts/dev.sh`, `backend/scripts/setup.sh`.
- **Exact changes**:
  1. `backend/scripts/smoke.sh` must:
     - Use a temp dir (e.g. `mktemp -d`) for `pb_data`; do not touch
       `backend/pb_data`.
     - Resolve the pinned binary the same way as the other scripts.
     - Start `serve --http=127.0.0.1:18090 --dir=<tmp>/pb_data
       --migrationsDir=<backend>/pb_migrations --dev` in the background;
       trap `kill` on EXIT and remove the temp dir.
     - Wait for `/api/health`.
     - `superuser upsert smoke-admin@local.test smoke-secret-123`.
     - Authenticate as superuser at
       `POST /api/collections/_superusers/auth-with-password`.
     - Create the single user at `POST /api/collections/users/records`
       (`smoke-user@local.test` / `smoke-secret-123`).
     - Authenticate as that user; capture `userId`.
     - Create a device (`owner`, `name`, `rev: 0`).
     - Create a thread with `owner: userId`, `title: "smoke"`, `rev: 0`;
       assert it round-trips with that owner and `rev == 0`, and that the
       response has non-empty `created` and `updated`.
     - Create a thread with `owner: "someoneelse"` and assert it is rejected
       (400/403) by the create rule.
     - Create a message with `owner: userId`, `thread`, `role: "user"`,
       `status: "complete"`, `sent_at: "2026-12-06 00:00:00.000Z"`, `rev: 0`
       and **no `parent` key at all**; assert 200.
     - Create a second message with `parent` = first message id in the same
       thread; assert 200.
     - Create a message in a **different** thread with `parent` = first message
       id; assert rejected (400/403/404).
     - `PATCH` the message with a new `text` and `rev: 1`; assert `rev == 1`.
     - `PATCH` the same message again with `rev: 1` (stale); assert rejected
       with 404, and `GET` it back to assert the text and `rev` did not change.
     - `PATCH` with `rev: 2`; assert 200.
     - `POST` a message with `text` of 262145 chars; assert 400 (text cap).
     - `POST` a message with `parts` larger than 1 MiB; assert 400 (json cap).
     - List messages filtered by `owner` and assert `totalItems >= 2`.
     - Soft-delete the second message (`PATCH deleted_at`, `rev: 3`), assert the
       `deleted_at = ""` filter no longer returns it.
     - Create a memory with `owner: userId`, `kind: "fact"`, `text: "smoke"`,
       `status: "active"`, `rev: 0`; assert owner-scoped list returns it.
     - Assert an unauthenticated list returns HTTP 200 with `totalItems == 0`.
     - Assert `DELETE` on the device returns 404 (deleteRule null).
     - Assert a hard `DELETE` on the thread returns 204 and that a subsequent
       `filter=(thread="<id>")` message list returns `totalItems == 0`
       (cascade works).
     - Assert the keyset query works:
       `filter=(updated>"2026-01-01 00:00:00.000Z" && updated<="2030-01-01 00:00:00.000Z")&sort=updated,id&perPage=1`
       returns 200, and a `(updated > T || (updated = T && id > I))` page-2
       query returns a different record.
     - Assert no `ERROR` line appears in the captured server log except for the
       deliberately-rejected requests.
     - Print `SMOKE PASS` and exit 0; on any assertion failure print the
       response body and exit non-zero.
     - Use `python3 -c` / a heredoc python script for JSON parsing and URL
       encoding (no `jq` dependency). Filters **must** be URL-encoded — raw
       spaces in the query string make the request invalid.
  2. Run `backend/scripts/smoke.sh` and iterate until it passes. If a
     migration is wrong, fix the relevant file from Step 2 and re-run.
- **Acceptance criteria**:
  - [ ] `bash -n backend/scripts/smoke.sh` passes.
  - [ ] `backend/scripts/smoke.sh` exits 0 and prints `SMOKE PASS`.
  - [ ] The temp data dir is removed on exit.
  - [ ] `backend/pb_data/` is untouched by the smoke test.
  - [ ] Spoofed-owner create is rejected.
  - [ ] Cross-thread `parent` is rejected.
  - [ ] Stale `rev` write is rejected and does not land.
  - [ ] Oversize `text` and `parts` are rejected.
  - [ ] Device hard delete is rejected; thread hard delete cascades messages.
  - [ ] `created`/`updated` are present on created records.
  - [ ] No migration errors in the captured server log.
- **Worker context**:
  - The smoke test is the source of truth for "done". Do not weaken
    assertions to make it pass; fix the schema instead.
  - Port 18090 is free; do not use 8090 (may be in use).
  - On 0.40.4, a list with a denied rule is HTTP 200 + empty items, not 403;
    a rule-denied **PATCH** is 404; a rule-denied create is 400.
  - A body that omits `parent` is legal only because of the `:isset` guard —
    if the smoke test fails there, the create rule is wrong, not the payload.

### Step 4: Design doc and root README

- **Status**: pending
- **Goal**: Document the architecture, schema and sync protocol so the desktop
  client (Phase B) can be built against a stable contract.
- **Files to modify**:
  - `docs/backend.md` — new.
  - `README.md` — modify Contents list.
- **Files to read for context only**:
  - `backend/README.md`, `backend/pb_migrations/*.js`.
- **Exact changes**:
  1. `docs/backend.md` with sections:
     - Goals and non-goals (single user, offline-first, per-device keys, no
       gateway, **PocketBase is dumb storage**).
     - Version pin (0.40.4) and why `/usr/bin/pocketbase` is not used.
     - Collection table: `devices`, `threads`, `messages`, `memories` — purpose,
       key fields, and the explicit note that **there is no `attachments`
       collection and no `settings` collection**.
     - Auth and API rules:
       - owner-scoped read/update; client sends `owner`; create rule checks
         `@request.body.owner`;
       - `rev` is **server-enforced** monotonic CAS (`@request.body.rev > rev`);
         every update — including soft delete and resurrect — must increment
         `rev`; a rejected update returns **404**, so clients treat 404 on PATCH
         as conflict-or-gone and re-fetch;
       - soft delete via `deleted_at` is the default "delete"; hard delete is
         allowed on threads/messages/memories (owner-scoped) and cascades
         (thread → messages, message → reply subtree);
       - `devices` is soft-delete-only and must never be hard-deleted;
       - why: deleting a target of a `cascadeDelete: false` relation makes PB
         clear the field and bump `updated` without bumping `rev`.
     - "No server logic" contract: no hooks; client owns ids, `rev`, soft-delete
       policy, counters, titles and message immutability (immutability is a
       convention, not enforced).
     - Field caps table (text chars, json bytes) and that PB returns 400 when
       exceeded; clients validate before writing.
     - Sync protocol:
       - client-generated 15-char `[a-z0-9]` ids → idempotent creates;
       - local SQLite mirror + outbox;
       - **delta pull = exact keyset pagination**:
         `filter=(updated > "{cursor}" && updated <= "{upper}")&sort=updated,id&perPage=500`,
         page with the `(updated > T || (updated = T && id > I))` tiebreak,
         then `cursor = upper`; `upper` is the server time captured at pull
         start; rows changed after `upper` arrive next round. No overlap window,
         no duplicates, no missed rows. Explain why a `cursor - 5s` heuristic is
         worse (missed rows during pagination, duplicated work).
       - realtime SSE for latency; delta pull on reconnect (no replay buffer);
         de-duplicate by `(id, updated)`;
       - **id-sweep reconciliation** for hard deletes (invisible to delta pull):
         on connect, `GET /api/collections/<c>/records?fields=id&perPage=500`
         per collection, diff against local ids, delete local rows that vanished;
       - soft deletes via `deleted_at`;
       - messages append-only; threads/memories last-writer-wins *guarded by the
         `rev` CAS*; on conflict, pull the row and re-apply;
       - streaming assistant rows use `status`; counters (`message_count`,
         `last_message_at`) are recomputed by the client on connect rather than
         trusted, because concurrent appends cannot be merged by LWW.
     - Message tree: `parent`; delete = subtree delete; soft delete keeps the
       tree; context assembly walks up from the active leaf, which is
       **client-side state** (per device, local SQLite) — it is deliberately not
       synced so PB never has to rewrite a thread row.
     - Secrets: keys stay in the OS keychain; **never** in PB; there is no
       settings collection so there is no sync path for them.
     - Backups & ops (runbook only): stop-free snapshot via
       `sqlite3 pb_data/data.db ".backup '<path>'"`, copy offsite, restore by
       swapping `pb_data`; note this is user-owned and not automated here.
     - Phasing: A schema (this plan), B desktop sync, C memories/context,
       D gateway only if mobile needs it (currently rejected).
     - Open questions / deferred (embeddings, multi-user, attachment support,
       binary checksum hardening).
  2. Root `README.md`: add `backend/` to the Contents list with a one-line
     description, and link `docs/backend.md`.
- **Acceptance criteria**:
  - [ ] Doc matches the actual migrations (field names, caps, rule behaviour).
  - [ ] Doc states PocketBase is dumb storage with no hooks.
  - [ ] Doc states the gateway is intentionally not built.
  - [ ] Doc states per-device keys and that they are never synced, with no
        settings collection.
  - [ ] Doc states `rev` is server-enforced and that a rejected update is 404.
  - [ ] Doc states hard delete is allowed on threads/messages/memories and
        devices are soft-delete-only.
  - [ ] Doc documents the exact keyset delta-pull query and the id-sweep.
  - [ ] Root README lists `backend/`.
- **Worker context**:
  - Keep the doc factual; no aspirational features that are not in the schema.
  - Use the exact collection/field names from the migrations.
