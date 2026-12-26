#include "core/Report.h"

#include "core/Income.h"

YearReport buildReport(Store &store, int year)
{
    store.addDueRecurring(store.currentMonth());

    YearReport report;
    report.total.label = QStringLiteral("Total");
    const auto first = store.firstTrackedMonth();
    if (!first)
        return report;

    const auto income = calculateIncome(store.incomeSources(), store.taxSettings(year), year);
    const auto categories = store.categories();
    for (const auto &category : categories)
        report.categories.push_back({category.name, category.name});

    const Month from = std::max(*first, Month(year, 1));
    const Month to(year, 12);
    for (Month m = from; m <= to; m = m + 1) {
        ReportRow row{m.label(), m.shortName(), 0, 0, income.in(m).net()};
        const auto budgets = store.budgets(m);
        const auto spent = store.spentByCategory(m);
        for (std::size_t i = 0; i < categories.size(); ++i) {
            const Cents b = budgets.value(categories[i].id);
            const Cents s = spent.value(categories[i].id);
            report.categories[i].budgeted += b;
            report.categories[i].spent += s;
            row.budgeted += b;
            row.spent += s;
        }
        report.total.budgeted += row.budgeted;
        report.total.spent += row.spent;
        report.total.net += row.net;
        report.months.push_back(row);
    }
    return report;
}
