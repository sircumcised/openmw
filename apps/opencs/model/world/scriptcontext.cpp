#include "scriptcontext.hpp"

#include <algorithm>
#include <charconv>
#include <sstream>
#include <type_traits>
#include <vector>

#include <apps/opencs/model/world/cell.hpp>
#include <apps/opencs/model/world/columns.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/record.hpp>
#include <apps/opencs/model/world/refidcollection.hpp>
#include <apps/opencs/model/world/refiddata.hpp>
#include <apps/opencs/model/world/universalid.hpp>

#include <components/compiler/errorhandler.hpp>
#include <components/compiler/exception.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/nullerrorhandler.hpp>
#include <components/compiler/quickfileparser.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/tokenloc.hpp>
#include <components/esm3/loaddial.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadglob.hpp>
#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadregn.hpp>
#include <components/esm3/loadscpt.hpp>
#include <components/esm3/loadsoun.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/variant.hpp>
#include <components/misc/strings/lower.hpp>

#include "data.hpp"
#include "scriptarguments.hpp"

namespace
{
    using Type = CSMWorld::UniversalId::Type;

    enum class IdState
    {
        Valid,
        Missing,
        Deleted,
        WrongType,
    };

    template <class Collection>
    IdState getState(const Collection& collection, const ESM::RefId& id)
    {
        const int index = collection.searchId(id);
        if (index == -1)
            return IdState::Missing;
        return collection.getRecord(index).isDeleted() ? IdState::Deleted : IdState::Valid;
    }

    bool isActor(Type type)
    {
        return type == Type::Type_Npc || type == Type::Type_Creature;
    }

    bool isItem(Type type)
    {
        switch (type)
        {
            case Type::Type_Potion:
            case Type::Type_Apparatus:
            case Type::Type_Armor:
            case Type::Type_Book:
            case Type::Type_Clothing:
            case Type::Type_Ingredient:
            case Type::Type_Light:
            case Type::Type_Lockpick:
            case Type::Type_Miscellaneous:
            case Type::Type_Probe:
            case Type::Type_Repair:
            case Type::Type_Weapon:
            case Type::Type_ItemLevelledList:
                return true;
            default:
                return false;
        }
    }

    /// \param accept Function that decides whether a type of referenceable is right
    IdState getObjectState(const CSMWorld::Data& data, const ESM::RefId& id, auto&& accept)
    {
        if (id == "player") // always exists in the game
            return accept(Type::Type_Npc) ? IdState::Valid : IdState::WrongType;
        const CSMWorld::RefIdData& objects = data.getReferenceables().getDataSet();
        const CSMWorld::RefIdData::LocalIndex index = objects.searchId(id);
        if (index.first == -1)
            return IdState::Missing;
        if (objects.getRecord(index).isDeleted())
            return IdState::Deleted;
        return accept(index.second) ? IdState::Valid : IdState::WrongType;
    }

    /// Recognizes "x,y" like the command COC in the game, which ignores text after a number.
    bool isCoordinates(std::string_view value)
    {
        const std::size_t comma = value.find(',');
        if (comma == std::string_view::npos)
            return false;
        const char* const end = value.data() + value.size();
        int number;
        return std::from_chars(value.data(), value.data() + comma, number).ec == std::errc()
            && std::from_chars(value.data() + comma + 1, end, number).ec == std::errc();
    }
}

CSMWorld::ScriptContext::ScriptContext(const Data& data)
    : mData(data)
    , mIdsUpdated(false)
{
}

bool CSMWorld::ScriptContext::canDeclareLocals() const
{
    return !mDialogue;
}

char CSMWorld::ScriptContext::getGlobalType(const std::string& name) const
{
    const int index = mData.getGlobals().searchId(ESM::RefId::stringRefId(name));

    if (index != -1)
    {
        switch (mData.getGlobals().getRecord(index).get().mValue.getType())
        {
            case ESM::VT_Short:
                return 's';
            case ESM::VT_Long:
                return 'l';
            case ESM::VT_Float:
                return 'f';

            default:
                return ' ';
        }
    }

    return ' ';
}

std::pair<char, bool> CSMWorld::ScriptContext::getMemberType(const std::string& name, const ESM::RefId& id) const
{
    ESM::RefId id2 = id;

    int index = mData.getScripts().searchId(id2);
    bool reference = false;

    if (index == -1)
    {
        // ID is not a script ID. Search for a matching referenceable instead.
        index = mData.getReferenceables().searchId(id2);

        if (index != -1)
        {
            // Referenceable found.
            id2 = getScript(index);

            if (!id2.empty())
            {
                // Referenceable has a script -> use it.
                index = mData.getScripts().searchId(id2);
                reference = true;
            }
        }
    }

    if (index == -1)
        return std::make_pair(' ', false);

    const Compiler::Locals* const locals = getLocals(id2);
    if (locals == nullptr)
        return std::make_pair(' ', false);

    return std::make_pair(locals->getType(Misc::StringUtils::lowerCase(name)), reference);
}

ESM::RefId CSMWorld::ScriptContext::getScript(int referenceable) const
{
    const int column = mData.getReferenceables().findColumnIndex(Columns::ColumnId_Script);
    return ESM::RefId::stringRefId(
        mData.getReferenceables().getData(referenceable, column).toString().toUtf8().constData());
}

const Compiler::Locals* CSMWorld::ScriptContext::getLocals(const ESM::RefId& script) const
{
    const int index = mData.getScripts().searchId(script);
    if (index == -1)
        return nullptr;

    auto iter = mLocals.find(script);

    if (iter == mLocals.end())
    {
        Compiler::Locals locals;

        try
        {
            Compiler::NullErrorHandler errorHandler;
            std::istringstream stream(mData.getScripts().getRecord(index).get().mScriptText);
            Compiler::QuickFileParser parser(errorHandler, *this, locals);
            Compiler::Scanner scanner(errorHandler, stream, getExtensions());
            scanner.scan(parser);
        }
        catch (const Compiler::SourceException&)
        {
            // An error in that script is reported when it is compiled. The declarations before the error count.
        }

        iter = mLocals.emplace(script, std::move(locals)).first;
    }

    return &iter->second;
}

std::optional<Compiler::Locals> CSMWorld::ScriptContext::getObjectLocals(const ESM::RefId& object) const
{
    const int index = mData.getReferenceables().searchId(object);
    if (index == -1)
        return std::nullopt;
    const Compiler::Locals* const locals = getLocals(getScript(index));
    return locals == nullptr ? Compiler::Locals() : *locals;
}

Compiler::Locals CSMWorld::ScriptContext::getActorLocals() const
{
    const RefIdData& objects = mData.getReferenceables().getDataSet();
    std::set<ESM::RefId> scripts;
    for (int i = 0; i < mData.getReferenceables().getSize(); ++i)
        if (isActor(objects.globalToLocalIndex(i).second))
            scripts.insert(getScript(i));

    Compiler::Locals result;
    std::set<std::string> names;
    for (const ESM::RefId& script : scripts)
    {
        const Compiler::Locals* const locals = getLocals(script);
        if (locals == nullptr)
            continue;
        for (const char type : { 's', 'l', 'f' })
            for (const std::string& name : locals->get(type))
                if (names.insert(name).second)
                    result.declare(type, name);
    }
    return result;
}

void CSMWorld::ScriptContext::updateCellNames() const
{
    if (mCellNamesUpdated)
        return;

    mCellNames.clear();
    mExteriorCellNames.clear();
    const auto insert = [this](std::string_view name) {
        if (!name.empty())
            mCellNames.insert(Misc::StringUtils::lowerCase(name));
    };

    const auto& cells = mData.getCells();
    for (int i = 0; i < cells.getSize(); ++i)
    {
        if (cells.getRecord(i).isDeleted())
            continue;
        const Cell& cell = cells.getRecord(i).get();
        insert(cell.mName);
        if (cell.isExterior() && !cell.mName.empty())
            mExteriorCellNames.insert(Misc::StringUtils::lowerCase(cell.mName));
    }

    // The game uses the name of the region for an exterior cell without a name.
    const auto& regions = mData.getRegions();
    for (int i = 0; i < regions.getSize(); ++i)
    {
        if (regions.getRecord(i).isDeleted())
            continue;
        insert(regions.getRecord(i).get().mName);
        insert(regions.getId(i).getRefIdString());
    }

    const int defaultName = mData.getGmsts().searchId(ESM::RefId::stringRefId("sDefaultCellname"));
    if (defaultName != -1 && !mData.getGmsts().getRecord(defaultName).isDeleted())
    {
        const ESM::Variant& value = mData.getGmsts().getRecord(defaultName).get().mValue;
        if (value.getType() == ESM::VT_String)
            insert(value.getString());
    }

    mCellNamesUpdated = true;
}

std::string CSMWorld::ScriptContext::findProblem(ScriptIdType type, const std::string& value) const
{
    const ESM::RefId id = ESM::RefId::stringRefId(value);
    IdState state = IdState::Missing;
    std::string_view name;

    const auto findCell = [&](const std::set<std::string, std::less<>>& names, bool prefix) {
        updateCellNames();
        const std::string lower = Misc::StringUtils::lowerCase(value);
        const auto it = names.lower_bound(lower);
        if (it != names.end() && (prefix ? it->starts_with(lower) : *it == lower))
            return IdState::Valid;
        return IdState::Missing;
    };

    switch (type)
    {
        case ScriptIdType::Item:
            name = "Item";
            state = getObjectState(mData, id, isItem);
            break;
        case ScriptIdType::Spell:
            name = "Spell";
            state = getState(mData.getSpells(), id);
            break;
        case ScriptIdType::SpellSource:
            name = "Spell";
            state = getState(mData.getSpells(), id);
            if (state != IdState::Valid && getState(mData.getEnchantments(), id) == IdState::Valid)
                state = IdState::Valid;
            if (state != IdState::Valid && getObjectState(mData, id, isItem) == IdState::Valid)
                state = IdState::Valid;
            break;
        case ScriptIdType::Script:
            name = "Script";
            state = getState(mData.getScripts(), id);
            break;
        case ScriptIdType::Sound:
            name = "Sound";
            state = getState(mData.getSounds(), id);
            break;
        case ScriptIdType::Journal:
            name = "Journal";
            state = getState(mData.getJournals(), id);
            break;
        case ScriptIdType::Topic:
            name = "Topic";
            state = getState(mData.getTopics(), id);
            break;
        case ScriptIdType::Actor:
            name = "Actor";
            state = getObjectState(mData, id, isActor);
            break;
        case ScriptIdType::Cell:
            name = "Cell";
            state = findCell(mCellNames, false);
            break;
        case ScriptIdType::CellOrCoordinates:
            name = "Cell";
            state = isCoordinates(value) ? IdState::Valid : findCell(mCellNames, false);
            break;
        case ScriptIdType::InteriorCell:
            name = "Interior cell";
            state = getState(mData.getCells(), id);
            if (value.starts_with('#')) // exterior
                state = IdState::Missing;
            break;
        case ScriptIdType::CellPrefix:
            name = "Cell";
            state = findCell(mCellNames, true);
            break;
        case ScriptIdType::ExteriorCellPrefix:
            name = "Exterior cell";
            if (!value.empty()) // stops the script in the game
                state = findCell(mExteriorCellNames, true);
            break;
        case ScriptIdType::Object:
            name = "Object";
            state = getObjectState(mData, id, [](Type) { return true; });
            break;
        case ScriptIdType::Faction:
            name = "Faction";
            state = getState(mData.getFactions(), id);
            break;
        case ScriptIdType::Race:
            name = "Race";
            state = getState(mData.getRaces(), id);
            break;
        case ScriptIdType::Region:
            name = "Region";
            state = getState(mData.getRegions(), id);
            break;
        case ScriptIdType::CreatureList:
            name = "Levelled creature list";
            state = getObjectState(mData, id, [](Type object) { return object == Type::Type_CreatureLevelledList; });
            break;
        case ScriptIdType::CreatureListEntry:
            name = "Creature";
            state = getObjectState(mData, id,
                [](Type object) { return isActor(object) || object == Type::Type_CreatureLevelledList; });
            break;
        case ScriptIdType::ItemList:
            name = "Levelled item list";
            state = getObjectState(mData, id, [](Type object) { return object == Type::Type_ItemLevelledList; });
            break;
        case ScriptIdType::Creature:
            name = "Creature";
            state = getObjectState(mData, id, [](Type object) { return object == Type::Type_Creature; });
            break;
    }

    switch (state)
    {
        case IdState::Valid:
            break;
        case IdState::Missing:
            return std::string(name) + " '" + value + "' does not exist";
        case IdState::Deleted:
            return std::string(name) + " '" + value + "' is deleted";
        case IdState::WrongType:
            return "Object '" + value + "' has the wrong type, expected: " + Misc::StringUtils::lowerCase(name);
    }
    return {};
}

void CSMWorld::ScriptContext::checkArgument(int command, int index, const std::string& value,
    const Compiler::TokenLoc& loc, Compiler::ErrorHandler& errorHandler) const
{
    if (!mCheckIds || getExtensions() == nullptr)
        return;

    if (mArguments.empty())
        for (const ScriptArgument& argument : getScriptArguments())
            mArguments.emplace(
                std::make_pair(getExtensions()->searchKeyword(std::string(argument.mCommand)), argument.mIndex),
                &argument);

    const auto found = mArguments.find(std::make_pair(command, index));
    if (found == mArguments.end())
        return;

    const ScriptArgument& argument = *found->second;
    if (value.empty() && argument.mHarmless && argument.mType != ScriptIdType::ExteriorCellPrefix)
        return;

    const std::string problem = findProblem(argument.mType, value);
    if (problem.empty())
        return;

    if (argument.mHarmless)
        errorHandler.warning(problem, loc);
    else
        errorHandler.error(problem, loc);
}

void CSMWorld::ScriptContext::checkReference(
    const std::string& id, const Compiler::TokenLoc& loc, Compiler::ErrorHandler& errorHandler) const
{
    if (!mCheckIds)
        return;

    // The game does not compile a script with a reference to anything else.
    const ESM::RefId refId = ESM::RefId::stringRefId(id);
    const IdState object = getObjectState(mData, refId, [](Type) { return true; });
    const IdState script = getState(mData.getScripts(), refId);
    if (object == IdState::Valid || script == IdState::Valid)
        return;

    if (object == IdState::Deleted || script == IdState::Deleted)
        errorHandler.error("Reference '" + id + "' is deleted", loc);
    else
        errorHandler.error("Reference '" + id + "' is neither an object nor a script", loc);
}

bool CSMWorld::ScriptContext::isId(const ESM::RefId& name) const
{
    if (name == "player") // always exists in the game
        return true;

    if (!mIdsUpdated)
    {
        mIds = mData.getIds();

        std::sort(mIds.begin(), mIds.end());

        mIdsUpdated = true;
    }

    return std::binary_search(mIds.begin(), mIds.end(), name);
}

void CSMWorld::ScriptContext::invalidateIds()
{
    mIdsUpdated = false;
    mCellNamesUpdated = false;
}

void CSMWorld::ScriptContext::clear()
{
    mIds.clear();
    mIdsUpdated = false;
    mCellNamesUpdated = false;
    mLocals.clear();
}

bool CSMWorld::ScriptContext::clearLocals(const std::string& script)
{
    const auto iter = mLocals.find(script);

    if (iter != mLocals.end())
    {
        mLocals.erase(iter);
        mIdsUpdated = false;
        return true;
    }

    return false;
}
