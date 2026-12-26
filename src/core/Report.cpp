#include "core/Report.h"

#include "core/Income.h"

QString CategoryLine::label() const
{
    const QString indent(6, QLatin1Char(' '));
    switch (kind) {
    case Kind::Subcategory: return indent + category.name;
    case Kind::Unassigned: return indent + QStringLiteral("Not in a subcategory");
    case Kind::Category: break;
    }
    return category.name;
}

std::vector<CategoryLine> categoryLines(const std::vector<Category> &categories, const QHash<Id, Cents> &budgets,
                                        const QHash<Id, Cents> &spent)
{
    using Kind = CategoryLine::Kind;
    std::vector<CategoryLine> lines;
    for (std::size_t i = 0; i < categories.size();) {
        const Category &top = categories[i++];
        const std::size_t at = lines.size();
        lines.push_back({Kind::Category, top, budgets.value(top.id), spent.value(top.id)});
        const CategoryLine own = lines[at];
        for (; i < categories.size() && categories[i].parentId == top.id; ++i) {
            const Category &c = categories[i];
            lines.push_back({Kind::Subcategory, c, budgets.value(c.id), spent.value(c.id)});
            lines[at].budgeted += lines.back().budgeted;
            lines[at].spent += lines.back().spent;
        }
        if (lines.size() > at + 1 && (own.budgeted || own.spent))
            lines.push_back({Kind::Unassigned, top, own.budgeted, own.spent});
    }
    return lines;
}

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
    QHash<Id, Cents> yearBudgets, yearSpent;

    const Month from = std::max(*first, Month(year, 1));
    const Month to(year, 12);
    for (Month m = from; m <= to; m = m + 1) {
        ReportRow row{m.label(), m.shortName(), 0, 0, income.in(m).net()};
        const auto budgets = store.budgets(m);
        const auto spent = store.spentByCategory(m);
        for (const auto &category : categories) {
            const Cents b = budgets.value(category.id);
            const Cents s = spent.value(category.id);
            yearBudgets[category.id] += b;
            yearSpent[category.id] += s;
            row.budgeted += b;
            row.spent += s;
        }
        report.total.budgeted += row.budgeted;
        report.total.spent += row.spent;
        report.total.net += row.net;
        report.months.push_back(row);
    }
    report.categories = categoryLines(categories, yearBudgets, yearSpent);
    return report;
}
