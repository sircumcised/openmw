#include "scriptcheck.hpp"

#include <string>

#include <apps/opencs/model/doc/messages.hpp>
#include <apps/opencs/model/prefs/category.hpp>
#include <apps/opencs/model/prefs/setting.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/record.hpp>
#include <apps/opencs/model/world/scriptcontext.hpp>
#include <apps/opencs/model/world/universalid.hpp>

#include <components/compiler/extensions0.hpp>
#include <components/esm3/loadscpt.hpp>

#include "../doc/document.hpp"

#include "../world/data.hpp"

#include "../prefs/state.hpp"

#include "scriptcompiler.hpp"

CSMTools::ScriptCheckStage::ScriptCheckStage(const CSMDoc::Document& document)
    : mDocument(document)
    , mContext(document.getData())
    , mWarningsMode(1)
    , mIgnoreBaseRecords(false)
{
    Compiler::registerExtensions(mExtensions);
    mContext.setExtensions(&mExtensions);
}

int CSMTools::ScriptCheckStage::setup()
{
    mWarningsMode = getWarningsMode(CSMPrefs::get()["Scripts"]["warnings"].toString());
    mIgnoreBaseRecords = CSMPrefs::get()["Reports"]["ignore-base-records"].isTrue();

    mContext.clear();
    mContext.setCheckIds(CSMPrefs::get()["Scripts"]["check-ids"].isTrue());

    return mDocument.getData().getScripts().getSize();
}

void CSMTools::ScriptCheckStage::perform(int stage, CSMDoc::Messages& messages)
{
    const CSMWorld::Record<ESM::Script>& record = mDocument.getData().getScripts().getRecord(stage);

    // Skip "Base" records (setting!) and "Deleted" records
    if ((mIgnoreBaseRecords && record.mState == CSMWorld::RecordBase::State_BaseOnly) || record.isDeleted())
        return;

    const CSMWorld::UniversalId id(CSMWorld::UniversalId::Type_Script, mDocument.getData().getScripts().getId(stage));

    for (const ScriptMessage& message : compileScript(record.get().mScriptText, mContext, mWarningsMode))
    {
        // The script window counts lines from 0.
        const std::string hint = message.mLine < 0
            ? std::string()
            : "l:" + std::to_string(message.mLine) + " " + std::to_string(message.mColumn);
        messages.add(id, describe(message), hint, message.mSeverity);
    }
}
