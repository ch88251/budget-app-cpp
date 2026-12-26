#include "core/Money.h"

#include <QLocale>
#include <QRegularExpression>
#include <cmath>

QString formatMoney(Cents amount)
{
    const Cents abs = amount < 0 ? -amount : amount;
    const QString text = QStringLiteral("$%1.%2")
                             .arg(QLocale(QLocale::English, QLocale::UnitedStates).toString(qlonglong(abs / 100)))
                             .arg(int(abs % 100), 2, 10, QLatin1Char('0'));
    return amount < 0 ? QStringLiteral("(%1)").arg(text) : text;
}

std::optional<Cents> parseMoney(const QString &text)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"(^\$?\s*([0-9]{1,3}(?:,[0-9]{3})+|[0-9]{1,10})?(?:\.([0-9]{0,2}))?$)"));
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch())
        return std::nullopt;
    const QString whole = match.captured(1).remove(QLatin1Char(','));
    const QString fraction = match.captured(2);
    if ((whole.isEmpty() && fraction.isEmpty()) || whole.size() > 10)
        return std::nullopt;
    return whole.toLongLong() * 100 + fraction.leftJustified(2, QLatin1Char('0')).toLongLong();
}

Cents proportion(Cents amount, Cents part, Cents whole)
{
    if (whole == 0)
        return 0;
    return std::llround(static_cast<long double>(amount) * part / whole);
}
