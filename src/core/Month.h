#pragma once

#include <QDate>
#include <QLocale>
#include <QString>
#include <algorithm>
#include <compare>

// A calendar month, stored as a running count so months can be compared and stepped.
class Month
{
public:
    constexpr Month() = default;
    constexpr Month(int year, int month) : m_index(year * 12 + month - 1) {}
    static Month of(QDate date) { return {date.year(), date.month()}; }
    static Month parse(const QString &text) // "yyyy-MM"
    {
        return {text.left(4).toInt(), text.mid(5, 2).toInt()};
    }

    constexpr int year() const { return m_index / 12; }
    constexpr int month() const { return m_index % 12 + 1; }

    // The given day, or the last day in shorter months.
    QDate day(int d) const
    {
        const QDate first(year(), month(), 1);
        return first.addDays(std::clamp(d, 1, first.daysInMonth()) - 1);
    }
    QDate firstDay() const { return day(1); }
    QDate lastDay() const { return day(31); }

    QString key() const { return firstDay().toString(QStringLiteral("yyyy-MM")); }
    QString label() const // "March 2026"
    {
        return QLocale(QLocale::English).toString(firstDay(), QStringLiteral("MMMM yyyy"));
    }
    QString shortName() const // "Mar"
    {
        return QLocale(QLocale::English).toString(firstDay(), QStringLiteral("MMM"));
    }

    constexpr Month operator+(int months) const
    {
        Month m = *this;
        m.m_index += months;
        return m;
    }
    constexpr auto operator<=>(const Month &) const = default;

private:
    int m_index = 0;
};
