#include "core/Retirement.h"

#include "core/Tax.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {

struct LimitYear
{
    int year;
    int limit; // dollars
    int catchUp; // more from age 50
    int catchUp60; // instead of catchUp at ages 60 to 63
};

// To add a year, append a row. Sources: IRS Notices 2025-67 (2026) and 2026-66 (2027).
constexpr LimitYear kLimitYears[] = {
    {2026, 24'500, 8'000, 11'250},
    {2027, 25'500, 8'500, 11'750},
};

int monthsBetween(Month from, Month to)
{
    return (to.year() - from.year()) * 12 + to.month() - from.month();
}

// The job's pay that month, raised once for every full year since it was last known.
Cents projectedSalary(const IncomeSource &job, const RetirementPlan &plan, Month month)
{
    Month known = plan.balanceMonth;
    if (job.start)
        known = std::max(known, *job.start);
    for (const auto &change : job.changes) {
        if (change.from <= month)
            known = std::max(known, change.from);
    }
    const int raises = std::max(0, monthsBetween(known, month) / 12);
    return std::llround(double(job.salaryIn(month)) * std::pow(1 + plan.yearlyRaise / 100, raises));
}

} // namespace

Cents contributionLimit(int year, int age)
{
    const int first = kLimitYears[0].year;
    const int last = first + int(std::size(kLimitYears)) - 1;
    const LimitYear &row = kLimitYears[std::clamp(year, first, last) - first];
    const double prices = std::pow(1 + kProjectedInflation, std::max(0, year - last));
    // Indexed by law in steps, rounded down.
    const auto indexed = [&](int dollars, int step) { return Cents(std::floor(dollars * prices / step)) * step * 100; };
    Cents limit = indexed(row.limit, 500);
    if (age >= 60 && age <= 63)
        limit += indexed(row.catchUp60, 250);
    else if (age >= 50)
        limit += indexed(row.catchUp, 500);
    return limit;
}

RetirementProjection projectRetirement(const IncomeSource &job, const RetirementPlan &plan)
{
    RetirementProjection result;
    result.balance = plan.balance;
    const Month retirement = plan.retirement();
    const double monthlyGrowth = std::pow(1 + plan.yearlyReturn / 100, 1.0 / 12) - 1;

    for (Month month = plan.balanceMonth + 1; month < retirement; month = month + 1) {
        const int ageAtYearEnd = month.year() - plan.birth.year();
        if (result.years.empty() || result.years.back().year != month.year())
            result.years.push_back({month.year(), ageAtYearEnd});
        RetirementYear &year = result.years.back();

        const Cents salary = job.isJob() ? projectedSalary(job, plan, month) : 0;
        Cents contribution = 0;
        Cents match = 0;
        if (salary > 0) {
            // The limit is spread over the year, so reaching it doesn't cost any match.
            const Cents wanted = std::min(salary, job.yearly(PayItem::Kind::PreTaxIncomeOnly, salary));
            const Cents limit = contributionLimit(month.year(), ageAtYearEnd);
            if (wanted > limit && !result.firstLimitedYear)
                result.firstLimitedYear = month.year();
            const Cents yearly = std::min(wanted, limit);
            contribution = proportion(yearly, 1, 12);
            if (plan.match) {
                const double matched = std::min(double(yearly), double(salary) * plan.match->limit / 100);
                match = std::llround(matched * plan.match->rate / 100 / 12);
            }
        }
        // Money goes in at the end of the month, so it grows from the next one.
        const Cents growth = std::llround(double(result.balance) * monthlyGrowth);
        year.contributions += contribution;
        year.match += match;
        year.growth += growth;
        result.contributions += contribution;
        result.match += match;
        result.growth += growth;
        result.balance += contribution + match + growth;
        year.balance = result.balance;
    }
    if (!result.years.empty() && result.years.back().year == retirement.year())
        result.years.back().age = plan.retirementAge;

    // From the end of the balance's month to the start of the retirement month.
    const int months = std::max(0, monthsBetween(plan.balanceMonth, retirement) - 1);
    result.balanceInTodaysMoney =
        std::llround(double(result.balance) / std::pow(1 + kProjectedInflation, months / 12.0));
    return result;
}
