#ifndef CSV_WORLD_SCRIPTERRORTABLE_H
#define CSV_WORLD_SCRIPTERRORTABLE_H

#include <QTableWidget>

#include <string>

#include <components/compiler/extensions.hpp>

#include "../../model/doc/messages.hpp"
#include "../../model/world/scriptcontext.hpp"

namespace CSMDoc
{
    class Document;
}

namespace CSMPrefs
{
    class Setting;
}

namespace CSVWorld
{
    class ScriptErrorTable : public QTableWidget
    {
        Q_OBJECT

        Compiler::Extensions mExtensions;
        CSMWorld::ScriptContext mContext;
        int mWarningsMode = 1;

        void addMessage(const std::string& message, CSMDoc::Message::Severity severity, int line = -1, int column = -1);

    public:
        ScriptErrorTable(const CSMDoc::Document& document, QWidget* parent = nullptr);

        void update(const std::string& source);

        void clear();

        /// Clear local variable cache for \a script.
        ///
        /// \return Were there any locals that needed clearing?
        bool clearLocals(const std::string& script);

        /// Forget all IDs and names of cells.
        void invalidateIds();

    private slots:

        void settingChanged(const CSMPrefs::Setting* setting);

        void cellClicked(int row, int column);

    signals:

        void highlightError(int line, int column);
    };
}

#endif
