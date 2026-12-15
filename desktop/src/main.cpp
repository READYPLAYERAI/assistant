#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QEventLoop>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

#include <functional>

#include <KAboutData>
#include <KAboutLicense>

#include "BrowserEngine.h"
#include "CalculatorTool.h"
#include "ClipboardReadTool.h"
#include "CurrencyTool.h"
#include "DictionaryTool.h"
#include "DiffTool.h"
#include "FetchPageTool.h"
#include "KagiLoginDialog.h"
#include "KagiSearchProvider.h"
#include "MainWindow.h"
#include "NetDiagTool.h"
#include "RegexTool.h"
#include "SysInfoTool.h"
#include "TextCodecTool.h"
#include "TimeTool.h"
#include "Tool.h"
#include "UnitConvertTool.h"
#include "WebSearchTool.h"
#include "WeatherTool.h"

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

    parser.addOptions(
        {probeSearch, probeCount, probeContentFlag, probeContent, probeCalc, probeNow, probeWeather,
         weatherDays, weatherImperial, probeUnits, probeCurrency, probeCodec, probeRegex, probeDiff,
         probeClipboard, probeSysinfo, probeDns, probePort, probeHttp, probeDictionary});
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

    MainWindow window;
    window.show();

    return app.exec();
}
