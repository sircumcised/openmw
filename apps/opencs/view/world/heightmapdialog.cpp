#include "heightmapdialog.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <vector>

#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>

#include <apps/opencs/model/doc/document.hpp>
#include <apps/opencs/model/doc/state.hpp>
#include <apps/opencs/model/world/cellcoordinates.hpp>
#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/heightmapimage.hpp>

namespace
{
    constexpr int sMaxCoordinate = 10000;
    constexpr int sMaxHeight = 1000000;
    constexpr int sSummaryDelay = 300; // ms
    const QString sFilter = "PNG (*.png)";

    /// Shared by both dialogs, for the time that the editor runs
    QString sDirectory;

    class WaitCursor
    {
    public:
        WaitCursor() { QApplication::setOverrideCursor(Qt::WaitCursor); }

        WaitCursor(const WaitCursor&) = delete;
        WaitCursor& operator=(const WaitCursor&) = delete;

        ~WaitCursor() { QApplication::restoreOverrideCursor(); }
    };

    QString getNames(const std::vector<CSMWorld::CellCoordinates>& cells)
    {
        constexpr std::size_t maxNames = 10;
        QStringList names;
        for (std::size_t i = 0; i < std::min(cells.size(), maxNames); ++i)
            names.append(QString("(%1, %2)").arg(cells[i].getX()).arg(cells[i].getY()));
        if (cells.size() > maxNames)
            names.append(QObject::tr("%1 more").arg(cells.size() - maxNames));
        return names.join(", ");
    }
}

CSVWorld::HeightmapDialog::HeightmapDialog(
    const QString& okay, CSMDoc::Document& document, const CSMWorld::CellRectangle& cells, QWidget* parent)
    : QDialog(parent)
    , mDocument(document)
    , mForm(new QFormLayout)
    , mSummary(new QLabel(this))
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(mForm);

    mCellX = addSpinBox(tr("South-west cell X"), -sMaxCoordinate, sMaxCoordinate, cells.mX);
    mCellY = addSpinBox(tr("South-west cell Y"), -sMaxCoordinate, sMaxCoordinate, cells.mY);
    mCellsX = addSpinBox(tr("Cells from west to east"), 1, CSMWorld::sMaxHeightmapCells, cells.mWidth);
    mCellsY = addSpinBox(tr("Cells from south to north"), 1, CSMWorld::sMaxHeightmapCells, cells.mHeight);

    mSummary->setWordWrap(true);
    mSummary->setMinimumWidth(420);
    mSummary->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    layout->addWidget(mSummary, 1);

    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    mOkay = buttons->addButton(okay, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

CSMWorld::CellRectangle CSVWorld::HeightmapDialog::getCells() const
{
    return { mCellX->value(), mCellY->value(), mCellsX->value(), mCellsY->value() };
}

void CSVWorld::HeightmapDialog::setCells(const CSMWorld::CellRectangle& cells)
{
    mCellX->setValue(cells.mX);
    mCellY->setValue(cells.mY);
    mCellsX->setValue(cells.mWidth);
    mCellsY->setValue(cells.mHeight);
}

bool CSVWorld::HeightmapDialog::checkCells()
{
    const int count = getCells().getCellCount();
    if (count <= CSMWorld::sMaxHeightmapCells)
        return true;
    mSummary->setText(tr("%1 cells are too many. The limit is %2.").arg(count).arg(CSMWorld::sMaxHeightmapCells));
    return false;
}

QSpinBox* CSVWorld::HeightmapDialog::addSpinBox(const QString& label, int min, int max, int value)
{
    QSpinBox* result = new QSpinBox(this);
    result->setRange(min, max);
    result->setValue(value);
    mForm->addRow(label, result);
    connect(result, qOverload<int>(&QSpinBox::valueChanged), this, [this] { changed(); });
    return result;
}

CSVWorld::ImportHeightmapDialog::ImportHeightmapDialog(
    CSMDoc::Document& document, const CSMWorld::CellRectangle& cells, QWidget* parent)
    : HeightmapDialog(tr("Import"), document, cells, parent)
    , mFile(new QLabel(tr("No file"), this))
    , mTimer(new QTimer(this))
{
    setWindowTitle(tr("Import Heightmap"));

    QPushButton* choose = new QPushButton(tr("Choose..."), this);
    connect(choose, &QPushButton::clicked, this, &ImportHeightmapDialog::chooseFile);
    QHBoxLayout* file = new QHBoxLayout;
    file->addWidget(mFile, 1);
    file->addWidget(choose);
    mForm->insertRow(0, tr("File"), file);

    mBlack = addSpinBox(tr("Height of black"), -sMaxHeight, sMaxHeight, -2048);
    mWhite = addSpinBox(tr("Height of white"), -sMaxHeight, sMaxHeight, 8192);
    mBlend = addSpinBox(tr("Blend into the surroundings over"), 0, CSMWorld::sMaxHeightmapBlendDistance, 16);
    mBlend->setSuffix(tr(" vertices"));
    mBlend->setToolTip(tr("Distance from surrounding land to the unchanged heights of the image"));

    mTimer->setSingleShot(true);
    mTimer->setInterval(sSummaryDelay);
    connect(mTimer, &QTimer::timeout, this, &ImportHeightmapDialog::updateSummary);

    updateSummary();
}

void CSVWorld::ImportHeightmapDialog::changed()
{
    mImport.reset();
    mOkay->setEnabled(false);
    mTimer->start();
}

void CSVWorld::ImportHeightmapDialog::chooseFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Heightmap"), sDirectory, sFilter);
    if (path.isEmpty())
        return;
    const QFileInfo info(path);
    sDirectory = info.absolutePath();

    QImageReader reader(path);
    const QImage image = reader.read();
    if (image.isNull())
    {
        QMessageBox::warning(this, windowTitle(), tr("Cannot read %1: %2").arg(info.fileName(), reader.errorString()));
        return;
    }
    const CSMWorld::HeightmapImageFormat format = CSMWorld::getHeightmapImageFormat(image);
    if (format == CSMWorld::HeightmapImageFormat::Unsupported)
    {
        QMessageBox::warning(this, windowTitle(),
            tr("%1 is not a greyscale image. Save it as greyscale PNG with 16 bits and without transparency.")
                .arg(info.fileName()));
        return;
    }

    mImage = image;
    mFile->setText(tr("%1 (%2 x %3, %4 bits)")
                       .arg(info.fileName())
                       .arg(image.width())
                       .arg(image.height())
                       .arg(format == CSMWorld::HeightmapImageFormat::Gray16 ? 16 : 8));
    if (const auto values = CSMWorld::parseHeightmapFileName(info.fileName()))
    {
        setCells(values->mCells);
        mBlack->setValue(values->mRange.mBlack);
        mWhite->setValue(values->mRange.mWhite);
    }
    changed();
}

void CSVWorld::ImportHeightmapDialog::updateSummary()
{
    mTimer->stop();
    mImport.reset();
    mOkay->setEnabled(false);

    if (mImage.isNull())
    {
        mSummary->setText(tr("Choose a greyscale PNG with the north at the top."));
        return;
    }
    if (!checkCells())
        return;
    if (mWhite->value() <= mBlack->value())
    {
        mSummary->setText(tr("White must be higher than black."));
        return;
    }

    const CSMWorld::CellRectangle cells = getCells();
    try
    {
        const WaitCursor cursor;
        mImport = CSMWorld::prepareHeightmapImport(mDocument.getData(), cells,
            CSMWorld::toHeightmap(mImage, cells.mWidth, cells.mHeight, { mBlack->value(), mWhite->value() }),
            mBlend->value());
    }
    catch (const std::exception& e)
    {
        mSummary->setText(tr("The import is not possible: %1").arg(e.what()));
        return;
    }

    QStringList lines;
    if (!mImport->mDeletedCells.empty())
        lines.append(tr("The import is not possible, because these cells are deleted: %1. Revert them first.")
                         .arg(getNames(mImport->mDeletedCells)));
    lines.append(
        tr("%1 new cells, %2 changed cells.").arg(mImport->mNewCells).arg(mImport->mModifiedCells));
    if (mImport->mSkippedCells > 0)
        lines.append(tr("%1 cells of empty sea stay without land.").arg(mImport->mSkippedCells));
    if (mImport->mObjects > 0)
        lines.append(tr("%1 objects in these cells keep their height. Pathgrids and doors do too.")
                         .arg(mImport->mObjects));

    const int width = cells.mWidth * CSMWorld::Heightmap::sCellSteps + 1;
    const int height = cells.mHeight * CSMWorld::Heightmap::sCellSteps + 1;
    if (mImage.width() != width || mImage.height() != height)
        lines.append(tr("The image will be resized to %1 x %2.").arg(width).arg(height));
    if (CSMWorld::getHeightmapImageFormat(mImage) == CSMWorld::HeightmapImageFormat::Gray8)
        lines.append(tr("The image has only 8 bits, so slopes will have steps of %1 units.")
                         .arg((mWhite->value() - mBlack->value()) / 255.0, 0, 'f', 1));
    if (mImport->mLimitedVertices > 0)
        lines.append(tr("%1 vertices were too steep and get another height.").arg(mImport->mLimitedVertices));
    if (!mImport->mCrackedCells.empty())
        lines.append(tr("The surrounding land does not fit together, so cracks are possible at: %1.")
                         .arg(getNames(mImport->mCrackedCells)));

    mSummary->setText(lines.join('\n'));
    mOkay->setEnabled(mImport->mDeletedCells.empty() && mImport->mNewCells + mImport->mModifiedCells > 0);
}

void CSVWorld::ImportHeightmapDialog::accept()
{
    // Enter in a spin box can come before the summary is up to date.
    if (!mImport.has_value())
        updateSummary();
    if (!mOkay->isEnabled())
        return;
    if (mDocument.getState() & CSMDoc::State_Locked)
    {
        QMessageBox::warning(this, windowTitle(), tr("The document is busy. Try again when it is done."));
        return;
    }

    try
    {
        const WaitCursor cursor;
        CSMWorld::importHeightmap(mDocument.getData(), mDocument.getUndoStack(), *mImport);
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, windowTitle(), tr("The import failed: %1").arg(e.what()));
    }
    QDialog::accept();
}

CSVWorld::ExportHeightmapDialog::ExportHeightmapDialog(
    CSMDoc::Document& document, const CSMWorld::CellRectangle& cells, QWidget* parent)
    : HeightmapDialog(tr("Export..."), document, cells, parent)
{
    setWindowTitle(tr("Export Heightmap"));
    changed();
}

void CSVWorld::ExportHeightmapDialog::changed()
{
    const bool okay = checkCells();
    if (okay)
        mSummary->setText(tr("%1 x %2 pixels, 16 bits, with the north at the top.\n"
                             "The file name contains the cells and the heights of black and white. "
                             "The import reads them from there.")
                              .arg(mCellsX->value() * CSMWorld::Heightmap::sCellSteps + 1)
                              .arg(mCellsY->value() * CSMWorld::Heightmap::sCellSteps + 1));
    mOkay->setEnabled(okay);
}

void CSVWorld::ExportHeightmapDialog::accept()
{
    if (!mOkay->isEnabled())
        return;

    const CSMWorld::CellRectangle cells = getCells();
    try
    {
        const CSMWorld::Heightmap map = CSMWorld::readHeightmap(mDocument.getData(), cells);
        const CSMWorld::HeightRange range = CSMWorld::getHeightRange(map);
        const QString name = CSMWorld::makeHeightmapFileName({ cells, range });
        const QString path
            = QFileDialog::getSaveFileName(this, windowTitle(), QDir(sDirectory).filePath(name), sFilter);
        if (path.isEmpty())
            return;
        sDirectory = QFileInfo(path).absolutePath();

        bool saved = false;
        {
            const WaitCursor cursor;
            saved = CSMWorld::toImage(map, range).save(path, "PNG");
        }
        if (!saved)
        {
            QMessageBox::warning(this, windowTitle(), tr("Cannot write %1").arg(QDir::toNativeSeparators(path)));
            return;
        }
    }
    catch (const std::exception& e)
    {
        QMessageBox::critical(this, windowTitle(), tr("The export failed: %1").arg(e.what()));
        return;
    }
    QDialog::accept();
}
