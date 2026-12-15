#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

#include <functional>

#include <KAboutData>
#include <KAboutLicense>

#include "BrowserEngine.h"
#include "CalculatorTool.h"
#include "ClipboardReadTool.h"
#include "ColorConvertTool.h"
#include "CsvQueryTool.h"
#include "CurrencyTool.h"
#include "DictionaryTool.h"
#include "DiffTool.h"
#include "EnvVarTool.h"
#include "FetchPageTool.h"
#include "FileStatTool.h"
#include "GitInfoTool.h"
#include "HashFileTool.h"
#include "JsonQueryTool.h"
#include "KagiLoginDialog.h"
#include "KagiSearchProvider.h"
#include "MainWindow.h"
#include "NetDiagTool.h"
#include "RegexTool.h"
#include "SemverCompareTool.h"
#include "SqliteQueryTool.h"
#include "SunTimesTool.h"
#include "SysInfoTool.h"
#include "TextCodecTool.h"
#include "TextStatsTool.h"
#include "TimeTool.h"
#include "TokenCountTool.h"
#include "TomlQueryTool.h"
#include "Tool.h"
#include "UnitConvertTool.h"
#include "UrlParseTool.h"
#include "WebSearchTool.h"
#include "WeatherTool.h"
#include "WhichTool.h"
#include "WikiSummaryTool.h"
#include "XmlQueryTool.h"
#include "YamlQueryTool.h"

namespace {

int runProbe(QCommandLineParser &parser)
{
    QTextStream out(stdout);
    QTextStream err(stderr);

    BrowserEngine engine;

    // ASSISTANT_NO_LOGIN=1 keeps automated runs from opening a modal window.
    const bool suppressLogin = qEnvironmentVariableIntValue("ASSISTANT_NO_LOGIN") != 0;
    auto ensureLogin = [&engine, suppressLogin](std::function<void(bool)> done) {
        if (suppressLogin) {
            done(false);
            return;
        }
        KagiLoginDialog dialog(&engine);
        dialog.exec();
        done(dialog.signedIn());
    };

    KagiSearchProvider provider(&engine, ensureLogin);

    QEventLoop loop;
    int exitCode = 1;

    if (parser.isSet(QStringLiteral("probe-content"))) {
        FetchPageTool tool(&provider);
        QJsonObject args;
        args.insert(QStringLiteral("url"), parser.value(QStringLiteral("probe-content")));
        QTimer::singleShot(180000, &loop, [&loop, &err]() {
            err << "✗ Timed out" << Qt::endl;
            loop.quit();
        });
        tool.run(args, [&](const ToolResult &result) {
            if (result.ok) {
                out << result.output << Qt::endl;
                exitCode = 0;
            } else {
                err << "✗ " << result.error << Qt::endl;
            }
            loop.quit();
        });
    } else {
        bool ok = false;
        int count = parser.value(QStringLiteral("n")).toInt(&ok);
        if (!ok || count < 1 || count > 10)
            count = 3;

        WebSearchTool tool(&provider);
        QJsonObject args;
        args.insert(QStringLiteral("query"), parser.value(QStringLiteral("probe-search")));
        args.insert(QStringLiteral("num_results"), count);
        args.insert(QStringLiteral("fetch_content"),
                    parser.isSet(QStringLiteral("content")));

        QTimer::singleShot(300000, &loop, [&loop, &err]() {
            err << "✗ Timed out" << Qt::endl;
            loop.quit();
        });
        tool.run(args, [&](const ToolResult &result) {
            if (result.ok) {
                out << result.output << Qt::endl;
                exitCode = 0;
            } else {
                err << "✗ " << result.error << Qt::endl;
            }
            loop.quit();
        });
    }

    loop.exec();
    return exitCode;
}

int runSimpleProbe(Tool &tool, const QJsonObject &arguments, int timeoutMs)
{
    QTextStream out(stdout);
    QTextStream err(stderr);

    QEventLoop loop;
    int exitCode = 1;
    bool completed = false;

    QTimer::singleShot(timeoutMs, &loop, [&loop, &err, &tool, &completed]() {
        if (completed)
            return;
        err << "✗ Timed out" << Qt::endl;
        tool.cancel();
        loop.quit();
    });

    tool.run(arguments, [&](const ToolResult &result) {
        completed = true;
        if (result.ok) {
            out << result.output << Qt::endl;
            exitCode = 0;
        } else {
            err << "✗ " << result.error << Qt::endl;
        }
        loop.quit();
    });

    if (!completed)
        loop.exec();
    return exitCode;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

    QApplication app(argc, argv);
    QApplication::setApplicationName("assistant");
    QApplication::setOrganizationName("assistant");
    QApplication::setApplicationDisplayName("assistant");
    QApplication::setDesktopFileName("assistant");

    KAboutData about(QStringLiteral("assistant"),
                     QStringLiteral("assistant"),
                     QStringLiteral("0.1.0"),
                     QStringLiteral("Minimal OpenRouter chat client"),
                     KAboutLicense::Unknown);
    KAboutData::setApplicationData(about);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Minimal OpenRouter chat client"));
    parser.addHelpOption();

    QCommandLineOption probeSearch(
        QStringLiteral("probe-search"),
        QStringLiteral("Run a search from the terminal and print the results, then exit."),
        QStringLiteral("query"));
    QCommandLineOption probeCount(
        QStringList{QStringLiteral("n")},
        QStringLiteral("Number of results for --probe-search (default 3)."),
        QStringLiteral("num"),
        QStringLiteral("3"));
    QCommandLineOption probeContentFlag(
        QStringLiteral("content"),
        QStringLiteral("Also fetch readable page content for --probe-search."));
    QCommandLineOption probeContent(
        QStringLiteral("probe-content"),
        QStringLiteral("Fetch a single URL and print its readable Markdown, then exit."),
        QStringLiteral("url"));
    QCommandLineOption probeCalc(
        QStringLiteral("probe-calc"),
        QStringLiteral("Evaluate an arithmetic expression and print the result, then exit."),
        QStringLiteral("expression"));
    QCommandLineOption probeNow(
        QStringLiteral("probe-now"),
        QStringLiteral("Print the current date/time for a timezone (IANA id, \"local\" or "
                       "\"UTC\"), then exit."),
        QStringLiteral("timezone"));
    QCommandLineOption probeWeather(
        QStringLiteral("probe-weather"),
        QStringLiteral("Fetch the current weather and a daily forecast for a location, then exit."),
        QStringLiteral("location"));
    QCommandLineOption weatherDays(
        QStringList{QStringLiteral("weather-days")},
        QStringLiteral("Number of forecast days for --probe-weather (1-7, default 1)."),
        QStringLiteral("days"),
        QStringLiteral("1"));
    QCommandLineOption weatherImperial(
        QStringLiteral("weather-imperial"),
        QStringLiteral("Use imperial units for --probe-weather."));
    QCommandLineOption probeUnits(
        QStringLiteral("probe-units"),
        QStringLiteral("Convert units from the terminal: --probe-units <value> <from> <to>."));
    QCommandLineOption probeCurrency(
        QStringLiteral("probe-currency"),
        QStringLiteral("Convert currency from the terminal: --probe-currency <amount> <from> <to>."));
    QCommandLineOption probeCodec(
        QStringLiteral("probe-codec"),
        QStringLiteral("Encode, decode or hash text from the terminal: --probe-codec <operation> "
                       "<text>, then exit."),
        QStringLiteral("operation"));
    QCommandLineOption probeRegex(
        QStringLiteral("probe-regex"),
        QStringLiteral("Test a regex from the terminal: --probe-regex <pattern> <text>, then "
                       "exit."),
        QStringLiteral("pattern"));
    QCommandLineOption probeDiff(
        QStringLiteral("probe-diff"),
        QStringLiteral("Diff two files from the terminal: --probe-diff <a_path> <b_path>, then "
                       "exit."),
        QStringLiteral("a_path"));
    QCommandLineOption probeClipboard(
        QStringLiteral("probe-clipboard"),
        QStringLiteral("Print the current clipboard text, then exit."));
    QCommandLineOption probeSysinfo(
        QStringLiteral("probe-sysinfo"),
        QStringLiteral("Print system information from the terminal, then exit."),
        QStringLiteral("section"),
        QStringLiteral("all"));
    QCommandLineOption probeDns(
        QStringLiteral("probe-dns"),
        QStringLiteral("Resolve a host from the terminal, then exit."),
        QStringLiteral("host"));
    QCommandLineOption probePort(
        QStringLiteral("probe-port"),
        QStringLiteral("Check a TCP port from the terminal: --probe-port <host> <port>, then "
                       "exit."),
        QStringLiteral("host"));
    QCommandLineOption probeHttp(
        QStringLiteral("probe-http"),
        QStringLiteral("Send an HTTP HEAD request from the terminal, then exit."),
        QStringLiteral("url"));
    QCommandLineOption probeDictionary(
        QStringLiteral("probe-dictionary"),
        QStringLiteral("Look up a word in a dictionary from the terminal, then exit."),
        QStringLiteral("word"));
    QCommandLineOption probeStat(
        QStringLiteral("probe-stat"),
        QStringLiteral("Show file metadata from the terminal, then exit."),
        QStringLiteral("path"));
    QCommandLineOption probeHash(
        QStringLiteral("probe-hash"),
        QStringLiteral("Hash a file from the terminal, then exit."),
        QStringLiteral("path"));
    QCommandLineOption probeSqlite(
        QStringLiteral("probe-sqlite"),
        QStringLiteral("Run a read-only SQL query from the terminal: --probe-sqlite <path> <sql>."),
        QStringLiteral("path"));
    QCommandLineOption probeJson(
        QStringLiteral("probe-json"),
        QStringLiteral("Query JSON from the terminal: --probe-json <file-or-json> [query]."),
        QStringLiteral("file-or-json"));
    QCommandLineOption probeCsv(
        QStringLiteral("probe-csv"),
        QStringLiteral("Query a CSV file from the terminal: --probe-csv <path> [filter]."),
        QStringLiteral("path"));
    QCommandLineOption probeWiki(
        QStringLiteral("probe-wiki"),
        QStringLiteral("Summarise a Wikipedia article from the terminal, then exit."),
        QStringLiteral("title"));
    QCommandLineOption wikiLanguage(
        QStringLiteral("wiki-language"),
        QStringLiteral("Two- or three-letter language code for --probe-wiki (default en)."),
        QStringLiteral("code"));
    QCommandLineOption probeTls(
        QStringLiteral("probe-tls"),
        QStringLiteral("Inspect a TLS certificate from the terminal: --probe-tls <host> [port]."),
        QStringLiteral("host"));
    QCommandLineOption probePing(
        QStringLiteral("probe-ping"),
        QStringLiteral("Ping a host from the terminal, then exit."),
        QStringLiteral("host"));
    QCommandLineOption pingCount(
        QStringLiteral("ping-count"),
        QStringLiteral("Number of probes for --probe-ping (1-5, default 4)."),
        QStringLiteral("n"));
    QCommandLineOption probePublicIp(
        QStringLiteral("probe-public-ip"),
        QStringLiteral("Report this machine's public IP from the terminal, then exit."));
    QCommandLineOption probeWhois(
        QStringLiteral("probe-whois"),
        QStringLiteral("Look a host up in whois from the terminal, then exit."),
        QStringLiteral("host"));
    QCommandLineOption probeTrace(
        QStringLiteral("probe-trace"),
        QStringLiteral("Trace the route to a host from the terminal, then exit."),
        QStringLiteral("host"));
    QCommandLineOption probeGit(
        QStringLiteral("probe-git"),
        QStringLiteral("Run one read-only git operation from the terminal: --probe-git "
                       "<operation> [path] [ref] [file] [pattern], then exit."),
        QStringLiteral("operation"));
    QCommandLineOption probeXml(
        QStringLiteral("probe-xml"),
        QStringLiteral("Query an XML document from the terminal: --probe-xml "
                       "<file-or-xml> [query], then exit."),
        QStringLiteral("file-or-xml"));
    QCommandLineOption probeToml(
        QStringLiteral("probe-toml"),
        QStringLiteral("Query a TOML document from the terminal: --probe-toml "
                       "<file-or-toml> [query], then exit."),
        QStringLiteral("file-or-toml"));
    QCommandLineOption probeYaml(
        QStringLiteral("probe-yaml"),
        QStringLiteral("Query a YAML document from the terminal: --probe-yaml "
                       "<file-or-yaml> [query], then exit."),
        QStringLiteral("file-or-yaml"));
    QCommandLineOption probeText(
        QStringLiteral("probe-text"),
        QStringLiteral("Report text statistics from the terminal: --probe-text "
                       "<file-or-text>, then exit."),
        QStringLiteral("file-or-text"));
    QCommandLineOption probeTokens(
        QStringLiteral("probe-tokens"),
        QStringLiteral("Estimate a token count from the terminal: --probe-tokens "
                       "<file-or-text>, then exit."),
        QStringLiteral("file-or-text"));
    QCommandLineOption probeUrl(
        QStringLiteral("probe-url"),
        QStringLiteral("Parse a URL from the terminal: --probe-url <url> [operation], then "
                       "exit."),
        QStringLiteral("url"));
    QCommandLineOption probeColor(
        QStringLiteral("probe-color"),
        QStringLiteral("Convert a colour from the terminal: --probe-color <value>, then exit."),
        QStringLiteral("value"));
    QCommandLineOption probeSemver(
        QStringLiteral("probe-semver"),
        QStringLiteral("Compare two semantic versions: --probe-semver <a> <b>, then exit."));
    QCommandLineOption probeWhich(
        QStringLiteral("probe-which"),
        QStringLiteral("Locate a program on the PATH from the terminal: --probe-which "
                       "<command>, then exit."),
        QStringLiteral("command"));
    QCommandLineOption probeEnv(
        QStringLiteral("probe-env"),
        QStringLiteral("Read an environment variable or list variable names from the terminal: "
                       "--probe-env [name], then exit."));
    QCommandLineOption probeSun(
        QStringLiteral("probe-sun"),
        QStringLiteral("Compute sun times from the terminal: --probe-sun <latitude> "
                       "<longitude> [date] [timezone], then exit."));
    QCommandLineOption autoPrompt(
        QStringLiteral("auto-prompt"),
        QStringLiteral("After launch, send this prompt in a fresh thread (repeatable)."),
        QStringLiteral("text"));
    QCommandLineOption autoDelay(
        QStringLiteral("auto-delay"),
        QStringLiteral("Delay in ms between automated prompts (default 1200)."),
        QStringLiteral("ms"),
        QStringLiteral("1200"));

    parser.addOptions(
        {probeSearch, probeCount, probeContentFlag, probeContent, probeCalc, probeNow, probeWeather,
         weatherDays, weatherImperial, probeUnits, probeCurrency, probeCodec, probeRegex, probeDiff,
         probeClipboard, probeSysinfo, probeDns, probePort, probeHttp, probeDictionary, probeStat,
         probeHash, probeSqlite, probeJson, probeCsv, probeWiki, wikiLanguage, probeTls, probePing,
         pingCount, probePublicIp, probeWhois, probeTrace, probeGit, probeXml, probeToml,
         probeYaml, probeText, probeTokens, probeUrl, probeColor, probeSemver, probeWhich,
         probeEnv, probeSun});
    parser.addOption(autoPrompt);
    parser.addOption(autoDelay);
    parser.process(app);

    if (parser.isSet(probeSearch) || parser.isSet(probeContent))
        return runProbe(parser);

    if (parser.isSet(probeCalc)) {
        CalculatorTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("expression"), parser.value(probeCalc));
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeNow)) {
        TimeTool tool;
        QJsonObject arguments;
        const QString timezone = parser.value(probeNow).trimmed();
        if (!timezone.isEmpty())
            arguments.insert(QStringLiteral("timezone"), timezone);
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeWeather)) {
        WeatherTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("location"), parser.value(probeWeather));
        arguments.insert(QStringLiteral("days"), parser.value(weatherDays).toInt());
        if (parser.isSet(weatherImperial))
            arguments.insert(QStringLiteral("units"), QStringLiteral("imperial"));
        return runSimpleProbe(tool, arguments, 25000);
    }

    if (parser.isSet(probeUnits) || parser.isSet(probeCurrency)) {
        const QStringList positional = parser.positionalArguments();
        if (positional.size() != 3) {
            QTextStream err(stderr);
            err << "✗ expected <value> <from> <to>" << Qt::endl;
            return 1;
        }

        bool ok = false;
        const double value = positional.at(0).toDouble(&ok);
        if (!ok) {
            QTextStream err(stderr);
            err << "✗ value must be a number" << Qt::endl;
            return 1;
        }

        QJsonObject arguments;
        if (parser.isSet(probeUnits)) {
            arguments.insert(QStringLiteral("value"), value);
            arguments.insert(QStringLiteral("from"), positional.at(1));
            arguments.insert(QStringLiteral("to"), positional.at(2));
            UnitConvertTool tool;
            return runSimpleProbe(tool, arguments, 5000);
        }

        arguments.insert(QStringLiteral("amount"), value);
        arguments.insert(QStringLiteral("from"), positional.at(1));
        arguments.insert(QStringLiteral("to"), positional.at(2));
        CurrencyTool tool;
        return runSimpleProbe(tool, arguments, 20000);
    }

    if (parser.isSet(probeCodec)) {
        const QStringList positional = parser.positionalArguments();
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), parser.value(probeCodec).trimmed());
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("text"), positional.join(QLatin1Char(' ')));
        TextCodecTool tool;
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeRegex)) {
        const QStringList positional = parser.positionalArguments();
        QJsonObject arguments;
        arguments.insert(QStringLiteral("pattern"), parser.value(probeRegex).trimmed());
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("text"), positional.join(QLatin1Char(' ')));
        RegexTool tool;
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeDiff)) {
        const QStringList positional = parser.positionalArguments();
        if (positional.size() != 1) {
            QTextStream(stderr) << "✗ expected <a_path> <b_path>" << Qt::endl;
            return 1;
        }
        QJsonObject arguments;
        arguments.insert(QStringLiteral("a_path"), parser.value(probeDiff).trimmed());
        arguments.insert(QStringLiteral("b_path"), positional.at(0));
        DiffTool tool;
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeClipboard)) {
        ClipboardReadTool tool;
        return runSimpleProbe(tool, QJsonObject{}, 5000);
    }

    if (parser.isSet(probeSysinfo)) {
        QJsonObject arguments;
        const QString section = parser.value(probeSysinfo).trimmed();
        arguments.insert(QStringLiteral("section"),
                         section.isEmpty() ? QStringLiteral("all") : section);
        SysInfoTool tool;
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeDns)) {
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("dns"));
        arguments.insert(QStringLiteral("host"), parser.value(probeDns).trimmed());
        NetDiagTool tool;
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probePort)) {
        const QStringList positional = parser.positionalArguments();
        bool ok = false;
        const int port = positional.size() == 1 ? positional.at(0).toInt(&ok) : 0;
        if (positional.size() != 1 || !ok) {
            QTextStream(stderr) << "✗ expected <host> <port>" << Qt::endl;
            return 1;
        }
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("port"));
        arguments.insert(QStringLiteral("host"), parser.value(probePort).trimmed());
        arguments.insert(QStringLiteral("port"), port);
        NetDiagTool tool;
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probeHttp)) {
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("http"));
        arguments.insert(QStringLiteral("url"), parser.value(probeHttp).trimmed());
        NetDiagTool tool;
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probeDictionary)) {
        QJsonObject arguments;
        arguments.insert(QStringLiteral("word"), parser.value(probeDictionary).trimmed());
        DictionaryTool tool;
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probeStat)) {
        FileStatTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("path"), parser.value(probeStat).trimmed());
        return runSimpleProbe(tool, arguments, 10000);
    }

    if (parser.isSet(probeHash)) {
        HashFileTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("path"), parser.value(probeHash).trimmed());
        return runSimpleProbe(tool, arguments, 25000);
    }

    if (parser.isSet(probeSqlite)) {
        const QString sql = parser.positionalArguments().join(QLatin1Char(' ')).trimmed();
        if (sql.isEmpty()) {
            QTextStream(stderr) << "✗ expected <path> <sql>" << Qt::endl;
            return 1;
        }
        SqliteQueryTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("path"), parser.value(probeSqlite).trimmed());
        arguments.insert(QStringLiteral("sql"), sql);
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probeJson)) {
        const QString input = parser.value(probeJson);
        const QStringList positional = parser.positionalArguments();
        JsonQueryTool tool;
        QJsonObject arguments;
        if (QFileInfo::exists(input))
            arguments.insert(QStringLiteral("path"), input);
        else
            arguments.insert(QStringLiteral("json"), input);
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("query"), positional.at(0));
        return runSimpleProbe(tool, arguments, 10000);
    }

    if (parser.isSet(probeCsv)) {
        const QStringList positional = parser.positionalArguments();
        CsvQueryTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("path"), parser.value(probeCsv).trimmed());
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("filter"), positional.join(QLatin1Char(' ')));
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probeWiki)) {
        WikiSummaryTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("title"), parser.value(probeWiki).trimmed());
        const QString language = parser.value(wikiLanguage).trimmed();
        if (!language.isEmpty())
            arguments.insert(QStringLiteral("language"), language);
        return runSimpleProbe(tool, arguments, 20000);
    }

    if (parser.isSet(probeTls)) {
        const QStringList positional = parser.positionalArguments();
        NetDiagTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("tls"));
        arguments.insert(QStringLiteral("host"), parser.value(probeTls).trimmed());
        if (!positional.isEmpty()) {
            bool ok = false;
            const int port = positional.at(0).toInt(&ok);
            if (!ok) {
                QTextStream(stderr) << "✗ port must be a number" << Qt::endl;
                return 1;
            }
            arguments.insert(QStringLiteral("port"), port);
        }
        return runSimpleProbe(tool, arguments, 20000);
    }

    if (parser.isSet(probePing)) {
        NetDiagTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("ping"));
        arguments.insert(QStringLiteral("host"), parser.value(probePing).trimmed());
        const QString count = parser.value(pingCount).trimmed();
        if (!count.isEmpty()) {
            bool ok = false;
            const int value = count.toInt(&ok);
            if (!ok) {
                QTextStream(stderr) << "✗ --ping-count must be a number" << Qt::endl;
                return 1;
            }
            arguments.insert(QStringLiteral("count"), value);
        }
        return runSimpleProbe(tool, arguments, 20000);
    }

    if (parser.isSet(probePublicIp)) {
        NetDiagTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("public_ip"));
        return runSimpleProbe(tool, arguments, 20000);
    }

    if (parser.isSet(probeWhois)) {
        NetDiagTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("whois"));
        arguments.insert(QStringLiteral("host"), parser.value(probeWhois).trimmed());
        return runSimpleProbe(tool, arguments, 20000);
    }

    if (parser.isSet(probeTrace)) {
        NetDiagTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), QStringLiteral("trace"));
        arguments.insert(QStringLiteral("host"), parser.value(probeTrace).trimmed());
        return runSimpleProbe(tool, arguments, 25000);
    }

    if (parser.isSet(probeGit)) {
        const QStringList positional = parser.positionalArguments();
        const QStringList keys{
            QStringLiteral("path"),
            QStringLiteral("ref"),
            QStringLiteral("file"),
            QStringLiteral("pattern"),
        };
        GitInfoTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("operation"), parser.value(probeGit).trimmed());
        for (int i = 0; i < positional.size() && i < keys.size(); ++i)
            arguments.insert(keys.at(i), positional.at(i));
        return runSimpleProbe(tool, arguments, 15000);
    }

    if (parser.isSet(probeXml)) {
        const QString input = parser.value(probeXml);
        const QStringList positional = parser.positionalArguments();
        XmlQueryTool tool;
        QJsonObject arguments;
        if (QFileInfo::exists(input))
            arguments.insert(QStringLiteral("path"), input);
        else
            arguments.insert(QStringLiteral("xml"), input);
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("query"), positional.at(0));
        return runSimpleProbe(tool, arguments, 10000);
    }

    if (parser.isSet(probeToml)) {
        const QString input = parser.value(probeToml);
        const QStringList positional = parser.positionalArguments();
        TomlQueryTool tool;
        QJsonObject arguments;
        if (QFileInfo::exists(input))
            arguments.insert(QStringLiteral("path"), input);
        else
            arguments.insert(QStringLiteral("toml"), input);
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("query"), positional.at(0));
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeYaml)) {
        const QString input = parser.value(probeYaml);
        const QStringList positional = parser.positionalArguments();
        YamlQueryTool tool;
        QJsonObject arguments;
        if (QFileInfo::exists(input))
            arguments.insert(QStringLiteral("path"), input);
        else
            arguments.insert(QStringLiteral("yaml"), input);
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("query"), positional.at(0));
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeText)) {
        const QString input = parser.value(probeText);
        TextStatsTool tool;
        QJsonObject arguments;
        if (QFileInfo::exists(input))
            arguments.insert(QStringLiteral("path"), input);
        else
            arguments.insert(QStringLiteral("text"), input);
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeTokens)) {
        const QString input = parser.value(probeTokens);
        TokenCountTool tool;
        QJsonObject arguments;
        if (QFileInfo::exists(input))
            arguments.insert(QStringLiteral("path"), input);
        else
            arguments.insert(QStringLiteral("text"), input);
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeUrl)) {
        const QStringList positional = parser.positionalArguments();
        QJsonObject arguments;
        arguments.insert(QStringLiteral("url"), parser.value(probeUrl).trimmed());
        if (!positional.isEmpty())
            arguments.insert(QStringLiteral("operation"), positional.at(0));
        UrlParseTool tool;
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeColor)) {
        ColorConvertTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("value"), parser.value(probeColor).trimmed());
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeSemver)) {
        const QStringList positional = parser.positionalArguments();
        if (positional.size() < 2) {
            QTextStream(stderr) << "✗ expected <a> <b>" << Qt::endl;
            return 1;
        }
        SemverCompareTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("a"), positional.at(0));
        arguments.insert(QStringLiteral("b"), positional.at(1));
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeWhich)) {
        WhichTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("command"), parser.value(probeWhich).trimmed());
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeEnv)) {
        EnvVarTool tool;
        QJsonObject arguments;
        const QString name = parser.positionalArguments().value(0);
        if (!name.isEmpty())
            arguments.insert(QStringLiteral("name"), name);
        return runSimpleProbe(tool, arguments, 5000);
    }

    if (parser.isSet(probeSun)) {
        const QStringList positional = parser.positionalArguments();
        if (positional.size() < 2) {
            QTextStream(stderr) << "✗ expected <latitude> <longitude>" << Qt::endl;
            return 1;
        }
        bool ok = false;
        const double latitude = positional.at(0).toDouble(&ok);
        if (!ok) {
            QTextStream(stderr) << "✗ expected <latitude> <longitude>" << Qt::endl;
            return 1;
        }
        const double longitude = positional.at(1).toDouble(&ok);
        if (!ok) {
            QTextStream(stderr) << "✗ expected <latitude> <longitude>" << Qt::endl;
            return 1;
        }
        SunTimesTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("latitude"), latitude);
        arguments.insert(QStringLiteral("longitude"), longitude);
        if (positional.size() > 2)
            arguments.insert(QStringLiteral("date"), positional.at(2));
        if (positional.size() > 3)
            arguments.insert(QStringLiteral("timezone"), positional.at(3));
        return runSimpleProbe(tool, arguments, 5000);
    }

    MainWindow window;
    window.show();

    const QStringList autoPrompts = parser.values(autoPrompt);
    if (!autoPrompts.isEmpty()) {
        bool ok = false;
        int delayMs = parser.value(autoDelay).toInt(&ok);
        if (!ok)
            delayMs = 1200;
        window.startAutomation(autoPrompts, delayMs);
    }

    return app.exec();
}
