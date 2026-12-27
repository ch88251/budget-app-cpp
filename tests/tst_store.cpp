#include "core/Income.h"
#include "core/Report.h"
#include "core/Store.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

class TestStore : public QObject
{
    Q_OBJECT

    QDate m_now;
    std::unique_ptr<Store> m_store;

    Store::Clock clock()
    {
        return [this] { return m_now; };
    }
    std::vector<Expense> list(int year, int month) const { return m_store->expenses(Month(year, month)); }

private slots:
    void init()
    {
        m_now = QDate(2026, 5, 15);
        m_store = std::make_unique<Store>(":memory:", clock());
    }

    void incomeRoundTripAndReopen()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("b.db");
        IncomeSource s;
        s.name = "Job";
        s.salary = 5000000;
        s.paychecks = 24;
        s.items = {{"LTD", PayItem::Kind::AfterTax, PayItem::Unit::PerPaycheck, 1619, 0},
                   {"LTD", PayItem::Kind::Tax, PayItem::Unit::PercentOfPay, 0, 0.44}};
        s.start = Month(2025, 3);
        s.end = Month(2027, 12);
        s.federalTax = FixedTax{PayItem::Unit::PerPaycheck, 12345, 0};
        s.stateTax = FixedTax{PayItem::Unit::PercentOfPay, 0, 0};
        s.changes = {{Month(2026, 7), 6000000}, {Month(2026, 1), 5500000}};
        {
            Store a(path, clock());
            s.id = a.saveIncomeSource(s);
        }
        Store b(path, clock());
        const auto r = b.incomeSources().at(0);
        QCOMPARE(r.name, "Job");
        QCOMPARE(r.paychecks, 24);
        QCOMPARE(r.items.size(), 2);
        QCOMPARE(r.items[0].name, "LTD");
        QCOMPARE(r.items[0].amount, 1619);
        QCOMPARE(r.items[1].kind, PayItem::Kind::Tax);
        QCOMPARE(r.items[1].unit, PayItem::Unit::PercentOfPay);
        QCOMPARE(r.items[1].percent, 0.44);
        QVERIFY(r.start == s.start && r.end == s.end);
        QCOMPARE(r.kind, IncomeSource::Kind::Job);
        QVERIFY(r.federalTax == s.federalTax);
        QVERIFY(r.stateTax == s.stateTax);
        QCOMPARE(r.changes.size(), 2);
        QCOMPARE(r.salaryIn(Month(2026, 2)), 5500000);
        s.changes.clear();
        s.items.pop_back();
        s.federalTax.reset();
        s.stateTax = FixedTax{PayItem::Unit::PerYear, 99, 0};
        s.kind = IncomeSource::Kind::SocialSecurity;
        b.saveIncomeSource(s);
        QCOMPARE(b.incomeSources().size(), 1);
        const auto e = b.incomeSources()[0];
        QCOMPARE(e.items.size(), 1);
        QVERIFY(e.changes.empty() && !e.federalTax);
        QVERIFY(e.stateTax == s.stateTax);
        QCOMPARE(e.kind, IncomeSource::Kind::SocialSecurity);
        QCOMPARE(e.paychecks, 12); // Social Security is paid monthly
        for (const auto kind : {IncomeSource::Kind::Ira, IncomeSource::Kind::Other, IncomeSource::Kind::Retirement401k}) {
            s.kind = kind;
            b.saveIncomeSource(s);
            QCOMPARE(b.incomeSources()[0].kind, kind);
            QCOMPARE(b.incomeSources()[0].paychecks, 24);
        }
        s.end = Month(2024, 1);
        QVERIFY_THROWS_EXCEPTION(StoreError, b.saveIncomeSource(s));
        b.deleteIncomeSource(s.id);
        QVERIFY(b.incomeSources().empty());
    }

    void upgradesVersion1Files()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("old.db");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "old");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            for (const char *sql : {
                     "CREATE TABLE income_sources (id INTEGER PRIMARY KEY, name TEXT NOT NULL, person TEXT NOT NULL, "
                     "salary INTEGER NOT NULL CHECK (salary >= 0), retirement INTEGER NOT NULL, hsa INTEGER NOT NULL, "
                     "health INTEGER NOT NULL, fsa INTEGER NOT NULL, other INTEGER NOT NULL, start_month TEXT, "
                     "end_month TEXT, state_rate REAL)",
                     "CREATE TABLE salary_changes (source_id INTEGER NOT NULL REFERENCES income_sources(id) "
                     "ON DELETE CASCADE, month TEXT NOT NULL, salary INTEGER NOT NULL, PRIMARY KEY (source_id, month))",
                     "INSERT INTO income_sources VALUES (7,'Job','Alex',9000000,500,0,300,20,1,'2026-03',NULL,4.0)",
                     "INSERT INTO salary_changes VALUES (7,'2026-09',9500000)",
                     "CREATE TABLE categories (id INTEGER PRIMARY KEY, name TEXT NOT NULL COLLATE NOCASE UNIQUE)",
                     "INSERT INTO categories VALUES (3,'Food')",
                     "PRAGMA user_version = 1"})
                QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
        }
        QSqlDatabase::removeDatabase("old");
        for (int pass = 0; pass < 2; ++pass) { // and it opens again once upgraded
            Store store(path, clock());
            const auto s = store.incomeSources().at(0);
            QCOMPARE(s.name, "Job");
            QCOMPARE(s.salary, 9000000);
            QCOMPARE(s.changes.size(), 1);
            QVERIFY(s.start == std::optional(Month(2026, 3)) && !s.end);
            QVERIFY((s.stateTax == FixedTax{PayItem::Unit::PercentOfPay, 0, 4.0})); // its own rate is kept
            QVERIFY(!s.federalTax);
            QCOMPARE(s.kind, IncomeSource::Kind::Job);
            QCOMPARE(s.items.size(), 4); // zero amounts are dropped
            QCOMPARE(s.yearlyPreTax(s.salary), 821);
            QCOMPARE(s.yearly(PayItem::Kind::PreTax, s.salary), 320);
        }
        QVERIFY(QFile::exists(path + ".v1-backup"));
    }

    void upgradesVersion2Files()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("v2.db");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "v2");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            for (const char *sql : {
                     "CREATE TABLE income_sources (id INTEGER PRIMARY KEY, name TEXT NOT NULL, person TEXT NOT NULL, "
                     "salary INTEGER NOT NULL, start_month TEXT, end_month TEXT, state_rate REAL, "
                     "paychecks INTEGER NOT NULL DEFAULT 26)",
                     "CREATE TABLE salary_changes (source_id INTEGER, month TEXT, salary INTEGER)",
                     "CREATE TABLE pay_items (source_id INTEGER, position INTEGER, name TEXT, kind INTEGER, "
                     "unit INTEGER, amount INTEGER, percent REAL)",
                     "INSERT INTO income_sources VALUES (1,'A','',100,NULL,NULL,NULL,24)",
                     "INSERT INTO income_sources VALUES (2,'B','',200,NULL,NULL,2.5,26)",
                     "CREATE TABLE categories (id INTEGER PRIMARY KEY, name TEXT NOT NULL COLLATE NOCASE UNIQUE)",
                     "INSERT INTO categories VALUES (3,'Food')",
                     "PRAGMA user_version = 2"})
                QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
        }
        QSqlDatabase::removeDatabase("v2");
        Store store(path, clock());
        const auto s = store.incomeSources();
        QCOMPARE(s.size(), 2);
        QCOMPARE(s[0].paychecks, 24);
        QVERIFY(!s[0].stateTax && !s[0].federalTax);
        QVERIFY((s[1].stateTax == FixedTax{PayItem::Unit::PercentOfPay, 0, 2.5}));
        QVERIFY(QFile::exists(path + ".v2-backup"));
        QCOMPARE(store.categories().at(0).name, "Food");
        QCOMPARE(store.categories().at(0).parentId, 0);
    }

    void upgradesVersion3Files()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("v3.db");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "v3");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            for (const char *sql : {
                     "CREATE TABLE categories (id INTEGER PRIMARY KEY, name TEXT NOT NULL COLLATE NOCASE UNIQUE)",
                     "CREATE TABLE category_budgets (category_id INTEGER NOT NULL REFERENCES categories(id) "
                     "ON DELETE CASCADE, month TEXT NOT NULL, amount INTEGER NOT NULL, PRIMARY KEY (category_id, month))",
                     "INSERT INTO categories VALUES (1,'Utilities'), (2,'Electric')",
                     "INSERT INTO category_budgets VALUES (2,'2026-01',9000)",
                     "PRAGMA user_version = 3"})
                QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
        }
        QSqlDatabase::removeDatabase("v3");
        {
            Store store(path, clock());
            store.moveCategory(2, 1);
        }
        Store store(path, clock()); // opens again once upgraded
        QCOMPARE(store.categories().at(1).fullName(), "Utilities: Electric");
        QCOMPARE(store.budgets(Month(2026, 5)).value(2), 9000);
        QVERIFY(QFile::exists(path + ".v3-backup"));
    }

    void upgradesVersion4Files()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("v4.db");
        {
            Store store(path, clock());
            store.addCategory("Rent", 100000, Month(2026, 5));
        }
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "v4");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            for (const char *sql : {"DROP TABLE retirement_plans", "PRAGMA user_version = 4"})
                QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
        }
        QSqlDatabase::removeDatabase("v4");
        Store store(path, clock());
        QCOMPARE(store.categories().size(), 1);
        QVERIFY(store.retirementPlans().empty());
        QVERIFY(QFile::exists(path + ".v4-backup"));
    }

    void retirementPlans()
    {
        IncomeSource job;
        job.name = "Acme";
        job.salary = 9000000;
        job.id = m_store->saveIncomeSource(job);
        RetirementPlan p;
        p.sourceId = job.id;
        p.birth = Month(1985, 3);
        p.retirementAge = 62;
        p.balance = 4500050;
        p.balanceMonth = Month(2026, 5);
        p.match = EmployerMatch{80, 5};
        p.yearlyReturn = 6.5;
        p.yearlyRaise = 2.25;
        m_store->saveRetirementPlan(p);
        m_store->saveIncomeSource(job); // editing the job keeps its plan
        QCOMPARE(m_store->retirementPlans().size(), 1);
        const auto saved = m_store->retirementPlans()[0];
        QVERIFY(saved.birth == p.birth && saved.balanceMonth == p.balanceMonth && saved.match == p.match);
        QCOMPARE(saved.retirementAge, 62);
        QCOMPARE(saved.balance, p.balance);
        QCOMPARE(saved.yearlyReturn, 6.5);
        QCOMPARE(saved.yearlyRaise, 2.25);
        p.match.reset();
        m_store->saveRetirementPlan(p); // replaces it
        QCOMPARE(m_store->retirementPlans().size(), 1);
        QVERIFY(!m_store->retirementPlans()[0].match);
        p.birth = Month(1950, 1);
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->saveRetirementPlan(p));
        m_store->deleteIncomeSource(job.id);
        QVERIFY(m_store->retirementPlans().empty());
    }

    void taxSettingsCarryOver()
    {
        TaxSettings t;
        t.status = FilingStatus::MarriedJoint;
        t.stateRate = 4.25;
        t.federalOverride = 0;
        m_store->saveTaxSettings(2026, t);
        QCOMPARE(m_store->taxSettings(2026).federalOverride, std::optional<Cents>(0));
        for (int year : {2024, 2028}) {
            QCOMPARE(m_store->taxSettings(year).status, FilingStatus::MarriedJoint);
            QCOMPARE(m_store->taxSettings(year).stateRate, 4.25);
            QVERIFY(!m_store->taxSettings(year).federalOverride);
        }
        m_store->saveTaxSettings(2027, {});
        QCOMPARE(m_store->taxSettings(2026).stateRate, 4.25);
        QCOMPARE(m_store->taxSettings(2028).stateRate, 0.0);
    }

    void budgetChangesKeepPastMonths()
    {
        const Id food = m_store->addCategory("Food", 50000, Month(2026, 2));
        m_store->setBudget(food, 60000, Month(2026, 5));
        QVERIFY(!m_store->budgets(Month(2026, 1)).contains(food));
        QCOMPARE(m_store->budgets(Month(2026, 4)).value(food), 50000);
        QCOMPARE(m_store->budgets(Month(2026, 5)).value(food), 60000);
        QCOMPARE(m_store->budgets(Month(2030, 1)).value(food), 60000);
        // Added while looking at a later month, it still starts now.
        const Id fun = m_store->addCategory("Fun", 100, Month(2027, 1));
        QCOMPARE(m_store->budgets(Month(2026, 5)).value(fun), 100);
    }

    void budgetsForSomeMonths()
    {
        const Id id = m_store->addCategory("Gifts", 100, Month(2026, 2));
        const Id other = m_store->addCategory("Other", 7, Month(2026, 2));
        const auto in = [&](int year, int month) { return m_store->budgets(Month(year, month)).value(id); };

        // One month only, across a year end.
        m_store->setBudget(id, 900, Month(2026, 12), Month(2026, 12));
        QCOMPARE(in(2026, 11), 100);
        QCOMPARE(in(2026, 12), 900);
        QCOMPARE(in(2027, 1), 100);
        QCOMPARE(m_store->budgetChanges(id).size(), 3);

        // A range up to the next change leaves the later ones alone.
        m_store->setBudget(id, 200, Month(2026, 6), Month(2026, 11));
        QCOMPARE(in(2026, 5), 100);
        QCOMPARE(in(2026, 11), 200);
        QCOMPARE(in(2026, 12), 900);
        QCOMPARE(in(2027, 1), 100);

        // A range over a change: the month after it keeps its budget.
        m_store->setBudget(id, 300, Month(2026, 11), Month(2027, 3));
        QCOMPARE(in(2026, 10), 200);
        QCOMPARE(in(2026, 12), 300);
        QCOMPARE(in(2027, 4), 100);

        // Every later month. Setting the budget it already had leaves no change behind.
        m_store->setBudget(id, 100, Month(2026, 6));
        QCOMPARE(in(2030, 1), 100);
        QCOMPARE(m_store->budgetChanges(id).size(), 1);

        // Before the category started.
        m_store->setBudget(id, 50, Month(2025, 12), Month(2025, 12));
        QCOMPARE(in(2025, 12), 50);
        QCOMPARE(in(2026, 1), 0);
        QCOMPARE(in(2026, 2), 100);

        QCOMPARE(m_store->budgetChanges(other).size(), 1);
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->setBudget(id, 1, Month(2026, 2), Month(2026, 1)));
    }

    void categoryNames()
    {
        const Id a = m_store->addCategory(" Food ", 0, m_store->currentMonth());
        QCOMPARE(m_store->categories()[0].name, "Food");
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->addCategory("food", 0, m_store->currentMonth()));
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->addCategory("  ", 0, m_store->currentMonth()));
        m_store->renameCategory(a, "FOOD");
        QCOMPARE(m_store->categories()[0].name, "FOOD");
    }

    void subcategories()
    {
        const Month may(2026, 5);
        const Id water = m_store->addCategory("Water", 3000, may);
        const Id zoo = m_store->addCategory("Zoo", 100, may);
        const Id utilities = m_store->addCategory("utilities", 0, may);
        const Id electric = m_store->addCategory("Electric", 9000, may, utilities);
        m_store->moveCategory(water, utilities);
        QStringList names;
        for (const auto &c : m_store->categories())
            names << c.fullName();
        QCOMPARE(names, QStringList({"utilities", "utilities: Electric", "utilities: Water", "Zoo"}));

        // One level only.
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->addCategory("Night rate", 0, may, electric));
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->moveCategory(zoo, electric));
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->moveCategory(utilities, zoo));
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->moveCategory(zoo, zoo));

        m_store->addExpense({0, electric, {}, "bill", 8000, m_now, true});
        m_store->addExpense({0, zoo, {}, "ticket", 50, m_now});
        QCOMPARE(m_store->expenses(may, utilities).size(), 1);
        QCOMPARE(m_store->expenses(may, electric).size(), 1);
        QCOMPARE(m_store->expenses(may, water).size(), 0);
        QCOMPARE(m_store->expenses(may, utilities)[0].categoryName, "utilities: Electric");
        QCOMPARE(m_store->recurringExpenses()[0].categoryName, "utilities: Electric");

        const auto lines = [&] {
            return categoryLines(m_store->categories(), m_store->budgets(may), m_store->spentByCategory(may));
        };
        QCOMPARE(lines().size(), 4); // nothing outside the subcategories
        QCOMPARE(lines()[0].budgeted, 12000);
        QCOMPARE(lines()[0].spent, 8000);
        m_store->addExpense({0, utilities, {}, "fee", 25, m_now});
        QCOMPARE(lines().size(), 5);
        QCOMPARE(lines()[0].spent, 8025);
        QCOMPARE(lines()[3].kind, CategoryLine::Kind::Unassigned);
        QCOMPARE(lines()[3].spent, 25);

        const auto r = buildReport(*m_store, 2026); // May to December
        QCOMPARE(r.total.budgeted, 8 * 12100);
        QCOMPARE(r.categories[0].budgeted, 8 * 12000);
        QCOMPARE(r.categories[1].budgeted, 8 * 9000);

        // Deleting the category keeps its subcategories and what's in them.
        m_store->deleteCategory(utilities);
        QCOMPARE(m_store->categories().size(), 3);
        QCOMPARE(m_store->categories()[0].fullName(), "Electric");
        QCOMPARE(m_store->expenses(may).size(), 2);
        QCOMPARE(m_store->recurringExpenses().size(), 1);
    }

    void deletingCategoryDeletesItsExpenses()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        const Id b = m_store->addCategory("B", 0, m_store->currentMonth());
        m_store->addExpense({0, a, {}, "x", 100, m_now});
        m_store->addExpense({0, a, {}, "rent", 100, m_now, true});
        m_store->addExpense({0, b, {}, "y", 100, m_now, true});
        QCOMPARE(m_store->expenseCount(a), 2);
        m_store->deleteCategory(a);
        QCOMPARE(list(2026, 5).size(), 1);
        QCOMPARE(m_store->recurringExpenses().size(), 1);
        m_store->addDueRecurring(Month(2026, 6));
        QCOMPARE(list(2026, 6).size(), 1);
    }

    void expenseOrderFilterAndEdit()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        const Id b = m_store->addCategory("B", 0, m_store->currentMonth());
        const Id first = m_store->addExpense({0, a, {}, "first", 100, QDate(2026, 5, 1)});
        m_store->addExpense({0, b, {}, "last", 250, QDate(2026, 5, 31)});
        m_store->addExpense({0, a, {}, "june", 100, QDate(2026, 6, 1)});
        QCOMPARE(list(2026, 5).size(), 2);
        QCOMPARE(list(2026, 5)[0].description, "last");
        QCOMPARE(m_store->expenses(Month(2026, 5), a).size(), 1);
        QCOMPARE(m_store->spentByCategory(Month(2026, 5)).value(b), 250);
        m_store->updateExpense({first, b, {}, "moved", 300, QDate(2026, 5, 2)});
        QCOMPARE(m_store->spentByCategory(Month(2026, 5)).value(b), 550);
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->addExpense({0, a, {}, "zero", 0, m_now}));
        QVERIFY_THROWS_EXCEPTION(StoreError, m_store->addExpense({0, a, {}, " ", 5, m_now}));
    }

    void recurringFillsEveryMonthOnce()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        m_store->addExpense({0, a, {}, "rent", 100, QDate(2026, 1, 31), true});
        m_store->addDueRecurring(m_store->currentMonth());
        m_store->addDueRecurring(m_store->currentMonth());
        for (int m = 1; m <= 5; ++m)
            QCOMPARE(list(2026, m).size(), 1);
        QCOMPARE(list(2026, 2)[0].date, QDate(2026, 2, 28));
        QCOMPARE(list(2026, 3)[0].date, QDate(2026, 3, 31));
        QVERIFY(list(2025, 12).empty());

        // Looking ahead fills in only that month; time passing fills in the rest.
        m_store->addDueRecurring(Month(2026, 9));
        QCOMPARE(list(2026, 9).size(), 1);
        QVERIFY(list(2026, 8).empty());
        m_now = QDate(2026, 10, 1);
        m_store->addDueRecurring(m_store->currentMonth());
        QCOMPARE(list(2026, 8).size(), 1);
        QCOMPARE(list(2026, 9).size(), 1);
    }

    void deletedOccurrenceStaysDeletedUntilRestored()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        m_store->addRecurring({0, a, {}, "rent", 100, 31, Month(2026, 4)});
        m_store->addDueRecurring(m_store->currentMonth());
        m_store->deleteExpense(list(2026, 4)[0].id);
        m_store->addDueRecurring(m_store->currentMonth());
        QVERIFY(list(2026, 4).empty());
        QCOMPARE(m_store->restoreRecurring(Month(2026, 4)), 1);
        QCOMPARE(m_store->restoreRecurring(Month(2026, 4)), 0);
        QCOMPARE(m_store->restoreRecurring(Month(2026, 3)), 0);
        QCOMPARE(list(2026, 4).size(), 1);
        QCOMPARE(list(2026, 4)[0].date, QDate(2026, 4, 30));
    }

    void changingRecurringStartsNextMonth()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        const Id r = m_store->addRecurring({0, a, {}, "rent", 100, 1, Month(2026, 3)});
        m_store->addDueRecurring(Month(2026, 7)); // already looked ahead
        m_store->deleteExpense(list(2026, 4)[0].id);
        m_store->updateRecurring({r, a, {}, "rent", 200, 5, {}});
        m_store->addDueRecurring(Month(2026, 6));
        QCOMPARE(list(2026, 5)[0].amount, 100);
        QCOMPARE(list(2026, 6)[0].amount, 200);
        QCOMPARE(list(2026, 7)[0].amount, 200);
        QCOMPARE(list(2026, 7)[0].date, QDate(2026, 7, 5));
        QCOMPARE(m_store->recurringExpenses()[0].amount, 200);
        QVERIFY(m_store->recurringExpenses()[0].start == Month(2026, 3));
        // An earlier month gets back what it had, not the new amount.
        m_store->restoreRecurring(Month(2026, 4));
        QCOMPARE(list(2026, 4)[0].amount, 100);
    }

    void changingRecurringSettlesUnopenedMonths()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        const Id r = m_store->addRecurring({0, a, {}, "rent", 100, 1, Month(2026, 5)});
        m_now = QDate(2026, 8, 2); // app not opened since May
        m_store->updateRecurring({r, a, {}, "rent", 200, 1, {}});
        QCOMPARE(list(2026, 8)[0].amount, 100);
        m_store->addDueRecurring(Month(2026, 9));
        QCOMPARE(list(2026, 9)[0].amount, 200);
    }

    void deletingRecurringKeepsThisMonthAndEarlier()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        const Id r = m_store->addRecurring({0, a, {}, "rent", 100, 1, Month(2026, 4)});
        m_store->addDueRecurring(Month(2026, 6));
        m_store->deleteRecurring(r);
        m_store->addDueRecurring(Month(2026, 6));
        QCOMPARE(list(2026, 4).size(), 1);
        QCOMPARE(list(2026, 5).size(), 1);
        QVERIFY(list(2026, 6).empty());
    }

    void movedOccurrenceIsNotDuplicated()
    {
        const Id a = m_store->addCategory("A", 0, m_store->currentMonth());
        m_store->addRecurring({0, a, {}, "rent", 100, 1, Month(2026, 5)});
        m_store->addDueRecurring(m_store->currentMonth());
        auto e = list(2026, 5)[0];
        e.date = QDate(2026, 4, 30); // paid a day early
        m_store->updateExpense(e);
        QCOMPARE(m_store->restoreRecurring(Month(2026, 5)), 0);
    }

    void report()
    {
        QVERIFY(buildReport(*m_store, 2026).months.empty());
        IncomeSource s;
        s.name = "Job";
        s.salary = 1200000;
        m_store->saveIncomeSource(s);
        const Id a = m_store->addCategory("A", 1000, Month(2026, 3));
        const Id b = m_store->addCategory("B", 500, Month(2026, 4));
        m_store->addExpense({0, a, {}, "x", 700, QDate(2026, 3, 9)});
        m_store->addExpense({0, b, {}, "y", 900, QDate(2026, 5, 9)});
        m_store->addExpense({0, b, {}, "future", 900, QDate(2026, 6, 9)});
        const auto r = buildReport(*m_store, 2026);
        // March to December, past this month (May): later months show budgets and expenses entered ahead.
        QCOMPARE(r.months.size(), 10);
        QCOMPARE(r.total.budgeted, 10 * 1000 + 9 * 500);
        QCOMPARE(r.total.spent, 700 + 900 + 900);
        QCOMPARE(r.categories[1].budgeted, 9 * 500);
        QCOMPARE(r.categories[1].spent, 1800);
        QCOMPARE(r.months[3].spent, 900); // June
        QCOMPARE(r.months[0].net, 100000 - 7650);
        QVERIFY(buildReport(*m_store, 2025).months.empty());

        // Later years: every month, with the budgets carried forward.
        const auto later = buildReport(*m_store, 2031);
        QCOMPARE(later.months.size(), 12);
        QCOMPARE(later.months.front().label, Month(2031, 1).label());
        QCOMPARE(later.total.budgeted, 12 * 1500);
        QCOMPARE(later.total.spent, 0);
        QCOMPARE(later.total.net, 12 * (100000 - 7650));
    }
};

QTEST_GUILESS_MAIN(TestStore)
#include "tst_store.moc"
