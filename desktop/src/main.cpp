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
#include "CurrencyTool.h"
#include "FetchPageTool.h"
#include "KagiLoginDialog.h"
#include "KagiSearchProvider.h"
#include "MainWindow.h"
#include "Tool.h"
#include "UnitConvertTool.h"
#include "WebSearchTool.h"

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
    QCommandLineOption probeUnits(
        QStringLiteral("probe-units"),
        QStringLiteral("Convert units from the terminal: --probe-units <value> <from> <to>."));
    QCommandLineOption probeCurrency(
        QStringLiteral("probe-currency"),
        QStringLiteral("Convert currency from the terminal: --probe-currency <amount> <from> <to>."));

    parser.addOptions(
        {probeSearch, probeCount, probeContentFlag, probeContent, probeCalc, probeUnits, probeCurrency});
    parser.process(app);

    if (parser.isSet(probeSearch) || parser.isSet(probeContent))
        return runProbe(parser);

    if (parser.isSet(probeCalc)) {
        CalculatorTool tool;
        QJsonObject arguments;
        arguments.insert(QStringLiteral("expression"), parser.value(probeCalc));
        return runSimpleProbe(tool, arguments, 5000);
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

    MainWindow window;
    window.show();

    return app.exec();
}
