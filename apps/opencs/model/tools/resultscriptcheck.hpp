#ifndef CSM_TOOLS_RESULTSCRIPTCHECK_H
#define CSM_TOOLS_RESULTSCRIPTCHECK_H

#include <string>
#include <vector>

#include <components/compiler/extensions.hpp>
#include <components/compiler/locals.hpp>

#include "../doc/stage.hpp"

#include "../world/scriptcontext.hpp"

#include "scriptcompiler.hpp"

namespace CSMWorld
{
    class Data;
}

namespace CSMTools
{
    /// Compiles the result of a dialogue like the game does.
    /// \param actor Actor of the record, can be empty
    /// \param actorLocals Local variables of all actors, for a record without an actor
    std::vector<ScriptMessage> compileResultScript(const std::string& source, const ESM::RefId& actor,
        const CSMWorld::ScriptContext& context, Compiler::Locals& actorLocals, int warningsMode);

    /// \brief VerifyStage: make sure that the results of dialogues compile
    class ResultScriptCheckStage : public CSMDoc::Stage
    {
        const CSMWorld::Data& mData;
        Compiler::Extensions mExtensions;
        CSMWorld::ScriptContext mContext;
        Compiler::Locals mActorLocals;
        int mWarningsMode = 1;
        bool mIgnoreBaseRecords = false;

    public:
        explicit ResultScriptCheckStage(const CSMWorld::Data& data);

        int setup() override;
        ///< \return number of steps

        void perform(int stage, CSMDoc::Messages& messages) override;
        ///< Messages resulting from this stage will be appended to \a messages.
    };
}

#endif
