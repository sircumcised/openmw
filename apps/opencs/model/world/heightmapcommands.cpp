#include "heightmapcommands.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include <QObject>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVariant>

#include <apps/opencs/model/world/cell.hpp>
#include <apps/opencs/model/world/columnimp.hpp>
#include <apps/opencs/model/world/columns.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/land.hpp>
#include <apps/opencs/model/world/record.hpp>
#include <apps/opencs/model/world/ref.hpp>
#include <apps/opencs/model/world/refcollection.hpp>
#include <apps/opencs/model/world/universalid.hpp>

#include <components/esm/refid.hpp>

#include "commands.hpp"
#include "data.hpp"
#include "idtable.hpp"
#include "idtree.hpp"

namespace CSMWorld
{
    namespace
    {
        constexpr int sSteps = Heightmap::sCellSteps;

        static_assert(Heightmap::sCellVertices == Land::LAND_SIZE);
        static_assert(Heightmap::sHeightStep == Land::sHeightScale);
        static_assert(Heightmap::sDefaultHeight == Land::DEFAULT_HEIGHT);

        /// \return Null without usable heights. The values stay valid until the record changes.
        const float* findHeights(const Data& data, int cellX, int cellY)
        {
            const int index
                = data.getLand().searchId(ESM::RefId::stringRefId(CellCoordinates::generateId(cellX, cellY)));
            if (index == -1)
                return nullptr;
            const Record<Land>& record = data.getLand().getRecord(index);
            if (record.isDeleted() || !record.get().isDataLoaded(Land::DATA_VHGT))
                return nullptr;
            return record.get().getLandData()->mHeights.data();
        }

        std::size_t getCellIndex(const CellRectangle& cells, int x, int y)
        {
            return static_cast<std::size_t>(y) * cells.mWidth + x;
        }

        /// Calls \a function with every cell that contains a vertex, counted from the south-west corner of the map.
        void visitCellsOfVertex(int x, int y, const auto& function)
        {
            const auto divide = [](int value) { return value < 0 ? -1 : value / sSteps; };
            const int cellX = divide(x);
            const int cellY = divide(y);
            for (int i = cellX; i >= cellX - (x % sSteps == 0); --i)
                for (int j = cellY; j >= cellY - (y % sSteps == 0); --j)
                    function(i, j);
        }

        bool isInside(const CellRectangle& cells, int x, int y)
        {
            return x >= 0 && y >= 0 && x < cells.mWidth && y < cells.mHeight;
        }

        /// \return Whether one of the cells that contain a vertex will be written
        bool isWritten(const CellRectangle& cells, const std::vector<bool>& write, int x, int y)
        {
            bool result = false;
            visitCellsOfVertex(x, y, [&](int cellX, int cellY) {
                result = result || (isInside(cells, cellX, cellY) && write[getCellIndex(cells, cellX, cellY)]);
            });
            return result;
        }

        /// Finds the heights of the surrounding land on the border of the map. The first cell in the order west, south,
        /// east, north, corners decides where they differ. Vertices of cells that will not be written do not matter.
        std::vector<FixedVertex> findFixedVertices(
            const Data& data, const CellRectangle& cells, const std::vector<bool>& write,
            std::set<CellCoordinates>& cracks)
        {
            std::vector<CellCoordinates> neighbours;
            for (int y = 0; y < cells.mHeight; ++y)
                neighbours.emplace_back(-1, y);
            for (int x = 0; x < cells.mWidth; ++x)
                neighbours.emplace_back(x, -1);
            for (int y = 0; y < cells.mHeight; ++y)
                neighbours.emplace_back(cells.mWidth, y);
            for (int x = 0; x < cells.mWidth; ++x)
                neighbours.emplace_back(x, cells.mHeight);
            for (int x : { -1, cells.mWidth })
                for (int y : { -1, cells.mHeight })
                    neighbours.emplace_back(x, y);

            std::map<std::pair<int, int>, float> found;
            for (const CellCoordinates& cell : neighbours)
            {
                const float* const heights = findHeights(data, cells.mX + cell.getX(), cells.mY + cell.getY());
                if (heights == nullptr)
                    continue;
                for (int y = 0; y <= sSteps; ++y)
                {
                    const int mapY = cell.getY() * sSteps + y;
                    if (mapY < 0 || mapY > cells.mHeight * sSteps)
                        continue;
                    for (int x = 0; x <= sSteps; ++x)
                    {
                        const int mapX = cell.getX() * sSteps + x;
                        if (mapX < 0 || mapX > cells.mWidth * sSteps || !isWritten(cells, write, mapX, mapY))
                            continue;
                        const float height = roundHeight(heights[y * Land::LAND_SIZE + x]);
                        const auto [it, inserted] = found.emplace(std::make_pair(mapX, mapY), height);
                        if (!inserted && it->second != height)
                            cracks.insert(cell.move(cells.mX, cells.mY));
                    }
                }
            }

            std::vector<FixedVertex> result;
            result.reserve(found.size());
            for (const auto& [position, height] : found)
                result.push_back({ position.first, position.second, height });
            return result;
        }

        /// \return Whether a cell without land has only vertices at the default height, apart from those on its border
        /// that belong to land of another cell
        bool isEmptySea(const Data& data, const CellRectangle& cells, const std::vector<bool>& write,
            const Heightmap& map, int cellX, int cellY)
        {
            for (int y = cellY * sSteps; y <= (cellY + 1) * sSteps; ++y)
            {
                for (int x = cellX * sSteps; x <= (cellX + 1) * sSteps; ++x)
                {
                    if (map.at(x, y) == Heightmap::sDefaultHeight)
                        continue;
                    if (x % sSteps != 0 && y % sSteps != 0)
                        return false;
                    bool shared = isWritten(cells, write, x, y);
                    visitCellsOfVertex(x, y, [&](int otherX, int otherY) {
                        shared = shared
                            || (!isInside(cells, otherX, otherY)
                                && findHeights(data, cells.mX + otherX, cells.mY + otherY) != nullptr);
                    });
                    if (!shared)
                        return false;
                }
            }
            return true;
        }

        bool hasInnerHeights(const Heightmap& map, int cellX, int cellY)
        {
            for (int y = 1; y < sSteps; ++y)
                for (int x = 1; x < sSteps; ++x)
                    if (map.at(cellX * sSteps + x, cellY * sSteps + y) != Heightmap::sDefaultHeight)
                        return true;
            return false;
        }

        /// \return The height after the import, inside and around the map
        std::optional<float> findHeight(const Data& data, const HeightmapImport& plan, int x, int y)
        {
            const CellRectangle& cells = plan.mCells;
            std::optional<float> result;
            visitCellsOfVertex(x, y, [&](int cellX, int cellY) {
                if (result.has_value())
                    return;
                if (isInside(cells, cellX, cellY))
                {
                    if (plan.mWrite[getCellIndex(cells, cellX, cellY)])
                        result = plan.mMap.at(x, y);
                }
                else if (const float* const heights = findHeights(data, cells.mX + cellX, cells.mY + cellY))
                    result = heights[(y - cellY * sSteps) * Land::LAND_SIZE + x - cellX * sSteps];
            });
            return result;
        }

        LandNormalsColumn::DataType makeNormals(const Data& data, const HeightmapImport& plan, int cellX, int cellY)
        {
            LandNormalsColumn::DataType result;
            result.reserve(Land::LAND_NUM_VERTS * 3);
            const Heightmap& map = plan.mMap;
            for (int y = cellY * sSteps; y <= (cellY + 1) * sSteps; ++y)
            {
                for (int x = cellX * sSteps; x <= (cellX + 1) * sSteps; ++x)
                {
                    // Looking for the cell is only needed on the border.
                    const auto get = [&](int i, int j) -> std::optional<float> {
                        if (i > cellX * sSteps && i < (cellX + 1) * sSteps && j > cellY * sSteps
                            && j < (cellY + 1) * sSteps)
                            return map.at(i, j);
                        return findHeight(data, plan, i, j);
                    };
                    const auto normal
                        = getNormal(map.at(x, y), get(x - 1, y), get(x + 1, y), get(x, y - 1), get(x, y + 1));
                    for (signed char value : normal)
                        result.push_back(value);
                }
            }
            return result;
        }

        /// Restores land without heights on undo. Setting the old heights again would give it flat land.
        class RestoreLandCommand : public QUndoCommand
        {
        public:
            RestoreLandCommand(IdTable& landTable, const std::string& id)
                : mLandTable(landTable)
                , mId(id)
                , mOld(landTable.getRecord(id).clone())
            {
            }

            void redo() override {}

            void undo() override { mLandTable.setRecord(mId, mOld->clone()); }

        private:
            IdTable& mLandTable;
            std::string mId;
            std::unique_ptr<RecordBase> mOld;
        };

        /// Ends the macro after an exception too. Undo would not work any more with an open macro.
        class Macro
        {
        public:
            Macro(QUndoStack& undoStack, const QString& text)
                : mUndoStack(undoStack)
            {
                mUndoStack.beginMacro(text);
            }

            Macro(const Macro&) = delete;
            Macro& operator=(const Macro&) = delete;

            ~Macro() { mUndoStack.endMacro(); }

        private:
            QUndoStack& mUndoStack;
        };
    }

    Heightmap readHeightmap(const Data& data, const CellRectangle& cells)
    {
        Heightmap result(cells.mWidth, cells.mHeight);
        for (int cellY = 0; cellY < cells.mHeight; ++cellY)
        {
            for (int cellX = 0; cellX < cells.mWidth; ++cellX)
            {
                const float* const heights = findHeights(data, cells.mX + cellX, cells.mY + cellY);
                if (heights == nullptr)
                    continue;
                for (int y = 0; y < Land::LAND_SIZE; ++y)
                    for (int x = 0; x < Land::LAND_SIZE; ++x)
                        result.at(cellX * sSteps + x, cellY * sSteps + y) = heights[y * Land::LAND_SIZE + x];
            }
        }
        return result;
    }

    HeightmapImport prepareHeightmapImport(
        const Data& data, const CellRectangle& cells, Heightmap map, int blendDistance)
    {
        if (map.getCellsX() != cells.mWidth || map.getCellsY() != cells.mHeight)
            throw std::invalid_argument("The heightmap has another number of cells");
        if (cells.mWidth > sMaxHeightmapCells || cells.mHeight > sMaxHeightmapCells
            || cells.getCellCount() > sMaxHeightmapCells)
            throw std::invalid_argument("Too many cells");

        HeightmapImport result;
        result.mCells = cells;
        std::set<ESM::RefId> ids;
        std::vector<bool>& write = result.mWrite;

        for (float& height : map.getHeights())
            height = roundHeight(height);

        for (int y = 0; y < cells.mHeight; ++y)
        {
            for (int x = 0; x < cells.mWidth; ++x)
            {
                const CellCoordinates coordinates(cells.mX + x, cells.mY + y);
                const ESM::RefId id
                    = ESM::RefId::stringRefId(CellCoordinates::generateId(coordinates.getX(), coordinates.getY()));
                const bool hasHeights = findHeights(data, coordinates.getX(), coordinates.getY()) != nullptr;
                write.push_back(hasHeights || hasInnerHeights(map, x, y));
                if (hasHeights)
                    ++result.mModifiedCells;
                const int cell = data.getCells().searchId(id);
                if (cell != -1 && data.getCells().getRecord(cell).isDeleted())
                    result.mDeletedCells.push_back(coordinates);
            }
        }

        // Heights on the border of a cell only count when no other land has them.
        for (int y = 0; y < cells.mHeight; ++y)
        {
            for (int x = 0; x < cells.mWidth; ++x)
            {
                const std::size_t index = getCellIndex(cells, x, y);
                if (!write[index] && !isEmptySea(data, cells, write, map, x, y))
                    write[index] = true;
                if (write[index])
                    ids.insert(ESM::RefId::stringRefId(CellCoordinates::generateId(cells.mX + x, cells.mY + y)));
            }
        }
        const int written = static_cast<int>(std::count(write.begin(), write.end(), true));
        result.mNewCells = written - result.mModifiedCells;
        result.mSkippedCells = cells.getCellCount() - written;

        std::set<CellCoordinates> cracks;
        const std::vector<FixedVertex> fixed = findFixedVertices(data, cells, write, cracks);
        blend(map, fixed, std::clamp(blendDistance, 0, sMaxHeightmapBlendDistance));
        for (float& height : map.getHeights())
            height = roundHeight(height);

        const SlopeLimitResult limited = limitSlope(map, fixed, result.mWrite);
        result.mLimitedVertices = limited.mChangedVertices;
        for (const auto& [x, y] : limited.mTooSteepCells)
            cracks.emplace(cells.mX + x, cells.mY + y);
        result.mCrackedCells.assign(cracks.begin(), cracks.end());

        const RefCollection& references = data.getReferences();
        for (int i = 0; i < references.getSize(); ++i)
        {
            const Record<CellRef>& reference = references.getRecord(i);
            if (!reference.isDeleted() && ids.contains(reference.get().mCell))
                ++result.mObjects;
        }

        result.mMap = std::move(map);
        return result;
    }

    void importHeightmap(Data& data, QUndoStack& undoStack, const HeightmapImport& plan)
    {
        if (!plan.mDeletedCells.empty())
            throw std::invalid_argument("Cannot import heights into deleted cells");

        IdTable& landTable = dynamic_cast<IdTable&>(*data.getTableModel(UniversalId::Type_Lands));
        IdTable& textureTable = dynamic_cast<IdTable&>(*data.getTableModel(UniversalId::Type_LandTextures));
        IdTree& cellTable = dynamic_cast<IdTree&>(*data.getTableModel(UniversalId::Type_Cells));

        std::vector<std::pair<int, int>> cells;
        for (int y = 0; y < plan.mCells.mHeight; ++y)
            for (int x = 0; x < plan.mCells.mWidth; ++x)
                if (plan.mWrite[getCellIndex(plan.mCells, x, y)])
                    cells.emplace_back(x, y);
        if (cells.empty())
            return;

        const auto getId = [&](const std::pair<int, int>& cell) {
            return CellCoordinates::generateId(plan.mCells.mX + cell.first, plan.mCells.mY + cell.second);
        };

        // The normals need the heights around the map, so get them before anything changes.
        std::vector<LandNormalsColumn::DataType> normals;
        normals.reserve(cells.size());
        for (const auto& [x, y] : cells)
            normals.push_back(makeNormals(data, plan, x, y));

        const Macro macro(undoStack, QObject::tr("Import Heightmap"));

        // All land comes before the first cell. A view creates missing land when a cell appears, and a command that is
        // added while the macro is redone breaks the undo stack.
        for (const auto& cell : cells)
            if (data.getLand().searchId(ESM::RefId::stringRefId(getId(cell))) == -1)
                undoStack.push(new CreateCommand(landTable, getId(cell)));

        const int heightsColumn = landTable.findColumnIndex(Columns::ColumnId_LandHeightsIndex);
        const int normalsColumn = landTable.findColumnIndex(Columns::ColumnId_LandNormalsIndex);
        for (std::size_t i = 0; i < cells.size(); ++i)
        {
            const std::string id = getId(cells[i]);
            if (!data.getLand().getRecord(ESM::RefId::stringRefId(id)).get().isDataLoaded(Land::DATA_VHGT))
                undoStack.push(new RestoreLandCommand(landTable, id));
            importLandTextures(undoStack, landTable, textureTable, id);

            const std::vector<float> values = getCellHeights(plan.mMap, cells[i].first, cells[i].second);
            const LandHeightsColumn::DataType heights(values.begin(), values.end());
            undoStack.push(
                new ModifyCommand(landTable, landTable.getModelIndex(id, heightsColumn), QVariant::fromValue(heights)));
            undoStack.push(new ModifyCommand(
                landTable, landTable.getModelIndex(id, normalsColumn), QVariant::fromValue(normals[i])));
        }

        const int cellColumn = cellTable.findColumnIndex(Columns::ColumnId_Cell);
        const int interiorColumn = cellTable.findNestedColumnIndex(cellColumn, Columns::ColumnId_Interior);
        for (const auto& cell : cells)
        {
            const std::string id = getId(cell);
            if (data.getCells().searchId(ESM::RefId::stringRefId(id)) != -1)
                continue;
            auto command = std::make_unique<CreateCommand>(cellTable, id);
            command->addNestedValue(cellColumn, interiorColumn, false);
            undoStack.push(command.release());
        }
    }
}
