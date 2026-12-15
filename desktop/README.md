# assistant (desktop)

A minimal desktop chat client for [OpenRouter](https://openrouter.ai), written in C++17 with Qt 6 Widgets and the KF6 frameworks (KXmlGui, KConfigWidgets, KCoreAddons, KWidgetsAddons, KColorScheme). It targets KDE Plasma on Linux and renders an IRC-style transcript. It keeps multiple chat threads persisted locally in SQLite, with streaming replies.

## Screenshots

![Main window: thread sidebar, IRC transcript and a tool call](../docs/screenshots/main-window.png)

![Archived chats revealed in the sidebar](../docs/screenshots/archived-chats.png)

![Configure dialog with the OpenRouter, web search and filesystem settings](../docs/screenshots/configure.png)

## Requirements

On Arch Linux, install the Arch packages `qt6-base` (Widgets, Network, Sql and the SQLite driver), `kconfig`, `kconfigwidgets`, `kcoreaddons`, `kxmlgui`, `kwidgetsaddons`, `kcolorscheme`, `ki18n`, `qt6-webengine` and `kwallet`, plus `cmake` and `g++`. `ctest` comes from CMake. No QML or `qt6-declarative` is needed. The calculator and unit converters are compiled into the app; the currency converter uses the already-required Qt Network stack and needs internet access, but no API key and no extra package. The build requires CMake ≥ 3.21 and a C++17 toolchain. Qt WebEngine pulls in Chromium at runtime, which powers the embedded browser used for web search.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

## Run

```sh
./build/assistant
```

## API key

Get a key at <https://openrouter.ai/keys>. Open `Settings → Configure assistant…` (or `Ctrl+,`) and paste the key into the masked field, choose a model and optionally enable "Remember key". If "Remember key" is left unchecked the key stays in memory for the session only. If it is checked the key is persisted (see Config below).

## Config

The configuration file lives at `~/.config/assistant/assistant/config.ini`. It uses the keys `api/model` and `api/rememberKey`, and `api/key` only when "Remember key" is enabled. Permissions are forced to `600` (owner read/write). When "Remember key" is checked the key is kept in KWallet (folder `assistant`, entry `openrouter-api-key`); when it is unchecked the key stays in memory for the session only. When no wallet is available the key falls back to plain text in `config.ini` with mode `600` and the app shows a warning in the configure dialog; set `ASSISTANT_KEYRING=off` to force that fallback. Settings are migrated automatically from the old `~/.config/llmchat/` location the first time the renamed app starts. Window size and splitter position are stored separately by KXmlGui/KConfig in `~/.config/assistantrc`.

## Data

Chat history is stored in SQLite at `~/.local/share/assistant/assistant/assistant.db` (WAL mode). The file and its parent directory are created automatically on first launch, and history survives restarts.

- `threads` — title, model, archived flag, message count, timestamps.
- `messages` — role, status, text, model, error, timestamps.

## Model

The configured model is the default for new chats, and each thread stores its own model; opening a thread restores that thread's model. The model defaults to `~deepseek/deepseek-flash-latest`. OpenRouter requires the leading `~` for alias model ids; without it the API returns HTTP 400 "not a valid model ID". The model field accepts any OpenRouter model id.

## Web search

When web search is enabled, the model can call two tools:

- `web_search(query, num_results?, fetch_content?)` — search the web and return ranked titles, links and snippets; `num_results` defaults to the configured count and `fetch_content` also fetches the readable text of each page.
- `fetch_page(url)` — fetch one absolute `http(s)` URL and return its readable Markdown.

Results come from [Kagi](https://kagi.com) and require a paid Kagi account plus a one-time sign-in. Configure it under `Settings → Configure assistant…` → *Web search*: toggle **Enable web search tools**, pick the **Provider** (Kagi), set **Results per search**, toggle **Fetch page content with search results**, then use **Sign in to Kagi…** and **Test search**.

The session lives in the app's own browser profile at `~/.local/share/assistant/assistant/web-profile` (override with `ASSISTANT_PROFILE_DIR`); delete that directory to sign out. Search runs in an embedded Chromium — no external browser and no Node — and the browser starts lazily on the first message.

The same operations are available from the terminal:

```sh
./build/assistant --probe-search "query" -n 3
./build/assistant --probe-search "query" -n 2 --content
./build/assistant --probe-content https://example.com
```

Exit code `0` means success and `1` means failure; set `ASSISTANT_NO_LOGIN=1` to suppress the sign-in window in scripts. If Chromium's sandbox cannot start, try `QTWEBENGINE_CHROMIUM_FLAGS="--no-sandbox"`.

## Filesystem tools

When filesystem tools are enabled, the model can call four read-only tools:

- `list_dir(path, depth?)` — list a directory (default depth 1, maximum 3), showing sizes and including hidden entries; it does not descend into pruned directories.
- `read_file(path, offset?, limit?)` — read UTF-8 text by line, default limit 2000 lines, stopping at 50 KiB; it refuses binary files and files larger than 5 MiB.
- `glob(pattern, path?, max?)` — a find(1) `-name` glob such as `*.cpp`, default maximum 500 results.
- `grep(pattern, path?, glob?, max?, regex?, ignore_case?)` — GNU grep, fixed-string by default, default maximum 200 matches, returning results as `path:line:text`.

Configure it under `Settings → Configure assistant…` → *Filesystem*: toggle **Enable filesystem tools (read-only)**. The setting is stored as `tools/filesystemEnabled` in `config.ini` and is enabled by default; disable it to hand the model no filesystem access at all.

Paths may be absolute, `~`-relative or relative to `$HOME`, and every path must resolve inside `$HOME` or `/tmp` after canonicalisation — anything else is rejected, and symlinks are never followed for recursive searches. Recursive searches skip `.git`, `node_modules`, `.cache`, `build`, `__pycache__`, `.venv`, `target` and `dist`. Timeouts are 5 s for `list_dir` and `read_file`, and 15 s for `glob` and `grep`.

The tools are strictly read-only: nothing is written, renamed, moved or deleted, and no shell is executed. Implementation lives in `src/ListDirTool.cpp`, `src/ReadFileTool.cpp`, `src/GlobTool.cpp` and `src/GrepTool.cpp`; results are capped and truncated with an explicit marker. Because they are read-only, several filesystem calls in one turn run concurrently.

## Calculator, units, currency, time and weather

Five always-on, read-only tools let the model do arithmetic, conversions, date math and weather lookups instead of guessing. They need no extra package, no API key and no sign-in; the currency and weather tools use the network.

- `calculate(expression)` — evaluates an arithmetic expression and returns the number. Supports `+ - * / % ^`, parentheses, factorial (`5!`), percent (`50% of 200`), the constants `pi`, `e` and `tau`, hex (`0x1F`) and binary (`0b1010`) literals, and the functions `sqrt`, `cbrt`, `abs`, `ln`, `log`, `log2`, `exp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `sinh`, `cosh`, `tanh`, `round`, `floor`, `ceil`, `mod`, `pow`, `min` and `max`. Trigonometry uses radians.
- `convert_units(value, from, to)` — converts between units in the length, mass, temperature, volume, area, speed, pressure, energy, power, time, data and angle categories. Unit names are case-insensitive and common aliases work, for example `10 km` to `mi`, `100 c` to `f`, `1 kg` to `lb`, `1 gal` to `l`, `1 byte` to `bit` or `180 deg` to `rad`.
- `convert_currency(amount, from, to)` — converts between the major currencies published by the European Central Bank (USD, EUR, GBP, JPY, AUD, CAD, CHF, CNY, INR and others) using daily reference rates from [frankfurter.dev](https://frankfurter.dev). The result includes the rate and its reference date, for example `10 USD = 9.19 EUR (1 USD = 0.91912 EUR; ECB reference, 2026-12-09)`. Rates are cached in memory for six hours. This tool needs internet access but no API key; if a currency is not covered, the model can fall back to `web_search` when that is enabled.
- `now(operation?, timezone?, date?, end_date?, amount?, unit?)` — reports the current date and time in a timezone and performs date arithmetic. `operation` is `current` (default), `difference` (signed days from `date` to `end_date`) or `add`; `timezone` is an IANA id such as `Europe/Berlin`, or `local`/`UTC`; `date` and `end_date` are `YYYY-MM-DD`; `add` takes `amount` and `unit` (`days`, `weeks`, `months`, `years`). For example `now(operation="difference", date="2026-12-13", end_date="2026-12-25")` returns `12 days`. This tool needs no network access.
- `weather(location, days?, units?)` — reports the current weather and a daily forecast from [Open-Meteo](https://open-meteo.com), for example `weather("Berlin")` or `weather("Paris, France", 3)`. `days` is the number of forecast days including today (1–7, default 1) and `units` is `metric` (default, °C and km/h) or `imperial` (°F and mph). It needs internet access but no API key.

The five tools are always on and never mutate anything; the calculator, unit converter and time tool need no network access. Because they are read-only, several calls in one turn run concurrently.

The same operations are available from the terminal:

```sh
./build/assistant --probe-calc "2 + 2 * 3"
./build/assistant --probe-units 10 km mi
./build/assistant --probe-currency 10 USD EUR
./build/assistant --probe-now Europe/Berlin
./build/assistant --probe-weather "Berlin" --weather-days 3
```

Exit code `0` means success and `1` means failure.

## Utility, clipboard, system and network tools

Seven always-on, read-only tools cover text processing, regular expressions, diffing, the desktop clipboard, system information, network diagnostics and dictionary lookups. They are always on, read-only, need no API key and no sign-in, and write nothing; `net_diag` and `dictionary` need internet access, while the others work offline (clipboard access depends on the desktop session).

- `text_codec(operation, text?)` — encodes, decodes or hashes text. `operation` is one of `base64_encode`, `base64_decode`, `url_encode`, `url_decode`, `hex_encode`, `hex_decode`, `sha256`, `sha1`, `sha512`, `md5` or `uuid`; `text` is required for every operation except `uuid`. For example `text_codec(operation="sha256", text="abc")` returns the SHA-256 digest of `abc`.
- `regex(pattern, text, ignore_case?, multiline?, dotall?, max?)` — tests a regular expression and returns the matches with their 1-based line and column positions and their capture groups. `ignore_case`, `multiline` and `dotall` are booleans (default false), and `max` is the maximum number of matches to return (1–1000, default 100).
- `diff(a?/a_path?, b?/b_path?)` — produces a unified diff with 3 lines of context. Provide exactly one of `a` (inline text) or `a_path` (a file), and exactly one of `b` or `b_path`. Files must be UTF-8 text inside `$HOME` or `/tmp`, at most 5 MiB and 2000 lines per side.
- `clipboard_read()` — returns the current clipboard text, or `(clipboard is empty)` when there is no text. Very large content is truncated at 100 KiB. It is strictly read-only.
- `sys_info(section?, limit?)` — reports system information. `section` is `all` (default), `os`, `uptime`, `cpu`, `memory`, `disk`, `battery` or `processes`; `all` emits os, uptime, cpu, memory, disk and battery. `limit` caps the number of process rows (1–100, default 20) and is only used by `processes`.
- `net_diag(operation, host?, port?, url?)` — runs a network diagnostic. `operation` is `dns` (resolve a host), `port` (check a TCP port) or `http` (send an HTTP HEAD request and report the status and headers). DNS and port checks require `host`, and `port` must be 1–65535; `http` requires an absolute `http://` or `https://` `url`.
- `dictionary(word, language?)` — looks a word up on [dictionaryapi.dev](https://dictionaryapi.dev) and returns definitions, phonetics, examples and synonyms. `language` is a two- or three-letter lowercase code (default `en`). No API key is needed.

The same operations are available from the terminal:

```sh
./build/assistant --probe-codec sha256 abc
./build/assistant --probe-regex 'a+b' 'aaab'
./build/assistant --probe-diff /tmp/a.txt /tmp/b.txt
./build/assistant --probe-clipboard
./build/assistant --probe-sysinfo memory
./build/assistant --probe-dns localhost
./build/assistant --probe-port localhost 8080
./build/assistant --probe-http https://example.com
./build/assistant --probe-dictionary serendipity
```

`--probe-codec uuid` takes no text argument, and `--probe-port` and `--probe-diff` take two arguments. Exit code `0` means success and `1` means failure.

## Approvals

Risky tool calls are gated by an approval bar that appears between the transcript and the input
row. The model does not see a decision until you make it; the call's own timeout only starts once
it is approved.

Three modes are available under `Settings → Configure assistant…` → *Approvals*:

- **Ask only for risky actions** (default) — prompts before `clipboard_read` when *Ask before
  reading the clipboard* is enabled, before filesystem reads of credential or private profile
  paths (`~/.ssh`, `~/.gnupg`, `~/.aws`, keyrings, browser profiles, `.kdbx`, `.pem` and similar),
  and before `net_diag` probes of hosts you have not yet allowed. Write, delete and execute tools
  (none are shipped yet) are always gated.
- **Ask before every tool call** — everything except the calculator, converters, time, weather,
  text codec, regex, diff, dictionary, search tools and read-only `sys_info` sections.
- **Never ask (not recommended)** — no prompts at all.

Four scopes are offered for an approval: **Allow once**, **Allow this turn**, **Allow this chat**
and **Always allow**. Turn and chat grants live in memory only; chat grants are keyed to the
active thread. *Always allow* is hidden for mutating or destructive tools and is stored in
`~/.config/assistant/assistant/config.ini` under `approvals/alwaysAllowed`; revoke saved grants
from the same Approvals panel.

While a prompt is open, `Enter` allows the call once and `Esc` denies it. Denying does not abort
the turn: the model receives `Denied by user: <tool> was not run. Ask the user before retrying.`
and may continue with other calls. Denied calls are recorded in the transcript as
`⚠ <action> → denied by you`. Pressing Stop (or closing the window) while a prompt is open
cancels the batch without running the pending tool.

The `--probe-*` command-line options call tools directly and never prompt.

## Chats

The left sidebar lists chats with the newest activity first, as two-line rows: the thread title and the relative last-activity time on the first line, and a dim preview of the last message on the second. `New chat` (`Ctrl+N`, or `File → New chat`) starts an empty thread, and switching chats loads that thread's stored history and its model.

Threads are auto-titled from the first user message: the text is whitespace-collapsed, then truncated to 60 characters plus `…` when longer.

`View → Show Archived Chats` reveals archived threads (a checkable menu item, replacing the old checkbox). Right-clicking a thread opens a context menu with `Archive`/`Unarchive` and `Delete`. Archive only hides the thread from the normal list and can be undone. Delete is permanent: it removes the thread and all its messages after a confirmation prompt, with no undo and no soft delete.

The window title shows `Chat title — assistant` when a titled chat is open.

## Transcript

The transcript is rendered in a fixed IRC-style format:

```
10:41 you            | hey, what's a monad?
10:41 deepseek-flash | A monoid in the category of endofunctors.
```

- Each message is timestamped with the local `HH:mm` clock derived from its stored UTC timestamp.
- The nick is `you` for user messages, and the responding model id for assistant messages (the last path segment, elided with `…` when too long).
- The nick column is fixed-width, so every message body starts at the same x and wrapped lines align under the body.
- A dim centred date separator is inserted when the local date changes.
- Blank lines inside a message separate markdown blocks; there are no blank lines between messages.
- `(stopped)`, `[error: …]` and `▍` (while streaming) are shown inline.
- Links are clickable and open in the default browser; only `http://`, `https://` and `mailto:`
  targets are linked, and bare `http(s)` URLs are autolinked.
- Message bodies are rendered as GitHub-flavoured Markdown: headings, bold, italic,
  strikethrough, inline code, fenced code blocks, links and bare-URL autolinks, ordered,
  unordered and nested lists, task lists, block quotes and thematic breaks. Tables are rendered
  as aligned text rows.
- The transcript uses the system font and KDE palette colours, with code in the system fixed-width
  font on a palette-derived background. The first paragraph of a message stays on the `HH:mm nick |`
  line; every later block is indented under the body column.
- Tool activity is shown as a single dim line per call, not the full results (the model receives the full text):

  ```
  10:42 deepseek-flash | ⚙ web_search("kagi")
  10:42 tool           | web_search("kagi") → 5 results
  ```

## Usage

Type in the input box. `Enter` sends the message, `Shift+Enter` inserts a newline.

- `Esc` stops a streaming reply or a running tool call when no find bar is open.
- The send button (one button tall, to the right of the input) becomes a stop button while a reply streams; clicking it or pressing `Esc` ends the reply, keeps the partial text and marks it `(stopped)`.
- Errors are stored and shown inline as `[error: …]`.
- `Ctrl+F` opens the find bar, `Enter` finds the next match, `Shift+Enter` finds the previous one, `F3`/`Shift+F3` repeat with wraparound, and `Esc` closes the find bar.
- Messages are stored per thread, and history persists across restarts.
- Tool activity can take a while; `web_search` with content fetching is the slow path.

## Menus and shortcuts

- **File** → New chat (`Ctrl+N`), Quit (`Ctrl+Q`)
- **Edit** → Copy (`Ctrl+C`), Find (`Ctrl+F`), Find Next (`F3`), Find Previous (`Shift+F3`)
- **View** → Show Archived Chats, Focus Message Input (`Ctrl+L`)
- **Settings** → Configure assistant… (`Ctrl+,`)
- **Help** → About assistant

## Development

Set `ASSISTANT_OPENROUTER_URL` to point the client at a local stub server instead of the real endpoint. The default is `https://openrouter.ai/api/v1/chat/completions`. Use `ASSISTANT_PROFILE_DIR` to relocate the embedded browser profile while developing. The search tools can be exercised from the terminal with `--probe-search` and `--probe-content` (see Web search above).

The documentation screenshots are generated by an opt-in target:

```sh
cmake -S desktop -B desktop/build -DASSISTANT_BUILD_SCREENSHOTS=ON
cmake --build desktop/build --target assistant_screenshots
./desktop/build/assistant_screenshots docs/screenshots
```

Run it against a seeded database, not your real chats; it grabs the main window, the archived
view and the Configure dialog with `QWidget::grab()`.

Run the test suite from `desktop/` with:

```sh
ctest --test-dir build --output-on-failure
```

The tests use a temporary database and need no display. The suite covers the chat store, settings, the OpenRouter client, the tool runners, the filesystem and calculator tools, the time and weather tools, the Markdown parser and renderer, and the streaming transcript; the Markdown and transcript tests need `Qt6::Gui` resp. `Qt6::Widgets` and run with `QT_QPA_PLATFORM=offscreen`.

## Install (optional)

```sh
cmake --install build --prefix ~/.local
```

This installs the `assistant` binary to `~/.local/bin` and the desktop entry to `~/.local/share/applications`.

## Current limitations

- No syntax highlighting inside code blocks; they are monospace with a plain background.
- Markdown tables are rendered as tab-aligned text rows rather than a real table widget, so cells
  are single-line and column widths are computed from the widest cell in each column.
- Images are not fetched or displayed; `![alt](url)` renders as a dim, clickable `[image: alt]`
  placeholder.
- Raw HTML tags written by the model are not rendered as HTML, but a small subset (for example
  `<b>`, `<i>`) is interpreted by Qt's markdown importer as formatting. Only fenced code blocks keep
  such text verbatim.
- The transcript keeps the newest 120 messages rendered; older messages in a long thread are not
  drawn, though they remain stored and are still sent to the model.
- No token or cost display, and no attachments.
- The model can only call read-only tools: `web_search`, `fetch_page`, `list_dir`, `read_file`, `glob`, `grep`, `calculate`, `convert_units`, `convert_currency`, `now` and `weather`. There are no write, rename, move or delete tools, no shell, and no arbitrary code execution.
- Search is Kagi-only; the provider interface exists but no other engines are implemented.
- Read-only tool batches run concurrently, up to 8 at a time; a batch containing an unknown or non-concurrency-safe tool falls back to sequential execution.
- There is currently no cap on the number of tool rounds per turn. The model decides when to stop researching; press `Esc` to interrupt a turn that keeps going.
- No sync or backend yet; storage is local-only.
- No memories, no pinning or renaming UI.
