#include "core/Income.h"
#include "core/Tax.h"

#include <QtTest>

class TestIncome : public QObject
{
    Q_OBJECT

    static IncomeSource job(Cents salary, const QString &person = {})
    {
        static Id next = 1;
        IncomeSource s;
        s.id = next++;
        s.name = QStringLiteral("Job");
        s.person = person;
        s.salary = salary;
        return s;
    }

    static IncomeSource benefit(Cents monthly, const QString &person = {})
    {
        IncomeSource s = job(monthly * 12, person);
        s.kind = IncomeSource::Kind::SocialSecurity;
        s.name = QStringLiteral("Social Security");
        s.paychecks = 12;
        return s;
    }

    static FixedTax percent(double p) { return {PayItem::Unit::PercentOfPay, 0, p}; }

    static void verifyMonthsAddUp(const YearIncome &y)
    {
        IncomeFigures sum;
        for (const auto &m : y.months) {
            sum.gross += m.gross;
            sum.deductions += m.deductions;
            sum.federal += m.federal;
            sum.fica += m.fica;
            sum.state += m.state;
            sum.otherTaxes += m.otherTaxes;
            sum.afterTax += m.afterTax;
        }
        QCOMPARE(sum.gross, y.total.gross);
        QCOMPARE(sum.deductions, y.total.deductions);
        QCOMPARE(sum.federal, y.total.federal);
        QCOMPARE(sum.fica, y.total.fica);
        QCOMPARE(sum.state, y.total.state);
        QCOMPARE(sum.otherTaxes, y.total.otherTaxes);
        QCOMPARE(sum.afterTax, y.total.afterTax);
    }

private slots:
    void money()
    {
        QCOMPARE(formatMoney(123456789), QStringLiteral("$1,234,567.89"));
        QCOMPARE(formatMoney(-5), QStringLiteral("($0.05)"));
        QCOMPARE(formatMoney(0), QStringLiteral("$0.00"));
        QCOMPARE(parseMoney(" $1,234.5 "), std::optional<Cents>(123450));
        QCOMPARE(parseMoney(".07"), std::optional<Cents>(7));
        QCOMPARE(parseMoney("0"), std::optional<Cents>(0));
        for (const char *bad : {"", "$", ".", "-5", "1.234", "1,23", "abc"})
            QVERIFY2(!parseMoney(bad), bad);
    }

    // The "tax is" base amounts the IRS prints for the start of the 37% bracket.
    void federalMatchesIrsTables_data()
    {
        QTest::addColumn<int>("year");
        QTest::addColumn<int>("status");
        QTest::addColumn<qint64>("expected");
        const qint64 table[5][4] = {
            // single, joint, separate, head of household
            {17423825, 18660150, 9330075, 17262350},
            {18364725, 19666950, 9833475, 18195450},
            {18876975, 20215450, 10107725, 18703150},
            {19297925, 20658350, 10329175, 19117100},
            {19923775, 21329050, 10664525, 19736000}};
        for (int y = 0; y < 5; ++y)
            for (int s = 0; s < 4; ++s)
                QTest::addRow("%d/%d", 2023 + y, s) << 2023 + y << s << table[y][s];
    }
    void federalMatchesIrsTables()
    {
        QFETCH(int, year);
        QFETCH(int, status);
        QFETCH(qint64, expected);
        const auto &rates = taxYearFor(year);
        const auto &s = rates.schedules[std::size_t(status)];
        const Cents income = Cents(s.standardDeduction + s.bracketTops.back()) * 100;
        QCOMPARE(federalTax(rates, FilingStatus(status), income).tax, expected);
        QCOMPARE(federalTax(rates, FilingStatus(status), income).bracketPercent, 35);
        QCOMPARE(federalTax(rates, FilingStatus(status), income + 100).bracketPercent, 37);
    }

    void belowStandardDeduction()
    {
        const auto t = federalTax(taxYearFor(2026), FilingStatus::Single, 1610000);
        QCOMPARE(t.tax, 0);
        QCOMPARE(t.bracketPercent, 0);
    }

    void earlierYearsUseTheFirst()
    {
        QCOMPARE(taxYearFor(2001).year, 2023);
        QVERIFY(!taxYearFor(2001).projected);
        QVERIFY(!taxYearFor(2027).projected);
        const auto y = calculateIncome({job(100)}, {}, 2040);
        QCOMPARE(y.ratesYear, 2040);
        QVERIFY(y.ratesProjected);
    }

    void laterYearsAreProjected()
    {
        // 2027 figures raised 2.5% a year, rounded down to $50 / $25; wage base 4%, to $300.
        const auto y2028 = taxYearFor(2028);
        QCOMPARE(y2028.year, 2028);
        QVERIFY(y2028.projected);
        const auto &single = y2028.schedules[std::size_t(FilingStatus::Single)];
        QCOMPARE(single.standardDeduction, 17000); // 16,600 x 1.025 = 17,015
        QCOMPARE(single.bracketTops[0], 13100); // 12,800 x 1.025 = 13,120
        QCOMPARE(y2028.socialSecurityWageBase, 200100); // 192,300 x 1.04 = 199,992
        const auto y2031 = taxYearFor(2031);
        QCOMPARE(y2031.schedules[std::size_t(FilingStatus::MarriedJoint)].standardDeduction, 36600); // x 1.1038
        QCOMPARE(y2031.socialSecurityWageBase, 225000); // 192,300 x 1.16986 = 224,964
        // Each year's rates are at least the year before's.
        for (int year = 2028; year <= 2031; ++year) {
            const auto now = taxYearFor(year), before = taxYearFor(year - 1);
            for (std::size_t s = 0; s < 4; ++s) {
                QVERIFY(now.schedules[s].standardDeduction >= before.schedules[s].standardDeduction);
                for (std::size_t b = 0; b < 6; ++b)
                    QVERIFY(now.schedules[s].bracketTops[b] >= before.schedules[s].bracketTops[b]);
            }
            QVERIFY(now.socialSecurityWageBase > before.socialSecurityWageBase);
        }
        // The same pay is taxed less as brackets rise.
        QVERIFY(calculateIncome({job(10000000)}, {}, 2031).total.federal
                < calculateIncome({job(10000000)}, {}, 2027).total.federal);
    }

    void fica()
    {
        const auto &r = taxYearFor(2026);
        // Below the base: 7.65%
        QCOMPARE(ficaTax(r, FilingStatus::Single, {10000000}), 765000);
        // 184,500 x 6.2% + 300,000 x 1.45% + 100,000 x 0.9%
        QCOMPARE(ficaTax(r, FilingStatus::Single, {30000000}), 1143900 + 435000 + 90000);
        // The base is per person, the 0.9% threshold is for the household
        QCOMPARE(ficaTax(r, FilingStatus::MarriedJoint, {15000000, 15000000}), 2 * 930000 + 435000 + 45000);
    }

    void wageBaseIsSharedByOnePersonsJobs()
    {
        auto a = job(24000000, "Alex"), b = job(24000000, " alex ");
        const auto same = calculateIncome({a, b}, {}, 2026);
        QCOMPARE(same.total.gross, 48000000);
        QCOMPARE(same.total.fica, 1143900 + 696000 + 252000);
        b.person = "Sam";
        QVERIFY(calculateIncome({a, b}, {}, 2026).total.fica > same.total.fica);
    }

    void deductionsTreatment()
    {
        auto s = job(10000000);
        using I = PayItem;
        s.items = {{"401(k)", I::Kind::PreTaxIncomeOnly, I::Unit::PerYear, 1000000, 0},
                   {"Health", I::Kind::PreTax, I::Unit::PerYear, 600000, 0}};
        TaxSettings t;
        t.stateRate = 5;
        const auto y = calculateIncome({s}, t, 2026);
        QCOMPARE(y.total.deductions, 1600000);
        QCOMPARE(y.total.fica, 719100); // the 401(k) is still subject
        QCOMPARE(y.total.state, 420000);
        // taxable 84,000 - 16,100 = 67,900: 5,800 + 22% of 17,500
        QCOMPARE(y.total.federal, 965000);
        QCOMPARE(y.bracketPercent, 22);
        QCOMPARE(y.effectiveFederalRate, 9.65);
        QCOMPARE(y.total.net(), 10000000 - 1600000 - 719100 - 420000 - 965000);
        verifyMonthsAddUp(y);
        QVERIFY(!y.payVaries);
    }

    void otherTaxesAndAfterTaxDeductions()
    {
        using I = PayItem;
        auto s = job(12000000);
        s.paychecks = 24;
        s.items = {{"Medical", I::Kind::PreTax, I::Unit::PerPaycheck, 25000, 0}};
        const auto before = calculateIncome({s}, {}, 2026);
        QCOMPARE(before.total.deductions, 600000);
        s.items.push_back({"LTD", I::Kind::AfterTax, I::Unit::PerPaycheck, 1050, 0});
        s.items.push_back({"LTD", I::Kind::AfterTax, I::Unit::PerYear, 1200, 0});
        s.items.push_back({"Family leave", I::Kind::Tax, I::Unit::PercentOfPay, 0, 0.44});
        const auto y = calculateIncome({s}, {}, 2026);
        QCOMPARE(y.total.afterTax, 24 * 1050 + 1200);
        QCOMPARE(y.total.otherTaxes, 52800); // of gross pay
        QCOMPARE(y.total.federal, before.total.federal);
        QCOMPARE(y.total.fica, before.total.fica);
        QCOMPARE(y.total.net(), before.total.net() - 26400 - 52800);
        verifyMonthsAddUp(y);

        // Percent items follow a raise; a short year takes only its months' share.
        s.changes = {{Month(2026, 7), 24000000}};
        QCOMPARE(calculateIncome({s}, {}, 2026).total.otherTaxes, 26400 + 52800);
        s.changes.clear();
        s.start = Month(2026, 11);
        QCOMPARE(calculateIncome({s}, {}, 2026).total.afterTax, 4400);
    }

    void salaryChange()
    {
        auto s = job(6000000);
        s.changes = {{Month(2026, 7), 7200000}};
        const auto y = calculateIncome({s}, {}, 2026);
        QCOMPARE(y.months[5].gross, 500000);
        QCOMPARE(y.months[6].gross, 600000);
        QCOMPARE(y.total.gross, 6600000);
        QVERIFY(y.payVaries);
        verifyMonthsAddUp(y);
        QCOMPARE(calculateIncome({s}, {}, 2025).total.gross, 6000000);
        QCOMPARE(calculateIncome({s}, {}, 2028).total.gross, 7200000);
        QVERIFY(!calculateIncome({s}, {}, 2028).payVaries);
    }

    void partialYear()
    {
        auto s = job(12000000);
        s.items = {{"401(k)", PayItem::Kind::PreTaxIncomeOnly, PayItem::Unit::PerYear, 1200000, 0}};
        s.start = Month(2026, 10);
        const auto y = calculateIncome({s}, {}, 2026);
        QCOMPARE(y.total.gross, 3000000);
        QCOMPARE(y.total.deductions, 300000);
        QCOMPARE(y.months[8].net(), 0);
        QCOMPARE(y.months[9].gross, 1000000);
        verifyMonthsAddUp(y);
        QCOMPARE(calculateIncome({s}, {}, 2025).total.net(), 0);
    }

    void partialYearIsTaxedAsAFullYear()
    {
        auto s = job(12000000);
        s.items = {{"401(k)", PayItem::Kind::PreTaxIncomeOnly, PayItem::Unit::PerYear, 1200000, 0}};
        TaxSettings t;
        t.stateRate = 4;
        const auto full = calculateIncome({s}, t, 2026);
        s.start = Month(2026, 11);
        const auto part = calculateIncome({s}, t, 2026);
        QCOMPARE(part.bracketPercent, 22);
        QCOMPARE(part.bracketPercent, full.bracketPercent);
        for (std::size_t m : {10, 11}) {
            QCOMPARE(part.months[m].federal, full.months[m].federal);
            QCOMPARE(part.months[m].fica, full.months[m].fica);
            QCOMPARE(part.months[m].state, full.months[m].state);
        }
        QCOMPARE(part.months[9].federal, 0);
        QVERIFY(qAbs(part.effectiveFederalRate - full.effectiveFederalRate) < 0.001);
        verifyMonthsAddUp(part);
    }

    void switchingJobsDoesNotStackSalaries()
    {
        auto a = job(12000000, "Alex"), b = job(12000000, "Alex");
        const auto one = calculateIncome({a}, {}, 2026);
        a.end = Month(2026, 10);
        b.start = Month(2026, 11);
        const auto both = calculateIncome({a, b}, {}, 2026);
        QCOMPARE(both.bracketPercent, one.bracketPercent);
        QCOMPARE(both.total.net(), one.total.net());
        verifyMonthsAddUp(both);
    }

    void filingStatusSetsTheBracket()
    {
        auto s = job(13500000);
        s.start = Month(2026, 11);
        QCOMPARE(calculateIncome({s}, {FilingStatus::Single, 0, {}, {}, {}}, 2026).bracketPercent, 24);
        QCOMPARE(calculateIncome({s}, {FilingStatus::MarriedJoint, 0, {}, {}, {}}, 2026).bracketPercent, 22);
    }

    void oddCentsAddUp()
    {
        const auto y = calculateIncome({job(10000001), job(3333333)}, {FilingStatus::Single, 4.95, {}, {}, {}}, 2026);
        QCOMPARE(y.total.gross, 13333334);
        verifyMonthsAddUp(y);
        QVERIFY(!y.payVaries);
    }

    void enteredStateTax()
    {
        auto a = job(5000000), b = job(5000000), c = job(5000000), d = job(5000000);
        b.stateTax = percent(0);
        c.stateTax = percent(10);
        d.paychecks = 24;
        d.stateTax = FixedTax{PayItem::Unit::PerPaycheck, 12345, 0};
        TaxSettings t;
        t.stateRate = 4;
        const auto y = calculateIncome({a, b, c, d}, t, 2026);
        QCOMPARE(y.total.state, 200000 + 0 + 500000 + 24 * 12345);
        verifyMonthsAddUp(y);

        // A percent is of pay after pre-tax deductions, like the calculated rate.
        c.items = {{"Health", PayItem::Kind::PreTax, PayItem::Unit::PerYear, 1000000, 0}};
        QCOMPARE(calculateIncome({c}, t, 2026).total.state, 400000);
    }

    void enteredFederalTax()
    {
        auto entered = job(10000000), calculated = job(5000000);
        entered.paychecks = 24;
        entered.federalTax = FixedTax{PayItem::Unit::PerPaycheck, 50000, 0};
        const auto alone = calculateIncome({entered}, {}, 2026);
        QCOMPARE(alone.total.federal, 1200000);
        QCOMPARE(alone.bracketPercent, 0); // nothing is calculated
        QCOMPARE(alone.total.fica, 765000); // still calculated
        verifyMonthsAddUp(alone);

        // The other income is calculated as if it were the only income.
        const auto both = calculateIncome({entered, calculated}, {}, 2026);
        QCOMPARE(both.total.federal, 1200000 + federalTax(taxYearFor(2026), FilingStatus::Single, 5000000).tax);
        verifyMonthsAddUp(both);

        // A yearly amount counts only for the months paid.
        entered.federalTax = FixedTax{PayItem::Unit::PerYear, 120000, 0};
        entered.start = Month(2026, 11);
        QCOMPARE(calculateIncome({entered}, {}, 2026).total.federal, 20000);

        // The tax settings figure replaces everything.
        TaxSettings t;
        t.federalOverride = 7;
        QCOMPARE(calculateIncome({entered, calculated}, t, 2026).total.federal, 7);
    }

    void taxablePartOfSocialSecurity()
    {
        const auto taxable = [](FilingStatus s, qint64 other, qint64 benefits) {
            return taxableSocialSecurity(s, other * 100, benefits * 100) / 100;
        };
        QCOMPARE(taxable(FilingStatus::Single, 0, 24000), 0); // provisional 12,000 is under 25,000
        QCOMPARE(taxable(FilingStatus::MarriedJoint, 20000, 30000), 1500); // half of 35,000 - 32,000
        QCOMPARE(taxable(FilingStatus::MarriedJoint, 30000, 40000), 11100); // 85% of 6,000 + 6,000
        QCOMPARE(taxable(FilingStatus::MarriedJoint, 100000, 40000), 34000); // at most 85%
        QCOMPARE(taxable(FilingStatus::Single, 30000, 20000), 9600); // 85% of 6,000 + 4,500
        QCOMPARE(taxable(FilingStatus::MarriedSeparate, 10000, 20000), 17000);
        QCOMPARE(taxable(FilingStatus::Single, 50000, 0), 0);
    }

    void socialSecurity()
    {
        TaxSettings t;
        t.status = FilingStatus::MarriedJoint;
        t.stateRate = 5;
        // Both spouses' benefits, 40,000 a year, and nothing else: none of it is taxed.
        const auto retired = calculateIncome({benefit(200000, "Alex"), benefit(133333, "Sam")}, t, 2026);
        QCOMPARE(retired.total.gross, 12 * 333333);
        QCOMPARE(retired.total.federal, 0);
        QCOMPARE(retired.total.fica, 0);
        QCOMPARE(retired.total.state, 0); // unless entered
        QCOMPARE(retired.total.net(), 12 * 333333);
        verifyMonthsAddUp(retired);

        // With a 60,000 salary: provisional income 80,000, so 34,000 of the 40,000 is taxable.
        // 60,000 + 34,000 - 32,200 = 61,800: 2,480 + 12% of 37,000
        const auto working = calculateIncome({job(6000000, "Sam"), benefit(333333, "Alex")}, t, 2026);
        QCOMPARE(working.total.federal, 692000);
        QCOMPARE(working.bracketPercent, 12);
        QCOMPARE(working.total.fica, 459000); // the salary only
        QCOMPARE(working.total.state, 300000); // the salary only
        verifyMonthsAddUp(working);

        // Entered taxes on the benefit: it is then left out of the federal calculation.
        auto withheld = benefit(333333, "Alex");
        withheld.federalTax = percent(10);
        withheld.stateTax = FixedTax{PayItem::Unit::PerPaycheck, 5000, 0};
        const auto entered = calculateIncome({job(6000000, "Sam"), withheld}, t, 2026);
        QCOMPARE(entered.total.federal, 400000 + federalTax(taxYearFor(2026), t.status, 6000000).tax);
        QCOMPARE(entered.total.state, 300000 + 60000);
        verifyMonthsAddUp(entered);
    }

    void iraAndOther()
    {
        TaxSettings t;
        t.stateRate = 5;
        const auto wages = calculateIncome({job(6000000), job(2000000)}, t, 2026);
        for (const auto kind : {IncomeSource::Kind::Ira, IncomeSource::Kind::Other, IncomeSource::Kind::Retirement401k}) {
            auto source = job(2000000);
            source.kind = kind;
            const auto y = calculateIncome({job(6000000), source}, t, 2026);
            QCOMPARE(y.total.gross, 8000000);
            QCOMPARE(y.total.federal, wages.total.federal); // taxed like wages
            QCOMPARE(y.total.state, wages.total.state);
            QCOMPARE(y.total.fica, 459000); // the salary only
            verifyMonthsAddUp(y);

            // It counts toward how much Social Security is taxable.
            const auto retired = calculateIncome({source, benefit(200000)}, t, 2026);
            const Cents taxable = taxableSocialSecurity(t.status, 2000000, 2400000);
            QVERIFY(taxable > 0);
            QCOMPARE(retired.total.federal, federalTax(taxYearFor(2026), t.status, 2000000 + taxable).tax);
            QCOMPARE(retired.total.fica, 0);
        }
    }

    void overrides()
    {
        TaxSettings t;
        t.federalOverride = 0;
        t.ficaOverride = 100001;
        t.stateOverride = 7;
        const auto y = calculateIncome({job(10000000)}, t, 2026);
        QCOMPARE(y.total.federal, 0);
        QCOMPARE(y.effectiveFederalRate, 0.0);
        QCOMPARE(y.total.fica, 100001);
        QCOMPARE(y.total.state, 7);
        QCOMPARE(y.bracketPercent, 22);
        verifyMonthsAddUp(y);
    }
};

QTEST_APPLESS_MAIN(TestIncome)
#include "tst_income.moc"
