# assistant (desktop)

A minimal desktop chat client for [OpenRouter](https://openrouter.ai), written in C++17 with Qt 6 Widgets and the KF6 frameworks (KXmlGui, KConfigWidgets, KCoreAddons, KWidgetsAddons, KColorScheme). It targets KDE Plasma on Linux and renders each message with a header line — nick on the left, clock on the right — and the Markdown body beneath it, flush left. It keeps multiple chat threads persisted locally in SQLite, with streaming replies.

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

### Automation

For scripted demos the app can submit prompts by itself after the window opens:

- `--auto-prompt <text>` — send this prompt in a fresh thread after launch. Repeat the flag to
  queue several threads; each prompt waits until the previous turn (including tool calls) has
  finished.
- `--auto-delay <ms>` — delay between automated prompts in milliseconds (default `1200`).

Approval prompts are suppressed for that process only (the app runs tools in `off` approval
mode in memory); the saved approval setting is not changed. The window stays open after the
last prompt.

```sh
./build/assistant \
  --auto-prompt "Use calculate for 2+2 and weather for Berlin." \
  --auto-prompt "List the files in ~/Documents." \
  --auto-delay 1500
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

When filesystem tools are enabled, the model can call a set of fifteen tools that only read local state — one of them, `git_info`, does so by running fixed read-only git commands:

- `list_dir(path, depth?)` — list a directory (default depth 1, maximum 3), showing sizes and including hidden entries; it does not descend into pruned directories.
- `read_file(path, offset?, limit?)` — read UTF-8 text by line, default limit 2000 lines, stopping at 50 KiB; it refuses binary files and files larger than 5 MiB.
- `glob(pattern, path?, max?)` — a find(1) `-name` glob such as `*.cpp`, default maximum 500 results.
- `grep(pattern, path?, glob?, max?, regex?, ignore_case?)` — GNU grep, fixed-string by default, default maximum 200 matches, returning results as `path:line:text`.

It also gates eight **local data tools**, so switching filesystem tools off removes every way for the model to read local files:

- `file_stat(path)` — reports metadata for a file or directory: type, size, MIME type, modified and accessed timestamps, POSIX permissions, owner and group, and the symlink target for links.
- `hash_file(path, algorithm?)` — hashes a file's contents with `sha256` (the default), `sha1`, `sha512` or `md5`; it streams the file in 1 MiB chunks and returns `<hex>  <path>` in `sha256sum` layout, refusing files larger than 2 GiB.
- `sqlite_query(path, sql, max_rows?)` — runs exactly one read-only SQL statement (`SELECT`, `WITH`, `EXPLAIN` or `PRAGMA`) against a SQLite database and returns the rows. The database is opened read-only (`QSQLITE_OPEN_READONLY` plus `PRAGMA query_only`), and any other statement is rejected. `max_rows` is 1–1000 and defaults to 200; the output is a `column | column` header and rows followed by `(N rows)`, or `(showing first 200 of 1234 rows)` when truncated.
- `json_query(json?, path?, query?)` — selects a value from a JSON document. Provide exactly one of `json` (inline) or `path` (a file, at most 5 MiB); `query` is a dotted path such as `results[0].title` with `[n]` array indices, and omitting it returns the whole document. The result is pretty-printed JSON, or a single JSON scalar.
- `csv_query(path?, text?, delimiter?, columns?, filter?, sort?, limit?)` — queries a CSV table with RFC 4180 quoting, where the first record is the header. Provide exactly one of `path` or `text`; `columns` selects by header name or 1-based index; `filter` is `column op value` with `= != ~ < <= > >=` (`~` is a case-insensitive regex); `sort` is `column [asc|desc]`; `limit` is 1–1000 and defaults to 50. Rows are joined by ` | ` and the output ends with `(showing N of M rows)`.
- `xml_query(xml?, path?, query?, max?)` — exactly one of `xml` or `path` (file at most 5 MiB); `query` is an element path starting at the document element, with `/` separators, a 1-based `[n]` index on any step, and an optional final `@attribute` or `text()`; empty selects the document element. Output is `N match(es)` followed by one compact XML rendering per match (300-character cap) and `(showing first M of N matches)` when `max` (1–200, default 20) cuts it; `no matches` on zero. `//`, `*`, namespaces and other predicates are rejected. Timeout 10 s.
- `toml_query(toml?, path?, query?)` — exactly one of `toml` or `path` (at most 5 MiB); `query` is a dotted path such as `package.name` or `servers[0].host`. Supports tables, arrays of tables (`[[bin]]`), dotted/quoted keys, arrays, inline tables, basic/literal/multi-line strings, integers (including `0x`/`0o`/`0b` and `_` separators), floats, `inf`/`nan`, booleans and date-times (returned as strings); comments are ignored. Collections render as pretty JSON, scalars unquoted; output truncated at 50 KiB. Timeout 5 s.
- `yaml_query(yaml?, path?, query?)` — same argument shape and limits. Supports block and flow mappings/sequences, quoted and plain scalars, `|`/`>` block scalars with `-`/`+` chomping, comments and typed scalars (`true`/`false`/`null`/numbers, dates stay strings). Anchors, aliases, tags, indentation tabs and multiple documents are rejected with a line-numbered error. Rendering and 50 KiB cap as for TOML. Timeout 5 s.

The toggle also gates two **text metrics** tools:

- `text_stats(text?, path?)` — one of `text` or `path`; reports `characters`, `characters (no whitespace)`, `words`, `lines`, `paragraphs`, `longest line`, `bytes (UTF-8)` and `tokens (approx)`.
- `token_count(text?, path?, model?)` — one of `text` or `path`; returns `tokens (approximate)` using `max(ceil(characters / 4), words)`, plus character/word/line counts; `model` is echoed with a note that the estimate is not model-specific.

The toggle also gates one **Git tool**:

- `git_info(operation, path?, ref?, file?, pattern?, max?)` — `operation` is `log`, `diff`, `show`, `blame` or `status`; `path` defaults to `~` (repository or any directory inside it), `ref` defaults to `HEAD` (empty for `diff`), `file` is repository-relative and required for `blame`, `pattern` is a grep filter for `log`, and `max` is 1–200 (default 20) commits for `log` or lines for `blame`. It runs only the fixed read-only git subcommands through `git --no-pager -C <repo> …` as an argv list — never a shell — with `ref`/`file` validated against option injection and path escapes. Timeout 15 s, output capped at 256 KiB; `git` must be installed (`git could not be started` otherwise). It is the one tool that is not read-only in the "no process" sense: it declares `Execute` risk, always asks in Smart mode once per repository, and is never offered **Always allow**. Calls run sequentially, never overlapped with other tools.

All ten are read-only and use the same `$HOME`/`/tmp` path policy as the four tools above; `sqlite_query`, `json_query`, `csv_query`, `xml_query`, `toml_query` and `yaml_query` truncate their output at 50 KiB.

Configure it under `Settings → Configure assistant…` → *Filesystem*: toggle **Enable filesystem tools (read-only)**. The setting is stored as `tools/filesystemEnabled` in `config.ini` and is enabled by default; disable it to hand the model no filesystem access at all.

Paths may be absolute, `~`-relative or relative to `$HOME`, and every path must resolve inside `$HOME` or `/tmp` after canonicalisation — anything else is rejected, and symlinks are never followed for recursive searches. Recursive searches skip `.git`, `node_modules`, `.cache`, `build`, `__pycache__`, `.venv`, `target` and `dist`. Timeouts are 5 s for `list_dir` and `read_file`, 15 s for `glob` and `grep`, 10 s for `xml_query`, 5 s for `toml_query`, `yaml_query`, `text_stats` and `token_count`, and 15 s for `git_info`.

The tools are strictly read-only: nothing is written, renamed, moved or deleted, and no shell is executed; the one exception is `git_info`, which runs the fixed read-only git subcommands as an argv list. Implementation lives in `src/ListDirTool.cpp`, `src/ReadFileTool.cpp`, `src/GlobTool.cpp`, `src/GrepTool.cpp`, `src/FileStatTool.cpp`, `src/HashFileTool.cpp`, `src/SqliteQueryTool.cpp`, `src/JsonQueryTool.cpp`, `src/CsvQueryTool.cpp`, `src/XmlQueryTool.cpp`, `src/TomlQueryTool.cpp`, `src/YamlQueryTool.cpp`, `src/TextStatsTool.cpp`, `src/TokenCountTool.cpp` and `src/GitInfoTool.cpp`; results are capped and truncated with an explicit marker. Because they are read-only, several filesystem calls in one turn run concurrently, except `git_info`, whose calls run sequentially.

The same operations are available from the terminal:

```sh
./build/assistant --probe-stat "$PWD/CMakeLists.txt"
./build/assistant --probe-hash "$PWD/CMakeLists.txt"
./build/assistant --probe-sqlite /tmp/data.db "select * from t limit 5"
./build/assistant --probe-json '{"a":[1,2]}' 'a[1]'
./build/assistant --probe-csv /tmp/data.csv
./build/assistant --probe-git log "$PWD"
./build/assistant --probe-xml '<root><a>1</a></root>' 'root/a'
./build/assistant --probe-toml /tmp/data.toml 'package.name'
./build/assistant --probe-yaml /tmp/data.yaml 'services.web.image'
./build/assistant --probe-text 'one two three'
./build/assistant --probe-tokens /tmp/notes.md
```

Exit code `0` means success and `1` means failure.

## Calculator, units, currency, time and weather

Five always-on, read-only tools let the model do arithmetic, conversions, date math and weather lookups instead of guessing. They need no extra package, no API key and no sign-in; the currency and weather tools use the network.

- `calculate(expression)` — evaluates an arithmetic expression and returns the number. Supports `+ - * / % ^`, parentheses, factorial (`5!`), percent (`50% of 200`), the constants `pi`, `e` and `tau`, hex (`0x1F`) and binary (`0b1010`) literals, and the functions `sqrt`, `cbrt`, `abs`, `ln`, `log`, `log2`, `exp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `sinh`, `cosh`, `tanh`, `round`, `floor`, `ceil`, `mod`, `pow`, `min` and `max`. Trigonometry uses radians.
- `convert_units(value, from, to)` — converts between units in the length, mass, temperature, volume, area, speed, pressure, energy, power, time, data and angle categories. Unit names are case-insensitive and common aliases work, for example `10 km` to `mi`, `100 c` to `f`, `1 kg` to `lb`, `1 gal` to `l`, `1 byte` to `bit` or `180 deg` to `rad`.
- `convert_currency(amount, from, to)` — converts between the major currencies published by the European Central Bank (USD, EUR, GBP, JPY, AUD, CAD, CHF, CNY, INR and others) using daily reference rates from [frankfurter.dev](https://frankfurter.dev). The result includes the rate and its reference date, for example `10 USD = 9.19 EUR (1 USD = 0.91912 EUR; ECB reference, 2026-12-09)`. Rates are cached in memory for six hours. This tool needs internet access but no API key; if a currency is not covered, the model can fall back to `web_search` when that is enabled.
- `now(operation?, timezone?, date?, end_date?, amount?, unit?, text?)` — reports the current date and time in a timezone and performs date arithmetic. `operation` is `current` (default), `difference` (signed days from `date` to `end_date`), `add` or `parse`; `timezone` is an IANA id such as `Europe/Berlin`, or `local`/`UTC`; `date` and `end_date` are `YYYY-MM-DD`; `add` takes `amount` and `unit` (`days`, `weeks`, `months`, `years`). For example `now(operation="difference", date="2026-12-13", end_date="2026-12-25")` returns `12 days`. `operation="parse"` interprets a `text` date expression: `YYYY-MM-DD`, `YYYY-MM-DDTHH:MM[:SS]`, `today`, `tomorrow`, `yesterday`, `[next|last] <weekday>` (English long or three-letter names; a bare weekday means the next occurrence after today), and the relative forms `+3d`, `-2w`, `in 2 weeks` and `3 days ago`; it returns `YYYY-MM-DD (Weekday), epoch <seconds>`, and anything else returns an error listing the supported forms. This tool needs no network access.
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

Fourteen always-on, read-only tools cover text processing, regular expressions, diffing, the desktop clipboard, system information, network diagnostics, Wikipedia summaries, dictionary lookups, URL/colour/SemVer conversion, PATH lookup, environment reads and solar times. They are always on, read-only, need no API key and no sign-in, and write nothing; `net_diag`, `wiki_summary` and `dictionary` need internet access, while the others work offline (clipboard access depends on the desktop session). Only `env_var` reads local state that can be sensitive; `sun_times`, `url_parse`, `color_convert`, `semver_compare` and `which` need no network.

- `text_codec(operation, text?)` — encodes, decodes or hashes text. `operation` is one of `base64_encode`, `base64_decode`, `url_encode`, `url_decode`, `hex_encode`, `hex_decode`, `sha256`, `sha1`, `sha512`, `md5` or `uuid`; `text` is required for every operation except `uuid`. For example `text_codec(operation="sha256", text="abc")` returns the SHA-256 digest of `abc`.
- `regex(pattern, text, ignore_case?, multiline?, dotall?, max?, replacement?, replace_all?)` — tests a regular expression and returns the matches with their 1-based line and column positions and their capture groups. `ignore_case`, `multiline` and `dotall` are booleans (default false), and `max` is the maximum number of matches to return (1–1000, default 100). When `replacement` is given the tool returns the substituted text instead of the match list: back-references use `\1` … `\9`, `\\` is a literal backslash, and a `\` before anything else is kept verbatim; `replace_all` (default true) replaces every match, or only the first when false.
- `diff(a?/a_path?, b?/b_path?)` — produces a unified diff with 3 lines of context. Provide exactly one of `a` (inline text) or `a_path` (a file), and exactly one of `b` or `b_path`. Files must be UTF-8 text inside `$HOME` or `/tmp`, at most 5 MiB and 2000 lines per side.
- `clipboard_read()` — returns the current clipboard text, or `(clipboard is empty)` when there is no text. Very large content is truncated at 100 KiB. It is strictly read-only.
- `sys_info(section?, limit?)` — reports system information. `section` is `all` (default), `os`, `uptime`, `cpu`, `memory`, `disk`, `battery` or `processes`; `all` emits os, uptime, cpu, memory, disk and battery. `limit` caps the number of process rows (1–100, default 20) and is only used by `processes`.
- `net_diag(operation, host?, port?, url?, count?)` — runs a read-only network diagnostic. `operation` is one of eight values: `dns` (resolve a host), `port` (check a TCP port), `http` (send an HTTP HEAD request and report the status and headers), `tls` (inspect a TLS certificate), `ping` (probe a host), `public_ip` (report this machine's public IP), `whois` (look a host up in whois) or `trace` (trace the route to a host). `dns`, `port`, `tls`, `ping`, `whois` and `trace` require `host`; `http` requires an absolute `http://` or `https://` `url`; `public_ip` takes no host. `port` is 1–65535 and also selects the TLS port, which defaults to 443; `count` is 1–5 and defaults to 4 for `ping`. `tls` reports the certificate subject and issuer, its validity with the days left or how long ago it expired, the negotiated protocol and cipher, and up to five subject alternative names. `trace` prefers `tracepath` and falls back to `traceroute`. `ping`, `tracepath`/`traceroute` and `whois` are executed as a fixed argv list — never through a shell — and `whois` and `traceroute` return a clear "not installed" error when missing.
- `dictionary(word, language?)` — looks a word up on [dictionaryapi.dev](https://dictionaryapi.dev) and returns definitions, phonetics, examples and synonyms. `language` is a two- or three-letter lowercase code (default `en`). No API key is needed.
- `wiki_summary(title, language?)` — looks up a Wikipedia article through the Wikipedia REST API and returns its title, short description, plain-text extract and article URL. `language` is a two- or three-letter code (default `en`) and no API key is needed. A disambiguation page is called out with a note.
- `url_parse(url, operation?)` — `parts` (default) prints scheme, userinfo, host, port, path, query and fragment; `query` prints decoded query parameters as `name = value` lines; `normalize` prints the normalised and encoded forms. Passwords are never printed (`userinfo: user:(redacted)`); relative URLs are accepted. Timeout 5 s.
- `color_convert(value)` — accepts `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa` (the `#` is optional), `rgb()`/`rgba()`, `hsl()`/`hsla()` and Qt colour names; prints `hex`, `rgb`, `rgba`, `hsl`, `hsv`, `alpha` and, for name input, `name`.
- `semver_compare(a, b)` — strict SemVer 2.0 comparison; build metadata ignored; prints one line such as `1.2.3-beta.1 < 1.2.3`.
- `which(command)` — resolves a bare program name on the PATH without running it and prints `command:` and `path:` lines; names containing `/` or whitespace are rejected.
- `env_var(name?)` — with `name`, prints `<name>=<value>`; without it, lists variable names only (never values, at most 500). Values of secret-looking names (`KEY`, `TOKEN`, `SECRET`, `PASS`, `CREDENTIAL`, `AUTH`, `SESSION`, `COOKIE`, `PRIVATE`, `SALT`, `SEED`) are always reported as `(redacted)`. It is privacy-gated (see Approvals).
- `sun_times(latitude, longitude, date?, timezone?)` — NOAA solar-position calculation, no network. `date` is `YYYY-MM-DD` (default today in the chosen timezone) and `timezone` is an IANA id, `local` or `UTC`; prints `date`, `latitude`, `longitude`, `timezone`, `sunrise`, `solar noon`, `sunset` and `day length`, with explicit polar-day/polar-night markers.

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
./build/assistant --probe-wiki "Ada Lovelace"
./build/assistant --probe-wiki "Ada Lovelace" --wiki-language de
./build/assistant --probe-tls example.com
./build/assistant --probe-ping localhost --ping-count 2
./build/assistant --probe-public-ip
./build/assistant --probe-whois example.com
./build/assistant --probe-trace example.com
./build/assistant --probe-url 'https://user:pass@example.com:8443/a/b?x=1&x=2#f'
./build/assistant --probe-url 'https://example.com/a//b/../c' normalize
./build/assistant --probe-color 'hsl(210, 50%, 40%)'
./build/assistant --probe-semver 1.2.3-beta.1 1.2.3
./build/assistant --probe-which git
./build/assistant --probe-env HOME
./build/assistant --probe-sun 52.52 13.405 2026-06-21 Europe/Berlin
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
  before `git_info` (Execute risk, once per repository, and no *Always allow*), before `env_var`
  (privacy, and no *Always allow*), before the ten local data tools (`file_stat`, `hash_file`,
  `sqlite_query`, `json_query`, `csv_query`, `xml_query`, `toml_query`, `yaml_query`, `text_stats`
  and `token_count`), which always ask whatever the path, and before `net_diag` probes of hosts you
  have not yet allowed. There are still no write, delete or shell tools; `net_diag` runs fixed
  read-only diagnostics binaries, and `git_info` is the only tool that executes a program (fixed
  read-only git subcommands) and is always gated.
- **Ask before every tool call** — everything except the calculator, converters, time, weather,
  text codec, regex, diff, dictionary, Wikipedia summaries, `url_parse`, `color_convert`,
  `semver_compare`, `which`, `sun_times`, search tools and read-only `sys_info` sections.
- **Never ask (not recommended)** — no prompts at all.

Four scopes are offered for an approval: **Allow once**, **Allow this turn**, **Allow this chat**
and **Always allow**. Turn and chat grants live in memory only; chat grants are keyed to the
active thread. *Always allow* is hidden for mutating or destructive tools, for `git_info`, for
`env_var`, and for the ten local data tools (`file_stat`, `hash_file`, `sqlite_query`,
`json_query`, `csv_query`, `xml_query`, `toml_query`, `yaml_query`, `text_stats` and
`token_count`), so only once, this turn and this chat are offered for them. It is stored in
`~/.config/assistant/assistant/config.ini` under `approvals/alwaysAllowed`; revoke saved grants
from the same Approvals panel. `read_file`, `list_dir`, `glob` and `grep` keep asking only for
credential and private-profile paths.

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

The transcript renders each message as a header line followed by its body:

```
you                                10:41
hey, what's a monad?
deepseek-flash                     10:41
A monoid in the category of endofunctors.
```

- Each message is timestamped with the local `HH:mm` clock, derived from its stored UTC timestamp and shown at the right end of the header line.
- The nick is `you` for user messages, and the responding model id for assistant messages (the last path segment, elided with `…` when too long).
- The header line shows the nick on the left and the `HH:mm` clock on the right; the message body follows it, rendered flush left, so wrapped lines use the full width of the transcript.
- A dim centred date separator is inserted when the local date changes.
- Blank lines inside a message separate markdown blocks; there are no blank lines between messages.
- A larger vertical gap separates one message from the next than separates paragraphs inside a message.
- `(stopped)`, `[error: …]` and `▍` (while streaming) are shown inline.
- Links are clickable and open in the default browser; only `http://`, `https://` and `mailto:`
  targets are linked, and bare `http(s)` URLs are autolinked.
- Message bodies are rendered as GitHub-flavoured Markdown: headings, bold, italic,
  strikethrough, inline code, fenced code blocks, links and bare-URL autolinks, ordered,
  unordered and nested lists, task lists, block quotes and thematic breaks. Tables are rendered
  as aligned text rows.
- The transcript uses the system font and KDE palette colours, with code in the system fixed-width
  font on a palette-derived background. The message body is not indented past the header line.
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

The tests use a temporary database and need no display. The suite covers the chat store, settings, the OpenRouter client, the tool runners, the filesystem and calculator tools, the time and weather tools, the git, structured-data (XML/TOML/YAML), developer-utility, environmental and solar tools, the Markdown parser and renderer, and the streaming transcript; the Markdown, transcript and developer-utility tests need `Qt6::Gui` resp. `Qt6::Widgets` and run with `QT_QPA_PLATFORM=offscreen`.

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
- The shipped tools are read-only except for `git_info`, which runs fixed read-only git commands: `web_search`, `fetch_page`, `list_dir`, `read_file`, `glob`, `grep`, `file_stat`, `hash_file`, `sqlite_query`, `json_query`, `csv_query`, `xml_query`, `toml_query`, `yaml_query`, `text_stats`, `token_count`, `git_info`, `calculate`, `convert_units`, `convert_currency`, `now`, `weather`, `regex`, `diff`, `text_codec`, `clipboard_read`, `sys_info`, `net_diag`, `dictionary`, `wiki_summary`, `url_parse`, `color_convert`, `semver_compare`, `which`, `env_var` and `sun_times`. There are still no write, rename, move, delete or shell tools; `net_diag` runs the fixed read-only diagnostics binaries (`ping`, `tracepath`/`traceroute`, `whois`) and `git_info` runs the fixed read-only git subcommands, both as argv lists when the binaries are installed.
- `xml_query`, `toml_query` and `yaml_query` use hand-written subset parsers, not full standards implementations: XML has no namespaces, `//`, wildcards or predicates beyond `[n]`; YAML rejects anchors, aliases, tags, indentation tabs and multiple documents; TOML and YAML both render through the same JSON tree. `token_count` is a heuristic, not a model tokenizer.
- Search is Kagi-only; the provider interface exists but no other engines are implemented.
- Read-only tool batches run concurrently, up to 8 at a time; a batch containing an unknown or non-concurrency-safe tool falls back to sequential execution.
- There is currently no cap on the number of tool rounds per turn. The model decides when to stop researching; press `Esc` to interrupt a turn that keeps going.
- No sync or backend yet; storage is local-only.
- No memories, no pinning or renaming UI.
