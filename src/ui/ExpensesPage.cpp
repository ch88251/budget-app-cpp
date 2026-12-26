#include "ui/ExpensesPage.h"

#include "ui/Dialogs.h"
#include "ui/UiHelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

QString dateText(QDate date) { return QLocale(QLocale::English).toString(date, QStringLiteral("MMM d, yyyy")); }

int selectedRow(const QTableWidget *table)
{
    const auto rows = table->selectionModel()->selectedRows();
    return rows.isEmpty() ? -1 : rows[0].row();
}

} // namespace

ExpensesPage::ExpensesPage(Store &store, QWidget *parent) : Page(store, parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(12);
    m_needCategory = new QGroupBox(tr("Add an expense"));
    auto *need = new QHBoxLayout(m_needCategory);
    auto *needText = makeLabel(tr("Every expense goes in a category, such as Groceries or Rent. Add your first one to get started."));
    needText->setWordWrap(true);
    need->addWidget(needText, 1);
    auto *first = new QPushButton(tr("Add category..."));
    need->addWidget(first);
    connect(first, &QPushButton::clicked, this, &ExpensesPage::addCategory);
    layout->addWidget(m_needCategory);
    layout->addWidget(buildAddBox());
    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(buildList());
    splitter->addWidget(buildRecurring());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);
}

QWidget *ExpensesPage::buildAddBox()
{
    m_addBox = new QGroupBox(tr("Add an expense"));
    auto *grid = new QGridLayout(m_addBox);
    m_category = new QComboBox;
    m_description = new QLineEdit;
    m_amount = new MoneyEdit;
    m_date = new QDateEdit(m_store.today());
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat(QStringLiteral("MMM d, yyyy"));
    m_makeRecurring = new QCheckBox(tr("&Recurring"));
    m_makeRecurring->setToolTip(tr("Also add it to every later month, on the same day."));
    auto *add = new QPushButton(tr("Add e&xpense"));

    const auto field = [&](int column, const QString &name, QWidget *widget) {
        auto *label = new QLabel(name);
        label->setBuddy(widget);
        grid->addWidget(label, 0, column);
        grid->addWidget(widget, 1, column);
    };
    field(0, tr("&Category"), m_category);
    field(1, tr("&Description"), m_description);
    field(2, tr("&Amount"), m_amount);
    field(3, tr("Da&te"), m_date);
    grid->addWidget(m_makeRecurring, 1, 4);
    grid->addWidget(add, 1, 5);
    grid->setColumnStretch(0, 2);
    grid->setColumnStretch(1, 3);
    auto *newCategory = new QPushButton(tr("Add category..."));
    grid->addWidget(newCategory, 2, 0, Qt::AlignLeft);
    connect(newCategory, &QPushButton::clicked, this, &ExpensesPage::addCategory);

    connect(add, &QPushButton::clicked, this, &ExpensesPage::addExpense);
    connect(m_description, &QLineEdit::returnPressed, this, &ExpensesPage::addExpense);
    return m_addBox;
}

QWidget *ExpensesPage::buildList()
{
    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 4);
    auto *bar = new QHBoxLayout;
    bar->addWidget(makeLabel(tr("Expenses"), true, 1.15));
    bar->addSpacing(12);
    m_filter = new QComboBox;
    m_filter->setMinimumWidth(180);
    m_filter->setAccessibleName(tr("Category filter"));
    bar->addWidget(m_filter);
    bar->addStretch();
    m_edit = new QPushButton(tr("Edit..."));
    m_delete = new QPushButton(tr("Delete..."));
    bar->addWidget(m_edit);
    bar->addWidget(m_delete);
    layout->addLayout(bar);

    m_table = makeTable({tr("Date"), tr("Category"), tr("Description"), tr("Recurring"), tr("Amount")}, 2, 4);
    m_table->setMinimumHeight(120);
    layout->addWidget(m_table, 1);
    auto *bottom = new QHBoxLayout;
    m_totalLabel = makeLabel({}, true, 1.15);
    m_total = makeLabel({}, true, 1.15);
    bottom->addWidget(m_totalLabel);
    bottom->addStretch();
    bottom->addWidget(m_total);
    layout->addLayout(bottom);

    connect(m_filter, &QComboBox::currentIndexChanged, this, [this] { guarded(this, [this] { refresh(); }); });
    connect(m_edit, &QPushButton::clicked, this, &ExpensesPage::editExpense);
    connect(m_delete, &QPushButton::clicked, this, &ExpensesPage::deleteExpense);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &ExpensesPage::editExpense);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ExpensesPage::updateButtons);
    return panel;
}

QWidget *ExpensesPage::buildRecurring()
{
    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 8, 0, 0);
    auto *bar = new QHBoxLayout;
    bar->addWidget(makeLabel(tr("Recurring expenses"), true, 1.15));
    bar->addStretch();
    m_addRecurring = new QPushButton(tr("Add..."));
    m_editRecurring = new QPushButton(tr("Edit..."));
    m_deleteRecurring = new QPushButton(tr("Delete..."));
    for (auto *b : {m_addRecurring, m_editRecurring, m_deleteRecurring})
        bar->addWidget(b);
    layout->addLayout(bar);

    m_recurringTable = makeTable({tr("Day"), tr("Category"), tr("Description"), tr("Since"), tr("Amount")}, 2, 4);
    m_recurringTable->setMinimumHeight(90);
    layout->addWidget(m_recurringTable, 1);

    auto *bottom = new QHBoxLayout;
    m_restore = new QPushButton(tr("Add recurring expenses"));
    m_restore->setToolTip(tr("Adds any recurring expenses the month on screen doesn't have."));
    m_restored = makeMuted();
    bottom->addWidget(m_restore);
    bottom->addWidget(m_restored, 1);
    layout->addLayout(bottom);

    connect(m_addRecurring, &QPushButton::clicked, this, &ExpensesPage::addRecurring);
    connect(m_editRecurring, &QPushButton::clicked, this, &ExpensesPage::editRecurring);
    connect(m_deleteRecurring, &QPushButton::clicked, this, &ExpensesPage::deleteRecurring);
    connect(m_restore, &QPushButton::clicked, this, &ExpensesPage::restoreRecurring);
    connect(m_recurringTable, &QTableWidget::cellDoubleClicked, this, &ExpensesPage::editRecurring);
    connect(m_recurringTable, &QTableWidget::itemSelectionChanged, this, &ExpensesPage::updateButtons);
    return panel;
}

void ExpensesPage::refresh()
{
    m_store.addDueRecurring(m_month);
    m_restored->clear();

    m_categories = m_store.categories();
    const Id chosen = m_category->currentData().toLongLong();
    m_category->clear();
    fillCategories(m_category, m_categories, chosen);
    const bool any = !m_categories.empty();
    m_addBox->setVisible(any);
    m_needCategory->setVisible(!any);

    {
        const QSignalBlocker block(m_filter);
        const Id filtered = m_filter->currentData().toLongLong();
        m_filter->clear();
        m_filter->addItem(tr("All categories"), Id(0));
        fillCategories(m_filter, m_categories, filtered);
    }

    m_expenses = m_store.expenses(m_month, m_filter->currentData().toLongLong());
    Cents total = 0;
    m_table->clearSelection();
    m_table->setRowCount(int(m_expenses.size()));
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const auto &e = m_expenses[std::size_t(r)];
        m_table->setItem(r, 0, textItem(dateText(e.date)));
        m_table->setItem(r, 1, textItem(e.categoryName));
        m_table->setItem(r, 2, textItem(e.description));
        m_table->setItem(r, 3, textItem(e.recurring ? tr("Yes") : QString()));
        m_table->setItem(r, 4, moneyItem(this, e.amount));
        total += e.amount;
    }
    m_totalLabel->setText(m_filter->currentIndex() > 0 ? tr("Total for %1").arg(m_filter->currentText())
                                                       : tr("Total"));
    setMoney(m_total, total);

    m_recurring = m_store.recurringExpenses();
    m_recurringTable->clearSelection();
    m_recurringTable->setRowCount(int(m_recurring.size()));
    for (int r = 0; r < m_recurringTable->rowCount(); ++r) {
        const auto &e = m_recurring[std::size_t(r)];
        m_recurringTable->setItem(r, 0, textItem(QString::number(e.day)));
        m_recurringTable->setItem(r, 1, textItem(e.categoryName));
        m_recurringTable->setItem(r, 2, textItem(e.description));
        m_recurringTable->setItem(r, 3, textItem(e.start.label()));
        m_recurringTable->setItem(r, 4, moneyItem(this, e.amount));
    }
    m_addRecurring->setEnabled(any);
    m_restore->setEnabled(!m_recurring.empty());
    updateButtons();
}

void ExpensesPage::updateButtons()
{
    const bool expense = selectedRow(m_table) >= 0;
    m_edit->setEnabled(expense);
    m_delete->setEnabled(expense);
    const bool recurring = selectedRow(m_recurringTable) >= 0;
    m_editRecurring->setEnabled(recurring);
    m_deleteRecurring->setEnabled(recurring);
}

void ExpensesPage::addCategory()
{
    const Id id = addCategoryWithDialog(this, m_store, m_month);
    if (id == 0)
        return;
    guarded(this, [&] {
        refresh();
        m_category->setCurrentIndex(m_category->findData(id)); // ready to use
        m_description->setFocus();
    });
}

void ExpensesPage::addExpense()
{
    const Expense e{0, m_category->currentData().toLongLong(), {}, m_description->text(), m_amount->cents(),
                    m_date->date(), m_makeRecurring->isChecked()};
    if (!guarded(this, [&] { m_store.addExpense(e); }))
        return;
    m_description->clear();
    m_amount->setCents(0);
    m_date->setDate(m_store.today());
    m_makeRecurring->setChecked(false);
    m_description->setFocus();
    emit monthRequested(Month::of(e.date)); // show the month it went into
}

void ExpensesPage::editExpense()
{
    const int row = selectedRow(m_table);
    if (row < 0)
        return;
    ExpenseDialog dialog(m_expenses[std::size_t(row)], m_categories, this);
    if (dialog.exec() == QDialog::Accepted) {
        guarded(this, [&] {
            m_store.updateExpense(dialog.expense());
            refresh();
        });
    }
}

void ExpensesPage::deleteExpense()
{
    const int row = selectedRow(m_table);
    if (row < 0)
        return;
    const Expense e = m_expenses[std::size_t(row)];
    if (confirmDelete(this, tr("Delete \"%1\" (%2)?").arg(e.description, formatMoney(e.amount)))) {
        guarded(this, [&] {
            m_store.deleteExpense(e.id);
            refresh();
        });
    }
}

void ExpensesPage::addRecurring()
{
    RecurringExpense r;
    r.start = m_month;
    RecurringDialog dialog(r, m_categories,
                           tr("Added to %1 and every month after it.").arg(m_month.label()), this);
    if (dialog.exec() == QDialog::Accepted) {
        guarded(this, [&] {
            m_store.addRecurring(dialog.recurring());
            refresh();
        });
    }
}

void ExpensesPage::editRecurring()
{
    const int row = selectedRow(m_recurringTable);
    if (row < 0)
        return;
    const RecurringExpense &r = m_recurring[std::size_t(row)];
    const Month from = std::max(m_store.currentMonth() + 1, r.start);
    RecurringDialog dialog(r, m_categories,
                           tr("Changes apply from %1 on. Earlier months keep what was added.").arg(from.label()), this);
    if (dialog.exec() == QDialog::Accepted) {
        guarded(this, [&] {
            m_store.updateRecurring(dialog.recurring());
            refresh();
        });
    }
}

void ExpensesPage::deleteRecurring()
{
    const int row = selectedRow(m_recurringTable);
    if (row < 0)
        return;
    const RecurringExpense r = m_recurring[std::size_t(row)];
    if (confirmDelete(this, tr("Stop \"%1\" from %2 on? Earlier months keep what was added.")
                                .arg(r.description, (m_store.currentMonth() + 1).label()))) {
        guarded(this, [&] {
            m_store.deleteRecurring(r.id);
            refresh();
        });
    }
}

void ExpensesPage::restoreRecurring()
{
    guarded(this, [this] {
        const int count = m_store.restoreRecurring(m_month);
        refresh();
        m_restored->setText(count == 0 ? tr("%1 already has all of them.").arg(m_month.label())
                                       : tr("Added %1 to %2.").arg(count).arg(m_month.label()));
    });
}
