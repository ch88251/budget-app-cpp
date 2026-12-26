#pragma once

#include <QString>
#include <cstdint>
#include <optional>

// All amounts are whole cents, so sums are exact.
using Cents = std::int64_t;

// "$1,234.56", or "($1,234.56)" when negative.
QString formatMoney(Cents amount);

// Accepts "1234.5", "$1,234.50". Returns nullopt for anything else,
// including negative amounts and fractions of a cent.
std::optional<Cents> parseMoney(const QString &text);

// amount * part / whole, rounded to the nearest cent. Zero when whole is zero.
Cents proportion(Cents amount, Cents part, Cents whole);
