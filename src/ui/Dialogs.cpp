#include "ui/Dialogs.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

FormDialog::FormDialog(const QString &title, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(title);
    auto *outer = new QVBoxLayout(this);
    outer->setSpacing(12);
    m_body = new QVBoxLayout;
    m_form = new QFormLayout;
    m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_body->addLayout(m_form);
    outer->addLayout(m_body);

    m_error = makeLabel();
    m_error->setWordWrap(true);
    QPalette p = m_error->palette();
    p.setColor(QPalette::WindowText, Theme::of(this).negative);
    m_error->setPalette(p);
    m_error->hide();
    outer->addWidget(m_error);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);
    setMinimumWidth(420);
}

void FormDialog::accept()
{
    const QString text = problem();
    if (text.isEmpty()) {
        QDialog::accept();
        return;
    }
    m_error->setText(text);
    m_error->show();
}

void fillCategories(QComboBox *combo, const std::vector<Category> &categories, Id selected)
{
    for (const auto &c : categories)
        combo->addItem(c.fullName(), c.id);
    if (const int index = combo->findData(selected); index >= 0)
        combo->setCurrentIndex(index);
}

namespace {

QString expenseProblem(const QLineEdit *description, const MoneyEdit *amount)
{
    if (description->text().trimmed().isEmpty())
        return QObject::tr("Enter a description.");
    if (amount->cents() <= 0)
        return QObject::tr("Enter an amount greater than zero.");
    return {};
}

} // namespace

// ---- Category ----

namespace {

Cents budgetIn(const std::vector<BudgetChange> &changes, Month month)
{
    Cents amount = 0;
    for (const auto &c : changes)
        if (c.from <= month)
            amount = c.amount;
    return amount;
}

} // namespace

CategoryDialog::CategoryDialog(const QString &title, const Category &category,
                               const std::vector<Category> &categories, Cents budget, QWidget *parent)
    : FormDialog(title, parent), m_name(new QLineEdit(category.name)), m_budget(new MoneyEdit)
{
    m_budget->setCents(budget);
    m_form->addRow(tr("&Name"), m_name);

    std::vector<Category> parents;
    bool hasSubcategories = false;
    for (const auto &c : categories) {
        if (category.id && c.parentId == category.id)
            hasSubcategories = true;
        else if (!c.parentId && c.id != category.id)
            parents.push_back(c);
    }
    if (!hasSubcategories && !parents.empty()) {
        m_parent = new QComboBox;
        m_parent->setObjectName(QStringLiteral("parent"));
        m_parent->addItem(tr("None"), Id(0));
        fillCategories(m_parent, parents, category.parentId);
        m_form->addRow(tr("&Subcategory of"), m_parent);
    }

    m_form->addRow(tr("Monthly &budget"), m_budget);
    if (hasSubcategories)
        m_form->addRow(makeMuted(tr("This budget is for spending that isn't in a subcategory. The subcategories' "
                                    "budgets are added to it.")));
}

Id CategoryDialog::parentId() const { return m_parent ? m_parent->currentData().toLongLong() : 0; }

CategoryDialog::CategoryDialog(const std::vector<Category> &categories, const QString &budgetNote, QWidget *parent)
    : CategoryDialog(tr("Add category"), {}, categories, 0, parent)
{
    auto *note = makeMuted(budgetNote);
    note->setWordWrap(true);
    m_form->addRow(note);
}

CategoryDialog::CategoryDialog(const Category &category, const std::vector<Category> &categories,
                               const std::vector<BudgetChange> &changes, Month month, QWidget *parent)
    : CategoryDialog(tr("Edit category"), category, categories, budgetIn(changes, month), parent)
{
    // The first choice, the default, never touches budgets already set for later months.
    m_months = new QComboBox;
    m_months->setObjectName(QStringLiteral("months"));
    const auto next = std::find_if(changes.begin(), changes.end(), [&](const auto &c) { return c.from > month; });
    const bool hasLater = next != changes.end();
    if (!hasLater)
        m_months->addItem(tr("%1 and later").arg(month.label()), QString());
    else if (const Month last = next->from + -1; last > month)
        m_months->addItem(tr("%1 to %2").arg(month.label(), last.label()), last.key());
    m_months->addItem(tr("%1 only").arg(month.label()), month.key());
    if (hasLater)
        m_months->addItem(tr("%1 and later, replacing later changes").arg(month.label()), QString());
    m_form->addRow(tr("&Applies to"), m_months);

    if (changes.size() > 1) {
        auto *table = makeTable({tr("From"), tr("Monthly budget")}, 0, 1);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setFocusPolicy(Qt::NoFocus);
        table->setFixedHeight(150);
        table->setRowCount(int(changes.size()));
        for (int i = 0; i < int(changes.size()); ++i) {
            table->setItem(i, 0, textItem(changes[std::size_t(i)].from.label()));
            table->setItem(i, 1, moneyItem(this, changes[std::size_t(i)].amount));
        }
        m_form->addRow(makeLabel(tr("Budget now set")));
        m_form->addRow(table);
        const int current = int(std::count_if(changes.begin(), changes.end(),
                                              [&](const auto &c) { return c.from <= month; })) - 1;
        table->scrollToItem(table->item(std::max(0, current), 0));
    }
}

std::optional<Month> CategoryDialog::lastMonth() const
{
    const QString key = m_months ? m_months->currentData().toString() : QString();
    return key.isEmpty() ? std::nullopt : std::optional(Month::parse(key));
}

QString CategoryDialog::problem() const
{
    return m_name->text().trimmed().isEmpty() ? tr("Enter a category name.") : QString();
}

Id addCategoryWithDialog(QWidget *parent, Store &store, Month monthOnScreen)
{
    const Month from = std::min(monthOnScreen, store.currentMonth());
    Id id = 0;
    guarded(parent, [&] {
        CategoryDialog dialog(store.categories(),
                              QObject::tr("The budget applies from %1 on. To change it for other months, edit the "
                                          "category while viewing that month.").arg(from.label()), parent);
        while (id == 0 && dialog.exec() == QDialog::Accepted)
            guarded(parent, [&] { id = store.addCategory(dialog.name(), dialog.budget(), from, dialog.parentId()); });
    });
    return id;
}

// ---- Expense ----

ExpenseDialog::ExpenseDialog(const Expense &expense, const std::vector<Category> &categories, QWidget *parent)
    : FormDialog(tr("Edit expense"), parent), m_expense(expense), m_category(new QComboBox),
      m_description(new QLineEdit(expense.description)), m_amount(new MoneyEdit), m_date(new QDateEdit(expense.date))
{
    fillCategories(m_category, categories, expense.categoryId);
    m_amount->setCents(expense.amount);
    m_date->setCalendarPopup(true);
    m_form->addRow(tr("&Category"), m_category);
    m_form->addRow(tr("&Description"), m_description);
    m_form->addRow(tr("&Amount"), m_amount);
    m_form->addRow(tr("Da&te"), m_date);
    if (expense.recurring)
        m_form->addRow(makeMuted(tr("This changes only this one expense, not the recurring expense.")));
}

QString ExpenseDialog::problem() const { return expenseProblem(m_description, m_amount); }

Expense ExpenseDialog::expense() const
{
    Expense e = m_expense;
    e.categoryId = m_category->currentData().toLongLong();
    e.description = m_description->text();
    e.amount = m_amount->cents();
    e.date = m_date->date();
    return e;
}

// ---- Recurring expense ----

RecurringDialog::RecurringDialog(const RecurringExpense &recurring, const std::vector<Category> &categories,
                                 const QString &note, QWidget *parent)
    : FormDialog(recurring.id ? tr("Edit recurring expense") : tr("Add recurring expense"), parent),
      m_recurring(recurring), m_category(new QComboBox), m_description(new QLineEdit(recurring.description)),
      m_amount(new MoneyEdit), m_day(new QSpinBox)
{
    fillCategories(m_category, categories, recurring.categoryId);
    m_amount->setCents(recurring.amount);
    m_day->setRange(1, 31);
    m_day->setValue(recurring.day);
    m_day->setToolTip(tr("In shorter months, the last day is used."));
    m_form->addRow(tr("&Category"), m_category);
    m_form->addRow(tr("&Description"), m_description);
    m_form->addRow(tr("&Amount"), m_amount);
    m_form->addRow(tr("Da&y of the month"), m_day);
    m_form->addRow(makeMuted(note));
}

QString RecurringDialog::problem() const { return expenseProblem(m_description, m_amount); }

RecurringExpense RecurringDialog::recurring() const
{
    RecurringExpense r = m_recurring;
    r.categoryId = m_category->currentData().toLongLong();
    r.description = m_description->text();
    r.amount = m_amount->cents();
    r.day = m_day->value();
    return r;
}

// ---- Income ----

namespace {

enum ItemColumn { NameColumn, KindColumn, AmountColumn, UnitColumn };

// Inside a scrolling table, the wheel should scroll rather than change a value.
class ItemCombo : public QComboBox
{
protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

class ItemAmount : public NumberEdit
{
public:
    ItemAmount() : NumberEdit(nullptr)
    {
        setButtonSymbols(QAbstractSpinBox::NoButtons);
        setAlignment(Qt::AlignRight);
        setGroupSeparatorShown(true);
        setMinimumWidth(110);
    }
    void setUnit(PayItem::Unit unit)
    {
        const bool percent = unit == PayItem::Unit::PercentOfPay;
        setPrefix(percent ? QString() : QStringLiteral("$"));
        setSuffix(percent ? QStringLiteral("%") : QString());
        setDecimals(percent ? 3 : 2);
        setMaximum(percent ? 100 : 9'999'999.99);
    }

protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

} // namespace

// How one tax on an income is found: the default for its type, an amount the user enters, or none.
// None is stored as an entered tax of 0%.
class TaxEdit : public QWidget
{
public:
    explicit TaxEdit(const std::optional<FixedTax> &tax) : m_how(new ItemCombo), m_amount(new ItemAmount)
    {
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 0, 0);
        m_how->addItems({QString(), QString(), QString(), QString(), tr("None")}); // 0, 1 + PayItem::Unit, NoTax
        row->addWidget(m_how, 1);
        row->addWidget(m_amount);
        if (tax && tax->amount == 0 && tax->percent == 0) {
            m_how->setCurrentIndex(NoTax);
        } else if (tax) {
            m_how->setCurrentIndex(1 + int(tax->unit));
            m_amount->setUnit(tax->unit);
            m_amount->setValue(tax->unit == PayItem::Unit::PercentOfPay ? tax->percent : double(tax->amount) / 100);
        }
        m_amount->setVisible(isEntered(m_how->currentIndex()));
        connect(m_how, &QComboBox::currentIndexChanged, this, [this](int index) {
            m_amount->setVisible(isEntered(index));
            if (isEntered(index))
                m_amount->setUnit(PayItem::Unit(index - 1));
        });
    }
    // Without a default tax, the first choice already means none, so the last one is left out.
    void setTexts(const QString &defaultTax, const QString &perPaycheck)
    {
        const QString notEntered = defaultTax.isEmpty() ? tr("None") : defaultTax;
        if (defaultTax.isEmpty() && m_how->count() > NoTax) {
            if (m_how->currentIndex() == NoTax)
                m_how->setCurrentIndex(0);
            m_how->removeItem(NoTax);
        } else if (!defaultTax.isEmpty() && m_how->count() == NoTax) {
            m_how->addItem(tr("None"));
        }
        const QString texts[] = {notEntered, perPaycheck, tr("Amount per year"), tr("Percent of taxable pay")};
        for (int i = 0; i < 4; ++i)
            m_how->setItemText(i, texts[i]);
    }
    std::optional<FixedTax> tax() const
    {
        if (m_how->currentIndex() <= 0)
            return std::nullopt;
        if (m_how->currentIndex() == NoTax)
            return FixedTax{PayItem::Unit::PercentOfPay, 0, 0};
        FixedTax tax;
        tax.unit = PayItem::Unit(m_how->currentIndex() - 1);
        if (tax.unit == PayItem::Unit::PercentOfPay)
            tax.percent = m_amount->value();
        else
            tax.amount = std::llround(m_amount->value() * 100);
        return tax;
    }
    QComboBox *how() const { return m_how; }
    QDoubleSpinBox *amount() const { return m_amount; }

private:
    static constexpr int NoTax = 4;
    static bool isEntered(int index) { return index > 0 && index < NoTax; }
    ItemCombo *m_how;
    ItemAmount *m_amount;
};

QStringList incomeKindNames()
{
    return {QObject::tr("Job"), QObject::tr("Social Security"), QObject::tr("IRA"), QObject::tr("Other"),
            QObject::tr("401K")};
}

IncomeDialog::IncomeDialog(const IncomeSource &source, const QStringList &people, double defaultStateRate,
                           Month month, QWidget *parent)
    : FormDialog(source.id ? tr("Edit income") : tr("Add income"), parent), m_source(source),
      m_defaultStateRate(defaultStateRate)
{
    m_kind = new QComboBox;
    using Kind = IncomeSource::Kind;
    for (const auto k : {Kind::Job, Kind::SocialSecurity, Kind::Ira, Kind::Retirement401k, Kind::Other})
        m_kind->addItem(incomeKindNames().value(int(k)), int(k));
    m_kind->setCurrentIndex(m_kind->findData(int(source.kind)));
    m_name = new QLineEdit(source.name);
    m_person = new QComboBox;
    m_person->setEditable(true);
    m_person->addItems(people);
    m_person->setCurrentText(source.person);
    m_salary = new MoneyEdit;
    m_salary->setCents(source.isSocialSecurity() ? proportion(source.salary, 1, 12) : source.salary);
    m_salaryLabel = new QLabel;
    m_salaryLabel->setBuddy(m_salary);
    m_form->addRow(tr("&Type"), m_kind);
    m_form->addRow(tr("&Name"), m_name);
    m_form->addRow(tr("&Person"), m_person);
    m_form->addRow(m_salaryLabel, m_salary);
    m_paychecks = new QComboBox;
    m_paychecks->addItem(tr("Every week"), 52);
    m_paychecks->addItem(tr("Every two weeks"), 26);
    m_paychecks->addItem(tr("Twice a month"), 24);
    m_paychecks->addItem(tr("Once a month"), 12);
    m_paychecks->setCurrentIndex(std::max(0, m_paychecks->findData(source.paychecks)));
    m_form->addRow(tr("Pai&d"), m_paychecks);

    const auto monthRow = [&](const QString &label, const std::optional<Month> &value, QCheckBox *&check,
                              MonthEdit *&edit) {
        check = new QCheckBox(label);
        check->setChecked(value.has_value());
        edit = new MonthEdit(value.value_or(month));
        edit->setEnabled(value.has_value());
        connect(check, &QCheckBox::toggled, edit, &QWidget::setEnabled);
        m_form->addRow(check, edit);
    };
    monthRow(tr("&Starts in"), source.start, m_hasStart, m_start);
    monthRow(tr("&Ends after"), source.end, m_hasEnd, m_end);

    m_federal = new TaxEdit(source.federalTax);
    m_state = new TaxEdit(source.stateTax);
    m_form->addRow(tr("&Federal tax"), m_federal);
    m_form->addRow(tr("State ta&x"), m_state);
    m_taxNote = makeMuted();
    m_taxNote->setWordWrap(true);
    m_form->addRow(m_taxNote);

    m_changesBox = new QGroupBox;
    auto *cLayout = new QVBoxLayout(m_changesBox);
    m_changes = makeTable({tr("From"), QString()}, 0, 1);
    m_changes->setFixedHeight(120);
    cLayout->addWidget(m_changes);
    auto *row = new QHBoxLayout;
    auto *changeMonth = new MonthEdit(month);
    m_newSalary = new MoneyEdit;
    auto *add = new QPushButton(tr("Add change"));
    auto *remove = new QPushButton(tr("Remove"));
    add->setAutoDefault(false);
    remove->setAutoDefault(false);
    row->addWidget(changeMonth);
    row->addWidget(m_newSalary, 1);
    row->addWidget(add);
    row->addWidget(remove);
    cLayout->addLayout(row);
    m_form->addRow(m_changesBox);
    m_body->setDirection(QBoxLayout::LeftToRight);
    m_body->addSpacing(8);
    m_body->addWidget(buildItems(), 1);
    setMinimumWidth(0); // two columns: let the layout set the minimum
    resize(sizeHint().expandedTo({1060, 600}));

    connect(add, &QPushButton::clicked, this, [=, this] {
        const Month from = changeMonth->monthValue();
        std::erase_if(m_source.changes, [&](const SalaryChange &c) { return c.from == from; });
        m_source.changes.push_back({from, m_newSalary->cents() * perYear()});
        std::sort(m_source.changes.begin(), m_source.changes.end(),
                  [](const auto &a, const auto &b) { return a.from < b.from; });
        m_newSalary->setCents(0);
        showChanges();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int r = m_changes->currentRow();
        if (r >= 0)
            m_source.changes.erase(m_source.changes.begin() + r);
        showChanges();
    });

    connect(m_kind, &QComboBox::currentIndexChanged, this, &IncomeDialog::showKind);
    connect(m_salary, &QDoubleSpinBox::valueChanged, this, &IncomeDialog::showPaycheck);
    connect(m_paychecks, &QComboBox::currentIndexChanged, this, &IncomeDialog::showPaycheck);
    for (auto *tax : {m_federal, m_state}) {
        connect(tax->how(), &QComboBox::currentIndexChanged, this, &IncomeDialog::showPaycheck);
        connect(tax->amount(), &QDoubleSpinBox::valueChanged, this, &IncomeDialog::showPaycheck);
    }
    showKind();
}

IncomeSource::Kind IncomeDialog::kind() const
{
    return IncomeSource::Kind(m_kind->currentData().toInt());
}

bool IncomeDialog::isSocialSecurity() const
{
    return kind() == IncomeSource::Kind::SocialSecurity;
}

// The amounts typed are monthly for Social Security, which is quoted that way, and yearly for the rest.
int IncomeDialog::perYear() const
{
    return isSocialSecurity() ? 12 : 1;
}

void IncomeDialog::showKind()
{
    const bool benefit = isSocialSecurity();
    const bool job = kind() == IncomeSource::Kind::Job;
    const bool ira = kind() == IncomeSource::Kind::Ira;
    const bool k401 = kind() == IncomeSource::Kind::Retirement401k;
    m_name->setPlaceholderText(job ? tr("For example, Acme Corp")
                               : benefit ? tr("For example, Alex's Social Security")
                               : ira ? tr("For example, Alex's IRA")
                               : k401 ? tr("For example, Alex's 401K")
                                     : tr("For example, Pension"));
    m_person->lineEdit()->setPlaceholderText(job ? tr("Who earns it (optional)") : tr("Who receives it (optional)"));
    m_person->setToolTip(job ? tr("Give jobs held by one person the same name, so the Social Security "
                                  "limit applies to their combined pay.")
                             : QString());
    m_salaryLabel->setText(benefit ? tr("Monthly &benefit") : ira || k401 ? tr("Yearly &withdrawals") : tr("Yearly &gross income"));
    m_form->setRowVisible(m_paychecks, !benefit);
    const QString each = job ? tr("Amount per paycheck") : benefit ? tr("Amount per month") : tr("Amount per payment");
    m_federal->setTexts(tr("Calculated"), each);
    m_state->setTexts(benefit ? QString() : tr("Tax settings rate (%1%)").arg(m_defaultStateRate), each);
    m_taxNote->setText(benefit
        ? tr("Enter the federal tax you have withheld, leave it calculated from the taxable part of your "
             "benefits, or choose None if your income is too low for them to be taxed. Most states don't tax Social Security; enter the state tax if yours does.")
        : !job
        ? tr("Taxed as ordinary income, with no Social Security or Medicare tax. Enter the federal and state tax "
             "if you know them, or choose None if it isn't taxed.")
        : tr("Enter the federal and state tax from your pay stub, or leave them calculated. Income with its "
             "own federal amount is left out of the federal calculation."));
    m_changesBox->setTitle(job ? tr("Salary changes") : benefit ? tr("Benefit changes") : tr("Amount changes"));
    m_changes->setHorizontalHeaderLabels({tr("From"), job ? tr("Yearly salary") : benefit ? tr("Monthly benefit") : tr("Yearly amount")});
    m_itemsNote->setText(benefit
        ? tr("Such as Medicare premiums taken from your benefit, as after-tax deductions.")
        : !job
        ? tr("Anything taken out before you're paid. Enter federal and state income tax at the left, or leave "
             "them calculated.")
        : tr("Copy these from the employee column of a pay stub. Leave out what your employer pays, and "
             "Social Security and Medicare, which are calculated. Enter federal and state income tax at "
             "the left, or leave them calculated."));
    showChanges();
    showPaycheck();
}

QWidget *IncomeDialog::buildItems()
{
    auto *box = new QGroupBox(tr("Deductions and other taxes"));
    auto *layout = new QVBoxLayout(box);
    m_items = makeTable({tr("Name"), tr("Type"), tr("Amount"), QString()}, NameColumn, UnitColumn + 1);
    m_items->setMinimumSize(620, 380);
    m_items->verticalHeader()->setDefaultSectionSize(34);
    m_items->setAlternatingRowColors(false);
    layout->addWidget(m_items, 1);

    auto *row = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add deduction or tax"));
    auto *remove = new QPushButton(tr("Remove"));
    add->setAutoDefault(false);
    remove->setAutoDefault(false);
    row->addWidget(add);
    row->addWidget(remove);
    row->addStretch();
    layout->addLayout(row);
    m_paycheck = makeLabel();
    m_paycheck->setWordWrap(true);
    layout->addWidget(m_paycheck);
    m_itemsNote = makeMuted();
    m_itemsNote->setWordWrap(true);
    layout->addWidget(m_itemsNote);

    connect(add, &QPushButton::clicked, this, [this] {
        addItemRow({});
        m_items->scrollToBottom();
        m_items->cellWidget(m_items->rowCount() - 1, NameColumn)->setFocus();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        // The row being typed in, else the selected one.
        int target = m_items->currentRow();
        for (int r = 0; r < m_items->rowCount(); ++r) {
            for (int c = 0; c < m_items->columnCount(); ++c) {
                if (m_items->cellWidget(r, c) == m_items->property("lastEdited").value<QWidget *>())
                    target = r;
            }
        }
        m_items->setProperty("lastEdited", {});
        if (target >= 0)
            m_items->removeRow(target);
        showPaycheck();
    });
    // The button takes focus when clicked, so remember where it was.
    connect(qApp, &QApplication::focusChanged, m_items, [this](QWidget *old) {
        if (old && m_items->isAncestorOf(old))
            m_items->setProperty("lastEdited", QVariant::fromValue(old));
    });
    for (const auto &item : m_source.items)
        addItemRow(item);
    return box;
}

void IncomeDialog::addItemRow(const PayItem &item)
{
    const int row = m_items->rowCount();
    m_items->insertRow(row);

    auto *name = new QLineEdit(item.name);
    name->setPlaceholderText(tr("Name on your pay stub"));
    auto *kind = new ItemCombo; // PayItem::Kind order
    const std::pair<QString, QString> kinds[] = {
        {tr("Pre-tax"), tr("Health, dental, vision, HSA, FSA. Taken out before all taxes.")},
        {tr("Pre-tax 401(k)"), tr("401(k), 403(b) and similar. Taken out before income taxes; Social Security and Medicare still apply.")},
        {tr("After-tax"), tr("Taken out after taxes, such as disability, legal or critical illness insurance.")},
        {tr("Tax"), tr("A payroll tax the app doesn't calculate, such as state family and medical leave.")}};
    for (const auto &[text, tip] : kinds) {
        kind->addItem(text);
        kind->setItemData(kind->count() - 1, tip, Qt::ToolTipRole);
    }
    kind->setCurrentIndex(int(item.kind));
    const auto showTip = [kind] { kind->setToolTip(kind->currentData(Qt::ToolTipRole).toString()); };
    showTip();
    auto *amount = new ItemAmount;
    amount->setUnit(item.unit);
    amount->setValue(item.unit == PayItem::Unit::PercentOfPay ? item.percent : double(item.amount) / 100);
    auto *unit = new ItemCombo; // PayItem::Unit order
    unit->addItems({tr("per paycheck"), tr("per year"), tr("% of pay")});
    unit->setCurrentIndex(int(item.unit));

    m_items->setCellWidget(row, NameColumn, name);
    m_items->setCellWidget(row, KindColumn, kind);
    m_items->setCellWidget(row, AmountColumn, amount);
    m_items->setCellWidget(row, UnitColumn, unit);

    connect(kind, &QComboBox::currentIndexChanged, this, [this, showTip] {
        showTip();
        showPaycheck();
    });
    connect(amount, &QDoubleSpinBox::valueChanged, this, &IncomeDialog::showPaycheck);
    connect(unit, &QComboBox::currentIndexChanged, this, [this, amount](int index) {
        amount->setUnit(PayItem::Unit(index));
        showPaycheck();
    });
}

PayItem IncomeDialog::itemAt(int row) const
{
    const auto combo = [&](int column) { return static_cast<QComboBox *>(m_items->cellWidget(row, column))->currentIndex(); };
    PayItem item;
    item.name = static_cast<QLineEdit *>(m_items->cellWidget(row, NameColumn))->text().trimmed();
    item.kind = PayItem::Kind(combo(KindColumn));
    item.unit = PayItem::Unit(combo(UnitColumn));
    const double value = static_cast<QDoubleSpinBox *>(m_items->cellWidget(row, AmountColumn))->value();
    if (item.unit == PayItem::Unit::PercentOfPay)
        item.percent = value;
    else
        item.amount = std::llround(value * 100);
    return item;
}

// Figures to compare with a pay stub.
void IncomeDialog::showPaycheck()
{
    const IncomeSource s = source();
    const auto each = [&](Cents yearly) { return formatMoney(proportion(yearly, 1, s.paychecks)); };
    QString text = (s.isJob() ? tr("Each paycheck: %1 gross, %2 pre-tax, %3 after-tax, %4 other taxes")
                              : tr("Each payment: %1 gross, %2 pre-tax, %3 after-tax, %4 other taxes"))
                       .arg(each(s.salary), each(s.yearlyPreTax(s.salary)),
                            each(s.yearly(PayItem::Kind::AfterTax, s.salary)),
                            each(s.yearly(PayItem::Kind::Tax, s.salary)));
    if (s.federalTax)
        text += tr(", %1 federal tax").arg(each(s.yearly(*s.federalTax, s.salary)));
    if (s.stateTax)
        text += tr(", %1 state tax").arg(each(s.yearly(*s.stateTax, s.salary)));
    m_paycheck->setText(text);
}

void IncomeDialog::showChanges()
{
    m_changes->setRowCount(int(m_source.changes.size()));
    for (int r = 0; r < m_changes->rowCount(); ++r) {
        const auto &change = m_source.changes[std::size_t(r)];
        m_changes->setItem(r, 0, textItem(change.from.label()));
        m_changes->setItem(r, 1, moneyItem(this, proportion(change.salary, 1, perYear())));
    }
}

QString IncomeDialog::problem() const
{
    if (m_name->text().trimmed().isEmpty())
        return tr("Enter a name for this income.");
    if (m_hasStart->isChecked() && m_hasEnd->isChecked() && m_end->monthValue() < m_start->monthValue())
        return tr("The end month is before the start month.");
    if (m_newSalary->cents() > 0)
        return kind() == IncomeSource::Kind::Job ? tr("Press \"Add change\" to add the new salary, or clear it.")
             : isSocialSecurity() ? tr("Press \"Add change\" to add the new benefit, or clear it.")
                                  : tr("Press \"Add change\" to add the new amount, or clear it.");
    const auto s = source();
    if (std::any_of(s.items.begin(), s.items.end(), [](const PayItem &i) { return i.name.isEmpty(); }))
        return tr("Enter a name for each deduction and tax.");
    if (s.yearlyTaken(s.salary) > s.salary)
        return s.isSocialSecurity() ? tr("The deductions and taxes add up to more than the benefit.")
                                    : tr("The deductions and taxes add up to more than the yearly gross income.");
    return {};
}

IncomeSource IncomeDialog::source() const
{
    IncomeSource s = m_source;
    s.kind = kind();
    s.name = m_name->text();
    s.person = m_person->currentText();
    s.salary = m_salary->cents() * perYear();
    s.paychecks = isSocialSecurity() ? 12 : m_paychecks->currentData().toInt();
    s.items.clear();
    for (int r = 0; r < m_items->rowCount(); ++r) {
        const PayItem item = itemAt(r);
        if (!item.name.isEmpty() || item.amount > 0 || item.percent > 0) // skip rows left blank
            s.items.push_back(item);
    }
    s.start = m_hasStart->isChecked() ? std::optional(m_start->monthValue()) : std::nullopt;
    s.end = m_hasEnd->isChecked() ? std::optional(m_end->monthValue()) : std::nullopt;
    s.federalTax = m_federal->tax();
    s.stateTax = m_state->tax();
    return s;
}

// ---- Retirement ----

RetirementDialog::RetirementDialog(const std::vector<IncomeSource> &jobs, const RetirementPlan &plan, Month now,
                                   QWidget *parent)
    : FormDialog(plan.sourceId ? tr("Edit 401(k) plan") : tr("Add 401(k) plan"), parent), m_jobs(jobs),
      m_plan(plan), m_now(now), m_job(new QComboBox), m_contribution(new PercentEdit),
      m_contributionNote(makeMuted()), m_hasMatch(new QCheckBox(tr("Company &match"))),
      m_matchRate(new PercentEdit), m_matchLimit(new PercentEdit), m_balance(new MoneyEdit),
      m_balanceMonth(new MonthEdit(plan.balanceMonth)), m_birth(new MonthEdit(plan.birth)), m_age(new QSpinBox),
      m_return(new PercentEdit), m_raise(new PercentEdit)
{
    m_contribution->setObjectName(QStringLiteral("contribution"));
    m_hasMatch->setObjectName(QStringLiteral("hasMatch"));
    m_matchRate->setObjectName(QStringLiteral("matchRate"));
    m_matchLimit->setObjectName(QStringLiteral("matchLimit"));
    m_balance->setObjectName(QStringLiteral("balance"));
    m_birth->setObjectName(QStringLiteral("birth"));
    m_age->setObjectName(QStringLiteral("age"));

    for (const auto &job : m_jobs)
        m_job->addItem(job.person.isEmpty() ? job.name : tr("%1 (%2)").arg(job.name, job.person));
    m_job->setEnabled(plan.sourceId == 0);
    m_form->addRow(tr("&Job"), m_job);
    m_contribution->setSuffix(tr("% of pay"));
    m_form->addRow(tr("Your &contribution"), m_contribution);
    m_form->addRow(m_contributionNote);

    const EmployerMatch match = plan.match.value_or(EmployerMatch{});
    m_hasMatch->setChecked(plan.match.has_value());
    m_matchRate->setMaximum(1000);
    m_matchRate->setValue(match.rate);
    m_matchRate->setAccessibleName(tr("Percent of your contributions matched"));
    m_matchLimit->setValue(match.limit);
    m_matchLimit->setAccessibleName(tr("Percent of pay matched up to"));
    auto *matchFields = new QWidget;
    auto *row = new QHBoxLayout(matchFields);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(m_matchRate, 1);
    row->addWidget(makeLabel(tr("of what you put in, up to")));
    row->addWidget(m_matchLimit, 1);
    row->addWidget(makeLabel(tr("of pay")));
    matchFields->setEnabled(plan.match.has_value());
    connect(m_hasMatch, &QCheckBox::toggled, matchFields, &QWidget::setEnabled);
    m_form->addRow(m_hasMatch, matchFields);
    m_form->addRow(makeMuted(tr("For a match in steps, enter the average. For example, 100% of the first 3% of pay "
                                "and 50% of the next 2% is 80% up to 5%.")));

    m_balance->setCents(plan.balance);
    m_form->addRow(tr("Current &balance"), m_balance);
    m_form->addRow(tr("Balance at the end &of"), m_balanceMonth);
    connect(m_balance, &QDoubleSpinBox::valueChanged, this, [this] { m_balanceMonth->setDate(m_now.firstDay()); });
    m_form->addRow(tr("Bo&rn in"), m_birth);
    m_age->setRange(40, 80);
    m_age->setValue(plan.retirementAge);
    m_form->addRow(tr("Retire at &age"), m_age);
    m_return->setMaximum(20);
    m_return->setValue(plan.yearlyReturn);
    m_form->addRow(tr("Yearly return on in&vestments"), m_return);
    m_raise->setMaximum(20);
    m_raise->setValue(plan.yearlyRaise);
    m_form->addRow(tr("Yearly &pay raise"), m_raise);
    m_form->addRow(makeMuted(tr("The return and raise are your assumptions. Pay changes already entered on the "
                                "Income page are used too.")));
    setMinimumWidth(560);

    connect(m_job, &QComboBox::currentIndexChanged, this, &RetirementDialog::showJob);
    showJob();
}

const IncomeSource &RetirementDialog::selectedJob() const
{
    return m_jobs[std::size_t(std::max(0, m_job->currentIndex()))];
}

Cents RetirementDialog::pay() const
{
    const Cents current = selectedJob().salaryIn(m_now);
    return current > 0 ? current : selectedJob().salary; // not started yet, or ended
}

void RetirementDialog::showJob()
{
    QStringList names;
    for (const auto &item : selectedJob().items) {
        if (item.kind == PayItem::Kind::PreTaxIncomeOnly)
            names << item.name;
    }
    m_contribution->setValue(selectedJob().contributionPercent(pay()));
    m_shownContribution = m_contribution->value();
    m_contribution->setEnabled(names.size() <= 1);
    m_contributionNote->setText(
        names.isEmpty() ? tr("This adds a 401(k) deduction to the job on the Income page, which lowers its net income.")
        : names.size() == 1 ? tr("This is \"%1\" on the Income page. Changing it here changes it there, and net "
                                 "income with it.").arg(names.front())
                            : tr("This is the total of %1. Change them on the Income page.")
                                  .arg(names.join(tr(", "))));
}

QString RetirementDialog::problem() const
{
    if (plan().retirement() <= plan().balanceMonth)
        return tr("The retirement age has to be after the month of the balance. Check the birth month and age.");
    if (m_birth->monthValue() >= m_now)
        return tr("Enter the month you were born.");
    if (const auto changed = changedJob(); changed && changed->yearlyTaken(pay()) > pay())
        return tr("The contribution and the job's other deductions and taxes add up to more than its pay.");
    return {};
}

RetirementPlan RetirementDialog::plan() const
{
    RetirementPlan p = m_plan;
    p.sourceId = selectedJob().id;
    p.birth = m_birth->monthValue();
    p.retirementAge = m_age->value();
    p.balance = m_balance->cents();
    p.balanceMonth = m_balanceMonth->monthValue();
    p.match = m_hasMatch->isChecked() ? std::optional(EmployerMatch{m_matchRate->value(), m_matchLimit->value()})
                                      : std::nullopt;
    p.yearlyReturn = m_return->value();
    p.yearlyRaise = m_raise->value();
    return p;
}

std::optional<IncomeSource> RetirementDialog::changedJob() const
{
    // Left alone, a contribution entered in dollars stays in dollars.
    if (m_contribution->value() == m_shownContribution)
        return std::nullopt;
    IncomeSource job = selectedJob();
    const auto item = std::find_if(job.items.begin(), job.items.end(), [](const PayItem &i) {
        return i.kind == PayItem::Kind::PreTaxIncomeOnly;
    });
    const QString name = item == job.items.end() ? tr("401(k)") : item->name;
    const PayItem contribution{name, PayItem::Kind::PreTaxIncomeOnly, PayItem::Unit::PercentOfPay, 0,
                               m_contribution->value()};
    if (item == job.items.end())
        job.items.push_back(contribution);
    else
        *item = contribution;
    return job;
}

// ---- Taxes ----

TaxDialog::TaxDialog(int year, const TaxSettings &t, QWidget *parent)
    : FormDialog(tr("Tax settings for %1").arg(year), parent), m_status(new QComboBox), m_stateRate(new PercentEdit)
{
    m_status->addItems({tr("Single"), tr("Married filing jointly"), tr("Married filing separately"),
                        tr("Head of household")}); // FilingStatus order
    m_status->setCurrentIndex(int(t.status));
    m_stateRate->setValue(t.stateRate);
    m_form->addRow(tr("&Filing status"), m_status);
    m_form->addRow(tr("State income tax &rate"), m_stateRate);
    m_form->addRow(makeMuted(tr("These carry over to later years until you change them there.")));

    auto *box = new QGroupBox(tr("Use my own yearly figure"));
    auto *form = new QFormLayout(box);
    const auto overrideRow = [&](const QString &label, const std::optional<Cents> &value) {
        auto *edit = new QLineEdit(value ? formatMoney(*value) : QString());
        edit->setPlaceholderText(tr("Calculated"));
        edit->setAlignment(Qt::AlignRight);
        form->addRow(label, edit);
        return edit;
    };
    m_federal = overrideRow(tr("Federal taxes"), t.federalOverride);
    m_fica = overrideRow(tr("Social Security and Medicare"), t.ficaOverride);
    m_state = overrideRow(tr("State tax"), t.stateOverride);
    form->addRow(makeMuted(tr("For credits or itemizing. Applies to %1 only, and replaces the tax entered on "
                              "each income too. Leave blank to use the calculated and entered amounts.").arg(year)));
    m_body->addWidget(box);
}

QString TaxDialog::problem() const
{
    for (const auto *edit : {m_federal, m_fica, m_state}) {
        if (!edit->text().trimmed().isEmpty() && !parseMoney(edit->text()))
            return tr("\"%1\" isn't an amount. Enter one like 1,234.56, or leave it blank.").arg(edit->text());
    }
    return {};
}

TaxSettings TaxDialog::settings() const
{
    return {FilingStatus(m_status->currentIndex()), m_stateRate->value(), parseMoney(m_federal->text()),
            parseMoney(m_fica->text()), parseMoney(m_state->text())};
}
