#include "ExpressionParser.h"

#include <QVector>

#include <algorithm>
#include <cmath>

namespace {

enum class TokenType {
    Number,
    Identifier,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Caret,
    Bang,
    LParen,
    RParen,
    Comma,
    End,
};

struct Token {
    TokenType type = TokenType::End;
    QString text;
    double number = 0.0;
};

bool isAsciiLetter(QChar c)
{
    return (c >= QLatin1Char('a') && c <= QLatin1Char('z'))
        || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'));
}

bool isAsciiDigit(QChar c)
{
    return c >= QLatin1Char('0') && c <= QLatin1Char('9');
}

bool isHexDigit(QChar c)
{
    return isAsciiDigit(c) || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))
        || (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
}

QString unexpectedMessage(const Token &token)
{
    if (token.type == TokenType::End)
        return QStringLiteral("unexpected end of expression");
    return QStringLiteral("unexpected token \"%1\"").arg(token.text);
}

bool tokenize(const QString &input, QVector<Token> *tokens, QString *error)
{
    const int size = input.size();
    int i = 0;
    while (i < size) {
        const QChar c = input.at(i);
        if (c.isSpace()) {
            ++i;
            continue;
        }

        if (isAsciiDigit(c) || (c == QLatin1Char('.') && i + 1 < size && isAsciiDigit(input.at(i + 1)))) {
            const int start = i;

            if (c == QLatin1Char('0') && i + 1 < size
                && (input.at(i + 1) == QLatin1Char('x') || input.at(i + 1) == QLatin1Char('X'))) {
                i += 2;
                const int digitsStart = i;
                while (i < size && isHexDigit(input.at(i)))
                    ++i;
                const QString text = input.mid(start, i - start);
                bool ok = false;
                const qulonglong value = input.mid(digitsStart, i - digitsStart).toULongLong(&ok, 16);
                if (!ok) {
                    *error = QStringLiteral("invalid number \"%1\"").arg(text);
                    return false;
                }
                Token token;
                token.type = TokenType::Number;
                token.text = text;
                token.number = static_cast<double>(value);
                tokens->append(token);
                continue;
            }

            if (c == QLatin1Char('0') && i + 1 < size
                && (input.at(i + 1) == QLatin1Char('b') || input.at(i + 1) == QLatin1Char('B'))) {
                i += 2;
                const int digitsStart = i;
                while (i < size && (input.at(i) == QLatin1Char('0') || input.at(i) == QLatin1Char('1')))
                    ++i;
                const QString text = input.mid(start, i - start);
                bool ok = false;
                const qulonglong value = input.mid(digitsStart, i - digitsStart).toULongLong(&ok, 2);
                if (!ok) {
                    *error = QStringLiteral("invalid number \"%1\"").arg(text);
                    return false;
                }
                Token token;
                token.type = TokenType::Number;
                token.text = text;
                token.number = static_cast<double>(value);
                tokens->append(token);
                continue;
            }

            while (i < size && isAsciiDigit(input.at(i)))
                ++i;
            if (i < size && input.at(i) == QLatin1Char('.')) {
                ++i;
                while (i < size && isAsciiDigit(input.at(i)))
                    ++i;
            }
            if (i < size && (input.at(i) == QLatin1Char('e') || input.at(i) == QLatin1Char('E'))) {
                const int save = i;
                ++i;
                if (i < size && (input.at(i) == QLatin1Char('+') || input.at(i) == QLatin1Char('-')))
                    ++i;
                if (i < size && isAsciiDigit(input.at(i))) {
                    while (i < size && isAsciiDigit(input.at(i)))
                        ++i;
                } else {
                    i = save;
                }
            }

            const QString text = input.mid(start, i - start);
            bool ok = false;
            const double value = text.toDouble(&ok);
            if (!ok) {
                *error = QStringLiteral("invalid number \"%1\"").arg(text);
                return false;
            }
            if (!std::isfinite(value)) {
                *error = QStringLiteral("number is out of range");
                return false;
            }
            Token token;
            token.type = TokenType::Number;
            token.text = text;
            token.number = value;
            tokens->append(token);
            continue;
        }

        if (isAsciiLetter(c) || c == QLatin1Char('_')) {
            const int start = i;
            ++i;
            while (i < size
                   && (isAsciiLetter(input.at(i)) || isAsciiDigit(input.at(i))
                       || input.at(i) == QLatin1Char('_'))) {
                ++i;
            }
            Token token;
            token.type = TokenType::Identifier;
            token.text = input.mid(start, i - start);
            tokens->append(token);
            continue;
        }

        TokenType type = TokenType::End;
        switch (c.unicode()) {
        case u'+':
            type = TokenType::Plus;
            break;
        case u'-':
            type = TokenType::Minus;
            break;
        case u'*':
            type = TokenType::Star;
            break;
        case u'/':
            type = TokenType::Slash;
            break;
        case u'%':
            type = TokenType::Percent;
            break;
        case u'^':
            type = TokenType::Caret;
            break;
        case u'!':
            type = TokenType::Bang;
            break;
        case u'(':
            type = TokenType::LParen;
            break;
        case u')':
            type = TokenType::RParen;
            break;
        case u',':
            type = TokenType::Comma;
            break;
        default:
            *error = QStringLiteral("unexpected token \"%1\"").arg(c);
            return false;
        }

        Token token;
        token.type = type;
        token.text = QString(c);
        tokens->append(token);
        ++i;
    }

    Token end;
    end.type = TokenType::End;
    tokens->append(end);
    return true;
}

bool startsValue(const Token &token)
{
    if (token.type == TokenType::Number || token.type == TokenType::LParen)
        return true;
    if (token.type == TokenType::Identifier && token.text.toLower() != QStringLiteral("of"))
        return true;
    return false;
}

struct Parser {
    QVector<Token> tokens;
    int pos = 0;
    QString error;

    const Token &current() const { return tokens.at(pos); }

    const Token &peek(int offset = 1) const
    {
        const int index = std::min(pos + offset, static_cast<int>(tokens.size()) - 1);
        return tokens.at(index);
    }

    void advance() { pos = std::min(pos + 1, static_cast<int>(tokens.size()) - 1); }

    bool fail(const QString &message)
    {
        error = message;
        return false;
    }

    bool parseExpression(double *out)
    {
        double value = 0.0;
        if (!parseTerm(&value))
            return false;

        while (current().type == TokenType::Plus || current().type == TokenType::Minus) {
            const TokenType op = current().type;
            advance();
            double rhs = 0.0;
            if (!parseTerm(&rhs))
                return false;
            value = (op == TokenType::Plus) ? value + rhs : value - rhs;
        }

        *out = value;
        return true;
    }

    bool parseTerm(double *out)
    {
        double value = 0.0;
        if (!parseUnary(&value))
            return false;

        while (true) {
            const TokenType type = current().type;
            if (type == TokenType::Star || type == TokenType::Slash || type == TokenType::Percent) {
                advance();
                double rhs = 0.0;
                if (!parseUnary(&rhs))
                    return false;
                if (type == TokenType::Star) {
                    value *= rhs;
                } else if (type == TokenType::Slash) {
                    if (rhs == 0.0)
                        return fail(QStringLiteral("division by zero"));
                    value /= rhs;
                } else {
                    if (rhs == 0.0)
                        return fail(QStringLiteral("modulo by zero"));
                    value = std::fmod(value, rhs);
                }
            } else if (type == TokenType::Identifier
                       && current().text.toLower() == QStringLiteral("of")) {
                advance();
                double rhs = 0.0;
                if (!parseUnary(&rhs))
                    return false;
                value *= rhs;
            } else {
                break;
            }
        }

        *out = value;
        return true;
    }

    bool parseUnary(double *out)
    {
        if (current().type == TokenType::Plus) {
            advance();
            return parseUnary(out);
        }
        if (current().type == TokenType::Minus) {
            advance();
            double value = 0.0;
            if (!parseUnary(&value))
                return false;
            *out = -value;
            return true;
        }
        return parsePower(out);
    }

    bool parsePower(double *out)
    {
        double base = 0.0;
        if (!parsePostfix(&base))
            return false;

        if (current().type == TokenType::Caret) {
            advance();
            double exponent = 0.0;
            if (!parseUnary(&exponent))
                return false;
            *out = std::pow(base, exponent);
            return true;
        }

        *out = base;
        return true;
    }

    bool parsePostfix(double *out)
    {
        double value = 0.0;
        if (!parsePrimary(&value))
            return false;

        while (true) {
            if (current().type == TokenType::Bang) {
                advance();
                if (value < 0.0)
                    return fail(QStringLiteral("factorial of a negative number"));
                if (std::floor(value) != value)
                    return fail(QStringLiteral("factorial of a non-integer"));
                if (value > 170.0)
                    return fail(QStringLiteral("factorial argument is too large"));
                double result = 1.0;
                for (int i = 2; i <= static_cast<int>(value); ++i)
                    result *= i;
                value = result;
            } else if (current().type == TokenType::Percent && !startsValue(peek())) {
                advance();
                value /= 100.0;
            } else {
                break;
            }
        }

        *out = value;
        return true;
    }

    bool applyFunction(const QString &name, const QVector<double> &args, double *out)
    {
        const auto expectArgs = [this, &name, &args](int count) {
            if (args.size() != count) {
                return fail(QStringLiteral("function \"%1\" expects %2 argument(s)")
                                .arg(name)
                                .arg(count));
            }
            return true;
        };

        double value = 0.0;
        if (name == QStringLiteral("sqrt")) {
            if (!expectArgs(1))
                return false;
            value = std::sqrt(args.at(0));
        } else if (name == QStringLiteral("cbrt")) {
            if (!expectArgs(1))
                return false;
            value = std::cbrt(args.at(0));
        } else if (name == QStringLiteral("abs")) {
            if (!expectArgs(1))
                return false;
            value = std::fabs(args.at(0));
        } else if (name == QStringLiteral("ln")) {
            if (!expectArgs(1))
                return false;
            value = std::log(args.at(0));
        } else if (name == QStringLiteral("log")) {
            if (!expectArgs(1))
                return false;
            value = std::log10(args.at(0));
        } else if (name == QStringLiteral("log2")) {
            if (!expectArgs(1))
                return false;
            value = std::log2(args.at(0));
        } else if (name == QStringLiteral("exp")) {
            if (!expectArgs(1))
                return false;
            value = std::exp(args.at(0));
        } else if (name == QStringLiteral("sin")) {
            if (!expectArgs(1))
                return false;
            value = std::sin(args.at(0));
        } else if (name == QStringLiteral("cos")) {
            if (!expectArgs(1))
                return false;
            value = std::cos(args.at(0));
        } else if (name == QStringLiteral("tan")) {
            if (!expectArgs(1))
                return false;
            value = std::tan(args.at(0));
        } else if (name == QStringLiteral("asin")) {
            if (!expectArgs(1))
                return false;
            value = std::asin(args.at(0));
        } else if (name == QStringLiteral("acos")) {
            if (!expectArgs(1))
                return false;
            value = std::acos(args.at(0));
        } else if (name == QStringLiteral("atan")) {
            if (!expectArgs(1))
                return false;
            value = std::atan(args.at(0));
        } else if (name == QStringLiteral("sinh")) {
            if (!expectArgs(1))
                return false;
            value = std::sinh(args.at(0));
        } else if (name == QStringLiteral("cosh")) {
            if (!expectArgs(1))
                return false;
            value = std::cosh(args.at(0));
        } else if (name == QStringLiteral("tanh")) {
            if (!expectArgs(1))
                return false;
            value = std::tanh(args.at(0));
        } else if (name == QStringLiteral("round")) {
            if (!expectArgs(1))
                return false;
            value = std::round(args.at(0));
        } else if (name == QStringLiteral("floor")) {
            if (!expectArgs(1))
                return false;
            value = std::floor(args.at(0));
        } else if (name == QStringLiteral("ceil")) {
            if (!expectArgs(1))
                return false;
            value = std::ceil(args.at(0));
        } else if (name == QStringLiteral("mod")) {
            if (!expectArgs(2))
                return false;
            value = std::fmod(args.at(0), args.at(1));
        } else if (name == QStringLiteral("pow")) {
            if (!expectArgs(2))
                return false;
            value = std::pow(args.at(0), args.at(1));
        } else if (name == QStringLiteral("min")) {
            if (!expectArgs(2))
                return false;
            value = std::min(args.at(0), args.at(1));
        } else if (name == QStringLiteral("max")) {
            if (!expectArgs(2))
                return false;
            value = std::max(args.at(0), args.at(1));
        } else {
            return fail(QStringLiteral("unknown function \"%1\"").arg(name));
        }

        if (!std::isfinite(value))
            return fail(QStringLiteral("result is not a finite number"));

        *out = value;
        return true;
    }

    bool parsePrimary(double *out)
    {
        const Token &token = current();

        if (token.type == TokenType::Number) {
            *out = token.number;
            advance();
            return true;
        }

        if (token.type == TokenType::LParen) {
            advance();
            double value = 0.0;
            if (!parseExpression(&value))
                return false;
            if (current().type != TokenType::RParen)
                return fail(QStringLiteral("unbalanced parentheses"));
            advance();
            *out = value;
            return true;
        }

        if (token.type == TokenType::Identifier) {
            const QString name = token.text.toLower();
            advance();

            if (current().type == TokenType::LParen) {
                advance();
                QVector<double> args;
                if (current().type != TokenType::RParen) {
                    while (true) {
                        double argument = 0.0;
                        if (!parseExpression(&argument))
                            return false;
                        args.append(argument);
                        if (current().type == TokenType::Comma) {
                            advance();
                            continue;
                        }
                        break;
                    }
                }
                if (current().type != TokenType::RParen)
                    return fail(QStringLiteral("unbalanced parentheses"));
                advance();
                return applyFunction(name, args, out);
            }

            if (name == QStringLiteral("pi")) {
                *out = std::acos(-1.0);
                return true;
            }
            if (name == QStringLiteral("e")) {
                *out = std::exp(1.0);
                return true;
            }
            if (name == QStringLiteral("tau")) {
                *out = 2.0 * std::acos(-1.0);
                return true;
            }

            return fail(QStringLiteral("unknown constant \"%1\"").arg(name));
        }

        return fail(unexpectedMessage(token));
    }
};

} // namespace

CalcResult ExpressionParser::evaluate(const QString &expression)
{
    CalcResult result;

    QVector<Token> tokens;
    QString error;
    if (!tokenize(expression, &tokens, &error)) {
        result.error = error;
        return result;
    }

    if (tokens.first().type == TokenType::End) {
        result.error = QStringLiteral("empty expression");
        return result;
    }

    Parser parser;
    parser.tokens = tokens;

    double value = 0.0;
    if (!parser.parseExpression(&value)) {
        result.error = parser.error;
        return result;
    }

    if (parser.current().type != TokenType::End) {
        result.error = unexpectedMessage(parser.current());
        return result;
    }

    if (!std::isfinite(value)) {
        result.error = QStringLiteral("result is not a finite number");
        return result;
    }

    result.ok = true;
    result.value = value;
    return result;
}
