#pragma once

#include "core/Store.h"

struct ReportRow
{
    QString label; // full name
    QString shortLabel;
    Cents budgeted = 0;
    Cents spent = 0;
    Cents net = 0; // months only
};

struct YearReport
{
    std::vector<ReportRow> months; // tracked months only
    std::vector<ReportRow> categories;
    ReportRow total;
};

// Months are tracked from the first one with a budget or an expense through the end of the year,
// so months still to come show their budgets and any expenses already entered for them.
YearReport buildReport(Store &store, int year);
