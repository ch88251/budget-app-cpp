#include "core/Income.h"

#include "core/Tax.h"

#include <QMap>
#include <algorithm>
#include <cmath>

Cents IncomeSource::salaryIn(Month m) const
{
    if ((start && m < *start) || (end && m > *end))
        return 0;
    Cents current = salary;
    for (const auto &change : changes) {
        if (change.from <= m)
            current = change.salary;
    }
    return current;
}

Cents IncomeSource::yearly(const PayItem &item, Cents yearlySalary) const
{
    switch (item.unit) {
    case PayItem::Unit::PerPaycheck: return item.amount * paychecks;
    case PayItem::Unit::PerYear: return item.amount;
    case PayItem::Unit::PercentOfPay: return std::llround(double(yearlySalary) * item.percent / 100);
    }
    return 0;
}

Cents IncomeSource::yearly(PayItem::Kind itemKind, Cents yearlySalary) const
{
    Cents sum = 0;
    for (const auto &item : items) {
        if (item.kind == itemKind)
            sum += yearly(item, yearlySalary);
    }
    return sum;
}

Cents IncomeSource::yearlyPreTax(Cents yearlySalary) const
{
    return yearly(PayItem::Kind::PreTax, yearlySalary) + yearly(PayItem::Kind::PreTaxIncomeOnly, yearlySalary);
}

Cents IncomeSource::yearly(const FixedTax &tax, Cents yearlySalary) const
{
    if (tax.unit != PayItem::Unit::PercentOfPay)
        return yearly(PayItem{{}, PayItem::Kind::Tax, tax.unit, tax.amount, 0}, yearlySalary);
    const Cents taxable = std::max<Cents>(0, yearlySalary - yearlyPreTax(yearlySalary));
    return std::llround(double(taxable) * tax.percent / 100);
}

Cents IncomeSource::yearlyTaken(Cents yearlySalary) const
{
    Cents taken = yearlyPreTax(yearlySalary) + yearly(PayItem::Kind::AfterTax, yearlySalary)
        + yearly(PayItem::Kind::Tax, yearlySalary);
    for (const auto &tax : {federalTax, stateTax})
        taken += tax ? yearly(*tax, yearlySalary) : 0;
    return taken;
}

IncomeFigures YearIncome::averageMonth() const
{
    const auto twelfth = [](Cents c) { return proportion(c, 1, 12); };
    return {twelfth(total.gross), twelfth(total.deductions), twelfth(total.federal),
            twelfth(total.fica), twelfth(total.state), twelfth(total.otherTaxes), twelfth(total.afterTax)};
}

namespace {

struct YearlyTaxes
{
    FederalTax federal;
    Cents fica = 0;
    Cents state = 0;
};

// A full year's calculated taxes if the salaries in effect that month were earned all year.
// Income with its own federal or state amount is left out of that calculation.
YearlyTaxes fullYearTaxes(const std::vector<IncomeSource> &sources, const TaxSettings &settings,
                          const TaxYear &rates, Month month)
{
    Cents otherIncome = 0; // everything but Social Security, for how much of it is taxed
    Cents benefits = 0;
    Cents calculatedIncome = 0;
    Cents calculatedBenefits = 0;
    QMap<QString, Cents> personWages;
    double state = 0;
    for (const auto &source : sources) {
        const Cents salary = source.salaryIn(month);
        if (salary <= 0)
            continue;
        const Cents afterDeductions = std::max<Cents>(0, salary - source.yearlyPreTax(salary));
        if (source.isSocialSecurity()) {
            benefits += afterDeductions;
            if (!source.federalTax)
                calculatedBenefits += afterDeductions;
            if (!source.stateTax)
                continue; // most states don't tax Social Security
        } else {
            otherIncome += afterDeductions;
            if (!source.federalTax)
                calculatedIncome += afterDeductions;
            if (source.isJob()) {
                const QString person = source.person.trimmed().toCaseFolded();
                personWages[person.isEmpty() ? QStringLiteral("\n%1").arg(source.id) : person]
                    += std::max<Cents>(0, salary - source.yearly(PayItem::Kind::PreTax, salary));
            }
        }
        if (!source.stateTax)
            state += double(afterDeductions) * settings.stateRate / 100;
    }
    if (benefits > 0) {
        const Cents taxable = taxableSocialSecurity(settings.status, otherIncome, benefits);
        calculatedIncome += proportion(taxable, calculatedBenefits, benefits);
    }
    const QList<Cents> wages = personWages.values();
    return {federalTax(rates, settings.status, calculatedIncome),
            ficaTax(rates, settings.status, std::vector<Cents>(wages.begin(), wages.end())),
            std::llround(state)};
}

} // namespace

YearIncome calculateIncome(const std::vector<IncomeSource> &sources, const TaxSettings &settings, int year)
{
    const TaxYear rates = taxYearFor(year);
    YearIncome result;
    result.year = year;
    result.ratesYear = rates.year;
    result.ratesProjected = rates.projected;
    auto &total = result.total;

    // One month's twelfth of a yearly amount. Leftover cents are spread so that
    // twelve months make exactly the yearly amount.
    const auto twelfth = [](Cents yearly, int i) { return proportion(yearly, i + 1, 12) - proportion(yearly, i, 12); };

    std::array<Cents, 12> salaries{}; // yearly salary in effect each month, all sources
    std::array<Cents, 12> fixedFederal{}, fixedState{}; // taxes entered on an income
    for (const auto &source : sources) {
        Cents pay = 0;
        Cents preTax = 0;
        for (int i = 0; i < 12; ++i) {
            const Cents salary = source.salaryIn({year, i + 1});
            if (salary <= 0)
                continue;
            salaries[std::size_t(i)] += salary;
            pay += twelfth(salary, i);
            preTax += twelfth(source.yearlyPreTax(salary), i);
            total.otherTaxes += twelfth(source.yearly(PayItem::Kind::Tax, salary), i);
            total.afterTax += twelfth(source.yearly(PayItem::Kind::AfterTax, salary), i);
            result.months[std::size_t(i)].gross += twelfth(salary, i);
            if (source.federalTax)
                fixedFederal[std::size_t(i)] += twelfth(source.yearly(*source.federalTax, salary), i);
            if (source.stateTax)
                fixedState[std::size_t(i)] += twelfth(source.yearly(*source.stateTax, salary), i);
        }
        total.gross += pay;
        total.deductions += std::min(pay, preTax);
    }

    result.payVaries = std::any_of(salaries.begin(), salaries.end(),
                                   [&](Cents s) { return s != salaries.front(); });
    if (total.gross == 0)
        return result;

    Cents payBefore = 0;
    for (int i = 0; i < 12; ++i) {
        auto &month = result.months[std::size_t(i)];
        if (month.gross == 0)
            continue;
        const auto taxes = fullYearTaxes(sources, settings, rates, {year, i + 1});
        result.bracketPercent = taxes.federal.bracketPercent; // the last paid month's stays

        // Yearly figures split by pay: the share so far, less what earlier months took.
        const Cents payAfter = payBefore + month.gross;
        const auto share = [&](Cents yearly) {
            return proportion(yearly, payAfter, total.gross) - proportion(yearly, payBefore, total.gross);
        };
        month.deductions = share(total.deductions);
        month.otherTaxes = share(total.otherTaxes);
        month.afterTax = share(total.afterTax);
        month.federal = settings.federalOverride ? share(*settings.federalOverride)
                                                 : twelfth(taxes.federal.tax, i) + fixedFederal[std::size_t(i)];
        month.fica = settings.ficaOverride ? share(*settings.ficaOverride) : twelfth(taxes.fica, i);
        month.state = settings.stateOverride ? share(*settings.stateOverride)
                                             : twelfth(taxes.state, i) + fixedState[std::size_t(i)];
        payBefore = payAfter;

        total.federal += month.federal;
        total.fica += month.fica;
        total.state += month.state;
    }
    result.effectiveFederalRate = 100.0 * double(total.federal) / double(total.gross);
    return result;
}
