#pragma once

#include "ui/Page.h"

#include <QMainWindow>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(Store &store, QWidget *parent = nullptr);
    void setMonth(Month month);
    void showPage(int index);

private:
    void addPage(const QString &name, Page *page);
    void step(int direction);
    void refresh();
    Page *currentPage() const;

    Store &m_store;
    Month m_month;
    QListWidget *m_nav;
    QStackedWidget *m_pages;
    QLabel *m_title;
    QWidget *m_period; // the controls below
    QComboBox *m_monthBox;
    QSpinBox *m_yearBox;
    QPushButton *m_now;
};
