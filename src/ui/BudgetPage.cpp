#include "ui/BudgetPage.h"

#include "core/Income.h"
#include "ui/Dialogs.h"
#include "ui/UiHelpers.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

constexpr int kUsedColumn = 4;
constexpr int kFractionRole = Qt::UserRole;

// Draws the share of the budget used as a bar with its label beside it.
class UsedDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem background = option;
        initStyleOption(&background, index);
        const QString text = background.text;
        background.text.clear();
        option.widget->style()->drawControl(QStyle::CE_ItemViewItem, &background, p, option.widget);

        const Theme theme = Theme::of(option.widget);
        QRectF area = QRectF(option.rect).adjusted(12, 0, -8, 0);
        const double fraction = index.data(kFractionRole).toDouble();
        if (fraction >= 0) {
            const QRectF track(area.left(), area.center().y() - 4, 90, 8);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(Qt::NoPen);
            p->setBrush(theme.track);
            p->drawRoundedRect(track, 4, 4);
            if (fraction > 0) {
                QRectF fill = track;
                fill.setWidth(std::max(8.0, track.width() * std::min(1.0, fraction)));
                p->setBrush(fraction > 1 ? theme.over : theme.good);
                p->drawRoundedRect(fill, 4, 4);
            }
            p->restore();
            area.setLeft(track.right() + 10);
        }
        p->setPen(option.palette.color(option.state & QStyle::State_Selected ? QPalette::HighlightedText
                                                                              : QPalette::Text));
        p->drawText(area, Qt::AlignLeft | Qt::AlignVCenter, text);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {130 + option.fontMetrics.horizontalAdvance(tr("0000% - Over budget")), 30};
    }
};

QLabel *moneyRow(QFormLayout *form, const QString &name, bool bold = false)
{
    auto *value = makeLabel({}, bold);
    form->addRow(makeLabel(name, bold), value);
    return value;
}

} // namespace

BudgetPage::BudgetPage(Store &store, QWidget *parent) : Page(store, parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(12);

    auto *top = new QHBoxLayout;
    auto *income = new QGroupBox(tr("Income"));
    auto *iForm = new QFormLayout(income);
    iForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_gross = moneyRow(iForm, tr("Gross pay"));
    m_deductions = moneyRow(iForm, tr("Pre-tax deductions"));
    m_federal = moneyRow(iForm, tr("Federal taxes"));
    m_fica = moneyRow(iForm, tr("Social Security and Medicare"));
    m_state = moneyRow(iForm, tr("State tax"));
    m_otherTaxes = moneyRow(iForm, tr("Other taxes"));
    m_afterTax = moneyRow(iForm, tr("After-tax deductions"));
    m_net = moneyRow(iForm, tr("Net income"), true);
    top->addWidget(income, 1);

    auto *summary = new QGroupBox(tr("Summary"));
    auto *sForm = new QFormLayout(summary);
    sForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_summaryNet = moneyRow(sForm, tr("Net income"));
    m_afterSpent = moneyRow(sForm, tr("Net income less total expenses"), true);
    m_afterBudget = moneyRow(sForm, tr("Net income less budgeted expenses"), true);
    top->addWidget(summary, 1);
    layout->addLayout(top);

    auto *bar = new QHBoxLayout;
    bar->addWidget(makeLabel(tr("Categories"), true, 1.15));
    bar->addStretch();
    auto *add = new QPushButton(tr("&Add category..."));
    m_edit = new QPushButton(tr("&Edit..."));
    m_delete = new QPushButton(tr("&Delete..."));
    for (auto *b : {add, m_edit, m_delete})
        bar->addWidget(b);
    layout->addLayout(bar);

    m_empty = makeMuted(tr("No categories yet. Add one, such as Groceries or Rent, to start your budget."));
    layout->addWidget(m_empty);
    m_table = makeTable({tr("Category"), tr("Budget"), tr("Spent"), tr("Left"), tr("Used")}, 0, 1);
    m_table->horizontalHeaderItem(kUsedColumn)->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->setItemDelegateForColumn(kUsedColumn, new UsedDelegate(m_table));
    layout->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    m_total = makeLabel({}, true, 1.25);
    bottom->addWidget(makeLabel(tr("Total expenses"), true, 1.25));
    bottom->addStretch();
    bottom->addWidget(m_total);
    layout->addLayout(bottom);

    connect(add, &QPushButton::clicked, this, &BudgetPage::addCategory);
    connect(m_edit, &QPushButton::clicked, this, &BudgetPage::editCategory);
    connect(m_delete, &QPushButton::clicked, this, &BudgetPage::deleteCategory);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &BudgetPage::editCategory);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        m_edit->setEnabled(selectedIndex() >= 0);
        m_delete->setEnabled(selectedIndex() >= 0);
    });
}

int BudgetPage::selectedIndex() const
{
    const auto rows = m_table->selectionModel()->selectedRows();
    return !rows.isEmpty() && rows[0].row() < int(m_categories.size()) ? rows[0].row() : -1;
}

void BudgetPage::refresh()
{
    m_store.addDueRecurring(m_month);
    const auto income = calculateIncome(m_store.incomeSources(), m_store.taxSettings(m_month.year()), m_month.year());
    const auto &month = income.in(m_month);
    setMoney(m_gross, month.gross);
    setMoney(m_deductions, month.deductions);
    setMoney(m_federal, month.federal);
    setMoney(m_fica, month.fica);
    setMoney(m_state, month.state);
    setMoney(m_otherTaxes, month.otherTaxes);
    setMoney(m_afterTax, month.afterTax);
    setMoney(m_net, month.net());

    m_categories = m_store.categories();
    const auto budgets = m_store.budgets(m_month);
    const auto spent = m_store.spentByCategory(m_month);
    Cents totalBudget = 0, totalSpent = 0;

    const int count = int(m_categories.size());
    m_table->clearSelection();
    m_table->clearContents();
    m_table->setRowCount(count ? count + 1 : 0);
    const auto fill = [&](int row, const QString &name, Cents b, Cents s) {
        m_table->setItem(row, 0, textItem(name));
        m_table->setItem(row, 1, moneyItem(this, b));
        m_table->setItem(row, 2, moneyItem(this, s));
        m_table->setItem(row, 3, moneyItem(this, b - s));
        const double fraction = b > 0 ? double(s) / double(b) : (s > 0 ? 2.0 : -1.0);
        QString used = b > 0 ? tr("%1%").arg(s * 100 / b) : tr("No budget");
        if (s > b)
            used += tr(" - Over budget");
        auto *item = textItem(used);
        item->setData(kFractionRole, fraction);
        m_table->setItem(row, kUsedColumn, item);
    };
    for (int i = 0; i < count; ++i) {
        const auto &c = m_categories[std::size_t(i)];
        const Cents b = budgets.value(c.id), s = spent.value(c.id);
        fill(i, c.name, b, s);
        totalBudget += b;
        totalSpent += s;
    }
    if (count) {
        fill(count, tr("Total"), totalBudget, totalSpent);
        makeRowBold(m_table, count);
        for (int c = 0; c < m_table->columnCount(); ++c)
            m_table->item(count, c)->setFlags(Qt::ItemIsEnabled);
    }
    m_empty->setVisible(count == 0);
    m_table->setVisible(count > 0);
    m_edit->setEnabled(false);
    m_delete->setEnabled(false);
    static_cast<QVBoxLayout *>(layout())->setAlignment(m_empty, count ? Qt::Alignment() : Qt::AlignTop);
    static_cast<QVBoxLayout *>(layout())->setStretchFactor(m_empty, count ? 0 : 1);

    setMoney(m_summaryNet, month.net());
    setMoney(m_afterSpent, month.net() - totalSpent);
    setMoney(m_afterBudget, month.net() - totalBudget);
    setMoney(m_total, totalSpent);
}

void BudgetPage::addCategory()
{
    if (addCategoryWithDialog(this, m_store, m_month) == 0)
        return;
    guarded(this, [this] { refresh(); });
}

void BudgetPage::editCategory()
{
    const int index = selectedIndex();
    if (index < 0)
        return;
    const Category category = m_categories[std::size_t(index)];
    guarded(this, [&] {
        // Always the budget being changed: the current month's, whichever month is on screen.
        const Month now = m_store.currentMonth();
        const Cents budget = m_store.budgets(now).value(category.id);
        CategoryDialog dialog(tr("Edit category"), category.name, budget,
                              tr("A new budget applies to %1 and later. Earlier months keep theirs.").arg(now.label()),
                              this);
        while (dialog.exec() == QDialog::Accepted) {
            const bool saved = guarded(this, [&] {
                if (dialog.name() != category.name)
                    m_store.renameCategory(category.id, dialog.name());
                if (dialog.budget() != budget)
                    m_store.setBudget(category.id, dialog.budget());
            });
            if (saved)
                break;
        }
        refresh();
    });
}

void BudgetPage::deleteCategory()
{
    const int index = selectedIndex();
    if (index < 0)
        return;
    const Category category = m_categories[std::size_t(index)];
    guarded(this, [&] {
        const int count = m_store.expenseCount(category.id);
        const QString question = count == 0
            ? tr("Delete \"%1\"?").arg(category.name)
            : tr("Delete \"%1\" and its expenses (%2, across all months)? This can't be undone.")
                  .arg(category.name).arg(count);
        if (confirmDelete(this, question)) {
            m_store.deleteCategory(category.id);
            refresh();
        }
    });
}
