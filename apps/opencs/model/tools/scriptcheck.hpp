#ifndef CSM_TOOLS_SCRIPTCHECK_H
#define CSM_TOOLS_SCRIPTCHECK_H

#include <components/compiler/extensions.hpp>

#include "../doc/stage.hpp"

#include "../world/scriptcontext.hpp"

namespace CSMDoc
{
    class Document;
}

namespace CSMTools
{
    /// \brief VerifyStage: make sure that scripts compile
    class ScriptCheckStage : public CSMDoc::Stage
    {
        const CSMDoc::Document& mDocument;
        Compiler::Extensions mExtensions;
        CSMWorld::ScriptContext mContext;
        int mWarningsMode;
        bool mIgnoreBaseRecords;

    public:
        ScriptCheckStage(const CSMDoc::Document& document);

        int setup() override;
        ///< \return number of steps

        void perform(int stage, CSMDoc::Messages& messages) override;
        ///< Messages resulting from this tage will be appended to \a messages.
    };
}

#endif
