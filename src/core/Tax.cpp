#include "core/Tax.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

// To add a year, append a row. Schedule order follows FilingStatus:
// single, married filing jointly, married filing separately, head of household.
// Sources: IRS Rev. Proc. 2022-38 (2023), 2023-34 (2024), 2024-40 (2025), 2025-32 (2026, and
// the raised 2025 standard deduction), 2026-35 (2027); SSA contribution and benefit base.
constexpr TaxYear kTaxYears[] = {
    {2023, 160'200, {{
        {13'850, {11'000, 44'725, 95'375, 182'100, 231'250, 578'125}},
        {27'700, {22'000, 89'450, 190'750, 364'200, 462'500, 693'750}},
        {13'850, {11'000, 44'725, 95'375, 182'100, 231'250, 346'875}},
        {20'800, {15'700, 59'850, 95'350, 182'100, 231'250, 578'100}}}}},
    {2024, 168'600, {{
        {14'600, {11'600, 47'150, 100'525, 191'950, 243'725, 609'350}},
        {29'200, {23'200, 94'300, 201'050, 383'900, 487'450, 731'200}},
        {14'600, {11'600, 47'150, 100'525, 191'950, 243'725, 365'600}},
        {21'900, {16'550, 63'100, 100'500, 191'950, 243'700, 609'350}}}}},
    {2025, 176'100, {{
        {15'750, {11'925, 48'475, 103'350, 197'300, 250'525, 626'350}},
        {31'500, {23'850, 96'950, 206'700, 394'600, 501'050, 751'600}},
        {15'750, {11'925, 48'475, 103'350, 197'300, 250'525, 375'800}},
        {23'625, {17'000, 64'850, 103'350, 197'300, 250'500, 626'350}}}}},
    {2026, 184'500, {{
        {16'100, {12'400, 50'400, 105'700, 201'775, 256'225, 640'600}},
        {32'200, {24'800, 100'800, 211'400, 403'550, 512'450, 768'700}},
        {16'100, {12'400, 50'400, 105'700, 201'775, 256'225, 384'350}},
        {24'150, {17'700, 67'450, 105'700, 201'750, 256'200, 640'600}}}}},
    {2027, 192'300, {{
        {16'600, {12'800, 52'025, 109'125, 208'325, 264'550, 661'375}},
        {33'200, {25'600, 104'050, 218'250, 416'650, 529'100, 793'650}},
        {16'600, {12'800, 52'025, 109'125, 208'325, 264'550, 396'825}},
        {24'925, {18'250, 69'650, 109'100, 208'300, 264'550, 661'350}}}}},
};

constexpr std::array<int, 7> kBracketPercents{10, 12, 22, 24, 32, 35, 37};

// Set by law and not indexed for inflation.
constexpr Cents additionalMedicareThreshold(FilingStatus status)
{
    switch (status) {
    case FilingStatus::MarriedJoint: return 250'000'00;
    case FilingStatus::MarriedSeparate: return 125'000'00;
    default: return 200'000'00;
    }
}

} // namespace

TaxYear taxYearFor(int year)
{
    const int first = kTaxYears[0].year;
    const int last = first + int(std::size(kTaxYears)) - 1;
    TaxYear rates = kTaxYears[std::clamp(year, first, last) - first];
    if (year <= last)
        return rates;

    // Indexed the way the law does, from the latest published year: the IRS rounds brackets down
    // to $25 and the standard deduction down to $50; SSA rounds the wage base to $300.
    const int years = year - last;
    const double prices = std::pow(1 + kProjectedInflation, years);
    const auto roundDown = [](double dollars, int step) { return int(std::floor(dollars / step)) * step; };
    for (auto &schedule : rates.schedules) {
        schedule.standardDeduction = roundDown(schedule.standardDeduction * prices, 50);
        for (auto &top : schedule.bracketTops)
            top = roundDown(top * prices, 25);
    }
    rates.socialSecurityWageBase =
        int(std::lround(rates.socialSecurityWageBase * std::pow(1 + kProjectedWageGrowth, years) / 300)) * 300;
    rates.year = year;
    rates.projected = true;
    return rates;
}

FederalTax federalTax(const TaxYear &rates, FilingStatus status, Cents income)
{
    const auto &schedule = rates.schedules[std::size_t(status)];
    const Cents taxable = income - Cents(schedule.standardDeduction) * 100;
    if (taxable <= 0)
        return {};

    FederalTax result;
    Cents hundredths = 0; // cents * percent, so the total is rounded only once
    Cents bottom = 0;
    for (std::size_t i = 0; i < kBracketPercents.size() && taxable > bottom; ++i) {
        const Cents top = i < schedule.bracketTops.size()
            ? std::min(taxable, Cents(schedule.bracketTops[i]) * 100) : taxable;
        hundredths += (top - bottom) * kBracketPercents[i];
        result.bracketPercent = kBracketPercents[i];
        bottom = top;
    }
    result.tax = (hundredths + 50) / 100;
    return result;
}

Cents ficaTax(const TaxYear &rates, FilingStatus status, const std::vector<Cents> &personWages)
{
    const Cents wageBase = Cents(rates.socialSecurityWageBase) * 100;
    Cents total = 0;
    Cents tenThousandths = 0;
    for (const Cents wages : personWages) {
        total += wages;
        tenThousandths += std::min(wages, wageBase) * 620 + wages * 145;
    }
    tenThousandths += std::max<Cents>(0, total - additionalMedicareThreshold(status)) * 90;
    return (tenThousandths + 5'000) / 10'000;
}

Cents taxableSocialSecurity(FilingStatus status, Cents otherIncome, Cents benefits)
{
    if (benefits <= 0)
        return 0;
    // Set by law and not indexed for inflation.
    Cents first = 25'000'00, second = 34'000'00;
    if (status == FilingStatus::MarriedJoint) {
        first = 32'000'00;
        second = 44'000'00;
    } else if (status == FilingStatus::MarriedSeparate) {
        first = second = 0;
    }
    const Cents provisional = otherIncome + benefits / 2;
    if (provisional <= first)
        return 0;
    if (provisional <= second)
        return std::min((provisional - first) / 2, benefits / 2);
    const Cents lowerTier = std::min((second - first) / 2, benefits / 2);
    return std::min((benefits * 85 + 50) / 100, ((provisional - second) * 85 + 50) / 100 + lowerTier);
}
