#ifndef CSM_WORLD_SCRIPTARGUMENTS_H
#define CSM_WORLD_SCRIPTARGUMENTS_H

#include <span>
#include <string_view>

namespace CSMWorld
{
    /// What an argument of a script command names
    enum class ScriptIdType
    {
        Item, // including levelled lists
        Spell,
        SpellSource, // spell, enchantment or item
        Script,
        Sound,
        Journal,
        Topic,
        Actor,
        Cell, // name of a cell or a region
        CellOrCoordinates,
        InteriorCell,
        CellPrefix, // first part of the name of a cell or a region
        ExteriorCellPrefix, // first part of the name of an exterior cell
        Object,
        Faction,
        Race,
        Region,
        CreatureList,
        CreatureListEntry,
        ItemList,
        Creature,
    };

    struct ScriptArgument
    {
        std::string_view mCommand; // lower case
        int mIndex; // starts at 0
        ScriptIdType mType;
        bool mHarmless; // The command only reads or removes something, and the game continues without a message.
    };

    std::span<const ScriptArgument> getScriptArguments();
}

#endif
