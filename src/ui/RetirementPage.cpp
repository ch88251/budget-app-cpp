#include "ui/RetirementPage.h"

#include "core/Retirement.h"
#include "core/Tax.h"
#include "ui/Dialogs.h"
#include "ui/UiHelpers.h"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace {

QString percentText(double percent) { return QObject::tr("%1%").arg(QString::number(percent, 'g', 5)); }

} // namespace

RetirementPage::RetirementPage(Store &store, QWidget *parent) : Page(store, parent)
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

    auto *bar = new QHBoxLayout;
    bar->addWidget(makeLabel(tr("401(k) plans"), true, 1.15));
    bar->addStretch();
    m_add = new QPushButton(tr("&Add plan..."));
    m_edit = new QPushButton(tr("&Edit..."));
    m_delete = new QPushButton(tr("&Delete..."));
    for (auto *b : {m_add, m_edit, m_delete})
        bar->addWidget(b);
    layout->addLayout(bar);
    m_empty = makeMuted();
    layout->addWidget(m_empty);
    m_plans = makeTable({tr("Job"), tr("Person"), tr("You put in"), tr("Company match"), tr("Retire"),
                         tr("Balance now"), tr("At retirement")}, 0, 5);
    layout->addWidget(m_plans);

    m_details = new QWidget;
    auto *details = new QVBoxLayout(m_details);
    details->setContentsMargins(0, 0, 0, 0);
    details->setSpacing(12);
    m_title = makeLabel({}, true, 1.15);
    details->addWidget(m_title);
    m_figures = makeTable({QString(), tr("Amount")}, 0, 1);
    details->addWidget(m_figures);
    m_limitNote = makeMuted();
    details->addWidget(m_limitNote);
    m_assumptions = makeMuted();
    details->addWidget(m_assumptions);
    details->addWidget(makeLabel(tr("Year by year"), true, 1.15));
    m_years = makeTable({tr("Year"), tr("Age"), tr("You put in"), tr("Company match"), tr("Growth"),
                         tr("Balance")}, 0, 1);
    details->addWidget(m_years);
    for (auto *table : {m_figures, m_years}) {
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setFocusPolicy(Qt::NoFocus);
    }
    layout->addWidget(m_details);
    layout->addStretch();

    connect(m_add, &QPushButton::clicked, this, [this] { editPlan(-1); });
    connect(m_edit, &QPushButton::clicked, this, [this] { editPlan(m_plans->currentRow()); });
    connect(m_plans, &QTableWidget::cellDoubleClicked, this, [this](int row) { editPlan(row); });
    connect(m_delete, &QPushButton::clicked, this, &RetirementPage::deletePlan);
    connect(m_plans, &QTableWidget::itemSelectionChanged, this, &RetirementPage::showSelected);
}

void RetirementPage::refresh()
{
    const auto plans = m_store.retirementPlans();
    m_rows.clear();
    m_jobsWithoutPlan.clear();
    for (const auto &source : m_store.incomeSources()) {
        const auto plan = std::find_if(plans.begin(), plans.end(),
                                       [&](const RetirementPlan &p) { return p.sourceId == source.id; });
        if (plan != plans.end())
            m_rows.push_back({source, *plan});
        else if (source.isJob())
            m_jobsWithoutPlan.push_back(source);
    }

    m_add->setEnabled(!m_jobsWithoutPlan.empty());
    m_empty->setVisible(m_rows.empty());
    m_empty->setText(m_jobsWithoutPlan.empty()
        ? tr("Add your job on the Income page first. Contributions are a percent of its pay.")
        : tr("Add a plan with your contribution, any company match and your retirement age to see what your "
             "401(k) could be worth when you retire."));
    m_plans->setVisible(!m_rows.empty());
    int selected = 0;
    {
        const QSignalBlocker block(m_plans);
        m_plans->clearSelection();
        m_plans->setRowCount(int(m_rows.size()));
        for (int r = 0; r < m_plans->rowCount(); ++r) {
            const auto &[job, plan] = m_rows[std::size_t(r)];
            if (job.id == m_selected)
                selected = r;
            const Cents current = job.salaryIn(m_store.currentMonth());
            m_plans->setItem(r, 0, textItem(job.name));
            m_plans->setItem(r, 1, textItem(job.person));
            m_plans->setItem(r, 2, textItem(tr("%1 of pay").arg(percentText(
                                       job.contributionPercent(current > 0 ? current : job.salary)))));
            m_plans->setItem(r, 3, textItem(plan.match ? tr("%1 up to %2 of pay").arg(percentText(plan.match->rate),
                                                                                       percentText(plan.match->limit))
                                                       : tr("None")));
            m_plans->setItem(r, 4, textItem(tr("%1, at %2").arg(plan.retirement().label()).arg(plan.retirementAge)));
            m_plans->setItem(r, 5, moneyItem(this, plan.balance));
            m_plans->setItem(r, 6, moneyItem(this, projectRetirement(job, plan).balance));
        }
        if (!m_rows.empty())
            m_plans->selectRow(selected);
    }
    fitTableHeight(m_plans);
    showSelected();
}

void RetirementPage::showSelected()
{
    const int row = m_plans->selectionModel()->hasSelection() ? m_plans->currentRow() : -1;
    const bool selected = row >= 0 && row < int(m_rows.size());
    m_edit->setEnabled(selected);
    m_delete->setEnabled(selected);
    m_details->setVisible(selected);
    if (!selected)
        return;

    const auto &[job, plan] = m_rows[std::size_t(row)];
    m_selected = job.id;
    const RetirementProjection projection = projectRetirement(job, plan);
    m_title->setText(tr("%1 at age %2").arg(job.name).arg(plan.retirementAge));
    const struct { QString name; Cents amount; } figures[] = {
        {tr("Balance at the end of %1").arg(plan.balanceMonth.label()), plan.balance},
        {tr("Your contributions"), projection.contributions},
        {tr("Company match"), projection.match},
        {tr("Investment growth"), projection.growth},
        {tr("Balance at retirement"), projection.balance},
        {tr("In %1 dollars").arg(plan.balanceMonth.label()), projection.balanceInTodaysMoney}};
    m_figures->setRowCount(int(std::size(figures)));
    for (int r = 0; r < m_figures->rowCount(); ++r) {
        m_figures->setItem(r, 0, textItem(figures[r].name));
        m_figures->setItem(r, 1, moneyItem(this, figures[r].amount));
    }
    makeRowBold(m_figures, 4);
    fitTableHeight(m_figures);

    m_limitNote->setVisible(projection.firstLimitedYear.has_value());
    if (projection.firstLimitedYear)
        m_limitNote->setText(tr("From %1, your contributions reach the yearly IRS limit in some or all years, so the "
                                "projection holds them to it. The limit is estimated for years not published yet.")
                                 .arg(*projection.firstLimitedYear));
    m_assumptions->setText(tr("An estimate before taxes on withdrawals, assuming a steady %1 return and %2 raise "
                              "each year, and %3 inflation. Real returns vary from year to year.")
                               .arg(percentText(plan.yearlyReturn), percentText(plan.yearlyRaise),
                                    percentText(kProjectedInflation * 100)));

    m_years->setRowCount(int(projection.years.size()));
    for (int r = 0; r < m_years->rowCount(); ++r) {
        const auto &y = projection.years[std::size_t(r)];
        m_years->setItem(r, 0, textItem(QString::number(y.year)));
        auto *age = textItem(QString::number(y.age));
        age->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_years->setItem(r, 1, age);
        int column = 2;
        for (const Cents amount : {y.contributions, y.match, y.growth, y.balance})
            m_years->setItem(r, column++, moneyItem(this, amount));
    }
    fitTableHeight(m_years);
}

void RetirementPage::editPlan(int row)
{
    if (row >= int(m_rows.size()) || (row < 0 && m_jobsWithoutPlan.empty()))
        return;
    const Month now = m_store.currentMonth();
    RetirementPlan plan;
    plan.birth = Month(now.year() - 35, 1);
    plan.balanceMonth = now;
    if (row >= 0)
        plan = m_rows[std::size_t(row)].plan;
    const auto jobs = row < 0 ? m_jobsWithoutPlan : std::vector{m_rows[std::size_t(row)].job};
    guarded(this, [&] {
        RetirementDialog dialog(jobs, plan, now, this);
        if (dialog.exec() == QDialog::Accepted) {
            if (const auto job = dialog.changedJob())
                m_store.saveIncomeSource(*job);
            m_store.saveRetirementPlan(dialog.plan());
            m_selected = dialog.plan().sourceId;
            refresh();
        }
    });
}

void RetirementPage::deletePlan()
{
    const int row = m_plans->currentRow();
    if (row < 0 || row >= int(m_rows.size()))
        return;
    const auto &job = m_rows[std::size_t(row)].job;
    if (confirmDelete(this, tr("Delete the 401(k) plan for \"%1\"? The job and its 401(k) deduction stay on the "
                               "Income page.").arg(job.name))) {
        guarded(this, [&] {
            m_store.deleteRetirementPlan(job.id);
            refresh();
        });
    }
}
