#pragma once

#include "ui/Page.h"

class MoneyEdit;
class QCheckBox;
class QComboBox;
class QDateEdit;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class ExpensesPage : public Page
{
    Q_OBJECT

public:
    explicit ExpensesPage(Store &store, QWidget *parent = nullptr);
    void refresh() override;

private:
    QWidget *buildAddBox();
    QWidget *buildList();
    QWidget *buildRecurring();
    void addCategory();
    void addExpense();
    void editExpense();
    void deleteExpense();
    void addRecurring();
    void editRecurring();
    void deleteRecurring();
    void restoreRecurring();
    void updateButtons();

    std::vector<Category> m_categories;
    std::vector<Expense> m_expenses;
    std::vector<RecurringExpense> m_recurring;

    QGroupBox *m_addBox;
    QGroupBox *m_needCategory; // shown in place of m_addBox until there is a category
    QComboBox *m_category;
    QLineEdit *m_description;
    MoneyEdit *m_amount;
    QDateEdit *m_date;
    QCheckBox *m_makeRecurring;

    QComboBox *m_filter;
    QTableWidget *m_table;
    QPushButton *m_edit, *m_delete;
    QLabel *m_totalLabel, *m_total;

    QTableWidget *m_recurringTable;
    QPushButton *m_addRecurring, *m_editRecurring, *m_deleteRecurring, *m_restore;
    QLabel *m_restored;
};
