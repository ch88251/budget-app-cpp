#pragma once

#include "core/Store.h"

// One line of a list of categories.
struct CategoryLine
{
    enum class Kind {
        Category, // with its subcategories' amounts
        Subcategory,
        Unassigned, // what a category with subcategories has outside of them
    };
    Kind kind = Kind::Category;
    Category category; // for Unassigned, the one it belongs to
    Cents budgeted = 0;
    Cents spent = 0;

    QString label() const; // indented under its category
};

// Takes categories in the order Store returns them, and each one's own amounts. Unassigned lines
// are left out when they're zero. The Category lines alone add up to the total.
std::vector<CategoryLine> categoryLines(const std::vector<Category> &categories, const QHash<Id, Cents> &budgets,
                                        const QHash<Id, Cents> &spent);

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
    std::vector<CategoryLine> categories;
    ReportRow total;
};

// Months are tracked from the first one with a budget or an expense through the end of the year,
// so months still to come show their budgets and any expenses already entered for them.
YearReport buildReport(Store &store, int year);
