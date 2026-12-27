#include "core/Store.h"

#include <QFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace {

constexpr int kSchemaVersion = 5;

const char *const kVersion1[] = {
    R"(CREATE TABLE income_sources (
        id INTEGER PRIMARY KEY,
        name TEXT NOT NULL,
        person TEXT NOT NULL,
        salary INTEGER NOT NULL CHECK (salary >= 0),
        retirement INTEGER NOT NULL, hsa INTEGER NOT NULL, health INTEGER NOT NULL,
        fsa INTEGER NOT NULL, other INTEGER NOT NULL,
        start_month TEXT, end_month TEXT,
        state_rate REAL))",
    R"(CREATE TABLE salary_changes (
        source_id INTEGER NOT NULL REFERENCES income_sources(id) ON DELETE CASCADE,
        month TEXT NOT NULL,
        salary INTEGER NOT NULL CHECK (salary >= 0),
        PRIMARY KEY (source_id, month)))",
    R"(CREATE TABLE tax_settings (
        year INTEGER PRIMARY KEY,
        filing_status INTEGER NOT NULL,
        state_rate REAL NOT NULL,
        federal_override INTEGER, fica_override INTEGER, state_override INTEGER))",
    R"(CREATE TABLE categories (
        id INTEGER PRIMARY KEY,
        name TEXT NOT NULL COLLATE NOCASE UNIQUE))",
    // The budget from this month until the next row's month.
    R"(CREATE TABLE category_budgets (
        category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE,
        month TEXT NOT NULL,
        amount INTEGER NOT NULL CHECK (amount >= 0),
        PRIMARY KEY (category_id, month)))",
    "CREATE TABLE recurring (id INTEGER PRIMARY KEY)",
    // What a recurring expense is from this month until the next row's month.
    R"(CREATE TABLE recurring_versions (
        recurring_id INTEGER NOT NULL REFERENCES recurring(id) ON DELETE CASCADE,
        month TEXT NOT NULL,
        category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE,
        description TEXT NOT NULL,
        amount INTEGER NOT NULL CHECK (amount > 0),
        day INTEGER NOT NULL CHECK (day BETWEEN 1 AND 31),
        PRIMARY KEY (recurring_id, month)))",
    // Months already filled in, so an expense the user deletes stays deleted.
    R"(CREATE TABLE recurring_added (
        recurring_id INTEGER NOT NULL REFERENCES recurring(id) ON DELETE CASCADE,
        month TEXT NOT NULL,
        PRIMARY KEY (recurring_id, month)))",
    // recurring_month is the month the expense was added for, even if its date is edited.
    R"(CREATE TABLE expenses (
        id INTEGER PRIMARY KEY,
        category_id INTEGER NOT NULL REFERENCES categories(id) ON DELETE CASCADE,
        description TEXT NOT NULL,
        amount INTEGER NOT NULL CHECK (amount > 0),
        date TEXT NOT NULL,
        recurring_id INTEGER REFERENCES recurring(id) ON DELETE SET NULL,
        recurring_month TEXT,
        UNIQUE (recurring_id, recurring_month)))",
    "CREATE INDEX expenses_by_date ON expenses(date)",
    "CREATE INDEX expenses_by_category ON expenses(category_id)",
};

// Replaces the fixed yearly deductions with a list of items per income source.
// Numbers are PayItem::Kind and PayItem::Unit values.
const char *const kVersion2[] = {
    "ALTER TABLE income_sources ADD COLUMN paychecks INTEGER NOT NULL DEFAULT 26",
    R"(CREATE TABLE pay_items (
        source_id INTEGER NOT NULL REFERENCES income_sources(id) ON DELETE CASCADE,
        position INTEGER NOT NULL,
        name TEXT NOT NULL,
        kind INTEGER NOT NULL,
        unit INTEGER NOT NULL,
        amount INTEGER NOT NULL CHECK (amount >= 0),
        percent REAL NOT NULL CHECK (percent >= 0),
        PRIMARY KEY (source_id, position)))",
    R"(INSERT INTO pay_items
        SELECT id, 0, '401(k)/403(b)', 1, 1, retirement, 0 FROM income_sources WHERE retirement > 0
        UNION ALL SELECT id, 1, 'HSA', 0, 1, hsa, 0 FROM income_sources WHERE hsa > 0
        UNION ALL SELECT id, 2, 'Health insurance', 0, 1, health, 0 FROM income_sources WHERE health > 0
        UNION ALL SELECT id, 3, 'FSA', 0, 1, fsa, 0 FROM income_sources WHERE fsa > 0
        UNION ALL SELECT id, 4, 'Other pre-tax', 1, 1, other, 0 FROM income_sources WHERE other > 0)",
    "ALTER TABLE income_sources DROP COLUMN retirement",
    "ALTER TABLE income_sources DROP COLUMN hsa",
    "ALTER TABLE income_sources DROP COLUMN health",
    "ALTER TABLE income_sources DROP COLUMN fsa",
    "ALTER TABLE income_sources DROP COLUMN other",
};

// Adds Social Security income and federal and state taxes entered on an income. A unit of
// NULL means the tax is calculated; otherwise it is a PayItem::Unit value. A per-income state
// rate becomes a state tax entered as a percent.
const char *const kVersion3[] = {
    "ALTER TABLE income_sources ADD COLUMN kind INTEGER NOT NULL DEFAULT 0",
    "ALTER TABLE income_sources ADD COLUMN federal_unit INTEGER",
    "ALTER TABLE income_sources ADD COLUMN federal_amount INTEGER NOT NULL DEFAULT 0 CHECK (federal_amount >= 0)",
    "ALTER TABLE income_sources ADD COLUMN federal_percent REAL NOT NULL DEFAULT 0 CHECK (federal_percent >= 0)",
    "ALTER TABLE income_sources ADD COLUMN state_unit INTEGER",
    "ALTER TABLE income_sources ADD COLUMN state_amount INTEGER NOT NULL DEFAULT 0 CHECK (state_amount >= 0)",
    "ALTER TABLE income_sources ADD COLUMN state_percent REAL NOT NULL DEFAULT 0 CHECK (state_percent >= 0)",
    "UPDATE income_sources SET state_unit = 2, state_percent = state_rate WHERE state_rate IS NOT NULL",
    "ALTER TABLE income_sources DROP COLUMN state_rate",
};

// Adds subcategories.
const char *const kVersion4[] = {
    "ALTER TABLE categories ADD COLUMN parent_id INTEGER REFERENCES categories(id) ON DELETE SET NULL",
};

// Adds 401(k) plans. A match_rate of NULL means no company match.
const char *const kVersion5[] = {
    R"(CREATE TABLE retirement_plans (
        source_id INTEGER PRIMARY KEY REFERENCES income_sources(id) ON DELETE CASCADE,
        birth_month TEXT NOT NULL,
        retirement_age INTEGER NOT NULL,
        balance INTEGER NOT NULL CHECK (balance >= 0),
        balance_month TEXT NOT NULL,
        match_rate REAL CHECK (match_rate >= 0),
        match_limit REAL CHECK (match_limit >= 0),
        yearly_return REAL NOT NULL,
        yearly_raise REAL NOT NULL))",
};

// Category::fullName() for a category c joined to its parent p.
#define FULL_NAME "coalesce(p.name || ': ', '') || c.name"

QString iso(QDate date) { return date.toString(Qt::ISODate); }

QVariant nullableMonth(const std::optional<Month> &m) { return m ? QVariant(m->key()) : QVariant(); }
QVariant nullableCents(const std::optional<Cents> &c) { return c ? QVariant(qlonglong(*c)) : QVariant(); }

std::optional<Month> toMonth(const QVariant &v)
{
    return v.isNull() ? std::nullopt : std::optional(Month::parse(v.toString()));
}
std::optional<Cents> toCents(const QVariant &v)
{
    return v.isNull() ? std::nullopt : std::optional<Cents>(v.toLongLong());
}

std::optional<FixedTax> toTax(const QVariant &unit, const QVariant &amount, const QVariant &percent)
{
    if (unit.isNull())
        return std::nullopt;
    return FixedTax{PayItem::Unit(unit.toInt()), amount.toLongLong(), percent.toDouble()};
}

// Unit, amount and percent columns.
QVariantList taxValues(const std::optional<FixedTax> &tax)
{
    if (!tax)
        return {QVariant(), 0, 0.0};
    return {int(tax->unit), qlonglong(tax->amount), tax->percent};
}

QString requireText(const QString &text, const char *message)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        throw StoreError(QString::fromUtf8(message));
    return trimmed;
}

void requirePositive(Cents amount)
{
    if (amount <= 0)
        throw StoreError(QStringLiteral("Enter an amount greater than zero."));
}

} // namespace

struct Store::Version
{
    Month from;
    Id categoryId;
    QString description;
    Cents amount;
    int day;

    // The version in effect that month, or null before the first one.
    static const Version *at(const std::vector<Version> &versions, Month month)
    {
        const Version *found = nullptr;
        for (const auto &v : versions) {
            if (v.from <= month)
                found = &v;
        }
        return found;
    }
};

Store::Store(const QString &path, Clock today)
    : m_connection(QUuid::createUuid().toString()), m_today(std::move(today))
{
    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    m_db.setDatabaseName(path);
    try {
        if (!m_db.open())
            throw StoreError(QStringLiteral("Can't open %1: %2").arg(path, m_db.lastError().text()));
        run(QStringLiteral("PRAGMA foreign_keys = ON"));
        migrate();
    } catch (...) {
        m_db = {};
        QSqlDatabase::removeDatabase(m_connection);
        throw;
    }
}

Store::~Store()
{
    m_db.close();
    m_db = {};
    QSqlDatabase::removeDatabase(m_connection);
}

void Store::migrate()
{
    int version = 0;
    {
        auto q = run(QStringLiteral("PRAGMA user_version"));
        q.next();
        version = q.value(0).toInt();
    }
    if (version > kSchemaVersion)
        throw StoreError(QStringLiteral("This budget file was made by a newer version of the app."));
    if (version == kSchemaVersion)
        return;
    if (version > 0) { // keep the user's file as it was before upgrading it
        const QString path = m_db.databaseName();
        const QString backup = QStringLiteral("%1.v%2-backup").arg(path).arg(version);
        if (QFile::exists(path) && !QFile::exists(backup) && !QFile::copy(path, backup))
            throw StoreError(QStringLiteral("Can't back up the budget file to %1 before upgrading it.").arg(backup));
    }
    transaction([&] {
        if (version < 1) {
            for (const char *sql : kVersion1)
                run(QString::fromUtf8(sql));
        }
        if (version < 2) {
            for (const char *sql : kVersion2)
                run(QString::fromUtf8(sql));
        }
        if (version < 3) {
            for (const char *sql : kVersion3)
                run(QString::fromUtf8(sql));
        }
        if (version < 4) {
            for (const char *sql : kVersion4)
                run(QString::fromUtf8(sql));
        }
        for (const char *sql : kVersion5)
            run(QString::fromUtf8(sql));
        run(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion));
    });
}

QSqlQuery Store::run(const QString &sql, const QVariantList &values) const
{
    QSqlQuery q(m_db);
    q.setForwardOnly(true);
    bool ok = q.prepare(sql);
    if (ok) {
        for (const auto &v : values)
            q.addBindValue(v);
        ok = q.exec();
    }
    if (!ok)
        throw StoreError(QStringLiteral("Database error: %1").arg(q.lastError().text()));
    return q;
}

void Store::transaction(const std::function<void()> &work)
{
    run(QStringLiteral("BEGIN IMMEDIATE"));
    try {
        work();
        run(QStringLiteral("COMMIT"));
    } catch (...) {
        QSqlQuery(m_db).exec(QStringLiteral("ROLLBACK"));
        throw;
    }
}

// ---- Income ----

std::vector<IncomeSource> Store::incomeSources() const
{
    std::vector<IncomeSource> sources;
    auto q = run(QStringLiteral(
        "SELECT id, name, person, salary, paychecks, start_month, end_month, kind, federal_unit, federal_amount, "
        "federal_percent, state_unit, state_amount, state_percent FROM income_sources ORDER BY id"));
    while (q.next()) {
        IncomeSource s;
        s.id = q.value(0).toLongLong();
        s.name = q.value(1).toString();
        s.person = q.value(2).toString();
        s.salary = q.value(3).toLongLong();
        s.paychecks = q.value(4).toInt();
        s.start = toMonth(q.value(5));
        s.end = toMonth(q.value(6));
        s.kind = IncomeSource::Kind(q.value(7).toInt());
        s.federalTax = toTax(q.value(8), q.value(9), q.value(10));
        s.stateTax = toTax(q.value(11), q.value(12), q.value(13));
        auto i = run(QStringLiteral("SELECT name, kind, unit, amount, percent FROM pay_items "
                                    "WHERE source_id = ? ORDER BY position"), {s.id});
        while (i.next()) {
            s.items.push_back({i.value(0).toString(), PayItem::Kind(i.value(1).toInt()),
                               PayItem::Unit(i.value(2).toInt()), i.value(3).toLongLong(), i.value(4).toDouble()});
        }
        auto c = run(QStringLiteral("SELECT month, salary FROM salary_changes WHERE source_id = ? ORDER BY month"),
                     {s.id});
        while (c.next())
            s.changes.push_back({Month::parse(c.value(0).toString()), c.value(1).toLongLong()});
        sources.push_back(std::move(s));
    }
    return sources;
}

Id Store::saveIncomeSource(const IncomeSource &s)
{
    const QString name = requireText(s.name, "Enter a name for this income.");
    if (s.start && s.end && *s.end < *s.start)
        throw StoreError(QStringLiteral("The end month is before the start month."));

    Id id = s.id;
    transaction([&] {
        QVariantList values{name, s.person.trimmed().isNull() ? QStringLiteral("") : s.person.trimmed(),
                            qlonglong(s.salary), s.isSocialSecurity() ? 12 : s.paychecks, nullableMonth(s.start),
                            nullableMonth(s.end), int(s.kind)};
        values << taxValues(s.federalTax) << taxValues(s.stateTax);
        if (id == 0) {
            id = run(QStringLiteral("INSERT INTO income_sources (name, person, salary, paychecks, start_month, "
                                    "end_month, kind, federal_unit, federal_amount, federal_percent, state_unit, "
                                    "state_amount, state_percent) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"),
                     values).lastInsertId().toLongLong();
        } else {
            values << id;
            run(QStringLiteral("UPDATE income_sources SET name=?, person=?, salary=?, paychecks=?, start_month=?, "
                               "end_month=?, kind=?, federal_unit=?, federal_amount=?, federal_percent=?, "
                               "state_unit=?, state_amount=?, state_percent=? WHERE id=?"),
                values);
            run(QStringLiteral("DELETE FROM salary_changes WHERE source_id = ?"), {id});
            run(QStringLiteral("DELETE FROM pay_items WHERE source_id = ?"), {id});
        }
        int position = 0;
        for (const auto &item : s.items) {
            run(QStringLiteral("INSERT INTO pay_items VALUES (?,?,?,?,?,?,?)"),
                {id, position++, requireText(item.name, "Enter a name for each deduction."), int(item.kind),
                 int(item.unit), qlonglong(item.amount), item.percent});
        }
        for (const auto &change : s.changes) {
            run(QStringLiteral("INSERT OR REPLACE INTO salary_changes VALUES (?,?,?)"),
                {id, change.from.key(), qlonglong(change.salary)});
        }
    });
    return id;
}

void Store::deleteIncomeSource(Id id)
{
    run(QStringLiteral("DELETE FROM income_sources WHERE id = ?"), {id});
}

std::vector<RetirementPlan> Store::retirementPlans() const
{
    std::vector<RetirementPlan> plans;
    auto q = run(QStringLiteral(
        "SELECT source_id, birth_month, retirement_age, balance, balance_month, match_rate, match_limit, "
        "yearly_return, yearly_raise FROM retirement_plans ORDER BY source_id"));
    while (q.next()) {
        RetirementPlan p;
        p.sourceId = q.value(0).toLongLong();
        p.birth = Month::parse(q.value(1).toString());
        p.retirementAge = q.value(2).toInt();
        p.balance = q.value(3).toLongLong();
        p.balanceMonth = Month::parse(q.value(4).toString());
        if (!q.value(5).isNull())
            p.match = EmployerMatch{q.value(5).toDouble(), q.value(6).toDouble()};
        p.yearlyReturn = q.value(7).toDouble();
        p.yearlyRaise = q.value(8).toDouble();
        plans.push_back(p);
    }
    return plans;
}

void Store::saveRetirementPlan(const RetirementPlan &p)
{
    if (p.retirement() <= p.balanceMonth)
        throw StoreError(QStringLiteral("The retirement age has to be after the month of the balance."));
    run(QStringLiteral("INSERT OR REPLACE INTO retirement_plans VALUES (?,?,?,?,?,?,?,?,?)"),
        {p.sourceId, p.birth.key(), p.retirementAge, qlonglong(p.balance), p.balanceMonth.key(),
         p.match ? QVariant(p.match->rate) : QVariant(), p.match ? QVariant(p.match->limit) : QVariant(),
         p.yearlyReturn, p.yearlyRaise});
}

void Store::deleteRetirementPlan(Id sourceId)
{
    run(QStringLiteral("DELETE FROM retirement_plans WHERE source_id = ?"), {sourceId});
}

TaxSettings Store::taxSettings(int year) const
{
    // This year's own row, else the latest earlier year, else the earliest later one.
    auto q = run(QStringLiteral(
        "SELECT year, filing_status, state_rate, federal_override, fica_override, state_override "
        "FROM tax_settings ORDER BY year > ?, abs(year - ?) LIMIT 1"), {year, year});
    TaxSettings t;
    if (!q.next())
        return t;
    t.status = FilingStatus(q.value(1).toInt());
    t.stateRate = q.value(2).toDouble();
    if (q.value(0).toInt() == year) {
        t.federalOverride = toCents(q.value(3));
        t.ficaOverride = toCents(q.value(4));
        t.stateOverride = toCents(q.value(5));
    }
    return t;
}

bool Store::hasTaxSettings() const
{
    return run(QStringLiteral("SELECT 1 FROM tax_settings LIMIT 1")).next();
}

void Store::saveTaxSettings(int year, const TaxSettings &t)
{
    run(QStringLiteral("INSERT OR REPLACE INTO tax_settings VALUES (?,?,?,?,?,?)"),
        {year, int(t.status), t.stateRate, nullableCents(t.federalOverride), nullableCents(t.ficaOverride),
         nullableCents(t.stateOverride)});
}

// ---- Categories ----

std::vector<Category> Store::categories() const
{
    std::vector<Category> result;
    auto q = run(QStringLiteral(
        "SELECT c.id, c.name, p.id, p.name FROM categories c LEFT JOIN categories p ON p.id = c.parent_id "
        "ORDER BY coalesce(p.name, c.name) COLLATE NOCASE, p.id IS NOT NULL, c.name"));
    while (q.next())
        result.push_back({q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toLongLong(),
                          q.value(3).toString()});
    return result;
}

void Store::requireParent(Id parentId) const
{
    if (!run(QStringLiteral("SELECT 1 FROM categories WHERE id = ? AND parent_id IS NULL"), {parentId}).next())
        throw StoreError(QStringLiteral("A subcategory can't have subcategories of its own."));
}

Id Store::addCategory(const QString &name, Cents budget, Month from, Id parentId)
{
    const QString text = requireText(name, "Enter a category name.");
    Id id = 0;
    transaction([&] {
        if (run(QStringLiteral("SELECT 1 FROM categories WHERE name = ?"), {text}).next())
            throw StoreError(QStringLiteral("There's already a category named \"%1\".").arg(text));
        if (parentId)
            requireParent(parentId);
        id = run(QStringLiteral("INSERT INTO categories (name, parent_id) VALUES (?,?)"),
                 {text, parentId ? QVariant(parentId) : QVariant()}).lastInsertId().toLongLong();
        run(QStringLiteral("INSERT INTO category_budgets VALUES (?,?,?)"),
            {id, std::min(from, currentMonth()).key(), qlonglong(budget)});
    });
    return id;
}

void Store::renameCategory(Id id, const QString &name)
{
    const QString text = requireText(name, "Enter a category name.");
    if (run(QStringLiteral("SELECT 1 FROM categories WHERE name = ? AND id <> ?"), {text, id}).next())
        throw StoreError(QStringLiteral("There's already a category named \"%1\".").arg(text));
    run(QStringLiteral("UPDATE categories SET name = ? WHERE id = ?"), {text, id});
}

void Store::moveCategory(Id id, Id parentId)
{
    transaction([&] {
        if (parentId) {
            requireParent(parentId);
            if (id == parentId || run(QStringLiteral("SELECT 1 FROM categories WHERE parent_id = ?"), {id}).next())
                throw StoreError(QStringLiteral("A category with subcategories can't be a subcategory itself."));
        }
        run(QStringLiteral("UPDATE categories SET parent_id = ? WHERE id = ?"),
            {parentId ? QVariant(parentId) : QVariant(), id});
    });
}

void Store::deleteCategory(Id id)
{
    transaction([&] {
        // A recurring expense goes if it's in this category now; one that has since moved
        // to another category only loses its old versions, by cascade.
        run(QStringLiteral("DELETE FROM recurring WHERE id IN (SELECT recurring_id FROM recurring_versions v "
                           "WHERE category_id = ? AND month = (SELECT max(month) FROM recurring_versions "
                           "WHERE recurring_id = v.recurring_id))"), {id});
        run(QStringLiteral("DELETE FROM categories WHERE id = ?"), {id});
    });
}

int Store::expenseCount(Id categoryId) const
{
    auto q = run(QStringLiteral("SELECT count(*) FROM expenses WHERE category_id = ?"), {categoryId});
    q.next();
    return q.value(0).toInt();
}

QHash<Id, Cents> Store::budgets(Month month) const
{
    QHash<Id, Cents> result;
    auto q = run(QStringLiteral("SELECT category_id, amount FROM category_budgets b WHERE month = "
                                "(SELECT max(month) FROM category_budgets "
                                "WHERE category_id = b.category_id AND month <= ?)"), {month.key()});
    while (q.next())
        result.insert(q.value(0).toLongLong(), q.value(1).toLongLong());
    return result;
}

std::vector<BudgetChange> Store::budgetChanges(Id categoryId) const
{
    std::vector<BudgetChange> result;
    auto q = run(QStringLiteral("SELECT month, amount FROM category_budgets WHERE category_id = ? ORDER BY month"),
                 {categoryId});
    while (q.next())
        result.push_back({Month::parse(q.value(0).toString()), q.value(1).toLongLong()});
    return result;
}

void Store::setBudget(Id categoryId, Cents amount, Month from, std::optional<Month> last)
{
    if (last && *last < from)
        throw StoreError(QStringLiteral("The last month can't be before the first."));
    transaction([&] {
        // Only real changes are stored: a month with the same budget as the one before has no row.
        const auto setFrom = [&](Month month, Cents value) {
            run(QStringLiteral("DELETE FROM category_budgets WHERE category_id = ? AND month = ?"),
                {categoryId, month.key()});
            const auto before = budgets(month + -1);
            if (!before.contains(categoryId) || before.value(categoryId) != value)
                run(QStringLiteral("INSERT INTO category_budgets VALUES (?,?,?)"),
                    {categoryId, month.key(), qlonglong(value)});
        };
        const Cents after = last ? budgets(*last + 1).value(categoryId) : 0;
        run(QStringLiteral("DELETE FROM category_budgets WHERE category_id = ? AND month >= ? AND (? = 0 OR month <= ?)"),
            {categoryId, from.key(), last ? 1 : 0, last.value_or(from).key()});
        setFrom(from, amount);
        if (last)
            setFrom(*last + 1, after);
    });
}

// ---- Expenses ----

std::vector<Expense> Store::expenses(Month month, Id categoryId) const
{
    std::vector<Expense> result;
    auto q = run(QStringLiteral(
        "SELECT e.id, e.category_id, " FULL_NAME ", e.description, e.amount, e.date, e.recurring_id IS NOT NULL "
        "FROM expenses e JOIN categories c ON c.id = e.category_id LEFT JOIN categories p ON p.id = c.parent_id "
        "WHERE e.date BETWEEN ? AND ? AND (? = 0 OR c.id = ? OR c.parent_id = ?) ORDER BY e.date DESC, e.id DESC"),
        {iso(month.firstDay()), iso(month.lastDay()), categoryId, categoryId, categoryId});
    while (q.next()) {
        result.push_back({q.value(0).toLongLong(), q.value(1).toLongLong(), q.value(2).toString(),
                          q.value(3).toString(), q.value(4).toLongLong(),
                          QDate::fromString(q.value(5).toString(), Qt::ISODate), q.value(6).toBool()});
    }
    return result;
}

QHash<Id, Cents> Store::spentByCategory(Month month) const
{
    QHash<Id, Cents> result;
    auto q = run(QStringLiteral("SELECT category_id, sum(amount) FROM expenses WHERE date BETWEEN ? AND ? "
                                "GROUP BY category_id"), {iso(month.firstDay()), iso(month.lastDay())});
    while (q.next())
        result.insert(q.value(0).toLongLong(), q.value(1).toLongLong());
    return result;
}

Id Store::addExpense(const Expense &e)
{
    const QString description = requireText(e.description, "Enter a description.");
    requirePositive(e.amount);
    Id id = 0;
    transaction([&] {
        QVariant recurringId, recurringMonth;
        if (e.recurring) {
            const Month month = Month::of(e.date);
            const Id rid = insertRecurring({0, e.categoryId, {}, description, e.amount, e.date.day(), month});
            run(QStringLiteral("INSERT INTO recurring_added VALUES (?,?)"), {rid, month.key()});
            recurringId = rid;
            recurringMonth = month.key();
        }
        id = run(QStringLiteral("INSERT INTO expenses (category_id, description, amount, date, recurring_id, "
                                "recurring_month) VALUES (?,?,?,?,?,?)"),
                 {e.categoryId, description, qlonglong(e.amount), iso(e.date), recurringId, recurringMonth})
                 .lastInsertId().toLongLong();
    });
    return id;
}

void Store::updateExpense(const Expense &e)
{
    const QString description = requireText(e.description, "Enter a description.");
    requirePositive(e.amount);
    run(QStringLiteral("UPDATE expenses SET category_id = ?, description = ?, amount = ?, date = ? WHERE id = ?"),
        {e.categoryId, description, qlonglong(e.amount), iso(e.date), e.id});
}

void Store::deleteExpense(Id id)
{
    run(QStringLiteral("DELETE FROM expenses WHERE id = ?"), {id});
}

// ---- Recurring expenses ----

QHash<Id, std::vector<Store::Version>> Store::recurringVersions() const
{
    QHash<Id, std::vector<Version>> result;
    auto q = run(QStringLiteral("SELECT recurring_id, month, category_id, description, amount, day "
                                "FROM recurring_versions ORDER BY recurring_id, month"));
    while (q.next()) {
        result[q.value(0).toLongLong()].push_back({Month::parse(q.value(1).toString()), q.value(2).toLongLong(),
                                                   q.value(3).toString(), q.value(4).toLongLong(),
                                                   q.value(5).toInt()});
    }
    return result;
}

std::vector<RecurringExpense> Store::recurringExpenses() const
{
    std::vector<RecurringExpense> result;
    auto q = run(QStringLiteral(
        "SELECT v.recurring_id, v.category_id, " FULL_NAME ", v.description, v.amount, v.day, "
        "(SELECT min(month) FROM recurring_versions WHERE recurring_id = v.recurring_id) "
        "FROM recurring_versions v JOIN categories c ON c.id = v.category_id "
        "LEFT JOIN categories p ON p.id = c.parent_id "
        "WHERE v.month = (SELECT max(month) FROM recurring_versions WHERE recurring_id = v.recurring_id) "
        "ORDER BY v.day, v.description COLLATE NOCASE"));
    while (q.next()) {
        result.push_back({q.value(0).toLongLong(), q.value(1).toLongLong(), q.value(2).toString(),
                          q.value(3).toString(), q.value(4).toLongLong(), q.value(5).toInt(),
                          Month::parse(q.value(6).toString())});
    }
    return result;
}

void Store::insertVersion(Id id, Month from, const RecurringExpense &r)
{
    const QString description = requireText(r.description, "Enter a description.");
    requirePositive(r.amount);
    run(QStringLiteral("INSERT INTO recurring_versions VALUES (?,?,?,?,?,?)"),
        {id, from.key(), r.categoryId, description, qlonglong(r.amount), r.day});
}

Id Store::insertRecurring(const RecurringExpense &r)
{
    const Id id = run(QStringLiteral("INSERT INTO recurring DEFAULT VALUES")).lastInsertId().toLongLong();
    insertVersion(id, r.start, r);
    return id;
}

Id Store::addRecurring(const RecurringExpense &r)
{
    Id id = 0;
    transaction([&] { id = insertRecurring(r); });
    return id;
}

void Store::updateRecurring(const RecurringExpense &r)
{
    transaction([&] {
        addDue(currentMonth()); // settle this month and earlier before changing anything
        const auto versions = recurringVersions().value(r.id);
        if (versions.empty())
            throw StoreError(QStringLiteral("That recurring expense no longer exists."));
        const Month from = std::max(currentMonth() + 1, versions.front().from);
        run(QStringLiteral("DELETE FROM recurring_versions WHERE recurring_id = ? AND month >= ?"),
            {r.id, from.key()});
        insertVersion(r.id, from, r);

        // Later months already added when the user looked ahead.
        QList<std::pair<Id, Month>> added;
        auto q = run(QStringLiteral("SELECT id, recurring_month FROM expenses "
                                    "WHERE recurring_id = ? AND recurring_month >= ? AND date >= ?"),
                     {r.id, from.key(), iso(from.firstDay())});
        while (q.next())
            added.append({q.value(0).toLongLong(), Month::parse(q.value(1).toString())});
        for (const auto &[expenseId, month] : added) {
            run(QStringLiteral("UPDATE expenses SET category_id = ?, description = ?, amount = ?, date = ? "
                               "WHERE id = ?"),
                {r.categoryId, r.description.trimmed(), qlonglong(r.amount), iso(month.day(r.day)), expenseId});
        }
    });
}

void Store::deleteRecurring(Id id)
{
    transaction([&] {
        addDue(currentMonth());
        const Month next = currentMonth() + 1;
        run(QStringLiteral("DELETE FROM expenses WHERE recurring_id = ? AND recurring_month >= ? AND date >= ?"),
            {id, next.key(), iso(next.firstDay())});
        run(QStringLiteral("DELETE FROM recurring WHERE id = ?"), {id});
    });
}

void Store::insertOccurrence(Id id, const Version &v, Month month)
{
    run(QStringLiteral("INSERT INTO expenses (category_id, description, amount, date, recurring_id, recurring_month) "
                       "VALUES (?,?,?,?,?,?)"),
        {v.categoryId, v.description, qlonglong(v.amount), iso(month.day(v.day)), id, month.key()});
    run(QStringLiteral("INSERT OR IGNORE INTO recurring_added VALUES (?,?)"), {id, month.key()});
}

void Store::addDue(Month month)
{
    QSet<std::pair<Id, QString>> added;
    auto q = run(QStringLiteral("SELECT recurring_id, month FROM recurring_added"));
    while (q.next())
        added.insert({q.value(0).toLongLong(), q.value(1).toString()});

    const auto all = recurringVersions();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const auto add = [&](Month m) {
            const Version *version = Version::at(it.value(), m);
            if (version && !added.contains({it.key(), m.key()}))
                insertOccurrence(it.key(), *version, m);
        };
        for (Month m = it.value().front().from; m <= currentMonth(); m = m + 1)
            add(m);
        if (month > currentMonth())
            add(month);
    }
}

void Store::addDueRecurring(Month month)
{
    transaction([&] { addDue(month); });
}

int Store::restoreRecurring(Month month)
{
    int count = 0;
    transaction([&] {
        QSet<Id> present;
        auto q = run(QStringLiteral("SELECT recurring_id FROM expenses WHERE recurring_id IS NOT NULL "
                                    "AND recurring_month = ?"), {month.key()});
        while (q.next())
            present.insert(q.value(0).toLongLong());
        const auto all = recurringVersions();
        for (auto it = all.begin(); it != all.end(); ++it) {
            const Version *version = Version::at(it.value(), month);
            if (version && !present.contains(it.key())) {
                insertOccurrence(it.key(), *version, month);
                ++count;
            }
        }
    });
    return count;
}

std::optional<Month> Store::firstTrackedMonth() const
{
    auto q = run(QStringLiteral("SELECT min(m) FROM (SELECT min(month) AS m FROM category_budgets "
                                "UNION ALL SELECT substr(min(date), 1, 7) FROM expenses)"));
    return q.next() ? toMonth(q.value(0)) : std::nullopt;
}
