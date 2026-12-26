#include "ui/ReportsPage.h"

#include "core/Report.h"
#include "ui/Charts.h"
#include "ui/UiHelpers.h"

#include <QFrame>
#include <QLabel>
#include <QScrollArea>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

ReportsPage::ReportsPage(Store &store, QWidget *parent) : Page(store, parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    auto *content = new QWidget;
    scroll->setWidget(content);
    auto *layout = new QVBoxLayout(content);
    layout->setSpacing(12);

    m_tracked = makeMuted();
    layout->addWidget(m_tracked);
    auto *tiles = new QHBoxLayout;
    const auto tile = [&](const QString &name) {
        auto *frame = new QFrame;
        frame->setFrameShape(QFrame::StyledPanel);
        auto *box = new QVBoxLayout(frame);
        box->addWidget(makeMuted(name));
        auto *value = makeLabel({}, true, 1.5);
        box->addWidget(value);
        tiles->addWidget(frame, 1);
        return value;
    };
    m_net = tile(tr("Net income"));
    m_budgeted = tile(tr("Budgeted"));
    m_spent = tile(tr("Spent"));
    m_left = tile(tr("Left over"));
    layout->addLayout(tiles);

    layout->addWidget(makeLabel(tr("Budget vs. actual by month"), true, 1.15));
    auto *tabs = new QTabWidget;
    m_monthChart = new BudgetChart(BudgetChart::Kind::Months);
    m_monthChart->setMinimumHeight(320);
    m_monthTable = makeTable({tr("Month"), tr("Net income"), tr("Budgeted"), tr("Spent"), tr("Budget left"),
                              tr("Left over")}, 0, 1);
    tabs->addTab(m_monthChart, tr("Chart"));
    tabs->addTab(m_monthTable, tr("Table"));
    layout->addWidget(tabs);

    layout->addWidget(makeLabel(tr("Budget vs. actual by category"), true, 1.15));
    m_categoryChart = new BudgetChart(BudgetChart::Kind::Categories);
    layout->addWidget(m_categoryChart);
    m_categoryTable = makeTable({tr("Category"), tr("Budgeted"), tr("Spent"), tr("Budget left")}, 0, 1);
    layout->addWidget(m_categoryTable);
    layout->addStretch();

    for (auto *table : {m_monthTable, m_categoryTable})
        table->setSelectionMode(QAbstractItemView::NoSelection);
}

void ReportsPage::refresh()
{
    const YearReport report = buildReport(m_store, m_month.year());
    if (report.months.empty())
        m_tracked->setText(tr("No months tracked in %1.").arg(m_month.year()));
    else if (report.months.size() == 1)
        m_tracked->setText(tr("Month tracked: %1").arg(report.months.front().label));
    else
        m_tracked->setText(tr("Months tracked: %1 to %2").arg(report.months.front().label, report.months.back().label));

    const auto &total = report.total;
    setMoney(m_net, total.net);
    setMoney(m_budgeted, total.budgeted);
    setMoney(m_spent, total.spent);
    setMoney(m_left, total.net - total.spent);
    for (auto *label : {m_net, m_budgeted, m_spent, m_left})
        label->setAlignment(Qt::AlignLeft);

    m_monthChart->setRows(report.months);
    // The chart has whole categories; the table breaks them down.
    std::vector<ReportRow> bars, lines;
    for (const auto &line : report.categories) {
        lines.push_back({line.label(), line.label(), line.budgeted, line.spent});
        if (line.kind == CategoryLine::Kind::Category)
            bars.push_back(lines.back());
    }
    m_categoryChart->setRows(report.months.empty() ? std::vector<ReportRow>() : bars);

    const auto fill = [&](QTableWidget *table, const std::vector<ReportRow> &rows, bool months) {
        table->clearContents();
        table->setRowCount(report.months.empty() || rows.empty() ? 0 : int(rows.size()) + 1);
        for (int r = 0; r < table->rowCount(); ++r) {
            const ReportRow &row = r < int(rows.size()) ? rows[std::size_t(r)] : total;
            int c = 0;
            table->setItem(r, c++, textItem(row.label));
            if (months)
                table->setItem(r, c++, moneyItem(this, row.net));
            table->setItem(r, c++, moneyItem(this, row.budgeted));
            table->setItem(r, c++, moneyItem(this, row.spent));
            table->setItem(r, c++, moneyItem(this, row.budgeted - row.spent));
            if (months)
                table->setItem(r, c++, moneyItem(this, row.net - row.spent));
        }
        if (table->rowCount())
            makeRowBold(table, table->rowCount() - 1);
    };
    fill(m_monthTable, report.months, true);
    fill(m_categoryTable, lines, false);
    fitTableHeight(m_categoryTable);
}
