# assistant

A monorepo for LLM chat clients.

![assistant desktop chat window](docs/screenshots/main-window.png)

## Contents

- [`desktop/`](desktop/README.md) — desktop chat client: C++17, Qt 6 Widgets + KF6, streaming OpenRouter replies, IRC-style transcript with live-rendered Markdown (headings, lists, task lists, quotes, code blocks, tables), multiple locally persisted chat threads, Kagi-backed web search tools, plus always-on calculator, unit and currency converters, current time with date parsing, weather, local utilities (text codec, regex with substitution, diff, clipboard, system info), local data tools (SQLite query, JSON, CSV, XML, TOML and YAML queries, file metadata and hashing, text metrics), network diagnostics (DNS, port, HTTP, TLS, ping, public IP, whois, traceroute), Wikipedia summaries and dictionary lookups, read-only git inspection (`git_info`), XML/TOML/YAML queries, URL, colour and SemVer utilities, text metrics and approximate token counts, PATH and redacted environment lookups, and local solar times, plus an approval gate for risky or privacy-sensitive tool calls.
- `mobile/` — planned.

## Quick start (desktop)

Requires Qt 6 (`qt6-base`, `qt6-webengine`), the KF6 packages (`kconfig`, `kconfigwidgets`, `kcoreaddons`, `kxmlgui`, `kwidgetsaddons`, `kcolorscheme`, `ki18n`, `kwallet`), CMake ≥ 3.21 and a C++17 compiler.

```sh
cmake -S desktop -B desktop/build -DCMAKE_BUILD_TYPE=Release
cmake --build desktop/build -j"$(nproc)"
./desktop/build/assistant
```

Open `Settings → Configure assistant…` (`Ctrl+,`) and paste an OpenRouter API key from <https://openrouter.ai/keys> into the masked field. See [`desktop/README.md`](desktop/README.md) for details, configuration and limitations.
