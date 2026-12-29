#ifndef CSV_WORLD_HEIGHTMAPDIALOG_H
#define CSV_WORLD_HEIGHTMAPDIALOG_H

#include <optional>

#include <QDialog>
#include <QImage>
#include <QString>

#include "../../model/world/heightmap.hpp"
#include "../../model/world/heightmapcommands.hpp"

class QFormLayout;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace CSMDoc
{
    class Document;
}

namespace CSVWorld
{
    /// Lets the user pick a rectangle of cells.
    class HeightmapDialog : public QDialog
    {
        Q_OBJECT

    protected:
        CSMDoc::Document& mDocument;
        QFormLayout* mForm;
        QSpinBox* mCellX;
        QSpinBox* mCellY;
        QSpinBox* mCellsX;
        QSpinBox* mCellsY;
        QLabel* mSummary;
        QPushButton* mOkay;

        HeightmapDialog(
            const QString& okay, CSMDoc::Document& document, const CSMWorld::CellRectangle& cells, QWidget* parent);

        CSMWorld::CellRectangle getCells() const;

        void setCells(const CSMWorld::CellRectangle& cells);

        /// \return Whether the number of cells is allowed. Otherwise the summary says so.
        bool checkCells();

        /// \return A spin box in a new row of the form, that calls changed() for each change
        QSpinBox* addSpinBox(const QString& label, int min, int max, int value);

    protected slots:
        virtual void changed() = 0;
    };

    class ImportHeightmapDialog : public HeightmapDialog
    {
        Q_OBJECT

        QImage mImage;
        QLabel* mFile;
        QSpinBox* mBlack;
        QSpinBox* mWhite;
        QSpinBox* mBlend;
        QTimer* mTimer;
        std::optional<CSMWorld::HeightmapImport> mImport;

    public:
        ImportHeightmapDialog(
            CSMDoc::Document& document, const CSMWorld::CellRectangle& cells, QWidget* parent = nullptr);

        void accept() override;

    private slots:
        void changed() override;

        void chooseFile();

        void updateSummary();
    };

    class ExportHeightmapDialog : public HeightmapDialog
    {
        Q_OBJECT

    public:
        ExportHeightmapDialog(
            CSMDoc::Document& document, const CSMWorld::CellRectangle& cells, QWidget* parent = nullptr);

        void accept() override;

    private slots:
        void changed() override;
    };
}

#endif
