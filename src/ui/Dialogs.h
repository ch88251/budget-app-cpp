#pragma once

#include "core/Store.h"
#include "ui/UiHelpers.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;
class TaxEdit;

// A dialog that stays open, showing why, while its input is invalid.
class FormDialog : public QDialog
{
    Q_OBJECT

public:
    void accept() override;

protected:
    FormDialog(const QString &title, QWidget *parent);
    virtual QString problem() const = 0; // empty when the input is fine

    QVBoxLayout *m_body;
    QFormLayout *m_form;

private:
    QLabel *m_error;
};

void fillCategories(QComboBox *combo, const std::vector<Category> &categories, Id selected = 0);

class CategoryDialog : public FormDialog
{
public:
    // For a new category. budgetNote says which months the budget applies to.
    CategoryDialog(const std::vector<Category> &categories, const QString &budgetNote, QWidget *parent);
    // For the budget in the given month, with a choice of how many months the change covers.
    CategoryDialog(const Category &category, const std::vector<Category> &categories,
                   const std::vector<BudgetChange> &changes, Month month, QWidget *parent);
    QString name() const { return m_name->text(); }
    Id parentId() const; // 0: not a subcategory
    Cents budget() const { return m_budget->cents(); }
    std::optional<Month> lastMonth() const; // none: every later month

private:
    CategoryDialog(const QString &title, const Category &category, const std::vector<Category> &categories,
                   Cents budget, QWidget *parent);
    QString problem() const override;
    QLineEdit *m_name;
    QComboBox *m_parent = nullptr; // left out when there's nothing to choose
    MoneyEdit *m_budget;
    QComboBox *m_months = nullptr; // data: the last month's key, or empty for every later month
};

// Asks for a new category and adds it. Returns its id, or 0 if cancelled.
Id addCategoryWithDialog(QWidget *parent, Store &store, Month monthOnScreen);

class ExpenseDialog : public FormDialog
{
public:
    ExpenseDialog(const Expense &expense, const std::vector<Category> &categories, QWidget *parent);
    Expense expense() const;

private:
    QString problem() const override;
    Expense m_expense;
    QComboBox *m_category;
    QLineEdit *m_description;
    MoneyEdit *m_amount;
    QDateEdit *m_date;
};

class RecurringDialog : public FormDialog
{
public:
    RecurringDialog(const RecurringExpense &recurring, const std::vector<Category> &categories,
                    const QString &note, QWidget *parent);
    RecurringExpense recurring() const;

private:
    QString problem() const override;
    RecurringExpense m_recurring;
    QComboBox *m_category;
    QLineEdit *m_description;
    MoneyEdit *m_amount;
    QSpinBox *m_day;
};

QStringList incomeKindNames(); // IncomeSource::Kind order

class IncomeDialog : public FormDialog
{
public:
    IncomeDialog(const IncomeSource &source, const QStringList &people, double defaultStateRate, Month month,
                 QWidget *parent);
    IncomeSource source() const;

private:
    QString problem() const override;
    IncomeSource::Kind kind() const;
    bool isSocialSecurity() const;
    int perYear() const;
    void showKind();
    void showChanges();
    QWidget *buildItems();
    void addItemRow(const PayItem &item);
    PayItem itemAt(int row) const;
    void showPaycheck();
    IncomeSource m_source;
    double m_defaultStateRate;
    QComboBox *m_kind;
    QLineEdit *m_name;
    QComboBox *m_person;
    QLabel *m_salaryLabel;
    MoneyEdit *m_salary;
    QComboBox *m_paychecks;
    QTableWidget *m_items;
    QLabel *m_paycheck;
    QLabel *m_itemsNote;
    QCheckBox *m_hasStart, *m_hasEnd;
    MonthEdit *m_start, *m_end;
    TaxEdit *m_federal, *m_state;
    QLabel *m_taxNote;
    QGroupBox *m_changesBox;
    QTableWidget *m_changes;
    MoneyEdit *m_newSalary;
};

// One job's 401(k): the plan, and the contribution, which belongs to the job.
class RetirementDialog : public FormDialog
{
public:
    // jobs has the ones to choose from; when editing, only the plan's own. It can't be empty.
    RetirementDialog(const std::vector<IncomeSource> &jobs, const RetirementPlan &plan, Month now, QWidget *parent);
    RetirementPlan plan() const;
    std::optional<IncomeSource> changedJob() const; // the job to save, if its contribution was changed

private:
    QString problem() const override;
    const IncomeSource &selectedJob() const;
    Cents pay() const;
    void showJob();
    std::vector<IncomeSource> m_jobs;
    RetirementPlan m_plan;
    Month m_now;
    double m_shownContribution = 0;
    QComboBox *m_job;
    PercentEdit *m_contribution;
    QLabel *m_contributionNote;
    QCheckBox *m_hasMatch;
    PercentEdit *m_matchRate, *m_matchLimit;
    MoneyEdit *m_balance;
    MonthEdit *m_balanceMonth, *m_birth;
    QSpinBox *m_age;
    PercentEdit *m_return, *m_raise;
};

class TaxDialog : public FormDialog
{
public:
    TaxDialog(int year, const TaxSettings &settings, QWidget *parent);
    TaxSettings settings() const;

private:
    QString problem() const override;
    QComboBox *m_status;
    PercentEdit *m_stateRate;
    QLineEdit *m_federal, *m_fica, *m_state;
};
