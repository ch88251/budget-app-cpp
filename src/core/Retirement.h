#pragma once

#include "core/Models.h"

struct RetirementYear
{
    int year = 0;
    int age = 0; // at the end of the year, or at retirement in the last one
    Cents contributions = 0;
    Cents match = 0;
    Cents growth = 0;
    Cents balance = 0; // at the end of the year, or at retirement in the last one
};

struct RetirementProjection
{
    std::vector<RetirementYear> years; // empty when retirement isn't after the balance's month
    Cents contributions = 0;
    Cents match = 0;
    Cents growth = 0;
    Cents balance = 0; // the starting balance and the three above
    Cents balanceInTodaysMoney = 0; // at prices in the balance's month
    std::optional<int> firstLimitedYear; // when the yearly limit first holds back contributions
};

// The most an employee can put in a 401(k) in a year, by age at the end of it. Years after the
// latest published one are projected.
Cents contributionLimit(int year, int age);

// Monthly steps from the month after the plan's balance until the month of retirement. Pay is the
// job's own, with its scheduled changes and end month, plus the plan's yearly raise.
RetirementProjection projectRetirement(const IncomeSource &job, const RetirementPlan &plan);
