#pragma once

#include "core/Models.h"

#include <array>

struct TaxYear
{
    struct Schedule
    {
        int standardDeduction; // dollars
        std::array<int, 6> bracketTops; // dollars, for the 10% to 35% brackets; 37% above
    };
    int year;
    int socialSecurityWageBase; // dollars
    std::array<Schedule, 4> schedules; // indexed by FilingStatus
    bool projected = false; // not published yet: estimated from the latest published year
};

// Assumed yearly growth for projecting years not published yet.
constexpr double kProjectedInflation = 0.025; // brackets and standard deduction follow consumer prices
constexpr double kProjectedWageGrowth = 0.04; // the Social Security wage base follows average wages

// Rates for the year. Later years than published are projected from the latest one; earlier
// years use the earliest one.
TaxYear taxYearFor(int year);

struct FederalTax
{
    Cents tax = 0;
    int bracketPercent = 0; // rate on the last dollar; 0 when nothing is taxable
};

FederalTax federalTax(const TaxYear &rates, FilingStatus status, Cents incomeAfterDeductions);

// Social Security and Medicare for a household. personWages has one entry per person.
Cents ficaTax(const TaxYear &rates, FilingStatus status, const std::vector<Cents> &personWages);

// The part of a household's Social Security benefits that is taxable income (IRS Publication 915).
// otherIncome is all other income after pre-tax deductions. Married filing separately assumes the
// couple lived together during the year.
Cents taxableSocialSecurity(FilingStatus status, Cents otherIncome, Cents benefits);
