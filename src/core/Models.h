#pragma once

#include "core/Money.h"
#include "core/Month.h"

#include <QDate>
#include <QString>
#include <optional>
#include <vector>

using Id = qint64;

enum class FilingStatus { Single = 0, MarriedJoint = 1, MarriedSeparate = 2, HeadOfHousehold = 3 };

// Something taken out of pay besides the calculated taxes.
struct PayItem
{
    enum class Kind {
        PreTax = 0, // before all taxes: health, dental, vision, HSA, FSA
        PreTaxIncomeOnly = 1, // before income taxes, but Social Security and Medicare apply: 401(k)
        AfterTax = 2,
        Tax = 3, // a payroll tax the app doesn't calculate, such as state family leave
    };
    enum class Unit { PerPaycheck = 0, PerYear = 1, PercentOfPay = 2 };

    QString name;
    Kind kind = Kind::PreTax;
    Unit unit = Unit::PerPaycheck;
    Cents amount = 0; // for the dollar units
    double percent = 0; // for PercentOfPay, of gross pay
};

struct SalaryChange
{
    Month from;
    Cents salary = 0; // yearly
};

// A tax on one income that the user enters instead of having it calculated.
struct FixedTax
{
    PayItem::Unit unit = PayItem::Unit::PerPaycheck;
    Cents amount = 0; // for the dollar units
    double percent = 0; // for PercentOfPay, of pay after pre-tax deductions

    bool operator==(const FixedTax &) const = default;
};

struct IncomeSource
{
    enum class Kind {
        Job = 0,
        SocialSecurity = 1, // paid monthly; no Social Security or Medicare tax, and only partly taxable
        Ira = 2, // withdrawals: taxed as income, but no Social Security or Medicare tax
        Other = 3, // such as a pension, interest or rent; taxed like Ira
        Retirement401k = 4, // withdrawals, taxed like Ira
    };

    Id id = 0;
    Kind kind = Kind::Job;
    QString name;
    QString person; // jobs of one person share a Social Security wage base; blank = its own person
    Cents salary = 0; // yearly
    int paychecks = 26; // per year
    std::vector<PayItem> items; // yearly amounts count only for the months the job pays
    std::optional<Month> start;
    std::optional<Month> end; // last month paid
    std::optional<FixedTax> federalTax; // blank: calculated
    std::optional<FixedTax> stateTax; // blank: the tax settings rate, or none for Social Security
    std::vector<SalaryChange> changes; // ordered by month

    // Yearly salary in effect that month; 0 outside the start and end months.
    Cents salaryIn(Month m) const;
    // What one item, or all items of a kind, take from a full year at this salary.
    Cents yearly(const PayItem &item, Cents yearlySalary) const;
    Cents yearly(PayItem::Kind itemKind, Cents yearlySalary) const;
    Cents yearlyPreTax(Cents yearlySalary) const; // both pre-tax kinds
    Cents yearlyTaken(Cents yearlySalary) const; // all items and entered taxes
    Cents yearly(const FixedTax &tax, Cents yearlySalary) const;
    // 401(k) and similar contributions as a percent of pay, however they were entered.
    double contributionPercent(Cents yearlySalary) const
    {
        return yearlySalary > 0
            ? 100.0 * double(yearly(PayItem::Kind::PreTaxIncomeOnly, yearlySalary)) / double(yearlySalary) : 0;
    }
    bool isSocialSecurity() const { return kind == Kind::SocialSecurity; }
    bool isJob() const { return kind == Kind::Job; } // only wages have Social Security and Medicare tax
};

// What an employer adds to a 401(k): rate percent of the employee's contributions, counting
// contributions up to limit percent of pay.
struct EmployerMatch
{
    double rate = 50;
    double limit = 6;

    bool operator==(const EmployerMatch &) const = default;
};

// The 401(k) of one job. Contributions aren't here: they're the job's PreTaxIncomeOnly items, so
// the projection and net income always agree.
struct RetirementPlan
{
    Id sourceId = 0; // the job
    Month birth;
    int retirementAge = 67;
    Cents balance = 0; // at the end of balanceMonth
    Month balanceMonth;
    std::optional<EmployerMatch> match;
    double yearlyReturn = 6; // percent
    double yearlyRaise = 3; // percent

    Month retirement() const { return birth + 12 * retirementAge; } // the first month without pay
};

struct TaxSettings
{
    FilingStatus status = FilingStatus::Single;
    double stateRate = 0; // percent
    // Yearly figures that replace the calculated ones.
    std::optional<Cents> federalOverride;
    std::optional<Cents> ficaOverride;
    std::optional<Cents> stateOverride;
};

// Subcategories go one level deep: a category that has some is never one itself.
struct Category
{
    Id id = 0;
    QString name;
    Id parentId = 0; // 0 = not a subcategory
    QString parentName;

    QString fullName() const { return parentId ? parentName + QStringLiteral(": ") + name : name; }
};

// A category's monthly budget from a month on, until its next change.
struct BudgetChange
{
    Month from;
    Cents amount = 0;
};

struct Expense
{
    Id id = 0;
    Id categoryId = 0;
    QString categoryName;
    QString description;
    Cents amount = 0;
    QDate date;
    bool recurring = false;
};

struct RecurringExpense
{
    Id id = 0;
    Id categoryId = 0;
    QString categoryName;
    QString description;
    Cents amount = 0;
    int day = 1;
    Month start;
};
