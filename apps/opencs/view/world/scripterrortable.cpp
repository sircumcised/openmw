#include "scripterrortable.hpp"

#include <QHeaderView>

#include <apps/opencs/model/doc/messages.hpp>
#include <apps/opencs/model/prefs/category.hpp>
#include <apps/opencs/model/prefs/setting.hpp>
#include <apps/opencs/model/world/scriptcontext.hpp>

#include <components/compiler/extensions0.hpp>

#include "../../model/doc/document.hpp"

#include "../../model/prefs/state.hpp"

#include "../../model/tools/scriptcompiler.hpp"

void CSVWorld::ScriptErrorTable::addMessage(
    const std::string& message, CSMDoc::Message::Severity severity, int line, int column)
{
    int row = rowCount();

    setRowCount(row + 1);

    QTableWidgetItem* severityItem
        = new QTableWidgetItem(QString::fromUtf8(CSMDoc::Message::toString(severity).c_str()));
    severityItem->setFlags(severityItem->flags() ^ Qt::ItemIsEditable);
    setItem(row, 0, severityItem);

    if (line != -1)
    {
        QTableWidgetItem* lineItem = new QTableWidgetItem;
        lineItem->setData(Qt::DisplayRole, line + 1);
        lineItem->setFlags(lineItem->flags() ^ Qt::ItemIsEditable);
        setItem(row, 1, lineItem);

        QTableWidgetItem* columnItem = new QTableWidgetItem;
        columnItem->setData(Qt::DisplayRole, column);
        columnItem->setFlags(columnItem->flags() ^ Qt::ItemIsEditable);
        setItem(row, 3, columnItem);
    }
    else
    {
        QTableWidgetItem* lineItem = new QTableWidgetItem;
        lineItem->setData(Qt::DisplayRole, "-");
        lineItem->setFlags(lineItem->flags() ^ Qt::ItemIsEditable);
        setItem(row, 1, lineItem);
    }

    QTableWidgetItem* messageItem = new QTableWidgetItem(QString::fromUtf8(message.c_str()));
    messageItem->setFlags(messageItem->flags() ^ Qt::ItemIsEditable);
    setItem(row, 2, messageItem);
}

CSVWorld::ScriptErrorTable::ScriptErrorTable(const CSMDoc::Document& document, QWidget* parent)
    : QTableWidget(parent)
    , mContext(document.getData())
{
    setColumnCount(4);

    QStringList headers;
    headers << "Severity"
            << "Line"
            << "Description";
    setHorizontalHeaderLabels(headers);
    horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    horizontalHeader()->setStretchLastSection(true);
    verticalHeader()->hide();
    setColumnHidden(3, true);

    setSelectionMode(QAbstractItemView::NoSelection);

    Compiler::registerExtensions(mExtensions);
    mContext.setExtensions(&mExtensions);

    connect(&CSMPrefs::State::get(), &CSMPrefs::State::settingChanged, this, &ScriptErrorTable::settingChanged);
    CSMPrefs::get()["Scripts"].update();

    connect(this, &QTableWidget::cellClicked, this, &ScriptErrorTable::cellClicked);
}

void CSVWorld::ScriptErrorTable::update(const std::string& source)
{
    clear();

    for (const CSMTools::ScriptMessage& message : CSMTools::compileScript(source, mContext, mWarningsMode))
        addMessage(message.mText, message.mSeverity, message.mLine, message.mColumn);
}

void CSVWorld::ScriptErrorTable::clear()
{
    setRowCount(0);
}

bool CSVWorld::ScriptErrorTable::clearLocals(const std::string& script)
{
    return mContext.clearLocals(script);
}

void CSVWorld::ScriptErrorTable::invalidateIds()
{
    mContext.invalidateIds();
}

void CSVWorld::ScriptErrorTable::settingChanged(const CSMPrefs::Setting* setting)
{
    if (*setting == "Scripts/warnings")
        mWarningsMode = CSMTools::getWarningsMode(setting->toString());
    else if (*setting == "Scripts/check-ids")
        mContext.setCheckIds(setting->isTrue());
}

void CSVWorld::ScriptErrorTable::cellClicked(int row, int column)
{
    if (item(row, 3))
    {
        int scriptLine = item(row, 1)->data(Qt::DisplayRole).toInt();
        int scriptColumn = item(row, 3)->data(Qt::DisplayRole).toInt();
        emit highlightError(scriptLine - 1, scriptColumn);
    }
}
