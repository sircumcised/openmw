#include "apps/opencs/model/world/collection.hpp"
#include "apps/opencs/model/world/columnimp.hpp"
#include "apps/opencs/model/world/columns.hpp"
#include "apps/opencs/model/world/commands.hpp"
#include "apps/opencs/model/world/data.hpp"
#include "apps/opencs/model/world/idcollection.hpp"
#include "apps/opencs/model/world/idtable.hpp"
#include "apps/opencs/model/world/land.hpp"
#include "apps/opencs/model/world/record.hpp"
#include "apps/opencs/model/world/universalid.hpp"

#include <components/esm3/esmreader.hpp>
#include <components/esm3/esmwriter.hpp>
#include <components/esm3/formatversion.hpp>
#include <components/esm3/loadland.hpp>
#include <components/esm3/loadltex.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gtest/gtest.h>

#include <QUndoStack>
#include <QVariant>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace CSMWorld
{
    namespace
    {
        const std::string sCell = "#0 0";

        // One cell of a base file, with the textures "mud" and "moss", and a third texture "ash" that it does not use
        struct CSMWorldLandTextureCommandsTest : ::testing::Test
        {
            Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            IdTable& mLands = dynamic_cast<IdTable&>(*mData.getTableModel(UniversalId::Type_Land));
            IdTable& mTextures = dynamic_cast<IdTable&>(*mData.getTableModel(UniversalId::Type_LandTextures));
            QUndoStack mUndoStack; // last, because the commands refer to the tables

            CSMWorldLandTextureCommandsTest()
            {
                loadBaseTexture("ash", 3);
                loadBaseTexture("mud", 7);
                loadBaseTexture("moss", 5);

                Land land;
                land.blank();
                land.mLandData->mTextures.fill(7 + 1);
                land.mLandData->mTextures[1] = 5 + 1;
                mData.getLand().appendRecord(
                    std::make_unique<Record<Land>>(Record<Land>(RecordBase::State_BaseOnly, &land)));
            }

            void loadBaseTexture(const std::string& id, std::uint32_t index)
            {
                ESM::LandTexture texture;
                texture.mId = ESM::RefId::stringRefId(id);
                texture.mTexture = id + ".dds";
                texture.mIndex = index;

                auto stream = std::make_unique<std::stringstream>();
                ESM::ESMWriter writer;
                writer.setFormatVersion(ESM::CurrentSaveGameFormatVersion);
                writer.save(*stream);
                writer.startRecord(ESM::REC_LTEX);
                texture.save(writer);
                writer.endRecord(ESM::REC_LTEX);

                ESM::ESMReader reader;
                reader.open(std::move(stream), "test");
                reader.setIndex(0);
                reader.getRecName();
                reader.getRecHeader();
                mData.getLandTextures().load(reader, true);
            }

            const Land& getLand() { return mData.getLand().getRecord(ESM::RefId::stringRefId(sCell)).get(); }

            // The texture that the renderer finds for a square of the cell
            std::string getTexture(std::size_t square)
            {
                const std::uint16_t index = getLand().getLandData()->mTextures[square];
                if (index == 0)
                    return "default";
                const std::string* texture = mData.getLandTextures().getLandTexture(
                    static_cast<std::uint16_t>(index - 1), getLand().getPlugin());
                return texture == nullptr ? "missing" : *texture;
            }

            std::vector<std::string> getTextures() { return { getTexture(0), getTexture(1), getTexture(2) }; }

            void importTextures() { importLandTextures(mUndoStack, mLands, mTextures, sCell); }

            void touchLand() { mUndoStack.push(new TouchLandCommand(mLands, mTextures, sCell)); }

            void paintColour()
            {
                const QModelIndex index
                    = mLands.getModelIndex(sCell, mLands.findColumnIndex(Columns::ColumnId_LandColoursIndex));
                auto colours = mLands.data(index).value<LandColoursColumn::DataType>();
                colours[0] = 1;
                mUndoStack.push(new ModifyCommand(mLands, index, QVariant::fromValue(colours)));
            }

            // As in TerrainTextureMode
            void paintAsh(std::size_t square)
            {
                mUndoStack.beginMacro("Edit texture records");
                importTextures();
                const QModelIndex index
                    = mLands.getModelIndex(sCell, mLands.findColumnIndex(Columns::ColumnId_LandTexturesIndex));
                auto textures = mLands.data(index).value<LandTexturesColumn::DataType>();
                textures[static_cast<int>(square)] = static_cast<std::uint16_t>(
                    mData.getLandTextures().getRecord(ESM::RefId::stringRefId("ash")).get().mIndex + 1);
                mUndoStack.push(new ModifyCommand(mLands, index, QVariant::fromValue(textures)));
                mUndoStack.endMacro();
            }
        };

        using Textures = std::vector<std::string>;

        TEST_F(CSMWorldLandTextureCommandsTest, touchMovesTheTexturesToTheCurrentPlugin)
        {
            ASSERT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));
            touchLand();
            EXPECT_EQ(getLand().getPlugin(), -1);
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));
        }

        TEST_F(CSMWorldLandTextureCommandsTest, touchAlsoWorksOnLandModifiedBefore)
        {
            paintColour();
            ASSERT_TRUE(mData.getLand().getRecord(ESM::RefId::stringRefId(sCell)).isModified());

            touchLand();
            EXPECT_EQ(getLand().getPlugin(), -1);
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));

            touchLand();
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));
        }

        TEST_F(CSMWorldLandTextureCommandsTest, importIsDoneOnce)
        {
            importTextures();
            EXPECT_EQ(mUndoStack.count(), 1);
            EXPECT_EQ(getLand().getPlugin(), -1);
            importTextures();
            EXPECT_EQ(mUndoStack.count(), 1);
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));
        }

        TEST_F(CSMWorldLandTextureCommandsTest, importRepeatsForRevertedTexture)
        {
            const auto isModified = [&](const std::string& id) {
                return mData.getLandTextures().getRecord(ESM::RefId::stringRefId(id)).isModified();
            };
            importTextures();
            mUndoStack.push(new RevertCommand(mTextures, "mud"));
            ASSERT_FALSE(isModified("mud"));

            importTextures();
            EXPECT_TRUE(isModified("mud"));
            EXPECT_TRUE(isModified("moss"));
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));
        }

        TEST_F(CSMWorldLandTextureCommandsTest, importRepeatsForNewIndexOfTexture)
        {
            const auto getIndex = [&] {
                return mData.getLandTextures().getRecord(ESM::RefId::stringRefId("mud")).get().mIndex;
            };
            importTextures();
            const auto oldIndex = getIndex();
            mUndoStack.push(new RevertCommand(mTextures, "mud"));
            mUndoStack.push(new TouchCommand(mTextures, "mud"));
            ASSERT_NE(getIndex(), oldIndex);

            importTextures();
            EXPECT_EQ(getLand().getLandData()->mTextures[0], getIndex() + 1);
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));
        }

        TEST_F(CSMWorldLandTextureCommandsTest, importRestoresDeletedLand)
        {
            const auto getState = [&] { return mData.getLand().getRecord(ESM::RefId::stringRefId(sCell)).mState; };
            mUndoStack.push(new DeleteCommand(mLands, sCell));
            ASSERT_EQ(getState(), RecordBase::State_Deleted);

            importTextures();
            EXPECT_EQ(getState(), RecordBase::State_Modified);
            EXPECT_EQ(getLand().getPlugin(), -1);
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));

            while (mUndoStack.index() > 1)
                mUndoStack.undo();
            EXPECT_EQ(getState(), RecordBase::State_Deleted);
        }

        TEST_F(CSMWorldLandTextureCommandsTest, paintingAfterColoursKeepsTheOtherTextures)
        {
            mUndoStack.push(new TouchCommand(mTextures, "ash")); // as when the brush gets its texture
            paintColour();
            paintColour();
            paintAsh(2);
            const Textures painted{ "mud.dds", "moss.dds", "ash.dds" };
            EXPECT_EQ(getTextures(), painted);

            mUndoStack.undo();
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));

            mUndoStack.redo();
            EXPECT_EQ(getTextures(), painted);

            while (mUndoStack.canUndo())
                mUndoStack.undo();
            EXPECT_FALSE(mData.getLand().getRecord(ESM::RefId::stringRefId(sCell)).isModified());
            EXPECT_EQ(getLand().getPlugin(), 0);
            EXPECT_EQ(getTextures(), (Textures{ "mud.dds", "moss.dds", "mud.dds" }));

            while (mUndoStack.canRedo())
                mUndoStack.redo();
            EXPECT_EQ(getTextures(), painted);
        }
    }
}
