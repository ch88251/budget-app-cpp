#include "ui/IncomePage.h"

#include "core/Income.h"
#include "core/Tax.h"
#include "ui/Dialogs.h"
#include "ui/UiHelpers.h"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

QString statusName(FilingStatus status)
{
    switch (status) {
    case FilingStatus::Single: return QObject::tr("Single");
    case FilingStatus::MarriedJoint: return QObject::tr("Married filing jointly");
    case FilingStatus::MarriedSeparate: return QObject::tr("Married filing separately");
    case FilingStatus::HeadOfHousehold: return QObject::tr("Head of household");
    }
    return {};
}

QString monthsText(const IncomeSource &s)
{
    if (s.start && s.end)
        return QObject::tr("%1 to %2").arg(s.start->label(), s.end->label());
    if (s.start)
        return QObject::tr("From %1").arg(s.start->label());
    if (s.end)
        return QObject::tr("Until %1").arg(s.end->label());
    return QObject::tr("Every month");
}

// How one tax on an income is found, for the income table.
QString taxText(const std::optional<FixedTax> &tax, const IncomeSource &s, const QString &notEntered)
{
    if (!tax)
        return notEntered;
    if (tax->amount == 0 && tax->percent == 0)
        return QObject::tr("None");
    switch (tax->unit) {
    case PayItem::Unit::PerPaycheck:
        return s.isSocialSecurity() ? QObject::tr("%1 a month").arg(formatMoney(tax->amount))
             : s.isJob() ? QObject::tr("%1 a paycheck").arg(formatMoney(tax->amount))
                         : QObject::tr("%1 a payment").arg(formatMoney(tax->amount));
    case PayItem::Unit::PerYear: return QObject::tr("%1 a year").arg(formatMoney(tax->amount));
    case PayItem::Unit::PercentOfPay: return QObject::tr("%1%").arg(tax->percent);
    }
    return {};
}

} // namespace

IncomePage::IncomePage(Store &store, QWidget *parent) : Page(store, parent)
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

    auto *notice = new QFrame;
    notice->setFrameShape(QFrame::StyledPanel);
    auto *noticeRow = new QHBoxLayout(notice);
    auto *noticeText = makeLabel(tr("Your filing status isn't set. Taxes and your bracket are calculated as Single until you choose one."), true);
    noticeText->setWordWrap(true);
    noticeRow->addWidget(noticeText, 1);
    auto *setStatus = new QPushButton(tr("Set &filing status..."));
    noticeRow->addWidget(setStatus);
    m_statusNotice = notice;
    layout->addWidget(notice);

    auto *bar = new QHBoxLayout;
    bar->addWidget(makeLabel(tr("Income sources"), true, 1.15));
    bar->addStretch();
    auto *add = new QPushButton(tr("&Add income..."));
    m_edit = new QPushButton(tr("&Edit..."));
    m_delete = new QPushButton(tr("&Delete..."));
    for (auto *b : {add, m_edit, m_delete})
        bar->addWidget(b);
    layout->addLayout(bar);
    m_sourceTable = makeTable({tr("Name"), tr("Type"), tr("Person"), tr("Paid"), tr("Federal tax"), tr("State tax"),
                               tr("Yearly gross"), tr("Deducted")}, 0, 6);
    layout->addWidget(m_sourceTable);

    auto *taxBar = new QHBoxLayout;
    taxBar->addWidget(makeLabel(tr("Net income"), true, 1.15));
    taxBar->addSpacing(12);
    m_settings = makeMuted();
    taxBar->addWidget(m_settings, 1);
    auto *taxes = new QPushButton(tr("&Tax settings..."));
    taxBar->addWidget(taxes);
    layout->addLayout(taxBar);
    m_figures = makeTable({QString(), tr("Year"), tr("Average month")}, 0, 1);
    m_figures->setSelectionMode(QAbstractItemView::NoSelection);
    m_figures->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_figures);
    m_rates = makeLabel();
    layout->addWidget(m_rates);
    layout->addWidget(makeMuted(tr("Calculated taxes assume a full year at each month's pay, whatever months a job "
                                   "starts or ends. Income with its own federal tax amount is left out of the "
                                   "calculated federal tax and bracket.")));
    m_ratesNote = makeMuted();
    layout->addWidget(m_ratesNote);

    m_byMonthTitle = makeLabel(tr("Pay by month"), true, 1.15);
    layout->addWidget(m_byMonthTitle);
    m_byMonth = makeTable({tr("Month"), tr("Gross pay"), tr("Pre-tax"), tr("Federal"), tr("SS and Medicare"),
                           tr("State"), tr("Other taxes"), tr("After-tax"), tr("Net income")}, 0, 1);
    m_byMonth->setSelectionMode(QAbstractItemView::NoSelection);
    m_byMonth->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_byMonth);
    layout->addStretch();

    connect(add, &QPushButton::clicked, this, [this] { editSource(-1); });
    connect(m_edit, &QPushButton::clicked, this, [this] { editSource(m_sourceTable->currentRow()); });
    connect(m_sourceTable, &QTableWidget::cellDoubleClicked, this, [this](int row) { editSource(row); });
    connect(m_delete, &QPushButton::clicked, this, &IncomePage::deleteSource);
    connect(taxes, &QPushButton::clicked, this, &IncomePage::editTaxes);
    connect(setStatus, &QPushButton::clicked, this, &IncomePage::editTaxes);
    connect(m_sourceTable, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool selected = m_sourceTable->selectionModel()->hasSelection();
        m_edit->setEnabled(selected);
        m_delete->setEnabled(selected);
    });
}

void IncomePage::refresh()
{
    const int year = m_month.year();
    m_sources = m_store.incomeSources();
    const TaxSettings settings = m_store.taxSettings(year);
    m_statusNotice->setVisible(!m_store.hasTaxSettings());
    const YearIncome income = calculateIncome(m_sources, settings, year);

    // The salary shown is the one in effect at the end of the year, or of the job if sooner.
    m_sourceTable->clearSelection();
    m_sourceTable->setRowCount(int(m_sources.size()));
    for (int r = 0; r < m_sourceTable->rowCount(); ++r) {
        const auto &s = m_sources[std::size_t(r)];
        Month at(year, 12);
        if (s.end)
            at = std::min(at, *s.end);
        if (s.start)
            at = std::max(at, *s.start);
        m_sourceTable->setItem(r, 0, textItem(s.name));
        m_sourceTable->setItem(r, 1, textItem(incomeKindNames().value(int(s.kind))));
        m_sourceTable->setItem(r, 2, textItem(s.person));
        m_sourceTable->setItem(r, 3, textItem(monthsText(s)));
        m_sourceTable->setItem(r, 4, textItem(taxText(s.federalTax, s, tr("Calculated"))));
        m_sourceTable->setItem(r, 5, textItem(taxText(s.stateTax, s, s.isSocialSecurity()
                                                          ? tr("None") : tr("%1%").arg(settings.stateRate))));
        m_sourceTable->setItem(r, 6, moneyItem(this, s.salaryIn(at)));
        m_sourceTable->setItem(r, 7, moneyItem(this, s.yearlyPreTax(s.salaryIn(at))
                                                    + s.yearly(PayItem::Kind::AfterTax, s.salaryIn(at))
                                                    + s.yearly(PayItem::Kind::Tax, s.salaryIn(at))));
    }
    fitTableHeight(m_sourceTable);
    m_edit->setEnabled(false);
    m_delete->setEnabled(false);

    m_settings->setText(tr("%1, %2% state tax").arg(statusName(settings.status)).arg(settings.stateRate));
    const auto average = income.averageMonth();
    const auto name = [](const QString &text, bool overridden) {
        return overridden ? tr("%1 (your figure)").arg(text) : text;
    };
    const struct { QString name; Cents year, month; } rows[] = {
        {tr("Gross income"), income.total.gross, average.gross},
        {tr("Pre-tax deductions"), income.total.deductions, average.deductions},
        {name(tr("Federal taxes"), settings.federalOverride.has_value()), income.total.federal, average.federal},
        {name(tr("Social Security and Medicare"), settings.ficaOverride.has_value()), income.total.fica, average.fica},
        {name(tr("State tax"), settings.stateOverride.has_value()), income.total.state, average.state},
        {tr("Other taxes"), income.total.otherTaxes, average.otherTaxes},
        {tr("After-tax deductions"), income.total.afterTax, average.afterTax},
        {tr("Net income"), income.total.net(), proportion(income.total.net(), 1, 12)}};
    m_figures->setRowCount(int(std::size(rows)));
    for (int r = 0; r < m_figures->rowCount(); ++r) {
        m_figures->setItem(r, 0, textItem(rows[r].name));
        m_figures->setItem(r, 1, moneyItem(this, rows[r].year));
        m_figures->setItem(r, 2, moneyItem(this, rows[r].month));
    }
    makeRowBold(m_figures, m_figures->rowCount() - 1);
    fitTableHeight(m_figures);

    m_rates->setText(tr("Federal bracket: %1%     Effective federal rate: %2%")
                         .arg(income.bracketPercent).arg(income.effectiveFederalRate, 0, 'f', 1));
    m_ratesNote->setVisible(income.ratesYear != year || income.ratesProjected);
    if (income.ratesProjected) {
        m_ratesNote->setText(tr("%1 tax rates aren't published yet, so these are estimates: the latest published "
                                "brackets and standard deduction raised %2% a year for inflation, and the Social "
                                "Security wage base %3% a year.")
                                 .arg(year).arg(kProjectedInflation * 100).arg(kProjectedWageGrowth * 100));
    } else {
        m_ratesNote->setText(tr("This app doesn't have %1 tax rates, so these are estimates using %2 rates.")
                                 .arg(year).arg(income.ratesYear));
    }

    m_byMonthTitle->setVisible(income.payVaries);
    m_byMonth->setVisible(income.payVaries);
    m_byMonth->setRowCount(12);
    for (int r = 0; r < 12; ++r) {
        const auto &m = income.months[std::size_t(r)];
        m_byMonth->setItem(r, 0, textItem(Month(year, r + 1).label()));
        int column = 1;
        for (const Cents amount : {m.gross, m.deductions, m.federal, m.fica, m.state, m.otherTaxes, m.afterTax, m.net()})
            m_byMonth->setItem(r, column++, moneyItem(this, amount));
    }
    fitTableHeight(m_byMonth);
}

void IncomePage::editSource(int row)
{
    if (row >= int(m_sources.size()))
        return;
    const IncomeSource source = row < 0 ? IncomeSource{} : m_sources[std::size_t(row)];
    QStringList people;
    for (const auto &s : m_sources) {
        if (!s.person.isEmpty() && !people.contains(s.person, Qt::CaseInsensitive))
            people << s.person;
    }
    guarded(this, [&] {
        IncomeDialog dialog(source, people, m_store.taxSettings(m_month.year()).stateRate, m_month, this);
        if (dialog.exec() == QDialog::Accepted) {
            m_store.saveIncomeSource(dialog.source());
            refresh();
        }
    });
}

void IncomePage::deleteSource()
{
    const int row = m_sourceTable->currentRow();
    if (row < 0 || row >= int(m_sources.size()))
        return;
    const auto &s = m_sources[std::size_t(row)];
    if (confirmDelete(this, tr("Delete \"%1\"? This removes its pay from every month, including past ones. "
                               "If the job ended, edit it and set an end month instead.").arg(s.name))) {
        guarded(this, [&] {
            m_store.deleteIncomeSource(s.id);
            refresh();
        });
    }
}

void IncomePage::editTaxes()
{
    const int year = m_month.year();
    guarded(this, [&] {
        TaxDialog dialog(year, m_store.taxSettings(year), this);
        if (dialog.exec() == QDialog::Accepted) {
            m_store.saveTaxSettings(year, dialog.settings());
            refresh();
        }
    });
}
