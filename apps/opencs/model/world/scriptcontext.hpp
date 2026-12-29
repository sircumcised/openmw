#ifndef CSM_WORLD_SCRIPTCONTEXT_H
#define CSM_WORLD_SCRIPTCONTEXT_H

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <components/compiler/context.hpp>
#include <components/compiler/locals.hpp>
#include <components/misc/algorithm.hpp>

namespace CSMWorld
{
    class Data;
    struct ScriptArgument;
    enum class ScriptIdType;

    class ScriptContext : public Compiler::Context
    {
        const Data& mData;
        mutable std::vector<ESM::RefId> mIds;
        mutable bool mIdsUpdated;
        mutable std::map<ESM::RefId, Compiler::Locals, std::less<>> mLocals;
        mutable std::map<std::pair<int, int>, const ScriptArgument*> mArguments; // by command and position
        mutable std::set<std::string, std::less<>> mCellNames; // lower case, with the names and IDs of regions
        mutable std::set<std::string, std::less<>> mExteriorCellNames; // lower case
        mutable bool mCellNamesUpdated = false;
        bool mCheckIds = false;
        bool mDialogue = false;

        /// \return Problem with an ID, empty if there is none
        std::string findProblem(ScriptIdType type, const std::string& value) const;

        void updateCellNames() const;

        /// \return ID of the script of a referenceable, empty if there is none
        ESM::RefId getScript(int referenceable) const;

        /// \return Local variables of a script, nullptr if there is no such script
        const Compiler::Locals* getLocals(const ESM::RefId& script) const;

    public:
        ScriptContext(const Data& data);

        /// Report IDs that do not exist? Off by default.
        void setCheckIds(bool check) { mCheckIds = check; }

        /// Follow the rules for the result of a dialogue, which cannot declare local variables. Off by default.
        void setDialogue(bool dialogue) { mDialogue = dialogue; }

        bool canDeclareLocals() const override;
        ///< Is the compiler allowed to declare local variables?

        char getGlobalType(const std::string& name) const override;
        ///< 'l: long, 's': short, 'f': float, ' ': does not exist.

        std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const override;
        ///< Return type of member variable \a name in script \a id or in script of reference of
        /// \a id
        /// \return first: 'l: long, 's': short, 'f': float, ' ': does not exist.
        /// second: true: script of reference

        bool isId(const ESM::RefId& name) const override;
        ///< Does \a name match an ID, that can be referenced?

        void checkArgument(int command, int index, const std::string& value, const Compiler::TokenLoc& loc,
            Compiler::ErrorHandler& errorHandler) const override;

        void checkReference(const std::string& id, const Compiler::TokenLoc& loc,
            Compiler::ErrorHandler& errorHandler) const override;

        /// \return Local variables of the script of an object, nothing if there is no such object
        std::optional<Compiler::Locals> getObjectLocals(const ESM::RefId& object) const;

        /// \return Every local variable of the scripts of all NPCs and creatures. Where types differ, the first counts.
        Compiler::Locals getActorLocals() const;

        void invalidateIds();
        ///< Forget all IDs and names of cells.

        void clear();
        ///< Remove all cached data.

        /// \return Were there any locals that needed clearing?
        bool clearLocals(const std::string& script);
    };
}

#endif
