#include "apps/opencs/model/doc/messages.hpp"
#include "apps/opencs/model/tools/resultscriptcheck.hpp"
#include "apps/opencs/model/tools/scriptcompiler.hpp"
#include "apps/opencs/model/world/cell.hpp"
#include "apps/opencs/model/world/columns.hpp"
#include "apps/opencs/model/world/data.hpp"
#include "apps/opencs/model/world/idcollection.hpp"
#include "apps/opencs/model/world/info.hpp"
#include "apps/opencs/model/world/infocollection.hpp"
#include "apps/opencs/model/world/record.hpp"
#include "apps/opencs/model/world/refidcollection.hpp"
#include "apps/opencs/model/world/scriptarguments.hpp"
#include "apps/opencs/model/world/scriptcontext.hpp"
#include "apps/opencs/model/world/universalid.hpp"

#include <components/compiler/extensions.hpp>
#include <components/compiler/extensions0.hpp>
#include <components/compiler/locals.hpp>
#include <components/esm3/loaddial.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadregn.hpp>
#include <components/esm3/loadscpt.hpp>
#include <components/esm3/loadsoun.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <QString>
#include <QVariant>

#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace CSMTools
{
    namespace
    {
        using CSMWorld::RecordBase;
        using CSMWorld::UniversalId;
        using testing::ElementsAre;
        using testing::IsEmpty;

        struct CSMToolsScriptCompilerTest : ::testing::Test
        {
            CSMWorld::Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            Compiler::Extensions mExtensions;
            CSMWorld::ScriptContext mContext{ mData };

            CSMToolsScriptCompilerTest()
            {
                Compiler::registerExtensions(mExtensions);
                mContext.setExtensions(&mExtensions);
                mContext.setCheckIds(true);

                addObject("sword", UniversalId::Type_Weapon);
                addObject("loot", UniversalId::Type_ItemLevelledList);
                addObject("guard", UniversalId::Type_Npc);
                addObject("rat", UniversalId::Type_Creature);
                addObject("rats", UniversalId::Type_CreatureLevelledList);
                addObject("door", UniversalId::Type_Door);
                addObject("broken sword", UniversalId::Type_Weapon);
                setDeleted(mData.getReferenceables(), "broken sword");

                add(mData.getSpells(), "fireball");
                add(mData.getSpells(), "old spell");
                setDeleted(mData.getSpells(), "old spell");
                add(mData.getEnchantments(), "flame");
                add(mData.getSounds(), "bell");
                add(mData.getFactions(), "guild");
                add(mData.getJournals(), "quest");
                add(mData.getTopics(), "rumors");
                add(mData.getRegions(), "coast").mName = "The Coast";
                CSMWorld::Cell& interior = add(mData.getCells(), "Balmora, Inn");
                interior.mName = "Balmora, Inn";
                interior.mData.mFlags |= ESM::Cell::Interior;
                ESM::GameSetting& defaultName = add(mData.getGmsts(), "sDefaultCellname");
                defaultName.mValue.setType(ESM::VT_String);
                defaultName.mValue.setString("Wilderness");
                add(mData.getCells(), "#1 2").mName = "Seyda Neen";
                addScript("helper", "begin helper\nshort count\nend\n");
            }

            template <class T>
            T& add(CSMWorld::IdCollection<T>& collection, const std::string& id)
            {
                const ESM::RefId refId = ESM::RefId::stringRefId(id);
                collection.appendBlankRecord(refId, UniversalId::Type_None);
                return const_cast<CSMWorld::Record<T>&>(collection.getRecord(refId)).get();
            }

            void addObject(const std::string& id, UniversalId::Type type)
            {
                mData.getReferenceables().appendBlankRecord(ESM::RefId::stringRefId(id), type);
            }

            void addScript(const std::string& id, const std::string& text)
            {
                add(mData.getScripts(), id).mScriptText = text;
            }

            void setScript(const std::string& object, const std::string& script)
            {
                CSMWorld::RefIdCollection& objects = mData.getReferenceables();
                objects.setData(objects.searchId(ESM::RefId::stringRefId(object)),
                    objects.findColumnIndex(CSMWorld::Columns::ColumnId_Script), QString::fromStdString(script));
            }

            void setDeleted(CSMWorld::CollectionBase& collection, const std::string& id)
            {
                collection.setData(collection.searchId(ESM::RefId::stringRefId(id)),
                    collection.findColumnIndex(CSMWorld::Columns::ColumnId_Modification),
                    static_cast<int>(RecordBase::State_Deleted));
            }

            static std::vector<std::string> describeAll(const std::vector<ScriptMessage>& messages)
            {
                std::vector<std::string> result;
                for (const ScriptMessage& message : messages)
                    result.push_back((message.mSeverity == CSMDoc::Message::Severity_Warning ? "W " : "E ")
                        + std::to_string(message.mLine + 1) + " " + message.mText);
                return result;
            }

            // Compiles lines, the first of which is line 2 of the script.
            std::vector<std::string> compileLines(const std::string& lines, int warningsMode = 1)
            {
                return describeAll(compileScript("begin test\n" + lines + "\nend test\n", mContext, warningsMode));
            }

            std::vector<std::string> compileResult(const std::string& text, const std::string& actor)
            {
                CSMWorld::ScriptContext context(mData);
                context.setExtensions(&mExtensions);
                context.setCheckIds(true);
                context.setDialogue(true);
                Compiler::Locals actorLocals = context.getActorLocals();
                return describeAll(compileResultScript(
                    text, actor.empty() ? ESM::RefId() : ESM::RefId::stringRefId(actor), context, actorLocals, 1));
            }
        };

        TEST_F(CSMToolsScriptCompilerTest, everyArgumentInTheTableShouldBeText)
        {
            for (const CSMWorld::ScriptArgument& argument : CSMWorld::getScriptArguments())
            {
                SCOPED_TRACE(argument.mCommand);
                const int keyword = mExtensions.searchKeyword(std::string(argument.mCommand));
                ASSERT_NE(keyword, 0);
                std::string arguments;
                char returnType;
                bool isExplicit = false;
                ASSERT_TRUE(mExtensions.isInstruction(keyword, arguments, isExplicit)
                    || mExtensions.isFunction(keyword, returnType, arguments, isExplicit));
                std::erase(arguments, '/');
                ASSERT_LT(argument.mIndex, static_cast<int>(arguments.size()));
                EXPECT_THAT(arguments[argument.mIndex], testing::AnyOf('c', 'S'));
            }
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldAcceptExistingIds)
        {
            EXPECT_THAT(compileLines("AddItem \"Sword\" 1\n"
                                     "AddItem loot 1\n"
                                     "player->AddSpell, fireball\n"
                                     "if ( guard->GetSpellEffects flame == 1 )\n"
                                     "  StartScript helper\n"
                                     "endif\n"
                                     "PlaySound bell\n"
                                     "Journal quest 10\n"
                                     "AddTopic rumors\n"
                                     "AiFollow player 0 0 0 0\n"
                                     "StartCombat rat\n"
                                     "PCJoinFaction guild\n"
                                     "PCJoinFaction\n"
                                     "ChangeWeather coast 1\n"
                                     "AddToLevCreature rats rat 1\n"
                                     "AddToLevItem loot sword 1\n"
                                     "AddSoulGem rat sword\n"
                                     "helper->GetDisabled"),
                IsEmpty());
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldAcceptNamesOfCellsAndRegions)
        {
            EXPECT_THAT(compileLines("PositionCell 0 0 0 0 \"balmora, inn\"\n"
                                     "PositionCell 0 0 0 0 \"Seyda Neen\"\n"
                                     "PositionCell 0 0 0 0 \"The Coast\"\n"
                                     "PositionCell 0 0 0 0 coast\n"
                                     "COC \"3,-4\"\n"
                                     "PositionCell 0 0 0 0 wilderness\n"
                                     "ShowMap Seyda\n"
                                     "if ( GetPCCell balmora == 1 )\n"
                                     "endif\n"
                                     "AiFollowCell player \"Balmora, Inn\" 0 0 0 0"),
                IsEmpty());
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldReportMissingIds)
        {
            EXPECT_THAT(compileLines("AddItem axe 1\n"
                                     "PositionCell 0 0 0 0 \"Balmora\"\n"
                                     "AiFollowCell player \"Seyda Neen\" 0 0 0 0\n"
                                     "if ( GetItemCount axe > 0 )\n"
                                     "endif\n"
                                     "if ( GetJournalIndex other > 0 )\n"
                                     "endif"),
                ElementsAre("E 2 Item 'axe' does not exist (axe)", "E 3 Cell 'Balmora' does not exist (\"Balmora\")",
                    "E 4 Interior cell 'Seyda Neen' does not exist (\"Seyda Neen\")",
                    "W 5 Item 'axe' does not exist (axe)", "W 7 Journal 'other' does not exist (other)"));
        }

        TEST_F(CSMToolsScriptCompilerTest, showMapShouldNeedAnExteriorCell)
        {
            EXPECT_THAT(compileLines("ShowMap Balmora\nShowMap \"The Coast\"\nShowMap \"\""),
                ElementsAre("W 2 Exterior cell 'Balmora' does not exist (Balmora)",
                    "W 3 Exterior cell 'The Coast' does not exist (\"The Coast\")",
                    "W 4 Exterior cell '' does not exist (\"\")"));
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldReportEveryTypeOfMissingId)
        {
            const std::vector<std::pair<std::string, std::string>> commands = {
                { "AddSpell x", "Spell" },
                { "RemoveSpellEffects x", "Spell" },
                { "StartScript x", "Script" },
                { "PlaySound x", "Sound" },
                { "Journal x 1", "Journal" },
                { "AddTopic x", "Topic" },
                { "StartCombat x", "Actor" },
                { "COC x", "Cell" },
                { "PlaceAtPC x 1 1 1", "Object" },
                { "PCJoinFaction x", "Faction" },
                { "ChangeWeather x 1", "Region" },
                { "AddToLevCreature x rat 1", "Levelled creature list" },
                { "AddToLevCreature rats x 1", "Creature" },
                { "AddToLevItem x sword 1", "Levelled item list" },
                { "AddToLevItem loot x 1", "Item" },
                { "AddSoulGem x sword", "Creature" },
                { "if ( GetRace x == 1 )\nendif", "Race" },
            };
            for (const auto& [command, type] : commands)
            {
                SCOPED_TRACE(command);
                const std::vector<std::string> messages = compileLines(command);
                ASSERT_EQ(messages.size(), 1);
                EXPECT_THAT(messages[0], testing::HasSubstr("2 " + type + " 'x' does not exist"));
            }
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldReportDeletedIdsAndWrongTypes)
        {
            EXPECT_THAT(compileLines("AddItem \"broken sword\" 1\n"
                                     "AddSpell \"old spell\"\n"
                                     "AddItem door 1\n"
                                     "StartCombat door"),
                ElementsAre("E 2 Item 'broken sword' is deleted (\"broken sword\")",
                    "E 3 Spell 'old spell' is deleted (\"old spell\")",
                    "E 4 Object 'door' has the wrong type, expected: item (door)",
                    "E 5 Object 'door' has the wrong type, expected: actor (door)"));
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldReportReferencesToOtherRecords)
        {
            EXPECT_THAT(compileLines("bell->Disable\n"
                                     "\"broken sword\"->Disable\n"
                                     "if ( bell->GetDisabled == 1 )\n"
                                     "endif\n"
                                     "door->Disable"),
                ElementsAre("E 2 Reference 'bell' is neither an object nor a script (bell)",
                    "E 3 Reference 'broken sword' is deleted (\"broken sword\")",
                    "E 4 Reference 'bell' is neither an object nor a script (bell)"));
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldNotCheckIdsWhenSwitchedOff)
        {
            mContext.setCheckIds(false);
            EXPECT_THAT(compileLines("AddItem axe 1\nbell->Disable"), IsEmpty());
        }

        TEST_F(CSMToolsScriptCompilerTest, warningsModeShouldApplyToHarmlessCommands)
        {
            const std::string text = "if ( GetItemCount axe > 0 )\nendif";
            EXPECT_THAT(compileLines(text, 0), IsEmpty());
            EXPECT_THAT(compileLines(text, 2), ElementsAre("E 2 Item 'axe' does not exist (axe)"));
        }

        TEST_F(CSMToolsScriptCompilerTest, invalidateIdsShouldForgetCellNames)
        {
            const std::string text = "PositionCell 0 0 0 0 \"New Town\"";
            EXPECT_EQ(compileLines(text).size(), 1);
            add(mData.getCells(), "#5 5").mName = "New Town";
            mContext.invalidateIds();
            EXPECT_THAT(compileLines(text), IsEmpty());
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldReportSeveralErrorsOnce)
        {
            const std::vector<ScriptMessage> messages = compileScript("begin test\n"
                                                                      "AddItem axe 1\n"
                                                                      "AddItem \"sword\" )\n"
                                                                      "AddItem axe 2\n"
                                                                      "set\n"
                                                                      "AddItem axe 3\n"
                                                                      "end\n",
                mContext, 1);
            std::vector<int> lines;
            for (const ScriptMessage& message : messages)
                lines.push_back(message.mLine + 1);
            EXPECT_THAT(lines, ElementsAre(2, 3, 4, 5, 6));
        }

        TEST_F(CSMToolsScriptCompilerTest, missingArgumentShouldBelongToItsLine)
        {
            const std::vector<ScriptMessage> messages
                = compileScript("begin test\nAddItem\nAddItem sword 1\nend\n", mContext, 1);
            ASSERT_EQ(messages.size(), 1);
            EXPECT_EQ(messages[0].mLine, 1);
            EXPECT_EQ(messages[0].mColumn, 0);
        }

        TEST_F(CSMToolsScriptCompilerTest, wrongConditionShouldKeepTheBlock)
        {
            for (const std::string block : { "if", "while" })
            {
                SCOPED_TRACE(block);
                const std::vector<ScriptMessage> messages = compileScript("begin test\n" + block
                        + " ( == 1 )\nAddItem axe 1\nend" + block + "\nAddItem axe 1\nend\n",
                    mContext, 1);
                std::vector<int> lines;
                for (const ScriptMessage& message : messages)
                    lines.push_back(message.mLine + 1);
                EXPECT_THAT(lines, ElementsAre(2, 3, 5));
            }
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldStopWhereTheRestLosesItsMeaning)
        {
            EXPECT_EQ(compileLines("if ( 1 == 1 )\nenfid").size(), 1);
            EXPECT_EQ(compileLines("shrt count\nset count to 1").size(), 1);
            EXPECT_EQ(compileLines("whlie ( 1 == 1 )\nendwhile").size(), 1);
        }

        TEST_F(CSMToolsScriptCompilerTest, missingParenthesisShouldNotHideOtherErrors)
        {
            EXPECT_THAT(compileLines("if ( 1 == 1\nAddItem axe 1\nendif\nAddItem axe 2"),
                ElementsAre("E 2 Missing ) in expression (1)", "E 3 Item 'axe' does not exist (axe)",
                    "E 5 Item 'axe' does not exist (axe)"));
        }

        TEST_F(CSMToolsScriptCompilerTest, missingExpressionShouldBelongToItsLine)
        {
            const std::vector<ScriptMessage> messages
                = compileScript("begin test\nshort x\nset x to 1\nset x to\nend\n", mContext, 1);
            ASSERT_EQ(messages.size(), 1);
            EXPECT_EQ(messages[0].mLine, 3);
        }

        TEST_F(CSMToolsScriptCompilerTest, openStringShouldNotCauseErrorsOnOtherLines)
        {
            const std::vector<ScriptMessage> messages = compileScript("begin test\n"
                                                                      "MessageBox \"hi\"\n"
                                                                      "AddItem \"sword 1\n"
                                                                      "AddItem \"sword\" 1\n"
                                                                      "AddItem \"sword\" 2\n"
                                                                      "AddItem \"sword\" 3\n"
                                                                      "end\n",
                mContext, 1);
            ASSERT_FALSE(messages.empty());
            // The open text ends in the next line and the text after it in the line below.
            for (const ScriptMessage& message : messages)
                EXPECT_LE(message.mLine, 4) << message.mText;
        }

        TEST_F(CSMToolsScriptCompilerTest, columnShouldCountCharacters)
        {
            const std::vector<ScriptMessage> messages
                = compileScript("begin test\nAddItem \"\xd0\xbc\xd0\xb5\xd1\x87\" 1\nend\n", mContext, 1);
            ASSERT_EQ(messages.size(), 1);
            EXPECT_EQ(messages[0].mColumn, 8);
        }

        TEST_F(CSMToolsScriptCompilerTest, shouldLimitTheNumberOfErrors)
        {
            std::string lines;
            for (int i = 0; i < 20; ++i)
                lines += "set\n";
            EXPECT_EQ(compileLines(lines).size(), 10);
        }

        TEST_F(CSMToolsScriptCompilerTest, resultShouldKnowTheLocalsOfItsActor)
        {
            addScript("guardScript", "begin guardScript\nshort angry\nend\n");
            addScript("ratScript", "begin ratScript\nfloat hungry\nend\n");
            setScript("guard", "guardScript");
            setScript("rat", "ratScript");

            // The last line has no line break.
            EXPECT_THAT(compileResult("Goodbye\nset angry to 1", "guard"), IsEmpty());
            EXPECT_THAT(compileResult("set angry to 1\nset hungry to 1", ""), IsEmpty());
            EXPECT_THAT(compileResult("set angry to 1\nset hungry to 1", "guard"),
                ElementsAre("W 2 Unknown variable (to)"));
        }

        TEST_F(CSMToolsScriptCompilerTest, resultStageShouldSkipDeletedRecordsAndTopics)
        {
            add(mData.getTopics(), "secrets");
            setDeleted(mData.getTopics(), "secrets");
            const auto addInfo = [&](const std::string& id, const std::string& topic, RecordBase::State state) {
                CSMWorld::Info info;
                info.blank();
                info.mId = ESM::RefId::stringRefId(topic + "#" + id);
                info.mOriginalId = ESM::RefId::stringRefId(id);
                info.mTopicId = ESM::RefId::stringRefId(topic);
                info.mResultScript = "set";
                auto record = std::make_unique<CSMWorld::Record<CSMWorld::Info>>();
                record->mState = state;
                record->mBase = info;
                record->mModified = info;
                mData.getTopicInfos().appendRecord(std::move(record));
            };
            addInfo("1", "rumors", RecordBase::State_ModifiedOnly);
            addInfo("2", "rumors", RecordBase::State_Deleted);
            addInfo("3", "secrets", RecordBase::State_ModifiedOnly);

            ResultScriptCheckStage stage(mData);
            CSMDoc::Messages messages(CSMDoc::Message::Severity_Error);
            for (int i = 0; i < mData.getTopicInfos().getSize(); ++i)
                stage.perform(i, messages);

            ASSERT_EQ(std::distance(messages.begin(), messages.end()), 1);
            EXPECT_EQ(messages.begin()->mId.getId(), "rumors#1");
            EXPECT_THAT(messages.begin()->mMessage, testing::StartsWith("Result script: "));
            EXPECT_EQ(messages.begin()->mSeverity, CSMDoc::Message::Severity_Error);
        }

        TEST_F(CSMToolsScriptCompilerTest, resultShouldReportMissingIdsAndDeclarations)
        {
            EXPECT_THAT(compileResult("AddItem axe 1", "guard"), ElementsAre("E 1 Item 'axe' does not exist (axe)"));
            EXPECT_THAT(compileResult("AddItem axe 1", "nobody"), ElementsAre("E 1 Item 'axe' does not exist (axe)"));
            EXPECT_THAT(compileResult("short count", "guard"),
                ElementsAre("E 1 Local variables cannot be declared in this context (short)"));
        }
    }
}
