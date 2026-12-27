cmake_minimum_required(VERSION 3.21)
project(BudgetApp VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Sql)

add_library(budget_core STATIC
  src/core/Money.h src/core/Money.cpp
  src/core/Month.h
  src/core/Models.h
  src/core/Tax.h src/core/Tax.cpp
  src/core/Income.h src/core/Income.cpp
  src/core/Retirement.h src/core/Retirement.cpp
  src/core/Store.h src/core/Store.cpp
  src/core/Report.h src/core/Report.cpp)
target_include_directories(budget_core PUBLIC src)
target_link_libraries(budget_core PUBLIC Qt6::Core Qt6::Sql)

add_library(budget_ui STATIC
  src/ui/UiHelpers.h src/ui/UiHelpers.cpp
  src/ui/Page.h
  src/ui/Dialogs.h src/ui/Dialogs.cpp
  src/ui/Charts.h src/ui/Charts.cpp
  src/ui/BudgetPage.h src/ui/BudgetPage.cpp
  src/ui/ExpensesPage.h src/ui/ExpensesPage.cpp
  src/ui/IncomePage.h src/ui/IncomePage.cpp
  src/ui/ReportsPage.h src/ui/ReportsPage.cpp
  src/ui/RetirementPage.h src/ui/RetirementPage.cpp
  src/ui/MainWindow.h src/ui/MainWindow.cpp)
target_link_libraries(budget_ui PUBLIC budget_core Qt6::Widgets)

add_executable(budget src/main.cpp)
target_link_libraries(budget PRIVATE budget_ui)

if(NOT MSVC)
  foreach(t budget_core budget_ui budget)
    target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
  endforeach()
endif()

include(GNUInstallDirs)
install(TARGETS budget RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

include(CTest)
if(BUILD_TESTING)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  foreach(t tst_income tst_retirement tst_store tst_ui)
    add_executable(${t} tests/${t}.cpp)
    target_link_libraries(${t} PRIVATE budget_ui Qt6::Test)
    add_test(NAME ${t} COMMAND ${t})
    set_tests_properties(${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endforeach()
endif()
