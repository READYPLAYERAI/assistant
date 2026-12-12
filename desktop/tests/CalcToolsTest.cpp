#include "ExpressionParser.h"
#include "CalculatorTool.h"
#include "UnitConverter.h"
#include "UnitConvertTool.h"
#include "CurrencyTool.h"

#include <QtTest>
#include <QJsonObject>

#include <cmath>
#include <limits>

class ExpressionParserTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void evaluates_data();
    void evaluates();
    void errors_data();
    void errors();
};

void ExpressionParserTest::evaluates_data()
{
    QTest::addColumn<QString>("expression");
    QTest::addColumn<double>("expected");

    QTest::newRow("addition") << QStringLiteral("2+2") << 4.0;
    QTest::newRow("precedence") << QStringLiteral("2+3*4") << 14.0;
    QTest::newRow("parentheses") << QStringLiteral("(2+3)*4") << 20.0;
    QTest::newRow("unary-power") << QStringLiteral("-2^2") << -4.0;
    QTest::newRow("right-assoc-power") << QStringLiteral("2^3^2") << 512.0;
    QTest::newRow("negative-exponent") << QStringLiteral("2^-3") << 0.125;
    QTest::newRow("modulo") << QStringLiteral("10%3") << 1.0;
    QTest::newRow("percent-of") << QStringLiteral("50% of 200") << 100.0;
    QTest::newRow("percent-postfix") << QStringLiteral("10%") << 0.1;
    QTest::newRow("percent-subtract") << QStringLiteral("50% - 10") << -9.5;
    QTest::newRow("factorial") << QStringLiteral("5!") << 120.0;
    QTest::newRow("sqrt") << QStringLiteral("sqrt(9)") << 3.0;
    QTest::newRow("min") << QStringLiteral("min(3,5)") << 3.0;
    QTest::newRow("pow") << QStringLiteral("pow(2,10)") << 1024.0;
    QTest::newRow("hex") << QStringLiteral("0x1F") << 31.0;
    QTest::newRow("binary") << QStringLiteral("0b1010") << 10.0;
    QTest::newRow("pi") << QStringLiteral("pi") << 3.141592653589793;
    QTest::newRow("combined") << QStringLiteral("(1+2)*(3+4)") << 21.0;
}

void ExpressionParserTest::evaluates()
{
    QFETCH(QString, expression);
    QFETCH(double, expected);

    const CalcResult result = ExpressionParser::evaluate(expression);
    QVERIFY2(result.ok, qPrintable(result.error));

    const double tolerance = 1e-9 * std::max(1.0, std::abs(expected));
    QVERIFY2(std::abs(result.value - expected) <= tolerance,
             qPrintable(QStringLiteral("%1: got %2, expected %3")
                            .arg(expression)
                            .arg(result.value)
                            .arg(expected)));
}

void ExpressionParserTest::errors_data()
{
    QTest::addColumn<QString>("expression");

    QTest::newRow("empty") << QString();
    QTest::newRow("trailing-operator") << QStringLiteral("2+");
    QTest::newRow("unclosed-call") << QStringLiteral("sqrt(");
    QTest::newRow("unknown-function") << QStringLiteral("foo(1)");
    QTest::newRow("division-by-zero") << QStringLiteral("1/0");
    QTest::newRow("negative-factorial") << QStringLiteral("(-1)!");
    QTest::newRow("double-star") << QStringLiteral("2**3");
    QTest::newRow("out-of-range") << QStringLiteral("1e999");
    QTest::newRow("unbalanced") << QStringLiteral("(1+2");
}

void ExpressionParserTest::errors()
{
    QFETCH(QString, expression);

    const CalcResult result = ExpressionParser::evaluate(expression);
    QVERIFY(!result.ok);
    QVERIFY(!result.error.isEmpty());
}

class CalculatorToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void evaluates();
    void rejectsEmpty();
};

void CalculatorToolTest::metadata()
{
    CalculatorTool tool;
    QCOMPARE(tool.name(), QStringLiteral("calculate"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    QVERIFY(schema.value(QStringLiteral("properties"))
                .toObject()
                .contains(QStringLiteral("expression")));
    QVERIFY(schema.value(QStringLiteral("required"))
                .toArray()
                .contains(QStringLiteral("expression")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
}

void CalculatorToolTest::evaluates()
{
    CalculatorTool tool;

    {
        int calls = 0;
        ToolResult result;
        tool.run(QJsonObject{{"expression", "2+2*3"}}, [&](const ToolResult &r) {
            ++calls;
            result = r;
        });
        QCOMPARE(calls, 1);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("8"));
    }

    {
        int calls = 0;
        ToolResult result;
        tool.run(QJsonObject{{"expression", "50% of 200"}}, [&](const ToolResult &r) {
            ++calls;
            result = r;
        });
        QCOMPARE(calls, 1);
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("100"));
    }

    {
        int calls = 0;
        ToolResult result;
        tool.run(QJsonObject{{"expression", "sqrt(2)"}}, [&](const ToolResult &r) {
            ++calls;
            result = r;
        });
        QCOMPARE(calls, 1);
        QVERIFY(result.ok);
        QVERIFY(result.output.startsWith(QStringLiteral("1.4142")));
    }
}

void CalculatorToolTest::rejectsEmpty()
{
    CalculatorTool tool;

    {
        int calls = 0;
        ToolResult result;
        tool.run(QJsonObject{}, [&](const ToolResult &r) {
            ++calls;
            result = r;
        });
        QCOMPARE(calls, 1);
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        int calls = 0;
        ToolResult result;
        tool.run(QJsonObject{{"expression", "   "}}, [&](const ToolResult &r) {
            ++calls;
            result = r;
        });
        QCOMPARE(calls, 1);
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }
}

class UnitConverterTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void converts_data();
    void converts();
    void rejectsUnknownAndCrossCategory();
    void sameUnitIsIdentity();
};

void UnitConverterTest::converts_data()
{
    QTest::addColumn<QString>("from");
    QTest::addColumn<QString>("to");
    QTest::addColumn<double>("input");
    QTest::addColumn<double>("expected");

    QTest::newRow("km-to-mi") << QStringLiteral("km") << QStringLiteral("mi") << 10.0 << 6.213711922373339;
    QTest::newRow("mi-to-km") << QStringLiteral("mi") << QStringLiteral("km") << 1.0 << 1.609344;
    QTest::newRow("c-to-f") << QStringLiteral("c") << QStringLiteral("f") << 0.0 << 32.0;
    QTest::newRow("f-to-c") << QStringLiteral("f") << QStringLiteral("c") << 32.0 << 0.0;
    QTest::newRow("c-to-k") << QStringLiteral("c") << QStringLiteral("k") << 100.0 << 373.15;
    QTest::newRow("kg-to-lb") << QStringLiteral("kg") << QStringLiteral("lb") << 1.0 << 2.2046226218487757;
    QTest::newRow("gal-to-l") << QStringLiteral("gal") << QStringLiteral("l") << 1.0 << 3.785411784;
    QTest::newRow("byte-to-bit") << QStringLiteral("byte") << QStringLiteral("bit") << 1.0 << 8.0;
    QTest::newRow("kib-to-byte") << QStringLiteral("kib") << QStringLiteral("byte") << 1.0 << 1024.0;
    QTest::newRow("mps-to-kph") << QStringLiteral("mps") << QStringLiteral("kph") << 1.0 << 3.6;
    QTest::newRow("deg-to-rad") << QStringLiteral("deg") << QStringLiteral("rad") << 180.0 << 3.141592653589793;
    QTest::newRow("case-insensitive") << QStringLiteral("KM") << QStringLiteral("MI") << 10.0 << 6.213711922373339;
    QTest::newRow("metres-to-feet") << QStringLiteral("metres") << QStringLiteral("feet") << 1.0 << 3.280839895013123;
    QTest::newRow("hour-to-min") << QStringLiteral("hour") << QStringLiteral("min") << 1.0 << 60.0;
}

void UnitConverterTest::converts()
{
    QFETCH(QString, from);
    QFETCH(QString, to);
    QFETCH(double, input);
    QFETCH(double, expected);

    const UnitResult result = UnitConverter::convert(input, from, to);
    QVERIFY2(result.ok, qPrintable(result.error));

    const double tolerance = 1e-9 * std::max(1.0, std::abs(expected));
    QVERIFY2(std::abs(result.value - expected) <= tolerance,
             qPrintable(QStringLiteral("%1 -> %2: got %3, expected %4")
                            .arg(from)
                            .arg(to)
                            .arg(result.value)
                            .arg(expected)));
    QVERIFY(!result.fromUnit.isEmpty());
    QVERIFY(!result.toUnit.isEmpty());
    QVERIFY(!result.category.isEmpty());
}

void UnitConverterTest::rejectsUnknownAndCrossCategory()
{
    {
        const UnitResult result = UnitConverter::convert(1.0, QStringLiteral("xyz"), QStringLiteral("m"));
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("unknown unit")));
    }

    {
        const UnitResult result = UnitConverter::convert(1.0, QStringLiteral("m"), QStringLiteral("kg"));
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("cannot convert")));
    }

    {
        const UnitResult result = UnitConverter::convert(std::numeric_limits<double>::infinity(),
                                                         QStringLiteral("m"), QStringLiteral("ft"));
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("finite")));
    }

    QVERIFY(!UnitConverter::convert(std::numeric_limits<double>::infinity(), QStringLiteral("km"),
                                    QStringLiteral("km"))
                 .ok);
    QVERIFY(!UnitConverter::convert(std::numeric_limits<double>::quiet_NaN(), QStringLiteral("m"),
                                    QStringLiteral("m"))
                 .ok);
}

void UnitConverterTest::sameUnitIsIdentity()
{
    {
        const UnitResult result = UnitConverter::convert(5.0, QStringLiteral("km"), QStringLiteral("km"));
        QVERIFY(result.ok);
        QCOMPARE(result.value, 5.0);
    }

    {
        const UnitResult result = UnitConverter::convert(2.0, QStringLiteral("Metres"), QStringLiteral("m"));
        QVERIFY(result.ok);
        QCOMPARE(result.value, 2.0);
    }
}

class UnitConvertToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void converts();
    void rejectsBadArguments();
};

void UnitConvertToolTest::metadata()
{
    UnitConvertTool tool;
    QCOMPARE(tool.name(), QStringLiteral("convert_units"));
    QCOMPARE(tool.timeoutMs(), 5000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("value")));
    QVERIFY(properties.contains(QStringLiteral("from")));
    QVERIFY(properties.contains(QStringLiteral("to")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("value")));
    QVERIFY(required.contains(QStringLiteral("from")));
    QVERIFY(required.contains(QStringLiteral("to")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    QCOMPARE(properties.value(QStringLiteral("value"))
                 .toObject()
                 .value(QStringLiteral("type"))
                 .toString(),
             QStringLiteral("number"));
}

void UnitConvertToolTest::converts()
{
    UnitConvertTool tool;

    auto run = [&](const QJsonObject &args) -> ToolResult {
        int calls = 0;
        ToolResult result;
        tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
        QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                       __FILE__, __LINE__);
        return result;
    };

    {
        const ToolResult result = run(QJsonObject{{"value", 10}, {"from", "km"}, {"to", "mi"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("10 km = 6.21371192237 mi"));
    }

    {
        const ToolResult result = run(QJsonObject{{"value", 0}, {"from", "c"}, {"to", "f"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("0 c = 32 f"));
    }

    {
        const ToolResult result = run(QJsonObject{{"value", "1"}, {"from", "kg"}, {"to", "lb"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("1 kg = 2.20462262185 lb"));
    }

    {
        const ToolResult result = run(QJsonObject{{"value", 5}, {"from", "KM"}, {"to", "km"}});
        QVERIFY(result.ok);
        QCOMPARE(result.output, QStringLiteral("5 km = 5 km"));
    }
}

void UnitConvertToolTest::rejectsBadArguments()
{
    UnitConvertTool tool;

    auto run = [&](const QJsonObject &args) -> ToolResult {
        int calls = 0;
        ToolResult result;
        tool.run(args, [&](const ToolResult &r) { ++calls; result = r; });
        QTest::qVerify(calls == 1, "calls == 1", "done must be called exactly once",
                       __FILE__, __LINE__);
        return result;
    };

    {
        const ToolResult result = run(QJsonObject{{"value", 1}, {"from", ""}, {"to", "m"}});
        QVERIFY(!result.ok);
        QVERIFY(!result.error.isEmpty());
    }

    {
        const ToolResult result = run(QJsonObject{{"value", 1}, {"from", "m"}, {"to", ""}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = run(QJsonObject{{"value", 1}, {"from", "m"}, {"to", "kg"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("cannot convert")));
    }

    {
        const ToolResult result = run(QJsonObject{{"value", "abc"}, {"from", "m"}, {"to", "ft"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("number")));
    }

    {
        const ToolResult result = run(QJsonObject{{"value", true}, {"from", "m"}, {"to", "ft"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = run(QJsonObject{});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = run(QJsonObject{{"value", 1}, {"from", "xyz"}, {"to", "m"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("unknown unit")));
    }
}

class CurrencyToolTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadata();
    void converts();
    void sameCurrencySkipsFetch();
    void reportsUnsupportedCurrency();
    void reportsMalformedPayload();
    void reportsFetcherError();
    void cachesRates();
    void cancelSuppressesCallback();
    void rejectsBadArguments();
};

static QJsonObject samplePayload()
{
    return QJsonObject{
        {QStringLiteral("amount"), 1.0},
        {QStringLiteral("base"), QStringLiteral("USD")},
        {QStringLiteral("date"), QStringLiteral("2026-12-10")},
        {QStringLiteral("rates"),
         QJsonObject{{QStringLiteral("EUR"), 0.92}, {QStringLiteral("GBP"), 0.79}}}};
}

void CurrencyToolTest::metadata()
{
    CurrencyTool tool;
    QCOMPARE(tool.name(), QStringLiteral("convert_currency"));
    QCOMPARE(tool.timeoutMs(), 15000);
    QVERIFY(tool.isConcurrentSafe());

    const QJsonObject schema = tool.parameterSchema();
    QCOMPARE(schema.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
    const QJsonObject properties = schema.value(QStringLiteral("properties")).toObject();
    QVERIFY(properties.contains(QStringLiteral("amount")));
    QVERIFY(properties.contains(QStringLiteral("from")));
    QVERIFY(properties.contains(QStringLiteral("to")));
    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    QVERIFY(required.contains(QStringLiteral("amount")));
    QVERIFY(required.contains(QStringLiteral("from")));
    QVERIFY(required.contains(QStringLiteral("to")));
    QCOMPARE(schema.value(QStringLiteral("additionalProperties")).toBool(), false);
    QCOMPARE(properties.value(QStringLiteral("amount"))
                 .toObject()
                 .value(QStringLiteral("type"))
                 .toString(),
             QStringLiteral("number"));
}

void CurrencyToolTest::converts()
{
    int calls = 0;
    CurrencyTool tool([&](const QString &, auto done) {
        ++calls;
        done(true, samplePayload(), QString());
    });

    int doneCalls = 0;
    ToolResult result;
    tool.run(QJsonObject{{"amount", 10}, {"from", "USD"}, {"to", "EUR"}},
             [&](const ToolResult &r) {
                 ++doneCalls;
                 result = r;
             });
    QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    QVERIFY(result.ok);
    QCOMPARE(result.output,
             QStringLiteral("10 USD = 9.2 EUR (1 USD = 0.92 EUR; ECB reference, 2026-12-10)"));
    QCOMPARE(calls, 1);
}

void CurrencyToolTest::sameCurrencySkipsFetch()
{
    int calls = 0;
    CurrencyTool tool([&](const QString &, auto) { ++calls; });

    int doneCalls = 0;
    ToolResult result;
    tool.run(QJsonObject{{"amount", 10}, {"from", "USD"}, {"to", "USD"}},
             [&](const ToolResult &r) {
                 ++doneCalls;
                 result = r;
             });
    QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    QVERIFY(result.ok);
    QCOMPARE(result.output, QStringLiteral("10 USD = 10 USD"));
    QCOMPARE(calls, 0);
}

void CurrencyToolTest::reportsUnsupportedCurrency()
{
    CurrencyTool tool([](const QString &, auto done) { done(true, samplePayload(), QString()); });

    int doneCalls = 0;
    ToolResult result;
    tool.run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "JPY"}},
             [&](const ToolResult &r) {
                 ++doneCalls;
                 result = r;
             });
    QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("not supported")));
    QVERIFY(result.error.contains(QStringLiteral("EUR")));
}

void CurrencyToolTest::reportsMalformedPayload()
{
    CurrencyTool tool([](const QString &, auto done) { done(true, QJsonObject{}, QString()); });

    int doneCalls = 0;
    ToolResult result;
    tool.run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "EUR"}},
             [&](const ToolResult &r) {
                 ++doneCalls;
                 result = r;
             });
    QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    QVERIFY(!result.ok);
    QVERIFY(result.error.contains(QStringLiteral("parse")));
}

void CurrencyToolTest::reportsFetcherError()
{
    CurrencyTool tool(
        [](const QString &, auto done) { done(false, {}, QStringLiteral("boom")); });

    int doneCalls = 0;
    ToolResult result;
    tool.run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "EUR"}},
             [&](const ToolResult &r) {
                 ++doneCalls;
                 result = r;
             });
    QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                   __FILE__, __LINE__);
    QVERIFY(!result.ok);
    QCOMPARE(result.error, QStringLiteral("boom"));
}

void CurrencyToolTest::cachesRates()
{
    int calls = 0;
    CurrencyTool tool([&](const QString &, auto done) {
        ++calls;
        done(true, samplePayload(), QString());
    });

    auto run = [&](const QJsonObject &args) -> ToolResult {
        int doneCalls = 0;
        ToolResult result;
        tool.run(args, [&](const ToolResult &r) {
            ++doneCalls;
            result = r;
        });
        QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                       __FILE__, __LINE__);
        return result;
    };

    const ToolResult first = run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "EUR"}});
    const ToolResult second = run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "EUR"}});
    QVERIFY(first.ok);
    QVERIFY(second.ok);
    QCOMPARE(calls, 1);
}

void CurrencyToolTest::cancelSuppressesCallback()
{
    int calls = 0;
    std::function<void(bool, const QJsonObject &, const QString &)> saved;
    CurrencyTool tool([&](const QString &, auto done) { saved = done; });
    tool.run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "EUR"}},
             [&](const ToolResult &) { ++calls; });
    QVERIFY(saved != nullptr);
    tool.cancel();
    saved(true, samplePayload(), QString());
    QCOMPARE(calls, 0);
}

void CurrencyToolTest::rejectsBadArguments()
{
    CurrencyTool tool([](const QString &, auto done) { done(true, samplePayload(), QString()); });

    auto run = [&](const QJsonObject &args) -> ToolResult {
        int doneCalls = 0;
        ToolResult result;
        tool.run(args, [&](const ToolResult &r) {
            ++doneCalls;
            result = r;
        });
        QTest::qVerify(doneCalls == 1, "doneCalls == 1", "done must be called exactly once",
                       __FILE__, __LINE__);
        return result;
    };

    {
        const ToolResult result = run(QJsonObject{{"from", "USD"}, {"to", "EUR"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = run(QJsonObject{{"amount", "abc"}, {"from", "USD"}, {"to", "EUR"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("number")));
    }

    {
        const ToolResult result = run(QJsonObject{{"amount", 1}, {"from", "US"}, {"to", "EUR"}});
        QVERIFY(!result.ok);
        QVERIFY(result.error.contains(QStringLiteral("three letters")));
    }

    {
        const ToolResult result = run(QJsonObject{{"amount", 1}, {"from", "USD"}, {"to", "EURO"}});
        QVERIFY(!result.ok);
    }

    {
        const ToolResult result = run(QJsonObject{{"amount", 1}, {"from", ""}, {"to", "EUR"}});
        QVERIFY(!result.ok);
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int status = 0;
    ExpressionParserTest exprTc;
    status |= QTest::qExec(&exprTc, argc, argv);
    CalculatorToolTest calcTc;
    status |= QTest::qExec(&calcTc, argc, argv);
    UnitConverterTest unitsTc;
    status |= QTest::qExec(&unitsTc, argc, argv);
    UnitConvertToolTest unitsToolTc;
    status |= QTest::qExec(&unitsToolTc, argc, argv);
    CurrencyToolTest currencyToolTc;
    status |= QTest::qExec(&currencyToolTc, argc, argv);
    return status;
}

#include "CalcToolsTest.moc"
