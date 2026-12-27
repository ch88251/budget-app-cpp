#pragma once

#include "core/Models.h"

#include <QHash>
#include <QSqlDatabase>
#include <functional>
#include <stdexcept>

// A database failure, or input the database can't accept. what() is fit to show the user.
class StoreError : public std::runtime_error
{
public:
    explicit StoreError(const QString &message) : std::runtime_error(message.toStdString()) {}
};

// The SQLite file and the rules about what a change affects.
class Store
{
public:
    using Clock = std::function<QDate()>;

    explicit Store(const QString &path, Clock today = [] { return QDate::currentDate(); });
    ~Store();
    Store(const Store &) = delete;
    Store &operator=(const Store &) = delete;

    QDate today() const { return m_today(); }
    Month currentMonth() const { return Month::of(m_today()); }

    // Income
    std::vector<IncomeSource> incomeSources() const;
    Id saveIncomeSource(const IncomeSource &source); // adds when id is 0
    void deleteIncomeSource(Id id);

    // At most one per income source, and deleted with it.
    std::vector<RetirementPlan> retirementPlans() const; // in incomeSources() order
    void saveRetirementPlan(const RetirementPlan &plan); // adds or replaces
    void deleteRetirementPlan(Id sourceId);

    // Filing status and state rate carry over to years without their own settings;
    // overrides belong to one year.
    TaxSettings taxSettings(int year) const;
    bool hasTaxSettings() const; // false until saved for any year
    void saveTaxSettings(int year, const TaxSettings &settings);

    // Categories
    std::vector<Category> categories() const; // by name, each followed by its subcategories
    Id addCategory(const QString &name, Cents budget, Month from, Id parentId = 0);
    void renameCategory(Id id, const QString &name);
    void moveCategory(Id id, Id parentId); // 0 = no longer a subcategory
    // With its expenses and recurring expenses. Its subcategories stay, as categories of their own.
    void deleteCategory(Id id);
    // Counts, budgets and spending are each category's own, without its subcategories'.
    int expenseCount(Id categoryId) const;
    QHash<Id, Cents> budgets(Month month) const;
    std::vector<BudgetChange> budgetChanges(Id categoryId) const; // oldest first
    // Sets the budget for the months from through last, or for every later month without a last.
    // Months outside that range keep theirs.
    void setBudget(Id categoryId, Cents amount, Month from, std::optional<Month> last = {});

    // Expenses
    // Newest first. A category includes its subcategories; 0 = all.
    std::vector<Expense> expenses(Month month, Id categoryId = 0) const;
    QHash<Id, Cents> spentByCategory(Month month) const;
    Id addExpense(const Expense &expense); // expense.recurring also starts a recurring expense
    void updateExpense(const Expense &expense);
    void deleteExpense(Id id);

    // Recurring expenses. Edits and deletes take effect next month.
    std::vector<RecurringExpense> recurringExpenses() const;
    Id addRecurring(const RecurringExpense &recurring);
    void updateRecurring(const RecurringExpense &recurring);
    void deleteRecurring(Id id);
    // Adds recurring expenses not yet added to any month up to now, or to `month` if it's later.
    void addDueRecurring(Month month);
    // Puts back the ones `month` doesn't have. Returns how many were added.
    int restoreRecurring(Month month);

    std::optional<Month> firstTrackedMonth() const;

private:
    struct Version;
    void migrate();
    QSqlQuery run(const QString &sql, const QVariantList &values = {}) const;
    void transaction(const std::function<void()> &work);
    void requireParent(Id parentId) const;
    QHash<Id, std::vector<Version>> recurringVersions() const;
    Id insertRecurring(const RecurringExpense &recurring);
    void insertVersion(Id id, Month from, const RecurringExpense &recurring);
    void insertOccurrence(Id id, const Version &version, Month month);
    void addDue(Month month);

    QString m_connection;
    QSqlDatabase m_db;
    Clock m_today;
};
