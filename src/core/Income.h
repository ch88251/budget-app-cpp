#pragma once

#include "core/Models.h"

#include <array>

struct IncomeFigures
{
    Cents gross = 0;
    Cents deductions = 0; // pre-tax
    Cents federal = 0;
    Cents fica = 0;
    Cents state = 0;
    Cents otherTaxes = 0;
    Cents afterTax = 0;

    Cents net() const { return gross - deductions - federal - fica - state - otherTaxes - afterTax; }
};

struct YearIncome
{
    int year = 0;
    int ratesYear = 0; // earlier than year when that year's rates aren't published
    bool ratesProjected = false; // estimated from the latest published year
    IncomeFigures total;
    std::array<IncomeFigures, 12> months; // add up exactly to total
    int bracketPercent = 0; // for the last paid month's salaries, over a full year
    double effectiveFederalRate = 0; // percent of gross
    bool payVaries = false; // the salary in effect isn't the same all year

    const IncomeFigures &in(Month m) const { return months[std::size_t(m.month() - 1)]; }
    IncomeFigures averageMonth() const;
};

// Each month is taxed as if its salaries were earned all year, so start and end months
// and salary changes don't shift the other months' bracket.
YearIncome calculateIncome(const std::vector<IncomeSource> &sources, const TaxSettings &settings, int year);
