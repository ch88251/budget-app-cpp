#include "core/Income.h"
#include "core/Store.h"
#include "ui/Dialogs.h"
#include "ui/MainWindow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QSpinBox>
#include <QStyleFactory>
#include <QTableWidget>
#include <QTimer>
#include <QtTest>

// Drives the real window. Set BUDGET_SCREENSHOTS to a folder to save pictures of each page.
class TestUi : public QObject
{
    Q_OBJECT

    static bool hasLabel(const QWidget &w, const QString &text)
    {
        for (const auto *l : w.findChildren<QLabel *>())
            if (l->isVisible() && l->text() == text)
                return true;
        return false;
    }
    static QPushButton *button(const QWidget &w, const QString &text)
    {
        for (auto *b : w.findChildren<QPushButton *>())
            if (b->isVisible() && b->text().remove('&') == text)
                return b;
        return nullptr;
    }
    static void shot(QWidget &w, const QString &name)
    {
        const QString dir = qEnvironmentVariable("BUDGET_SCREENSHOTS");
        if (dir.isEmpty())
            return;
        QTest::qWait(60); // let layouts settle
        w.grab().save(dir + '/' + name + ".png");
    }

private slots:
    void initTestCase()
    {
        QApplication::setStyle(QStyleFactory::create("Fusion"));
        if (qEnvironmentVariableIsSet("BUDGET_DARK")) {
            QPalette p(QColor(0x2b2b2b));
            p.setColor(QPalette::Base, QColor(0x191919));
            p.setColor(QPalette::AlternateBase, QColor(0x222222));
            QApplication::setPalette(p);
        }
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    void emptyFile()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        MainWindow w(store);
        w.show();
        for (int i = 0; i < 5; ++i) {
            w.showPage(i);
            shot(w, QStringLiteral("empty%1").arg(i));
        }
    }

    void walkthrough()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        IncomeSource a;
        a.name = "Acme Corp";
        a.person = "Alex";
        a.salary = 8400000;
        a.paychecks = 24;
        a.items = {{"401(k)", PayItem::Kind::PreTaxIncomeOnly, PayItem::Unit::PercentOfPay, 0, 10},
                   {"Medical", PayItem::Kind::PreTax, PayItem::Unit::PerPaycheck, 15000, 0},
                   {"LTD", PayItem::Kind::AfterTax, PayItem::Unit::PerPaycheck, 1200, 0},
                   {"Family leave", PayItem::Kind::Tax, PayItem::Unit::PercentOfPay, 0, 0.44}};
        IncomeDialog dialog(a, {"Alex", "Sam"}, 4.95, Month(2026, 12), nullptr);
        dialog.show();
        shot(dialog, "income-dialog-full");
        QVERIFY(dialog.width() >= dialog.layout()->minimumSize().width());
        QVERIFY(hasLabel(dialog, "Each paycheck: $3,500.00 gross, $500.00 pre-tax, $12.00 after-tax, $15.40 other taxes"));
        const auto same = dialog.source();
        QCOMPARE(same.items.size(), 4);
        QCOMPARE(same.items[0].percent, 10.0);
        QCOMPARE(same.items[1].amount, 15000);
        QCOMPARE(same.items[3].kind, PayItem::Kind::Tax);
        // Removes the row being edited, not another one.
        auto *table = dialog.findChildren<QTableWidget *>().last();
        for (auto *t : dialog.findChildren<QTableWidget *>())
            if (t->columnCount() == 4)
                table = t;
        QVERIFY(QTest::qWaitForWindowActive(&dialog));
        table->cellWidget(1, 0)->setFocus();
        for (auto *b : dialog.findChildren<QPushButton *>())
            if (b->text() == "Remove" && table->parentWidget()->isAncestorOf(b)) {
                b->setFocus();
                b->click();
            }
        QCOMPARE(dialog.source().items.size(), 3);
        QCOMPARE(dialog.source().items[1].name, "LTD");
        button(dialog, "Add deduction or tax")->click(); // a blank row is ignored
        QCOMPARE(dialog.source().items.size(), 3);
        dialog.accept();
        QVERIFY(!dialog.isVisible());
        a.changes = {{Month(2026, 9), 9600000}};
        store.saveIncomeSource(a);
        IncomeSource b;
        b.name = "City Schools";
        b.person = "Sam";
        b.salary = 5200000;
        b.stateTax = FixedTax{PayItem::Unit::PercentOfPay, 0, 3.5};
        store.saveIncomeSource(b);
        IncomeSource c;
        c.kind = IncomeSource::Kind::SocialSecurity;
        c.name = "Social Security";
        c.person = "Alex";
        c.salary = 12 * 180000;
        c.paychecks = 12;
        c.federalTax = FixedTax{PayItem::Unit::PercentOfPay, 0, 10};
        store.saveIncomeSource(c);
        store.saveTaxSettings(2026, {FilingStatus::MarriedJoint, 4.95, {}, {}, {}});

        const Month june(2026, 6);
        const Id rent = store.addCategory("Rent", 210000, june);
        const Id food = store.addCategory("Groceries", 70000, june);
        const Id fun = store.addCategory("Fun & <b>games</b>", 20000, june);
        store.addCategory("Travel", 30000, june);
        store.addExpense({0, rent, {}, "Rent", 210000, QDate(2026, 6, 1), true});
        store.addExpense({0, fun, {}, "Streaming", 1899, QDate(2026, 6, 12), true});
        for (int m = 6; m <= 12; ++m) {
            store.addExpense({0, food, {}, "Supermarket", 41000 + m * 2100, QDate(2026, m, 8)});
            store.addExpense({0, food, {}, "Farmers market", 6250, QDate(2026, m, 20)});
        }
        store.addExpense({0, fun, {}, "Concert", 24500, QDate(2026, 12, 19)});

        MainWindow w(store);
        w.show();
        shot(w, "budget");
        const Cents spent = 210000 + 1899 + 41000 + 12 * 2100 + 6250 + 24500;
        QVERIFY(hasLabel(w, formatMoney(spent)));

        // Add an expense through the form, dated in another month: the view follows it.
        w.showPage(1);
        shot(w, "expenses");
        auto *addBox = button(w, "Add expense")->parentWidget();
        auto *description = addBox->findChildren<QLineEdit *>(Qt::FindDirectChildrenOnly).at(0);
        description->setText("Flight");
        addBox->findChild<QComboBox *>()->setCurrentText("Travel");
        for (auto *s : addBox->findChildren<QDoubleSpinBox *>())
            s->setValue(99.99);
        for (auto *d : addBox->findChildren<QDateEdit *>())
            d->setDate(QDate(2026, 10, 3));
        addBox->findChild<QCheckBox *>()->setChecked(true);
        button(w, "Add expense")->click();
        QCOMPARE(store.expenses(Month(2026, 10)).back().description, "Rent");
        QCOMPARE(store.expenses(Month(2026, 11)).size(), 5); // rent, streaming, two groceries, flight
        QVERIFY(description->text().isEmpty());

        button(w, "Add recurring expenses")->click();
        QVERIFY(hasLabel(w, "October 2026 already has all of them."));

        w.showPage(2);
        w.resize(1080, 1000);
        shot(w, "income");
        w.showPage(3);
        w.resize(1080, 1150);
        shot(w, "reports");
        QVERIFY(hasLabel(w, "Months tracked: June 2026 to December 2026"));
        w.resize(1080, 780);
        w.showPage(0);
        w.setMonth(Month(2026, 1)); // before tracking
        shot(w, "budget-january");
    }

    void negativeAmountsAreRedInParentheses()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        const Id a = store.addCategory("A", 1000, Month(2026, 12));
        store.addExpense({0, a, {}, "x", 2500, QDate(2026, 12, 1)});
        MainWindow w(store);
        w.show();
        QTableWidget *table = nullptr;
        for (auto *t : w.findChildren<QTableWidget *>())
            if (t->isVisible())
                table = t;
        QVERIFY(table && table->rowCount() == 2);
        QCOMPARE(table->item(0, 3)->text(), "($15.00)");
        QVERIFY(table->item(0, 3)->foreground().color().red() > 180);
        QCOMPARE(table->item(0, 4)->text(), "250% - Over budget");
        bool found = false;
        for (auto *l : w.findChildren<QLabel *>()) {
            if (l->text() == "($25.00)") {
                found = true;
                QCOMPARE(l->palette().color(QPalette::WindowText), QColor(0xc62828));
            }
        }
        QVERIFY(found);
    }

    void editingABudgetForTheMonthOnScreen()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        const Id gifts = store.addCategory("Gifts", 5000, Month(2026, 12));
        MainWindow w(store);
        w.show();
        QStringList choices;
        const auto edit = [&](Month month, double amount, int choice, const QString &name) {
            w.setMonth(month);
            for (auto *t : w.findChildren<QTableWidget *>())
                if (t->isVisible())
                    t->selectRow(0);
            QTimer::singleShot(0, [&, amount, choice, name] {
                auto *dialog = static_cast<QDialog *>(QApplication::activeModalWidget());
                auto *months = dialog->findChild<QComboBox *>("months");
                choices.clear();
                for (int i = 0; i < months->count(); ++i)
                    choices << months->itemText(i);
                months->setCurrentIndex(choice);
                dialog->findChild<QDoubleSpinBox *>()->setValue(amount);
                shot(*dialog, name);
                dialog->accept();
            });
            button(w, "Edit...")->click();
        };
        const auto in = [&](int year, int month) { return store.budgets(Month(year, month)).value(gifts); };

        edit(Month(2027, 12), 400, 1, "category-dialog");
        QCOMPARE(choices, QStringList({"December 2027 and later", "December 2027 only"}));
        QCOMPARE(in(2027, 11), 5000);
        QCOMPARE(in(2027, 12), 40000);
        QCOMPARE(in(2028, 1), 5000);
        QVERIFY(hasLabel(w, "($400.00)")); // the page shows the new budget

        edit(Month(2027, 3), 60, 0, "category-dialog-changes");
        QCOMPARE(choices, QStringList({"March 2027 to November 2027", "March 2027 only",
                                       "March 2027 and later, replacing later changes"}));
        QCOMPARE(in(2027, 2), 5000);
        QCOMPARE(in(2027, 11), 6000);
        QCOMPARE(in(2027, 12), 40000);

        edit(Month(2027, 12), 70, 1, "category-dialog-replace");
        QCOMPARE(choices, QStringList({"December 2027 only", "December 2027 and later, replacing later changes"}));
        QCOMPARE(in(2027, 11), 6000);
        QCOMPARE(in(2030, 1), 7000);

        // Saving with nothing changed, before the category started, doesn't start it earlier.
        edit(Month(2026, 1), 0, 0, "category-dialog-before");
        QVERIFY(store.firstTrackedMonth() == Month(2026, 12));
    }

    void subcategories()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        const Month december(2026, 12);
        store.addCategory("Groceries", 60000, december);
        const Id utilities = store.addCategory("Utilities", 1000, december);
        store.addCategory("Water", 4000, december);
        MainWindow w(store);
        w.show();
        const auto table = [&] {
            for (auto *t : w.findChildren<QTableWidget *>())
                if (t->isVisible())
                    return t;
            return static_cast<QTableWidget *>(nullptr);
        };
        const auto inDialog = [&](const QString &name, double budget, const QString &shotName) {
            QTimer::singleShot(0, [&store, name, budget, shotName] {
                auto *dialog = static_cast<QDialog *>(QApplication::activeModalWidget());
                dialog->findChild<QLineEdit *>()->setText(name);
                if (auto *parent = dialog->findChild<QComboBox *>("parent"))
                    parent->setCurrentText("Utilities");
                dialog->findChild<QDoubleSpinBox *>()->setValue(budget);
                shot(*dialog, shotName);
                dialog->accept();
            });
        };
        inDialog("Electric", 90, "subcategory-add");
        button(w, "Add category...")->click();
        inDialog("Water", 40, "subcategory-move");
        table()->selectRow(3); // Groceries, Utilities, Electric, Not in a subcategory, Water
        QCOMPARE(table()->item(3, 0)->text().trimmed(), "Not in a subcategory");
        table()->selectRow(4);
        button(w, "Edit...")->click();
        QCOMPARE(store.categories()[2].fullName(), "Utilities: Electric");
        QCOMPARE(store.categories()[3].fullName(), "Utilities: Water");
        QCOMPARE(table()->rowCount(), 6);
        QCOMPARE(table()->item(1, 1)->text(), "$140.00");
        QCOMPARE(table()->item(5, 1)->text(), "$740.00"); // the total counts everything once

        // A category with subcategories edits its own budget and can't be moved.
        inDialog("Utilities", 0, "subcategory-parent");
        table()->selectRow(1);
        button(w, "Edit...")->click();
        QCOMPARE(store.budgets(december).value(utilities), 0);
        QCOMPARE(table()->rowCount(), 5);

        store.addExpense({0, store.categories()[2].id, {}, "Power bill", 8250, QDate(2026, 12, 3)});
        store.addExpense({0, utilities, {}, "Late fee", 500, QDate(2026, 12, 4)});
        w.setMonth(december);
        shot(w, "subcategory-budget");
        w.showPage(1);
        shot(w, "subcategory-expenses");
        w.showPage(3);
        w.resize(1080, 1150);
        shot(w, "subcategory-reports");
    }

    void clickingIntoAnAmountReplacesIt_data()
    {
        QTest::addColumn<QString>("typed");
        for (const char *text : {"95000", "95,000", "95000.00", "$95,000"})
            QTest::newRow(text) << text;
    }
    void clickingIntoAnAmountReplacesIt()
    {
        QFETCH(QString, typed);
        QWidget w;
        QLineEdit other(&w);
        MoneyEdit money(&w);
        money.setGeometry(0, 40, 200, 30);
        w.resize(220, 80);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        auto *line = money.findChild<QLineEdit *>();
        for (const double before : {0.0, 1234.56}) {
            for (int x = 2; x < line->width(); x += 6) {
                money.setValue(before);
                other.setFocus();
                QTest::mouseClick(line, Qt::LeftButton, {}, QPoint(x, line->height() / 2));
                QTest::keyClicks(line, typed);
                other.setFocus();
                QCOMPARE(money.cents(), 9500000);
            }
        }
        // Clicking again places the cursor in a real amount, but still selects a zero.
        money.setValue(0);
        QTest::mouseClick(line, Qt::LeftButton, {}, line->rect().center());
        line->setCursorPosition(3);
        QTest::mouseClick(line, Qt::LeftButton, {}, line->rect().center());
        QVERIFY(line->hasSelectedText());
        money.setValue(500);
        line->deselect();
        QTest::qWait(QApplication::doubleClickInterval() + 20); // not a double click
        QTest::mouseClick(line, Qt::LeftButton, {}, QPoint(line->width() - 3, 10));
        QVERIFY(!line->hasSelectedText());
    }

    void clickingIntoARateReplacesIt()
    {
        QWidget w;
        QLineEdit other(&w);
        PercentEdit rate(&w);
        rate.setGeometry(0, 40, 200, 30);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        auto *line = rate.findChild<QLineEdit *>();
        for (int x = 2; x < line->width(); x += 6) {
            rate.setValue(0);
            other.setFocus();
            QTest::mouseClick(line, Qt::LeftButton, {}, QPoint(x, line->height() / 2));
            QTest::keyClicks(line, "4.95");
            QCOMPARE(rate.value(), 4.95);
        }
    }

    void addingCategoriesFromTheExpensesPage()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        MainWindow w(store);
        w.show();
        w.showPage(1);
        shot(w, "expenses-no-category");
        QVERIFY(!button(w, "Add expense"));

        const auto add = [&](const QString &name) {
            QTimer::singleShot(0, [name] {
                auto *dialog = static_cast<QDialog *>(QApplication::activeModalWidget());
                dialog->findChild<QLineEdit *>()->setText(name);
                dialog->accept();
            });
            button(w, "Add category...")->click();
        };
        add("Rent");
        QVERIFY(button(w, "Add expense"));
        add("Groceries"); // sorts first, but the new one is chosen
        add("Zoo");
        shot(w, "expenses-form");
        auto *box = button(w, "Add expense")->parentWidget();
        QCOMPARE(box->findChild<QComboBox *>()->currentText(), "Zoo");

        box->findChildren<QLineEdit *>(Qt::FindDirectChildrenOnly).at(0)->setText("Tickets");
        for (auto *s : box->findChildren<QDoubleSpinBox *>())
            s->setValue(40);
        button(w, "Add expense")->click();
        const auto saved = store.expenses(Month(2026, 12));
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved[0].categoryName, "Zoo");

        QTimer::singleShot(0, [] { static_cast<QDialog *>(QApplication::activeModalWidget())->reject(); });
        button(w, "Add category...")->click();
        QCOMPARE(store.categories().size(), 3);
    }

    void filingStatusNotice()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        MainWindow w(store);
        w.show();
        w.showPage(2);
        shot(w, "income-notice");
        QVERIFY(button(w, "Set filing status..."));
        store.saveTaxSettings(2026, {}); // Single, but chosen
        w.showPage(0);
        w.showPage(2);
        QVERIFY(!button(w, "Set filing status..."));
        w.setMonth(Month(2028, 1)); // carried over
        QVERIFY(!button(w, "Set filing status..."));
    }

    void socialSecurityDialog()
    {
        IncomeSource s;
        s.kind = IncomeSource::Kind::SocialSecurity;
        s.name = "Social Security";
        s.salary = 12 * 200000;
        s.paychecks = 12;
        s.federalTax = FixedTax{PayItem::Unit::PercentOfPay, 0, 10};
        IncomeDialog d(s, {}, 5, Month(2026, 1), nullptr);
        d.show();
        shot(d, "income-dialog-social-security");
        QVERIFY(hasLabel(d, "Monthly &benefit"));
        QVERIFY(hasLabel(d, "Each payment: $2,000.00 gross, $0.00 pre-tax, $0.00 after-tax, $0.00 other taxes, "
                            "$200.00 federal tax"));
        QComboBox *paid = nullptr;
        for (auto *c : d.findChildren<QComboBox *>())
            if (c->findText("Every week") >= 0)
                paid = c;
        QVERIFY(paid && !paid->isVisible()); // always monthly
        QCOMPARE(d.source().salary, 2400000);
        QCOMPARE(d.source().paychecks, 12);
        QVERIFY(d.source().federalTax == s.federalTax);
        QVERIFY(!d.source().stateTax);

        // A cost-of-living raise is typed as the new monthly benefit.
        for (auto *t : d.findChildren<QTableWidget *>())
            if (t->columnCount() == 2)
                t->parentWidget()->findChild<QDoubleSpinBox *>()->setValue(2050);
        button(d, "Add change")->click();
        QCOMPARE(d.source().changes.at(0).salary, 2460000);
        d.accept();
        QVERIFY(!d.isVisible());

        // Entering a state tax by the year.
        d.show();
        QComboBox *state = nullptr;
        for (auto *c : d.findChildren<QComboBox *>())
            if (c->itemText(0) == "None")
                state = c;
        QVERIFY(state);
        state->setCurrentIndex(2);
        state->parentWidget()->findChild<QDoubleSpinBox *>()->setValue(300);
        QVERIFY((d.source().stateTax == FixedTax{PayItem::Unit::PerYear, 30000, 0}));
        QVERIFY(hasLabel(d, "Each payment: $2,000.00 gross, $0.00 pre-tax, $0.00 after-tax, $0.00 other taxes, "
                            "$200.00 federal tax, $25.00 state tax"));

        // Switching to a job: the amount typed becomes a yearly salary.
        for (auto *c : d.findChildren<QComboBox *>())
            if (c->findText("Social Security") >= 0)
                c->setCurrentIndex(0);
        QVERIFY(hasLabel(d, "Yearly &gross income"));
        QVERIFY(paid->isVisible());
        QCOMPARE(d.source().salary, 200000);
        QCOMPARE(state->itemText(0), "Tax settings rate (5%)");
    }

    void noTaxOnIncome()
    {
        IncomeSource s;
        s.kind = IncomeSource::Kind::SocialSecurity;
        s.name = "Social Security";
        s.salary = 12 * 200000;
        s.paychecks = 12;
        const FixedTax none{PayItem::Unit::PercentOfPay, 0, 0};
        const auto taxCombo = [](const IncomeDialog &d, const QString &first) -> QComboBox * {
            for (auto *c : d.findChildren<QComboBox *>())
                if (c->itemText(0) == first)
                    return c;
            return nullptr;
        };
        IncomeDialog d(s, {}, 5, Month(2026, 1), nullptr);
        d.show();
        auto *federal = taxCombo(d, "Calculated");
        auto *state = taxCombo(d, "None");
        QVERIFY(federal && state);
        QCOMPARE(state->count(), 4); // None is listed once
        federal->setCurrentText("None");
        shot(d, "income-dialog-no-tax");
        QVERIFY(!federal->parentWidget()->findChild<QDoubleSpinBox *>()->isVisible());
        QVERIFY(d.source().federalTax == none);
        QVERIFY(!d.source().stateTax);

        // Saved, it's no tax even with other income that makes benefits taxable.
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        IncomeSource ira;
        ira.kind = IncomeSource::Kind::Ira;
        ira.name = "IRA";
        ira.salary = 6000000;
        ira.paychecks = 12;
        ira.federalTax = none;
        store.saveIncomeSource(ira);
        store.saveIncomeSource(s);
        QVERIFY(calculateIncome(store.incomeSources(), {}, 2026).total.federal > 0);
        IncomeSource untaxed = d.source();
        untaxed.id = store.incomeSources().back().id;
        store.saveIncomeSource(untaxed);
        QCOMPARE(calculateIncome(store.incomeSources(), {}, 2026).total.federal, 0);

        // Reopened, None is still chosen, and it follows a change of type.
        IncomeDialog again(store.incomeSources().back(), {}, 5, Month(2026, 1), nullptr);
        again.show();
        QCOMPARE(taxCombo(again, "Calculated")->currentText(), "None");
        auto *kind = taxCombo(again, "Job");
        auto *stateAgain = taxCombo(again, "None");
        kind->setCurrentText("IRA");
        QCOMPARE(stateAgain->count(), 5);
        stateAgain->setCurrentText("None");
        QVERIFY(again.source().stateTax == none);
        kind->setCurrentText("Social Security");
        QCOMPARE(stateAgain->currentText(), "None");
        QVERIFY(!again.source().stateTax);
    }

    void iraAndOtherDialog()
    {
        IncomeSource s;
        s.name = "Retirement";
        s.salary = 2400000;
        s.paychecks = 12;
        IncomeDialog d(s, {}, 5, Month(2026, 1), nullptr);
        d.show();
        QComboBox *kind = nullptr;
        for (auto *c : d.findChildren<QComboBox *>())
            if (c->findText("Social Security") >= 0)
                kind = c;
        QVERIFY(kind);
        for (const auto &[text, value, label] :
             {std::tuple{"IRA", IncomeSource::Kind::Ira, "Yearly &withdrawals"},
              std::tuple{"401K", IncomeSource::Kind::Retirement401k, "Yearly &withdrawals"},
              std::tuple{"Other", IncomeSource::Kind::Other, "Yearly &gross income"}}) {
            QVERIFY(kind->findText(text) >= 0);
            kind->setCurrentText(text);
            QCOMPARE(d.source().kind, value);
            QCOMPARE(d.source().salary, 2400000);
            QVERIFY(hasLabel(d, label));
            QVERIFY(hasLabel(d, "Each payment: $2,000.00 gross, $0.00 pre-tax, $0.00 after-tax, $0.00 other taxes"));
            shot(d, value == IncomeSource::Kind::Ira              ? "income-dialog-ira"
                    : value == IncomeSource::Kind::Retirement401k ? "income-dialog-401k"
                                                                  : "income-dialog-other");
            IncomeDialog again(d.source(), {}, 5, Month(2026, 1), nullptr);
            QCOMPARE(again.source().kind, value);
        }
        d.accept();
        QVERIFY(!d.isVisible());
    }

    void retirementPlan()
    {
        Store store(":memory:", [] { return QDate(2026, 12, 23); });
        IncomeSource job;
        job.name = "Acme Corp";
        job.person = "Alex";
        job.salary = 8400000;
        store.saveIncomeSource(job);
        MainWindow w(store);
        w.show();
        w.showPage(4);
        QVERIFY(!button(w, "This month") && !button(w, "This year"));
        const auto inDialog = [](const std::function<void(QDialog &)> &work) {
            QTimer::singleShot(0, [work] { work(*static_cast<QDialog *>(QApplication::activeModalWidget())); });
        };
        inDialog([](QDialog &d) {
            d.findChild<QDoubleSpinBox *>("contribution")->setValue(8);
            d.findChild<QCheckBox *>("hasMatch")->setChecked(true);
            d.findChild<QDoubleSpinBox *>("balance")->setValue(45000);
            d.findChild<QDateEdit *>("birth")->setDate(QDate(1988, 5, 1));
            shot(d, "retirement-dialog");
            d.accept();
        });
        button(w, "Add plan...")->click();
        QVERIFY(!button(w, "Add plan...")->isEnabled()); // the only job has one
        QCOMPARE(store.retirementPlans().size(), 1);
        QVERIFY((store.retirementPlans()[0].match == EmployerMatch{50, 6}));
        // The contribution is the job's deduction, so net income has it too.
        QCOMPARE(calculateIncome(store.incomeSources(), {}, 2026).total.deductions, 672000);
        QVERIFY(hasLabel(w, "Acme Corp at age 67"));
        w.resize(1080, 1000);
        shot(w, "retirement");

        // An amount in dollars stays as it is unless the percent is changed.
        job = store.incomeSources()[0];
        job.items = {{"403(b)", PayItem::Kind::PreTaxIncomeOnly, PayItem::Unit::PerPaycheck, 12345, 0}};
        store.saveIncomeSource(job);
        w.showPage(0);
        w.showPage(4);
        inDialog([](QDialog &d) {
            d.findChild<QCheckBox *>("hasMatch")->setChecked(false);
            d.accept();
        });
        button(w, "Edit...")->click();
        QCOMPARE(store.incomeSources()[0].items[0].amount, 12345);
        QVERIFY(!store.retirementPlans()[0].match);
        inDialog([](QDialog &d) {
            auto *contribution = d.findChild<QDoubleSpinBox *>("contribution");
            contribution->setValue(100);
            d.findChild<QSpinBox *>("age")->setValue(40);
            d.findChild<QDateEdit *>("birth")->setDate(QDate(1960, 1, 1));
            d.accept();
            QVERIFY(d.isVisible()); // already past that age
            d.findChild<QDateEdit *>("birth")->setDate(QDate(1990, 1, 1));
            contribution->setValue(12);
            d.accept();
        });
        button(w, "Edit...")->click();
        const auto item = store.incomeSources()[0].items.at(0);
        QCOMPARE(item.name, "403(b)");
        QCOMPARE(item.unit, PayItem::Unit::PercentOfPay);
        QCOMPARE(item.percent, 12.0);
        QCOMPARE(store.retirementPlans()[0].retirementAge, 40);
    }

    void dialogsValidate()
    {
        IncomeSource s;
        s.name = "Job";
        s.salary = 100;
        s.items = {{"HSA", PayItem::Kind::PreTax, PayItem::Unit::PerYear, 200, 0}};
        s.stateTax = FixedTax{PayItem::Unit::PercentOfPay, 0, 0};
        s.changes = {{Month(2026, 3), 500}};
        IncomeDialog d(s, {"Alex"}, 5, Month(2026, 1), nullptr);
        d.show();
        shot(d, "income-dialog");
        d.accept();
        QVERIFY(d.isVisible()); // deductions exceed pay
        for (auto *e : d.findChildren<QDoubleSpinBox *>())
            if (e->value() == 2)
                e->setValue(0.5);
        d.accept();
        QVERIFY(!d.isVisible());
        QCOMPARE(d.source().items.at(0).amount, 50);

        // A salary change typed but not added must not be lost silently.
        d.show();
        for (auto *t : d.findChildren<QTableWidget *>())
            if (t->columnCount() == 2)
                t->parentWidget()->findChild<QDoubleSpinBox *>()->setValue(700);
        d.accept();
        QVERIFY(d.isVisible());
        button(d, "Add change")->click();
        d.accept();
        QVERIFY(!d.isVisible());
        QVERIFY(d.source().stateTax == s.stateTax);
        QVERIFY(!d.source().federalTax);
        QCOMPARE(d.source().changes.size(), 2);

        TaxSettings t;
        t.federalOverride = 123456;
        TaxDialog tax(2026, t, nullptr);
        tax.show();
        shot(tax, "tax-dialog");
        QCOMPARE(tax.settings().federalOverride, std::optional<Cents>(123456));
        QVERIFY(!tax.settings().stateOverride);
        for (auto *e : tax.findChildren<QLineEdit *>())
            if (e->text() == "$1,234.56")
                e->setText("lots");
        tax.accept();
        QVERIFY(tax.isVisible());
    }
};

QTEST_MAIN(TestUi)
#include "tst_ui.moc"
